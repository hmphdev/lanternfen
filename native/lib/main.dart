import 'dart:math' as math;

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'game_master.dart';
import 'gm_panel.dart';
import 'gm_provider.dart';
import 'gm_setup.dart';
import 'guide_setup.dart';
import 'route_choice.dart';
import 'title_menu.dart';

void main() => runApp(const Rainlight());

class Rainlight extends StatelessWidget {
  const Rainlight({super.key});

  @override
  Widget build(BuildContext context) => const MaterialApp(
    debugShowCheckedModeBanner: false,
    title: 'Lanternfen',
    home: Crossing(),
  );
}

class Crossing extends StatefulWidget {
  const Crossing({super.key});

  @override
  State<Crossing> createState() => _CrossingState();
}

class _CrossingState extends State<Crossing> {
  Origin? _origin;
  GuideSettings? _guide;
  GmSettings? _gmSettings;

  Future<void> _configureGm() async {
    final settings = await showDialog<GmSettings>(
      context: context,
      builder: (_) => GmSetup(settings: _gmSettings),
    );
    if (mounted && settings != null) setState(() => _gmSettings = settings);
  }

  Future<bool> _configureGuide() async {
    final guide = await showDialog<GuideSettings>(
      context: context,
      builder: (_) => GuideSetup(model: _guide?.model ?? defaultSurplusModel),
    );
    if (!mounted || guide == null) return false;
    setState(() => _guide = guide);
    return true;
  }

  @override
  Widget build(BuildContext context) {
    final origin = _origin;
    if (origin == null) {
      return TitleMenu(
        onEnter: (start) => setState(() => _origin = start),
        askGuide: (answers) => chooseOrigin(
          answers,
          surplusKey: _guide?.key,
          surplusModel: _guide?.model ?? defaultSurplusModel,
        ),
        configureGuide: usesPersonalGuide ? _configureGuide : null,
        guideConfigured: _guide != null,
        configureGm: _configureGm,
      );
    }
    final guide = _guide;
    return Fen(
      origin: origin,
      gmSettings:
          _gmSettings ??
          (guide == null
              ? null
              : GmSettings(
                  endpoint: chatCompletionsEndpoint(surplusBaseUrl)!,
                  key: guide.key,
                  model: guide.model,
                )),
      onTitle: () => setState(() => _origin = null),
    );
  }
}

class Fen extends StatefulWidget {
  const Fen({
    super.key,
    required this.origin,
    required this.onTitle,
    this.gmSettings,
  });

  final Origin origin;
  final GmSettings? gmSettings;
  final VoidCallback onTitle;

  @override
  State<Fen> createState() => _FenState();
}

class _FenState extends State<Fen> with WidgetsBindingObserver {
  static const _channel = MethodChannel('dev.lanternfen/preview');
  static const _artWidth = 1440;
  static const _artHeight = 810;
  static const _ink = Color(0xffefe2c7);

