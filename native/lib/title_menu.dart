import 'package:flutter/material.dart';

import 'route_choice.dart';

class TitleMenu extends StatefulWidget {
  const TitleMenu({
    super.key,
    required this.onEnter,
    this.askGuide = chooseOrigin,
    this.configureGuide,
    this.configureGm,
    this.guideConfigured = false,
  });

  final void Function(Origin) onEnter;
  final Future<Origin> Function(List<String>) askGuide;
  final Future<bool> Function()? configureGuide;
  final VoidCallback? configureGm;
  final bool guideConfigured;

  @override
  State<TitleMenu> createState() => _TitleMenuState();
}

class _TitleMenuState extends State<TitleMenu> {
  static const _gold = Color(0xffedbb7f);
  static const _ink = Color(0xffefe2c7);
  final List<String> _answers = [];
  bool _asking = false;
  bool _loading = false;
  Origin? _origin;
  RouteFailure? _failure;

  Future<void> _begin() async {
    final configure = widget.configureGuide;
    if (configure != null && !widget.guideConfigured && !await configure())
      return;
    if (mounted) setState(() => _asking = true);
  }

  Future<void> _configureAndRetry() async {
    final configure = widget.configureGuide;
    if (configure != null && await configure() && mounted) _requestOrigin();
  }

  void _answer(String choice) {
    if (_loading || _answers.length >= crossingQuestions.length) return;
    setState(() => _answers.add(choice));
    if (_answers.length == crossingQuestions.length) _requestOrigin();
  }

  Future<void> _requestOrigin() async {
    if (_loading || _answers.length != crossingQuestions.length) return;
    setState(() {
      _loading = true;
      _failure = null;
    });
    try {
      final origin = await widget.askGuide(List.unmodifiable(_answers));
      if (!mounted) return;
      setState(() {
        _loading = false;
        _origin = origin;
      });
    } on RouteFailure catch (failure) {
      if (!mounted) return;
      setState(() {
        _loading = false;
        _failure = failure;
      });
    }
  }

  void _back() {
    setState(() {
      _origin = null;
      _failure = null;
      if (_answers.isNotEmpty) {
        _answers.removeLast();
      } else {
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
        _action('Begin the crossing', _begin),
        if (widget.configureGuide != null && widget.guideConfigured)
          TextButton(
            onPressed: widget.configureGuide,
            child: const Text('Guide settings', style: TextStyle(color: _gold)),
          ),
        if (widget.configureGm != null)
          TextButton(
            onPressed: widget.configureGm,
            child: const Text(
              'Game master settings',
              style: TextStyle(color: _gold),
            ),
          ),
        const SizedBox(height: 12),
        _line(
          'The online guide chooses where you begin from your three answers. An internet connection is required.',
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
    final failure = _failure;
    if (failure != null) {
      return [
        _heading('The guide hasn’t answered'),
        const SizedBox(height: 8),
        _line(switch (failure) {
          RouteFailure.notConfigured =>
            'There is no guide configured. Connect the Surplus guide to continue.',
          RouteFailure.credentialsRejected =>
            'Surplus rejected the key. Check your buyer key and try again.',
          RouteFailure.paymentRequired =>
            'Surplus requires funds for this request. Top up your account, then try again.',
          RouteFailure.modelUnavailable =>
            'Surplus could not use this model. Check the model ID in guide settings.',
          RouteFailure.invalidAnswers =>
            'The guide needs three valid answers. Go back and check your choices.',
          RouteFailure.unavailable =>
            'Your answers are saved here. Check your connection and try again.',
        }),
        const SizedBox(height: 15),
        if (failure == RouteFailure.unavailable ||
            failure == RouteFailure.paymentRequired)
          _action('Ask again', _requestOrigin),
        if (widget.configureGuide != null &&
            failure != RouteFailure.invalidAnswers)
          _action('Guide settings', _configureAndRetry),
        TextButton(
          onPressed: _back,
          child: const Text('Back', style: TextStyle(color: _gold)),
        ),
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
