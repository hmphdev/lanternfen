"""Lanternfen's required route service, intended for an HTTPS reverse proxy."""

import json
import os
import re
from http import HTTPStatus
from http.client import HTTPException, HTTPSConnection
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlsplit


ANSWER_OPTIONS = (
    ("shelter", "water", "distance"),
    ("wait", "watch", "act"),
    ("memory", "rhythm", "wonder"),
)
ORIGINS = frozenset(("west", "bank", "east"))
DEFAULT_BASE_URL = "https://api.openai.com/v1"
MAX_REQUEST_BYTES = 256
MAX_UPSTREAM_BYTES = 16 * 1024
CLIENT_TIMEOUT = 3
UPSTREAM_TIMEOUT = 5
JSON_CONTENT_TYPE = re.compile(
    r'application/json(?:\s*;\s*charset\s*=\s*(?:utf-8|"utf-8"))?',
    re.IGNORECASE | re.ASCII,
)
SYSTEM_PROMPT = (
    "Choose a starting point in Lanternfen from three answers in order: place, "
    "approach, and motif. west is Alder Shelter (shelter, wait, memory). "
    "bank is Rainlight Bank (water, watch, rhythm). east is Falls Crossing "
    "(distance, act, wonder). For mixed answers choose the best overall fit. "
    "Return exactly one lowercase word: west, bank, or east."
)


def _unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError("Duplicate JSON key")
        result[key] = value
    return result


def _reject_constant(_value):
    raise ValueError("Invalid JSON constant")


def _load_json(body):
    try:
        return json.loads(
            body.decode("utf-8"),
            object_pairs_hook=_unique_object,
            parse_constant=_reject_constant,
        )
    except RecursionError:
        raise ValueError("JSON nesting is too deep") from None


def parse_answers(body):
    if len(body) > MAX_REQUEST_BYTES:
        raise ValueError("Request body too large")
    payload = _load_json(body)
    if not isinstance(payload, dict) or payload.keys() != {"answers"}:
        raise ValueError("Expected an answers object")
    answers = payload["answers"]
    if not isinstance(answers, list) or len(answers) != len(ANSWER_OPTIONS):
        raise ValueError("Expected three answers")
    if any(
        not isinstance(answer, str) or answer not in options
        for answer, options in zip(answers, ANSWER_OPTIONS)
    ):
        raise ValueError("Invalid answer")
    return tuple(answers)


def _validate_origin(origin):
    if not isinstance(origin, str) or origin not in ORIGINS:
        raise ValueError("Invalid origin")
    return origin


def parse_model_origin(body):
    if len(body) > MAX_UPSTREAM_BYTES:
        raise ValueError("Upstream body too large")
    payload = _load_json(body)
    choices = payload.get("choices") if isinstance(payload, dict) else None
    if not isinstance(choices, list) or len(choices) != 1:
        raise ValueError("Expected one upstream choice")
    choice = choices[0]
    if not isinstance(choice, dict) or choice.get("finish_reason", "stop") != "stop":
        raise ValueError("Incomplete upstream choice")
    message = choice.get("message")
    if (
        not isinstance(message, dict)
        or message.get("role", "assistant") != "assistant"
        or message.get("refusal") is not None
        or message.get("tool_calls")
        or message.get("function_call") is not None
    ):
        raise ValueError("Invalid upstream message")
    return _validate_origin(message.get("content"))


class OpenAIOrigin:
    def __init__(self, api_key, base_url, model):
        if not re.fullmatch(r"[!-~]{1,512}", api_key):
            raise ValueError("Set OPENAI_API_KEY to a valid API token")
        if not re.fullmatch(r"[!-~]{1,200}", model):
            raise ValueError("Set LANTERNFEN_MODEL explicitly to a model ID")
        try:
            if not re.fullmatch(r"[!-~]{1,2048}", base_url) or any(
                char in base_url for char in "?#\\"
            ):
                raise ValueError
            url = urlsplit(base_url)
            if url.scheme != "https" or not url.hostname or "@" in url.netloc:
                raise ValueError
            self.host = url.hostname
            self.port = url.port
        except ValueError:
            raise ValueError("Set OPENAI_BASE_URL to an HTTPS API base URL") from None
        self.path = url.path.rstrip("/") + "/chat/completions"
        self.api_key = api_key
        self.model = model

    def __call__(self, answers):
        body = json.dumps(
            {
                "model": self.model,
                "messages": [
                    {"role": "system", "content": SYSTEM_PROMPT},
                    {"role": "user", "content": json.dumps({"answers": answers})},
                ],
                "max_completion_tokens": 32,
                "n": 1,
                "stream": False,
            },
            separators=(",", ":"),
        ).encode("utf-8")
        # A direct HTTPS connection neither follows redirects nor retries.
        connection = HTTPSConnection(self.host, self.port, timeout=UPSTREAM_TIMEOUT)
        try:
            connection.request(
                "POST",
                self.path,
                body,
                {
                    "Authorization": "Bearer " + self.api_key,
                    "Content-Type": "application/json",
                },
            )
            with connection.getresponse() as response:
                if response.status != HTTPStatus.OK:
                    raise ValueError("Upstream request failed")
                return parse_model_origin(response.read(MAX_UPSTREAM_BYTES + 1))
        finally:
            connection.close()


