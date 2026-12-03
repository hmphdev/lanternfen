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

final routeEndpoint = _configuredEndpoint();

Uri? _configuredEndpoint() {
  final uri = Uri.tryParse(
    const String.fromEnvironment('LANTERNFEN_ROUTE_URL'),
  );
  if (uri == null ||
      uri.scheme != 'https' ||
      uri.host.isEmpty ||
      uri.userInfo.isNotEmpty ||
      uri.hasQuery ||
      uri.hasFragment)
    return null;
  return uri;
}

Origin _offline(List<String> answers) {
  const scores = {
    'shelter': 0,
    'wait': 0,
    'memory': 0,
    'water': 1,
    'watch': 1,
    'rhythm': 1,
    'distance': 2,
    'act': 2,
    'wonder': 2,
  };
  // The first answer breaks ties; the next two can agree to change the start.
  final first = scores[answers[0]] ?? 1;
  final second = scores[answers[1]];
  final third = scores[answers[2]];
  return Origin.values[second != null && second == third ? second : first];
}

Future<({Origin origin, bool usedEnquiry})> chooseOrigin(
  List<String> answers, {
  required bool online,
}) async {
  if (answers.length != crossingQuestions.length) {
    return (origin: Origin.bank, usedEnquiry: false);
  }
  for (var i = 0; i < answers.length; ++i) {
    if (!crossingQuestions[i].choices.containsKey(answers[i])) {
      return (origin: Origin.bank, usedEnquiry: false);
    }
  }
  final endpoint = routeEndpoint;
  if (online && endpoint != null) {
    final client = HttpClient()..connectionTimeout = const Duration(seconds: 3);
    try {
      final origin = await _request(
        client,
        endpoint,
        answers,
      ).timeout(const Duration(seconds: 6));
      if (origin != null) return (origin: origin, usedEnquiry: true);
    } on Exception {
      // A bad reply or timeout never blocks the start of the game.
    } finally {
      client.close(force: true);
    }
  }
  return (origin: _offline(answers), usedEnquiry: false);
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
