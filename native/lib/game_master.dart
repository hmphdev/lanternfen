import 'dart:convert';

import 'gm_content.dart';
import 'route_choice.dart';

typedef GmCompletion =
    Future<Map<String, dynamic>> Function(Map<String, dynamic> request);

typedef WorldSnapshot = ({
  int chunk,
  int waylights,
  bool won,
  bool waymark,
  bool waymarkLit,
  bool streamed,
  bool water,
});

typedef ActiveEncounter = ({int chunk, String id});
typedef EncounterRecord = ({String id, String choice});

class GmUnavailable implements Exception {
  const GmUnavailable();
}

/// One crossing's bounded encounter state. Native facts are read-only here.
class GameMaster {
  GameMaster({
    required this.origin,
    required this.model,
    required this.complete,
  });

  final Origin origin;
  final String model;
  final GmCompletion complete;

  static const memoryLimit = 64;
  static const _offerLimit = 5;
  static final _catalog = {
    for (final site in Site.values)
      site: List.unmodifiable(
        encounters.keys.where((id) => encounters[id]!.site == site),
      ),
  };
  final _history = <int, EncounterRecord>{};
  WorldSnapshot? world;
  ActiveEncounter? _active;
  ActiveEncounter? get active => _active;
  bool get canStart {
    final snapshot = world;
    return !_closed &&
        !_running &&
        active == null &&
        snapshot != null &&
        !_history.containsKey(snapshot.chunk) &&
        _localSites(snapshot).any((site) => _catalog[site]!.isNotEmpty);
  }

  bool _running = false;
  bool _closed = false;

  void close() => _closed = true;

  Future<void> start() => _turn(null);

  Future<void> resolve(String choice) => _turn(choice);

  Future<void> _turn(String? choice) async {
    final initialWorld = world;
    final initialActive = active;
    if (_closed ||
        _running ||
        initialWorld == null ||
        (choice == null
            ? !canStart
            : initialActive == null ||
                  initialActive.chunk != initialWorld.chunk ||
                  !encounters[initialActive.id]!.choices.containsKey(choice))) {
      throw const GmUnavailable();
    }
    _running = true;
    try {
      final id = await _runTurn(initialWorld, initialActive, choice);
      if (_closed || world?.chunk != initialWorld.chunk)
        throw const GmUnavailable();
      if (choice == null) {
        if (!_available(world!, encounters[id]!)) throw const GmUnavailable();
        _active = (chunk: initialWorld.chunk, id: id);
      } else {
        _history.remove(initialWorld.chunk);
        _history[initialWorld.chunk] = (id: id, choice: choice);
        if (_history.length > memoryLimit) _history.remove(_history.keys.first);
        _active = null;
      }
    } on Exception {
      throw const GmUnavailable();
    } finally {
      _running = false;
    }
  }

  void abandon() {
    if (!_running) _active = null;
  }

  Iterable<Site> _localSites(WorldSnapshot snapshot) sync* {
    if (snapshot.waymark) yield Site.waymark;
    yield snapshot.water ? Site.shallows : Site.bank;
  }

  bool _available(WorldSnapshot snapshot, Encounter content) =>
      !_history.containsKey(snapshot.chunk) &&
      _localSites(snapshot).contains(content.site);

  Iterable<String> _localOffers(WorldSnapshot snapshot) sync* {
    // Rotate each site's indexed list by chunk. Neither the request size nor
    // the per-turn scan grows with the catalog or distance traveled.
    final lists = [for (final site in _localSites(snapshot)) _catalog[site]!];
    for (var i = 0; i < _offerLimit; i++) {
      for (final ids in lists) {
        if (i < ids.length) yield ids[(snapshot.chunk + i) % ids.length];
      }
    }
  }