class RouteHandler(BaseHTTPRequestHandler):
    timeout = CLIENT_TIMEOUT

    def _send_json(self, status, payload):
        body = json.dumps(payload, separators=(",", ":")).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("Connection", "close")
        if status == HTTPStatus.METHOD_NOT_ALLOWED:
            self.send_header("Allow", "POST")
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)

    def send_error(self, code, message=None, explain=None):
        if code == HTTPStatus.NOT_IMPLEMENTED:
            code = HTTPStatus.METHOD_NOT_ALLOWED
        self._send_json(code, {"error": "route_unavailable"})

    def log_message(self, _format, *args):
        pass

    def do_POST(self):
        # BaseHTTPRequestHandler normalizes leading slashes in self.path.
        if self.requestline.split()[1] != "/route":
            self.send_error(HTTPStatus.NOT_FOUND)
            return
        if self.headers.get_all("Transfer-Encoding"):
            self.send_error(HTTPStatus.BAD_REQUEST)
            return
        lengths = self.headers.get_all("Content-Length", [])
        if not lengths:
            self.send_error(HTTPStatus.LENGTH_REQUIRED)
            return
        if len(lengths) != 1 or not re.fullmatch(r"[0-9]+", lengths[0]):
            self.send_error(HTTPStatus.BAD_REQUEST)
            return
        length = lengths[0].lstrip("0") or "0"
        if len(length) > len(str(MAX_REQUEST_BYTES)) or int(length) > MAX_REQUEST_BYTES:
            self.send_error(HTTPStatus.REQUEST_ENTITY_TOO_LARGE)
            return
        size = int(length)
        content_types = self.headers.get_all("Content-Type", [])
        if (
            self.headers.get_all("Content-Encoding")
            or len(content_types) != 1
            or not JSON_CONTENT_TYPE.fullmatch(content_types[0].strip())
        ):
            self.send_error(HTTPStatus.UNSUPPORTED_MEDIA_TYPE)
            return
        try:
            body = self.rfile.read(size)
            if len(body) != size:
                raise ValueError("Incomplete request body")
            answers = parse_answers(body)
        except TimeoutError:
            self.send_error(HTTPStatus.REQUEST_TIMEOUT)
            return
        except (OSError, ValueError):
            self.send_error(HTTPStatus.BAD_REQUEST)
            return

        try:
            origin = _validate_origin(self.server.choose_origin(answers))
        except TimeoutError:
            self.send_error(HTTPStatus.GATEWAY_TIMEOUT)
            return
        except (HTTPException, OSError, ValueError):
            self.send_error(HTTPStatus.BAD_GATEWAY)
            return
        self._send_json(HTTPStatus.OK, {"origin": origin})


class RouteServer(ThreadingHTTPServer):
    def __init__(self, address, choose_origin):
        self.choose_origin = choose_origin
        super().__init__(address, RouteHandler)

    def handle_error(self, _request, _client_address):
        # Avoid dumping exception details that could include request headers.
        pass


def main():
    try:
        choose_origin = OpenAIOrigin(
            os.environ.get("OPENAI_API_KEY", ""),
            os.environ.get("OPENAI_BASE_URL", DEFAULT_BASE_URL),
            os.environ.get("LANTERNFEN_MODEL", ""),
        )
    except ValueError as error:
        raise SystemExit(str(error)) from None
    with RouteServer(("127.0.0.1", 8080), choose_origin) as server:
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
