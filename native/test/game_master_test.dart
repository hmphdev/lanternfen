import 'dart:convert';

import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:lanternfen_preview/game_master.dart';
import 'package:lanternfen_preview/gm_panel.dart';
import 'package:lanternfen_preview/gm_provider.dart';
import 'package:lanternfen_preview/route_choice.dart';

WorldSnapshot world(int chunk, {bool water = false, bool waymark = false}) => (
  chunk: chunk,
  waylights: 5,
  won: false,
  streamed: true,
  water: water,
  waymark: waymark,
  waymarkLit: waymark,
);

Map<String, Object> tool(String id, String name, [String args = '{}']) => {
  'type': 'function',
  'id': id,
  'function': {'name': name, 'arguments': args},
};

Map<String, dynamic> response([List<Map<String, Object>> calls = const []]) => {
  'choices': [
    {
      'finish_reason': calls.isEmpty ? 'stop' : 'tool_calls',
      'message': {
        'role': 'assistant',
        'content': '{"id":"invented_by_model"}',
        if (calls.isNotEmpty) 'tool_calls': calls,
      },
    },
  ],
};

List<Map<String, dynamic>> messages(Map<String, dynamic> request) =>
    List<Map<String, dynamic>>.from(request['messages'] as List);

Map<String, dynamic> result(Map<String, dynamic> request, String id) =>
    jsonDecode(
          messages(
                request,
              ).singleWhere((m) => m['tool_call_id'] == id)['content']
              as String,
        )
        as Map<String, dynamic>;

Map<String, dynamic> automatic(Map<String, dynamic> request) {
  final history = messages(request);
  final action = jsonDecode(history[1]['content'] as String) as Map;
  final choice = action['choice'] as String?;
  if (history.length == 2) {
    return response([
      tool('world', 'inspect_world'),
      tool('options', choice == null ? 'find_encounters' : 'inspect_encounter'),
    ]);
  }
  if (history.last['tool_call_id'] == 'apply') {
    expect(result(request, 'apply')['ok'], true);
    return response();
  }
  final options = result(request, 'options');
  expect(options['ok'], true);
  return choice == null
      ? response([
          tool(
            'apply',
            'start_encounter',
            jsonEncode({'id': (options['encounters'] as List).first['id']}),
          ),
        ])
      : response([
          tool('apply', 'resolve_encounter', jsonEncode({'choice': choice})),
        ]);
}

