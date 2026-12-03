"""Route service tests with in-memory HTTP streams and a stub upstream."""

import importlib.util
import io
import itertools
import json
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch


spec = importlib.util.spec_from_file_location(
    "route_server", Path(__file__).resolve().parents[1] / "tools" / "route_server.py"
)
route_server = importlib.util.module_from_spec(spec)
spec.loader.exec_module(route_server)

VALID_BODY = b'{"answers":["shelter","wait","memory"]}'
VALID_ANSWERS = ("shelter", "wait", "memory")
OPTIONS = (
    ("shelter", "water", "distance"),
    ("wait", "watch", "act"),
    ("memory", "rhythm", "wonder"),
)


def model_body(content, **choice_fields):
    return json.dumps(
        {"choices": [{"message": {"content": content}, **choice_fields}]}
    ).encode("utf-8")


def request(choose_origin, body=VALID_BODY, method="POST", path="/route", headers=None):
    if headers is None:
        headers = (
            ("Content-Type", "application/json; charset=utf-8"),
            ("Content-Length", str(len(body))),
        )
    head = f"{method} {path} HTTP/1.1\r\n"
    head += "".join(f"{key}: {value}\r\n" for key, value in headers)
    handler = route_server.RouteHandler.__new__(route_server.RouteHandler)
    handler.server = SimpleNamespace(choose_origin=choose_origin)
    handler.rfile = io.BytesIO((head + "\r\n").encode("ascii") + body)
    handler.wfile = io.BytesIO()
    handler.handle_one_request()
    response_headers, _, response_body = handler.wfile.getvalue().partition(b"\r\n\r\n")
    return int(response_headers.split()[1]), json.loads(response_body)


class ParsingTests(unittest.TestCase):
    def test_all_ordered_combinations(self):
        for answers in itertools.product(*OPTIONS):
            with self.subTest(answers=answers):
                body = json.dumps({"answers": answers}).encode("utf-8")
                self.assertEqual(route_server.parse_answers(body), answers)

    def test_invalid_request_json_and_shapes(self):
        for body in (
            b"\xff",
            b"{",
            b"[]",
            b"{}",
            b'{"answers":"shelter,wait,memory"}',
            b'{"answers":["shelter","wait"]}',
            b'{"answers":["shelter","wait","memory","wonder"]}',
            b'{"answers":["wait","shelter","memory"]}',
            b'{"answers":["Shelter","wait","memory"]}',
            b'{"answers":["shelter",true,"memory"]}',
            b'{"answers":["shelter",NaN,"memory"]}',
            b'{"answers":["shelter","wait","memory"],"model":"untrusted"}',
            b'{"answers":null,"answers":["shelter","wait","memory"]}',
            VALID_BODY + b" " * route_server.MAX_REQUEST_BYTES,
        ):
            with self.subTest(body=body):
                with self.assertRaises(ValueError):
                    route_server.parse_answers(body)

    def test_exact_model_origin(self):
        for origin in ("west", "bank", "east"):
            with self.subTest(origin=origin):
                self.assertEqual(
                    route_server.parse_model_origin(model_body(origin)), origin
                )

    def test_invalid_model_responses(self):
        for body in (
            b"not JSON",
            b'{"choices":[]}',
            b'{"choices":[{},{}]}',
            b'{"choices":[{"message":{"content":"north","content":"west"}}]}',
            b'{"choices":[{"message":{"content":"west","refusal":"no"}}]}',
            b'{"choices":[{"message":{"content":"west","role":"user"}}]}',
            model_body({"origin": "west"}),
            model_body(None),
            model_body(" west"),
            model_body("east\n"),
            model_body("West"),
            model_body("north"),
            model_body("west because it fits"),
            model_body("west", finish_reason="length"),
            model_body("west") + b" " * route_server.MAX_UPSTREAM_BYTES,
        ):
            with self.subTest(body=body[:160]):
                with self.assertRaises(ValueError):
                    route_server.parse_model_origin(body)


