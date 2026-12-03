import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:lanternfen_preview/route_choice.dart';
import 'package:lanternfen_preview/title_menu.dart';

const answers = ['distance', 'act', 'wonder'];

Future<void> press(WidgetTester tester, String label) async {
  final target = find.text(label);
  await tester.ensureVisible(target);
  await tester.tap(target);
  await tester.pump();
}

Future<void> answerQuestions(WidgetTester tester) async {
  await press(tester, 'Begin the crossing');
  await press(tester, 'The falls, far across the ravine');
  await press(tester, 'Keep walking before it goes out');
  await press(tester, 'A question with no answer yet');
}

void main() {
  test('without guide configuration there is no local origin', () async {
    await expectLater(
      chooseOrigin(answers),
      throwsA(RouteFailure.notConfigured),
    );
    await expectLater(
      chooseOrigin(['distance', 'shelter', 'wonder']),
      throwsA(RouteFailure.invalidAnswers),
    );
  });

  test('Surplus response must be a completed, whitelisted choice', () {
    String response(String content, [String reason = 'stop']) =>
        '{"choices":[{"finish_reason":"$reason","message":{"content":"$content"}}]}';
    expect(parseGuideOrigin(response(' west '), personal: true), Origin.west);
    expect(parseGuideOrigin(response('north'), personal: true), isNull);
    expect(
      parseGuideOrigin(response('west', 'length'), personal: true),
      isNull,
    );
    expect(parseGuideOrigin('{"origin":"east"}', personal: true), isNull);
  });

  testWidgets('personal build can configure the guide before answering', (
    tester,
  ) async {
    var configured = false;
    await tester.pumpWidget(
      MaterialApp(
        home: TitleMenu(
          onEnter: (_) => fail('No model response was given'),
          configureGuide: () async {
            configured = true;
            return true;
          },
        ),
      ),
    );
    await press(tester, 'Begin the crossing');
    expect(configured, isTrue);
    expect(find.text(crossingQuestions.first.prompt), findsOneWidget);
  });

  testWidgets('title waits for the guide and honors its choice', (
    tester,
  ) async {
    final guide = Completer<Origin>();
    Origin? entered;
    var requests = 0;
    await tester.pumpWidget(
      MaterialApp(
        home: TitleMenu(
          onEnter: (origin) => entered = origin,
          askGuide: (submitted) {
            expect(submitted, answers);
            ++requests;
            return guide.future;
          },
        ),
      ),
    );
    expect(find.text('Start at Rainlight Bank'), findsNothing);
    expect(requests, 0);
    await answerQuestions(tester);
    expect(requests, 1);
    expect(find.text('THE FEN IS LISTENING'), findsOneWidget);
    expect(find.text('Enter the fen'), findsNothing);

    // The guide's choice need not match what a local rule would pick.
    guide.complete(Origin.west);
    await tester.pumpAndSettle();
    expect(find.text('Alder Shelter'), findsOneWidget);
    expect(entered, isNull);
    await press(tester, 'Enter the fen');
    expect(entered, Origin.west);
  });

  testWidgets('a failed guide call blocks play and retries the same answers', (
    tester,
  ) async {
    Origin? entered;
    var requests = 0;
    await tester.pumpWidget(
      MaterialApp(
        home: TitleMenu(
          onEnter: (origin) => entered = origin,
          askGuide: (submitted) async {
            expect(submitted, answers);
            if (++requests == 1) throw RouteFailure.unavailable;
            return Origin.east;
          },
        ),
      ),
    );
    await answerQuestions(tester);
    await tester.pumpAndSettle();
    expect(find.text('Enter the fen'), findsNothing);
    expect(entered, isNull);
    await press(tester, 'Ask again');
    await tester.pumpAndSettle();
    expect(requests, 2);
    expect(find.text('Falls Crossing'), findsOneWidget);
    await press(tester, 'Enter the fen');
    expect(entered, Origin.east);
  });

  testWidgets('a build with no guide configured cannot start', (tester) async {
    await tester.pumpWidget(
      MaterialApp(
        home: TitleMenu(
          onEnter: (_) => fail('An unconfigured game cannot be entered'),
        ),
      ),
    );
    await answerQuestions(tester);
    await tester.pumpAndSettle();
    expect(find.textContaining('no guide configured'), findsOneWidget);
    expect(find.text('Enter the fen'), findsNothing);
    expect(find.text('Ask again'), findsNothing);
  });
}
