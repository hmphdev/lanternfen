import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:lanternfen_preview/route_choice.dart';
import 'package:lanternfen_preview/title_menu.dart';

void main() {
  test('offline choice can select each known origin', () async {
    const routes = {
      Origin.west: ['shelter', 'wait', 'memory'],
      Origin.bank: ['water', 'watch', 'rhythm'],
      Origin.east: ['distance', 'act', 'wonder'],
    };
    for (final entry in routes.entries) {
      final result = await chooseOrigin(entry.value, online: false);
      expect(result.origin, entry.key);
      expect(result.usedEnquiry, isFalse);
    }
    final mixed = await chooseOrigin([
      'shelter',
      'act',
      'wonder',
    ], online: false);
    expect(mixed.origin, Origin.east);
    final invalid = await chooseOrigin([
      'distance',
      'shelter',
      'wonder',
    ], online: true);
    expect(invalid.origin, Origin.bank);
    expect(invalid.usedEnquiry, isFalse);
  });

  testWidgets('title asks three questions, then offers the selected origin', (
    tester,
  ) async {
    Origin? entered;
    await tester.pumpWidget(
      MaterialApp(home: TitleMenu(onEnter: (origin) => entered = origin)),
    );

    Future<void> press(String label) async {
      final target = find.text(label);
      await tester.ensureVisible(target);
      await tester.tap(target);
      await tester.pumpAndSettle();
    }

    await press('Begin the crossing');
    await press('The falls, far across the ravine');
    await press('Keep walking before it goes out');
    await press('A question with no answer yet');
    expect(find.text('Falls Crossing'), findsOneWidget);
    expect(entered, isNull);
    await press('Enter the fen');
    expect(entered, Origin.east);
  });

  testWidgets('title can skip the questions', (tester) async {
    Origin? entered;
    await tester.pumpWidget(
      MaterialApp(home: TitleMenu(onEnter: (origin) => entered = origin)),
    );
    await tester.tap(find.text('Start at Rainlight Bank'));
    expect(entered, Origin.bank);
  });
}
