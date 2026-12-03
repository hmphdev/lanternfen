import 'package:flutter/material.dart';

import 'game_master.dart';
import 'gm_content.dart';

class GmPanel extends StatefulWidget {
  const GmPanel({super.key, required this.gm});

  final GameMaster gm;

  @override
  State<GmPanel> createState() => _GmPanelState();
}

class _GmPanelState extends State<GmPanel> {
  bool _busy = false;
  bool _failed = false;
  String? _pendingChoice;
  String? _outcome;

  @override
  void initState() {
    super.initState();
    _run();
  }

  Future<void> _run([String? choice]) async {
    if (_busy) return;
    final gm = widget.gm;
    final scene = gm.active;
    setState(() {
      _busy = true;
      _failed = false;
      _pendingChoice = choice;
    });
    try {
      if (choice == null) {
        await gm.start();
      } else {
        await gm.resolve(choice);
        if (mounted) _outcome = encounters[scene!.id]!.choices[choice]!.result;
      }
    } on GmUnavailable {
      if (mounted) _failed = true;
    } finally {
      if (mounted) setState(() => _busy = false);
    }
  }

  @override
  Widget build(BuildContext context) {
    final scene = widget.gm.active;
    final encounter = scene == null ? null : encounters[scene.id];
    return PopScope(
      canPop: !_busy,
      child: AlertDialog(
        title: Text(encounter?.title ?? 'Look around'),
        scrollable: true,
        content: _busy
            ? const LinearProgressIndicator(
                semanticsLabel: 'Waiting for the game master',
              )
            : Text(
                _outcome ??
                    (_failed
                        ? 'The game master didn’t answer. Try again or keep walking.'
                        : encounter?.opening ?? ''),
              ),
        actions: [
          if (!_busy) ...[
            TextButton(
              onPressed: () => Navigator.pop(context),
              child: const Text('Close'),
            ),
            if (_failed)
              FilledButton(
                onPressed: () => _run(_pendingChoice),
                child: const Text('Try again'),
              )
            else if (encounter != null && _outcome == null)
              for (final choice in encounter.choices.entries)
                FilledButton.tonal(
                  onPressed: () => _run(choice.key),
                  child: Text(choice.value.label),
                ),
          ],
        ],
      ),
    );
  }
}