  Future<String> _runTurn(
    WorldSnapshot snapshot,
    ActiveEncounter? current,
    String? playerChoice,
  ) async {
    final clock = Stopwatch()..start();
    const budget = Duration(seconds: 24);
    String? staged;
    var readWorld = false;
    var readOptions = false;
    final offered = <String>{};
    Map<String, Object?> error(String reason) => {'ok': false, 'error': reason};
    Map<String, Object?> execute(String name, Map<String, dynamic> args) {
      switch (name) {
        case 'inspect_world':
          if (args.isNotEmpty) return error('Expected no arguments.');
          readWorld = true;
          return {
            'ok': true,
            'chunk': snapshot.chunk,
            'region': snapshot.streamed ? 'streamed fen' : 'starter ravine',
            'ground': snapshot.water ? 'shallow water' : 'dry bank',
            'local_waymark': snapshot.waymark
                ? (snapshot.waymarkLit ? 'lit' : 'unlit')
                : 'absent',
            'origin': origin.name,
            'starter_waylights_lit': [
              for (final origin in Origin.values)
                if ((snapshot.waylights & (1 << origin.index)) != 0)
                  origin.name,
            ],
            'crossing_complete': snapshot.won,
            'nearby_outcomes': [
              for (final offset in const [-2, -1, 0, 1, 2])
                if (_history[snapshot.chunk + offset] case final record?)
                  {
                    'chunk': snapshot.chunk + offset,
                    'id': record.id,
                    'choice': record.choice,
                  },
            ],
          };
        case 'find_encounters':
          if (args.isNotEmpty) return error('Expected no arguments.');
          if (current != null) return error('An encounter is already open.');
          offered.addAll(_localOffers(snapshot).take(_offerLimit));
          return {
            'ok': true,
            'encounters': [
              for (final id in offered)
                {'id': id, 'hook': encounters[id]!.hook},
            ],
          };
        case 'inspect_encounter':
          if (args.isNotEmpty) return error('Expected no arguments.');
          if (current == null) return error('There is no open encounter.');
          readOptions = true;
          return {
            'ok': true,
            'id': current.id,
            'choices': encounters[current.id]!.choices.keys.toList(),
          };
        case 'start_encounter':
          if (!readWorld ||
              current != null ||
              playerChoice != null ||
              staged != null) {
            return error('Read the world first; only one scene can be opened.');
          }
          final id = args['id'];
          if (args.length != 1 || id is! String || !offered.contains(id)) {
            return error('Use an ID returned by find_encounters.');
          }
          staged = id;
          return {'ok': true, 'id': id};
        case 'resolve_encounter':
          if (current == null ||
              !readOptions ||
              playerChoice == null ||
              staged != null) {
            return error(
              'Read the open encounter first; resolve it only once.',
            );
          }
          if (args.length != 1 || args['choice'] != playerChoice) {
            return error('Use the player’s exact choice.');
          }
          staged = current.id;
          return {'ok': true, 'id': current.id, 'choice': playerChoice};
        default:
          return error('Unknown tool.');
      }
    }

    final messages = <Map<String, dynamic>>[
      {
        'role': 'system',
        'content':
            'Run local encounters in Lanternfen. Respect world facts and the player’s choices. '
            'Pick a fitting local encounter when asked to look around. The game provides the prose.',
      },
      {
        'role': 'user',
        'content': jsonEncode(
          playerChoice == null
              ? {'action': 'look_around'}
              : {'action': 'respond', 'choice': playerChoice},
        ),
      },
    ];
    final usedIds = <String>{};
    for (var round = 0; round < 6; round++) {
      final remaining = budget - clock.elapsed;
      if (_closed || remaining <= Duration.zero) throw const GmUnavailable();
      final response = await complete({
        'model': model,
        'messages': List.of(messages),
        'tools': _tools,
        'tool_choice': 'auto',
        'stream': false,
      }).timeout(remaining);
      if (_closed || clock.elapsed >= budget) throw const GmUnavailable();
      final choices = response['choices'];
      if (choices is! List || choices.length != 1) throw const GmUnavailable();
      final result = choices.single;
      if (result is! Map) throw const GmUnavailable();
      final message = result['message'];
      if (message is! Map ||
          message['role'] != 'assistant' ||
          message['refusal'] != null ||
          message['function_call'] != null) {
        throw const GmUnavailable();
      }
      final calls = message['tool_calls'];
      if (result['finish_reason'] == 'stop' &&
          (calls == null || (calls is List && calls.isEmpty))) {
        final id = staged;
        if (id == null) throw const GmUnavailable();
        return id;
      }
      if (result['finish_reason'] != 'tool_calls' ||
          calls is! List ||
          calls.isEmpty ||
          calls.length > 4) {
        throw const GmUnavailable();
      }
      final toolCalls = <Map<String, dynamic>>[];
      final results = <Map<String, dynamic>>[];
      for (final call in calls) {
        if (call is! Map || call['type'] != 'function')
          throw const GmUnavailable();
        final id = call['id'];
        final function = call['function'];
        if (id is! String ||
            id.isEmpty ||
            id.length > 256 ||
            !usedIds.add(id) ||
            function is! Map ||
            function['name'] is! String ||
            function['arguments'] is! String) {
          throw const GmUnavailable();
        }
        final name = function['name'] as String;
        final raw = function['arguments'] as String;
        if (name.length > 64 || raw.length > 512) throw const GmUnavailable();
        final args = _decodeArgs(raw);
        final value = args == null
            ? error('Expected a JSON object.')
            : execute(name, args);
        toolCalls.add({
          'id': id,
          'type': 'function',
          'function': {'name': name, 'arguments': raw},
        });
        results.add({
          'role': 'tool',
          'tool_call_id': id,
          'content': jsonEncode(value),
        });
      }
      messages.add({
        'role': 'assistant',
        'content': null,
        'tool_calls': toolCalls,
      });
      messages.addAll(results);
    }
    throw const GmUnavailable();
  }

  static Map<String, dynamic>? _decodeArgs(String raw) {
    try {
      final value = jsonDecode(raw);
      return value is Map<String, dynamic> ? value : null;
    } on FormatException {
      return null;
    }
  }

  EncounterRecord? memoryAt(int chunk) => _history[chunk];
}

Map<String, dynamic> _function(
  String name,
  String description, [
  String? argument,
]) => {
  'type': 'function',
  'function': {
    'name': name,
    'description': description,
    'parameters': {
      'type': 'object',
      'properties': {
        if (argument != null) argument: {'type': 'string'},
      },
      'required': [if (argument != null) argument],
      'additionalProperties': false,
    },
  },
};

final _tools = List.unmodifiable([
  _function(
    'inspect_world',
    'Read the player’s current chunk, terrain, landmarks, and crossing progress.',
  ),
  _function(
    'find_encounters',
    'Find authored encounters available in this chunk. Returns encounter IDs and hooks.',
  ),
  _function(
    'inspect_encounter',
    'Read the currently open encounter and its valid player choices.',
  ),
  _function(
    'start_encounter',
    'Open an encounter returned by find_encounters after inspecting the world.',
    'id',
  ),
  _function(
    'resolve_encounter',
    'After inspecting the open encounter, apply the exact player choice supplied this turn.',
    'choice',
  ),
]);