  int? _texture;
  String? _error;
  bool? _sentReducedMotion;
  bool _reducedMotion = false;
  int _lit = 0;
  int _total = 0;
  bool _won = false;
  bool _closing = false;
  bool _gmOpen = false;
  GmProvider? _gmProvider;
  GameMaster? _gm;
  late final Future<void> _opened;
  final Map<int, int> _thumbs = {};
  final Set<LogicalKeyboardKey> _keys = {};
  (int, bool)? _sentInput;
  double _zoom = 1;
  Offset _camera = const Offset(.5, .5);
  double _previousScale = 1;
  int _previousPointers = 0;
  Offset? _previousFocal;
  (int, int, double, double, double)? _requestedViewport;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    final settings = widget.gmSettings;
    if (settings != null) {
      final provider = _gmProvider = GmProvider(settings);
      _gm = GameMaster(
        origin: widget.origin,
        model: settings.model,
        complete: provider.complete,
      );
    }
    _channel.setMethodCallHandler(_onNativeEvent);
    _opened = _open();
  }

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    _reducedMotion = MediaQuery.disableAnimationsOf(context);
    _sendMotionPreference();
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (state != AppLifecycleState.resumed) {
      setState(_clearInput);
    }
  }

  @override
  void dispose() {
    _gm?.close();
    _gmProvider?.close();
    _clearInput();
    WidgetsBinding.instance.removeObserver(this);
    _channel.setMethodCallHandler(null);
    super.dispose();
  }

  Future<void> _open() async {
    try {
      final id = await _channel.invokeMethod<int>('open', widget.origin.name);
      if (id == null) throw StateError('Android did not return a texture.');
      if (!mounted || _closing) return;
      setState(() => _texture = id);
      _sendMotionPreference();
    } catch (e) {
      if (mounted) setState(() => _error = 'Could not open Lanternfen.\n$e');
    }
  }

  Future<void> _onNativeEvent(MethodCall event) async {
    if (!mounted || event.method != 'progress') return;
    final values = Map<Object?, Object?>.from(event.arguments as Map);
    final won = values['won'] == true;
    setState(() {
      _lit = values['lit'] as int;
      _total = values['total'] as int;
      _won = won;
      final gm = _gm;
      final chunk = values['chunk'];
      final waylights = values['waylights'];
      if (gm != null && chunk is int && waylights is int) {
        gm.world = (
          chunk: chunk,
          waylights: waylights,
          won: won,
          waymark: values['waymark'] == true,
          waymarkLit: values['waymarkLit'] == true,
          streamed: values['streamed'] == true,
          water: values['water'] == true,
        );
      }
    });
  }

  Future<void> _lookAround() async {
    final gm = _gm;
    if (gm == null || !gm.canStart || _gmOpen || _closing) return;
    _gmOpen = true;
    _clearInput();
    try {
      await showDialog<void>(
        context: context,
        barrierDismissible: false,
        builder: (_) => GmPanel(gm: gm),
      );
    } finally {
      gm.abandon();
      if (mounted) setState(() => _gmOpen = false);
    }
  }

  Future<void> _command(String method, [Object? args]) async {
    try {
      await _channel.invokeMethod<void>(method, args);
    } on PlatformException catch (e) {
      if (mounted) {
        setState(
          () => _error =
              e.message ?? 'Lanternfen lost its connection to the game.',
        );
      }
    }
  }

  void _sendMotionPreference() {
    if (_texture == null || _sentReducedMotion == _reducedMotion) return;
    _sentReducedMotion = _reducedMotion;
    _command('setReducedMotion', _reducedMotion);
  }

  int get _direction {
    final left =
        _thumbs.containsValue(-1) ||
        _keys.contains(LogicalKeyboardKey.arrowLeft) ||
        _keys.contains(LogicalKeyboardKey.keyA);
    final right =
        _thumbs.containsValue(1) ||
        _keys.contains(LogicalKeyboardKey.arrowRight) ||
        _keys.contains(LogicalKeyboardKey.keyD);
    return (right ? 1 : 0) - (left ? 1 : 0);
  }

  bool get _jump =>
      _thumbs.containsValue(0) ||
      _keys.contains(LogicalKeyboardKey.space) ||
      _keys.contains(LogicalKeyboardKey.arrowUp) ||
      _keys.contains(LogicalKeyboardKey.keyW);

  void _sendInput() {
    final input = (_direction, _jump);
    if (_texture == null || input == _sentInput) return;
    _sentInput = input;
    // Pinch is an inspection gesture; walking or jumping returns to the
    // playable overview so a hand-panned crop cannot hide Veyr.
    if (input.$1 != 0 || input.$2) _resetCamera();
    _command('setInput', {'move': input.$1, 'jump': input.$2});
  }

  void _clearInput() {
    _thumbs.clear();
    _keys.clear();
    _sendInput();
  }

  void _thumb(int pointer, int? action) {
    if (_gmOpen && action != null) return;
    setState(() {
      if (action == null) {
        _thumbs.remove(pointer);
      } else {
        _thumbs[pointer] = action;
      }
    });
    _sendInput();
  }

  KeyEventResult _key(FocusNode node, KeyEvent event) {
    if (_gmOpen) return KeyEventResult.ignored;
    final key = event.logicalKey;
    if (_won && key == LogicalKeyboardKey.keyR && event is KeyDownEvent) {
      _returnToTitle();
      return KeyEventResult.handled;
    }
    if (!const [
      LogicalKeyboardKey.arrowLeft,
      LogicalKeyboardKey.arrowRight,
      LogicalKeyboardKey.keyA,
      LogicalKeyboardKey.keyD,
      LogicalKeyboardKey.arrowUp,
      LogicalKeyboardKey.keyW,
      LogicalKeyboardKey.space,
    ].contains(key)) {
      return KeyEventResult.ignored;
    }
    if (event is KeyUpEvent) {
      _keys.remove(key);
    } else if (event is KeyDownEvent) {
      _keys.add(key);
    }
    _sendInput();
    return KeyEventResult.handled;
  }

  Future<void> _returnToTitle() async {
    if (_closing) return;
    _closing = true;
    _gm?.close();
    _gmProvider?.close();
    _gmProvider = null;
    _clearInput();
    await _opened;
    await _command('close');
    if (mounted) widget.onTitle();
  }

  void _resetCamera() {
    if (_zoom == 1) return;
    setState(() {
      _zoom = 1;
      _camera = const Offset(.5, .5);
    });
  }

  void _requestViewport(int width, int height) {
    if (width <= 0 || height <= 0) return;
    final size = (width, height, _zoom, _camera.dx, _camera.dy);
    if (_requestedViewport == size) return;
    _requestedViewport = size;
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (!mounted || _requestedViewport != size) return;
      _command('setViewport', {
        'width': width,
        'height': height,
        'zoom': size.$3,
        'x': size.$4,
        'y': size.$5,
      });
    });
  }

  Offset _visibleFraction(Size viewport, double magnification) {
    final fit = math.max(
      viewport.width / _artWidth,
      viewport.height / _artHeight,
    );
    return Offset(
      viewport.width / (_artWidth * fit * magnification),
      viewport.height / (_artHeight * fit * magnification),
    );
  }

  Offset _boundCamera(Offset aim, Offset visible) {
    final halfX = math.min(.5, visible.dx / 2);
    final halfY = math.min(.5, visible.dy / 2);
    return Offset(
      aim.dx.clamp(halfX, 1 - halfX).toDouble(),
      aim.dy.clamp(halfY, 1 - halfY).toDouble(),
    );
  }

  void _moveCamera(double next, Offset from, Offset to, Size viewport) {
    final old = _visibleFraction(viewport, _zoom);
    final visible = _visibleFraction(viewport, next);
    // Keep in sync with the native full-scene gameplay crop (ground-biased).
    final center = _zoom == 1
        ? Offset(.5, .86 - .36 * old.dy)
        : _boundCamera(_camera, old);
    Offset point(Offset focal, Offset fraction) => Offset(
      (focal.dx / viewport.width - .5) * fraction.dx,
      (focal.dy / viewport.height - .5) * fraction.dy,
    );
    final aim = center + point(from, old) - point(to, visible);
    final target = next == 1
        ? const Offset(.5, .5)
        : _boundCamera(aim, visible);
    if (next == _zoom && target == _camera) return;
    setState(() {
      _zoom = next;
      _camera = target;
    });
  }

  Widget _control(int action, IconData icon, String label) => Semantics(
    button: true,
    label: label,
    child: Listener(
      behavior: HitTestBehavior.opaque,
      onPointerDown: (event) => _thumb(event.pointer, action),
      onPointerUp: (event) => _thumb(event.pointer, null),
      onPointerCancel: (event) => _thumb(event.pointer, null),
      child: DecoratedBox(
        decoration: BoxDecoration(
          shape: BoxShape.circle,
          color: _thumbs.containsValue(action)
              ? const Color(0xa46d5b40)
              : const Color(0xa0182027),
          border: Border.all(color: const Color(0x846f817f)),
        ),
        child: SizedBox.square(
          dimension: 54,
          child: Icon(icon, color: _ink, size: 27),
        ),
      ),
    ),
  );

  Widget _hud() => Align(
    alignment: Alignment.topLeft,
    child: Semantics(
      liveRegion: true,
      child: DecoratedBox(
        decoration: const BoxDecoration(
          color: Color(0xbd141a23),
          border: Border(left: BorderSide(color: Color(0xffc89356), width: 2)),
        ),
        child: Padding(
          padding: const EdgeInsets.fromLTRB(10, 6, 12, 6),
          child: _won
              ? const Text(
                  'CROSSING COMPLETE · KEEP EXPLORING',
                  style: TextStyle(
                    color: _ink,
                    fontSize: 10,
                    letterSpacing: 1.2,
                  ),
                )
              : Text(
                  'LIGHT THE WAY   $_lit / $_total',
                  style: const TextStyle(
                    color: _ink,
                    fontSize: 10,
                    letterSpacing: 1.7,
                  ),
                ),
        ),
      ),
    ),
  );

  @override
  Widget build(BuildContext context) => PopScope(
    canPop: false,
    onPopInvokedWithResult: (popped, _) {
      if (!popped) _returnToTitle();
    },
    child: _buildGame(context),
  );

  Widget _buildGame(BuildContext context) {
    final id = _texture;
    if (_error != null || id == null) {
      return Scaffold(
        backgroundColor: const Color(0xff100f1a),
        body: Center(
          child: _error == null
              ? Image.asset(
                  'assets/lanternfen-logo.png',
                  width: 240,
                  semanticLabel: 'Opening Lanternfen',
                )
              : Padding(
                  padding: const EdgeInsets.all(24),
                  child: Text(_error!, style: const TextStyle(color: _ink)),
                ),
        ),
      );
    }
    final landscape =
        MediaQuery.orientationOf(context) == Orientation.landscape;
    final dpr = MediaQuery.devicePixelRatioOf(context);
    return Scaffold(
      backgroundColor: const Color(0xff100f1a),
      body: Focus(
        autofocus: true,
        onFocusChange: (focused) {
          if (!focused && mounted) setState(_clearInput);
        },
        onKeyEvent: _key,
        child: LayoutBuilder(
          builder: (context, constraints) {
            final available = constraints.biggest;
            final fit = math.min(
              available.width / _artWidth,
              available.height / _artHeight,
            );
            final viewport = landscape
                ? available
                : Size(_artWidth * fit, _artHeight * fit);
            if (viewport.isEmpty) return const SizedBox.shrink();
            _requestViewport(
              landscape ? (viewport.width * dpr).round() : _artWidth,
              landscape ? (viewport.height * dpr).round() : _artHeight,
            );
            return Stack(
              fit: StackFit.expand,
              children: [
                Center(
                  child: SizedBox.fromSize(
                    size: viewport,
                    child: GestureDetector(
                      behavior: HitTestBehavior.opaque,
                      onDoubleTap: _resetCamera,
                      onScaleStart: (details) {
                        _previousFocal = details.localFocalPoint;
                        _previousScale = 1;
                        _previousPointers = details.pointerCount;
                      },
                      onScaleUpdate: (details) {
                        final previous = _previousFocal;
                        if (previous != null &&
                            _previousPointers == details.pointerCount &&
                            _previousScale > 0 &&
                            details.scale > 0 &&
                            (details.pointerCount > 1 || _zoom > 1)) {
                          final next = (_zoom * details.scale / _previousScale)
                              .clamp(1.0, 4.0)
                              .toDouble();
                          _moveCamera(
                            next,
                            previous,
                            details.localFocalPoint,
                            viewport,
                          );
                        }
                        _previousFocal = details.localFocalPoint;
                        _previousScale = details.scale;
                        _previousPointers = details.pointerCount;
                      },
                      onScaleEnd: (_) => _previousFocal = null,
                      child: Texture(
                        textureId: id,
                        filterQuality: FilterQuality.none,
                      ),
                    ),
                  ),
                ),
                if (_total > 0)
                  SafeArea(minimum: const EdgeInsets.all(12), child: _hud()),
                if (_gm?.canStart == true && !_gmOpen)
                  SafeArea(
                    minimum: const EdgeInsets.fromLTRB(12, 48, 12, 12),
                    child: Align(
                      alignment: Alignment.topRight,
                      child: FilledButton.tonal(
                        onPressed: _lookAround,
                        child: const Text('Look around'),
                      ),
                    ),
                  ),
                SafeArea(
                  minimum: const EdgeInsets.fromLTRB(16, 12, 16, 14),
                  child: Align(
                    alignment: Alignment.bottomCenter,
                    child: Row(
                      children: [
                        _control(-1, Icons.chevron_left, 'Move left'),
                        const SizedBox(width: 6),
                        _control(1, Icons.chevron_right, 'Move right'),
                        const Spacer(),
                        if (_won)
                          TextButton(
                            onPressed: _returnToTitle,
                            child: const Text(
                              'Return to title',
                              style: TextStyle(color: Color(0xffffc87f)),
                            ),
                          ),
                        _control(0, Icons.keyboard_arrow_up, 'Jump'),
                      ],
                    ),
                  ),
                ),
              ],
            );
          },
        ),
      ),
    );
  }
}
