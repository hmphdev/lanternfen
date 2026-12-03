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

enum RouteFailure implements Exception {
  notConfigured,
  invalidAnswers,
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

Future<Origin> chooseOrigin(List<String> answers) async {
  if (answers.length != crossingQuestions.length) {
    throw RouteFailure.invalidAnswers;
  }
  for (var i = 0; i < answers.length; ++i) {
    if (!crossingQuestions[i].choices.containsKey(answers[i])) {
      throw RouteFailure.invalidAnswers;
    }
  }
  final endpoint = _routeEndpoint;
  if (endpoint == null) throw RouteFailure.notConfigured;

  final client = HttpClient()..connectionTimeout = const Duration(seconds: 3);
  try {
    final origin = await _request(
      client,
      endpoint,
      answers,
    ).timeout(const Duration(seconds: 6));
    if (origin != null) return origin;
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
  List<String> answers,
) async {
  final request = await client.postUrl(uri);
  request.followRedirects = false;
  final payload = utf8.encode(jsonEncode({'answers': answers}));
  request.headers.contentType = ContentType.json;
  request.contentLength = payload.length;
  request.add(payload);
  final reply = await request.close();
  if (reply.statusCode != HttpStatus.ok) return null;
  final body = <int>[];
  await for (final chunk in reply) {
    if (body.length + chunk.length > 512) return null;
    body.addAll(chunk);
  }
  final value = jsonDecode(utf8.decode(body));
  if (value is! Map<String, dynamic>) return null;
  for (final origin in Origin.values) {
    if (origin.name == value['origin']) return origin;
  }
  return null;
}