class RouteTests(unittest.TestCase):
    def test_route_passes_only_validated_answers_and_returns_origin(self):
        choose = Mock(return_value="bank")
        self.assertEqual(request(choose), (200, {"origin": "bank"}))
        choose.assert_called_once_with(VALID_ANSWERS)

    def test_bad_requests_never_call_upstream(self):
        content_type = ("Content-Type", "application/json")
        length = ("Content-Length", str(len(VALID_BODY)))
        cases = (
            (404, {"path": "/other"}),
            (404, {"path": "//route"}),
            (404, {"path": "/route?extra=1"}),
            (405, {"method": "GET"}),
            (411, {"headers": (content_type,)}),
            (400, {"headers": (content_type, length, length)}),
            (400, {"headers": (content_type, ("Content-Length", "-1"))}),
            (400, {"headers": (content_type, length, ("Transfer-Encoding", "chunked"))}),
            (413, {"headers": (content_type, ("Content-Length", "9" * 100))}),
            (415, {"headers": (length, ("Content-Type", "text/plain"))}),
            (415, {"headers": (length, content_type, content_type)}),
            (415, {"headers": (length, content_type, ("Content-Encoding", "gzip"))}),
            (400, {"headers": (content_type, length), "body": b"{}"}),
            (400, {"body": b'{"answers":["free text","wait","memory"]}'}),
        )
        choose = Mock()
        for status, kwargs in cases:
            with self.subTest(status=status, kwargs=kwargs):
                self.assertEqual(
                    request(choose, **kwargs), (status, {"error": "route_unavailable"})
                )
        choose.assert_not_called()

    def test_upstream_failures_are_generic_and_have_no_origin(self):
        for status, choose in (
            (502, Mock(return_value="north")),
            (502, Mock(side_effect=ValueError("private upstream error"))),
            (504, Mock(side_effect=TimeoutError("private upstream error"))),
        ):
            with self.subTest(status=status):
                self.assertEqual(request(choose), (status, {"error": "route_unavailable"}))


class UpstreamTests(unittest.TestCase):
    def test_configured_https_request_is_bounded(self):
        choose = route_server.OpenAIOrigin(
            "stub-token", "https://example.test:9443/v1/", "stub-model"
        )
        with patch.object(route_server, "HTTPSConnection") as connect:
            connection = connect.return_value
            upstream = connection.getresponse.return_value.__enter__.return_value
            upstream.status = 200
            upstream.read.return_value = model_body("east", finish_reason="stop")
            self.assertEqual(choose(VALID_ANSWERS), "east")

        connect.assert_called_once_with(
            "example.test", 9443, timeout=route_server.UPSTREAM_TIMEOUT
        )
        upstream.read.assert_called_once_with(route_server.MAX_UPSTREAM_BYTES + 1)
        connection.close.assert_called_once_with()
        connection.request.assert_called_once()
        method, path, body, headers = connection.request.call_args.args
        self.assertEqual((method, path), ("POST", "/v1/chat/completions"))
        self.assertEqual(
            headers,
            {"Authorization": "Bearer stub-token", "Content-Type": "application/json"},
        )
        payload = json.loads(body)
        self.assertEqual(payload["model"], "stub-model")
        self.assertEqual(payload["n"], 1)
        self.assertIs(payload["stream"], False)
        self.assertEqual(payload["max_completion_tokens"], 32)
        self.assertEqual(
            json.loads(payload["messages"][1]["content"]),
            {"answers": list(VALID_ANSWERS)},
        )

    def test_upstream_redirect_is_not_followed(self):
        choose = route_server.OpenAIOrigin(
            "stub-token", route_server.DEFAULT_BASE_URL, "stub-model"
        )
        with patch.object(route_server, "HTTPSConnection") as connect:
            connection = connect.return_value
            upstream = connection.getresponse.return_value.__enter__.return_value
            upstream.status = 307
            with self.assertRaises(ValueError):
                choose(VALID_ANSWERS)
            connection.request.assert_called_once()
            upstream.read.assert_not_called()
            connection.close.assert_called_once_with()

    def test_rejects_missing_config_or_unsafe_upstream_url(self):
        for api_key, base_url, model in (
            ("", route_server.DEFAULT_BASE_URL, "stub-model"),
            ("stub-token\n", route_server.DEFAULT_BASE_URL, "stub-model"),
            ("stub-token", route_server.DEFAULT_BASE_URL, ""),
            ("stub-token", "http://example.test/v1", "stub-model"),
            ("stub-token", "https://user@example.test/v1", "stub-model"),
            ("stub-token", "https://example.test/v1?key=private", "stub-model"),
        ):
            with self.assertRaises(ValueError):
                route_server.OpenAIOrigin(api_key, base_url, model)


if __name__ == "__main__":
    unittest.main()
