import 'dart:convert';
import 'dart:io';

enum Origin {
  west('Alder Shelter'),
  bank('Rainlight Bank'),
  east('Falls Crossing');

  const Origin(this.title);
  final String title;
}

class CrossingQuestion {
  const CrossingQuestion(this.prompt, this.choices);
  final String prompt;
  final Map<String, String> choices;
}

const crossingQuestions = [
  CrossingQuestion('The rain closes in. What draws you onward?', {
    'shelter': 'A quiet place beneath the alders',
    'water': 'A light reflected in still water',
    'distance': 'The falls, far across the ravine',
  }),
  CrossingQuestion('Your lantern falters. What do you do?', {
    'wait': 'Cup it in both hands and wait',
    'watch': 'Watch how the flame moves',
    'act': 'Keep walking before it goes out',
  }),
  CrossingQuestion('What would you carry through the dark?', {
    'memory': 'The memory of someone I knew',
    'rhythm': 'A tune in time with the rain',
    'wonder': 'A question with no answer yet',
  }),
];

final _routeEndpoint = _configuredEndpoint();
final _surplusEndpoint = Uri.https(
  'api.surplusintelligence.ai',
  '/v1/chat/completions',
);

bool get usesPersonalGuide => _routeEndpoint == null;
const defaultSurplusModel = 'claude-opus-4.6';
const _guidePrompt =
    'Choose Veyr’s starting point in Lanternfen from the '
    'three answers in order: place, approach, and motif. West is Alder Shelter '
    '(shelter, wait, memory); bank is Rainlight Bank (water, watch, rhythm); '
    'east is Falls Crossing (distance, act, wonder). For mixed answers choose '
    'the best fit. Reply with one lowercase word: west, bank, or east.';

enum RouteFailure implements Exception {
  notConfigured,
  invalidAnswers,
  credentialsRejected,
  paymentRequired,
  modelUnavailable,
  unavailable,
}

Uri? _configuredEndpoint() {
  final uri = Uri.tryParse(
    const String.fromEnvironment('LANTERNFEN_ROUTE_URL'),
  );
  if (uri == null ||
      uri.scheme != 'https' ||
      uri.host.isEmpty ||
      uri.userInfo.isNotEmpty ||
      uri.path.isEmpty ||
      uri.hasQuery ||
      uri.hasFragment) {
    return null;
  }
  return uri;
}

Future<Origin> chooseOrigin(
  List<String> answers, {
  String? surplusKey,
  String surplusModel = defaultSurplusModel,
}) async {
  if (answers.length != crossingQuestions.length) {
    throw RouteFailure.invalidAnswers;
  }
  for (var i = 0; i < answers.length; ++i) {
    if (!crossingQuestions[i].choices.containsKey(answers[i])) {
      throw RouteFailure.invalidAnswers;
    }
  }
  final personal = usesPersonalGuide;
  if (personal && (surplusKey == null || surplusKey.isEmpty)) {
    throw RouteFailure.notConfigured;
  }
  final client = HttpClient()..connectionTimeout = const Duration(seconds: 5);
  try {
    final origin = await _request(
      client,
      _routeEndpoint ?? _surplusEndpoint,
      answers,
      key: personal ? surplusKey : null,
      model: surplusModel,
    ).timeout(Duration(seconds: personal ? 25 : 6));
    if (origin != null) return origin;
  } on RouteFailure {
    rethrow;
  } on Exception {
    throw RouteFailure.unavailable;
  } finally {
    client.close(force: true);
  }
  throw RouteFailure.unavailable;
}

Future<Origin?> _request(
  HttpClient client,
  Uri uri,
  List<String> answers, {
  required String? key,
  required String model,
}) async {
  final request = await client.postUrl(uri);
  request.followRedirects = false;
  if (key != null)
    request.headers.set(HttpHeaders.authorizationHeader, 'Bearer $key');
  final payload = utf8.encode(
    jsonEncode(
      key == null
          ? {'answers': answers}
          : {
              'model': model,
              'messages': [
                {'role': 'system', 'content': _guidePrompt},
                {
                  'role': 'user',
                  'content': jsonEncode({'answers': answers}),
                },
              ],
              'max_tokens': 64,
              'stream': false,
            },
    ),
  );
  request.headers.contentType = ContentType.json;
  request.contentLength = payload.length;
  request.add(payload);
  final reply = await request.close();
  if (reply.statusCode != HttpStatus.ok) {
    if (key != null) {
      switch (reply.statusCode) {
        case 401 || 403:
          throw RouteFailure.credentialsRejected;
        case 402:
          throw RouteFailure.paymentRequired;
        case 400 || 404:
          throw RouteFailure.modelUnavailable;
      }
    }
    return null;
  }
  final limit = key == null ? 512 : 16 * 1024;
  final body = <int>[];
  await for (final chunk in reply) {
    if (body.length + chunk.length > limit) return null;
    body.addAll(chunk);
  }
  return parseGuideOrigin(utf8.decode(body), personal: key != null);
}

Origin? parseGuideOrigin(String body, {required bool personal}) {
  final value = jsonDecode(body);
  if (value is! Map<String, dynamic>) return null;
  Object? choice = value['origin'];
  if (personal) {
    final choices = value['choices'];
    if (choices is! List || choices.length != 1) return null;
    final completion = choices.single;
    if (completion is! Map || completion['finish_reason'] != 'stop')
      return null;
    final message = completion['message'];
    if (message is! Map || message['refusal'] != null) return null;
    final content = message['content'];
    choice = content is String ? content.trim() : null;
  }
  for (final origin in Origin.values) {
    if (origin.name == choice) return origin;
  }
  return null;
}