void main() {
  test('provider URLs resolve safely to OpenAI Chat Completions', () {
    expect(
      chatCompletionsEndpoint('https://api.openai.com/v1/').toString(),
      'https://api.openai.com/v1/chat/completions',
    );
    expect(
      chatCompletionsEndpoint(
        'https://example.org/chat/completions',
      ).toString(),
      'https://example.org/chat/completions',
    );
    for (final uri in [
      'http://example.org/v1',
      'https://user@example.org/v1',
      'https://example.org/v1?key=1',
      'https://example.org/#frag',
    ]) {
      expect(chatCompletionsEndpoint(uri), isNull);
    }
  });

  test(
    'runs real tool calls and commits a choice in a negative streamed chunk',
    () async {
      final gm = GameMaster(
        origin: Origin.west,
        model: 'test',
        complete: (request) async {
          expect(request['tools'], hasLength(5));
          final history = messages(request);
          expect(history.first['content'], isNot(contains('lamp_cup')));
          if (history.length == 5) {
            expect(history[2]['role'], 'assistant');
            expect(history[3]['role'], 'tool');
            final facts = result(request, 'world');
            expect(facts['chunk'], -9001);
            expect(facts['starter_waylights_lit'], ['west', 'east']);
            expect(facts['local_waymark'], 'lit');
          }
          return automatic(request);
        },
      )..world = world(-9001, waymark: true);
      await gm.start();
      expect(gm.active, (chunk: -9001, id: 'lamp_cup'));
      expect(gm.memoryAt(-9001), isNull);
      await gm.resolve('inspect');
      expect(gm.active, isNull);
      expect(gm.memoryAt(-9001), (id: 'lamp_cup', choice: 'inspect'));
      expect(gm.canStart, false);
    },
  );

  test(
    'rejects invented and incompatible encounters and plain JSON replies',
    () async {
      var round = 0;
      final gm = GameMaster(
        origin: Origin.bank,
        model: 'test',
        complete: (request) async {
          switch (round++) {
            case 0:
              return response([
                tool('world', 'inspect_world'),
                tool('find', 'find_encounters'),
              ]);
            case 1:
              expect(result(request, 'find')['encounters'], [
                containsPair('id', 'waterline'),
              ]);
              return response([
                tool('wrong', 'start_encounter', '{"id":"lamp_cup"}'),
                tool('invented', 'start_encounter', '{"id":"new_story"}'),
              ]);
            default:
              expect(result(request, 'wrong')['ok'], false);
              expect(result(request, 'invented')['ok'], false);
              return response();
          }
        },
      )..world = world(9001, water: true);
      await expectLater(gm.start(), throwsA(isA<GmUnavailable>()));
      expect(gm.active, isNull);
      expect(gm.canStart, true);
    },
  );

  test('does not allow the model to replace the player choice', () async {
    final gm = GameMaster(
      origin: Origin.bank,
      model: 'test',
      complete: (request) async {
        final history = messages(request);
        if (!(history[1]['content'] as String).contains('respond'))
          return automatic(request);
        if (history.length == 2)
          return response([tool('read', 'inspect_encounter')]);
        if (history.last['tool_call_id'] == 'read') {
          return response([
            tool('wrong', 'resolve_encounter', '{"choice":"leave"}'),
          ]);
        }
        expect(result(request, 'wrong')['ok'], false);
        return response();
      },
    )..world = world(17);
    await gm.start();
    await expectLater(gm.resolve('inspect'), throwsA(isA<GmUnavailable>()));
    expect(gm.active, isNotNull);
    expect(gm.memoryAt(17), isNull);
  });

  test(
    'discards staged mutations when the player enters another chunk',
    () async {
      late final GameMaster gm;
      gm = GameMaster(
        origin: Origin.bank,
        model: 'test',
        complete: (request) async {
          if (messages(request).last['tool_call_id'] == 'apply')
            gm.world = world(-66);
          return automatic(request);
        },
      )..world = world(-65);
      await expectLater(gm.start(), throwsA(isA<GmUnavailable>()));
      expect(gm.active, isNull);
    },
  );

  test(
    'encounter history is bounded and nearby outcomes reach the model',
    () async {
      final gm = GameMaster(
        origin: Origin.bank,
        model: 'test',
        complete: (request) async {
          final history = messages(request);
          if (history.last['tool_call_id'] == 'options') {
            final facts = result(request, 'world');
            if (facts['chunk'] == 1 &&
                (history[1]['content'] as String).contains('look_around')) {
              expect(facts['nearby_outcomes'], [containsPair('chunk', 0)]);
            }
          }
          return automatic(request);
        },
      );
      for (var i = 0; i <= GameMaster.memoryLimit; i++) {
        gm.world = world(i);
        await gm.start();
        await gm.resolve('leave');
      }
      expect(gm.memoryAt(0), isNull);
      expect(gm.memoryAt(1), (id: 'rope_end', choice: 'leave'));
    },
  );

  testWidgets('panel shows authored scene and the outcome of a player choice', (
    tester,
  ) async {
    final gm = GameMaster(
      origin: Origin.bank,
      model: 'test',
      complete: (request) async => automatic(request),
    )..world = world(-25, water: true);
    await tester.pumpWidget(
      MaterialApp(
        home: Scaffold(body: GmPanel(gm: gm)),
      ),
    );
    await tester.pumpAndSettle();
    expect(find.textContaining('strip of cloth'), findsOneWidget);
    expect(find.textContaining('invented_by_model'), findsNothing);
    await tester.tap(find.text('Look closer'));
    await tester.pumpAndSettle();
    expect(find.textContaining('river silt'), findsOneWidget);
    expect(gm.memoryAt(-25)?.choice, 'inspect');
  });
}
