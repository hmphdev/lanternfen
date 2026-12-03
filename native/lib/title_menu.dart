import 'package:flutter/material.dart';

import 'route_choice.dart';

class TitleMenu extends StatefulWidget {
  const TitleMenu({super.key, required this.onEnter});

  final void Function(Origin) onEnter;

  @override
  State<TitleMenu> createState() => _TitleMenuState();
}

class _TitleMenuState extends State<TitleMenu> {
  static const _gold = Color(0xffedbb7f);
  static const _ink = Color(0xffefe2c7);
  final List<String> _answers = [];
  bool _asking = false;
  bool _loading = false;
  bool _online = false;
  Origin? _origin;
  bool _usedEnquiry = false;

  Future<void> _answer(String choice) async {
    if (_loading || _answers.length >= crossingQuestions.length) return;
    setState(() {
      _answers.add(choice);
      _loading = _answers.length == crossingQuestions.length;
    });
    if (!_loading) return;
    final result = await chooseOrigin(
      List.unmodifiable(_answers),
      online: _online,
    );
    if (!mounted) return;
    setState(() {
      _loading = false;
      _origin = result.origin;
      _usedEnquiry = result.usedEnquiry;
    });
  }

  void _back() {
    setState(() {
      final hadOrigin = _origin != null;
      _origin = null;
      if (_answers.isNotEmpty) {
        _answers.removeLast();
      } else if (!hadOrigin) {
        _asking = false;
      }
    });
  }

  Widget _label(String text) => Text(
    text,
    textAlign: TextAlign.center,
    style: const TextStyle(color: _gold, fontSize: 11, letterSpacing: 3),
  );

  Widget _heading(String text) => Text(
    text,
    textAlign: TextAlign.center,
    style: const TextStyle(color: _ink, fontFamily: 'serif', fontSize: 25),
  );

  Widget _line(String text) => Text(
    text,
    textAlign: TextAlign.center,
    style: const TextStyle(color: Color(0xffadb9b5), height: 1.4),
  );

  Widget _action(String text, VoidCallback pressed) => OutlinedButton(
    style: OutlinedButton.styleFrom(
      foregroundColor: _ink,
      backgroundColor: const Color(0xe01b282e),
      side: const BorderSide(color: Color(0xff675849)),
      shape: const RoundedRectangleBorder(
        borderRadius: BorderRadius.all(Radius.circular(3)),
      ),
      padding: const EdgeInsets.symmetric(horizontal: 22, vertical: 12),
    ),
    onPressed: pressed,
    child: Text(text, textAlign: TextAlign.center),
  );

  List<Widget> _contents() {
    if (!_asking) {
      return [
        Image.asset(
          'assets/lanternfen-logo.png',
          width: 288,
          semanticLabel: 'Lanternfen',
        ),
        const SizedBox(height: 14),
        _label('R A I N L I G H T'),
        const SizedBox(height: 24),
        _action('Begin the crossing', () => setState(() => _asking = true)),
        TextButton(
          onPressed: () => widget.onEnter(Origin.bank),
          child: const Text(
            'Start at Rainlight Bank',
            style: TextStyle(color: _gold),
          ),
        ),
      ];
    }
    if (_loading) {
      return [
        _label('THE FEN IS LISTENING'),
        const SizedBox(height: 18),
        const CircularProgressIndicator(color: _gold),
      ];
    }
    final origin = _origin;
    if (origin != null) {
      return [
        _label('YOUR STARTING POINT'),
        const SizedBox(height: 9),
        _heading(origin.title),
        const SizedBox(height: 8),
        _line(switch (origin) {
          Origin.west => 'You wake beneath the shelter of the old alder.',
          Origin.bank => 'Your lantern flickers on the mossy bank.',
          Origin.east =>
            'You begin on the far shore, within earshot of the falls.',
        }),
        if (_online)
          Padding(
            padding: const EdgeInsets.only(top: 8),
            child: _line(
              _usedEnquiry
                  ? 'Chosen by the online guide.'
                  : 'Chosen offline; the guide did not reply.',
            ),
          ),
        const SizedBox(height: 15),
        _action('Enter the fen', () => widget.onEnter(origin)),
        TextButton(
          onPressed: _back,
          child: const Text('Back', style: TextStyle(color: _gold)),
        ),
      ];
    }
    final question = crossingQuestions[_answers.length];
    return [
      _label(
        'BEFORE THE CROSSING   ${_answers.length + 1} / ${crossingQuestions.length}',
      ),
      const SizedBox(height: 9),
      _heading(question.prompt),
      const SizedBox(height: 12),
      for (final entry in question.choices.entries)
        Padding(
          padding: const EdgeInsets.only(bottom: 5),
          child: _action(entry.value, () => _answer(entry.key)),
        ),
      if (routeEndpoint != null && _answers.isEmpty)
        SwitchListTile(
          value: _online,
          activeThumbColor: _gold,
          onChanged: (value) => setState(() => _online = value),
          title: const Text(
            'Ask the online guide',
            style: TextStyle(color: _ink),
          ),
          subtitle: const Text(
            'Sends your three choices to the configured guide. Off by default.',
            style: TextStyle(color: Color(0xffadb9b5), fontSize: 12),
          ),
        ),
      TextButton(
        onPressed: _back,
        child: const Text('Back', style: TextStyle(color: _gold)),
      ),
    ];
  }

  @override
  Widget build(BuildContext context) => Scaffold(
    backgroundColor: const Color(0xff101a24),
    body: DecoratedBox(
      decoration: const BoxDecoration(
        image: DecorationImage(
          image: AssetImage('assets/rainlight-title.png'),
          fit: BoxFit.cover,
          filterQuality: FilterQuality.none,
        ),
      ),
      child: DecoratedBox(
        decoration: const BoxDecoration(
          gradient: RadialGradient(
            radius: 1.3,
            colors: [Color(0xd21b2935), Color(0xe2090e17)],
          ),
        ),
        child: SafeArea(
          child: Center(
            child: SingleChildScrollView(
              padding: const EdgeInsets.symmetric(horizontal: 24, vertical: 18),
              child: ConstrainedBox(
                constraints: const BoxConstraints(maxWidth: 395),
                child: Column(
                  mainAxisSize: MainAxisSize.min,
                  children: _contents(),
                ),
              ),
            ),
          ),
        ),
      ),
    ),
  );
}
