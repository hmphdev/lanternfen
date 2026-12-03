import 'dart:math' as math;

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

void main() => runApp(const Rainlight());

class Rainlight extends StatelessWidget {
  const Rainlight({super.key});

  @override
  Widget build(BuildContext context) => const MaterialApp(
    debugShowCheckedModeBanner: false,
    title: 'Lanternfen',
    home: Preview(),
  );
}

class Preview extends StatefulWidget {
  const Preview({super.key});

  @override
  State<Preview> createState() => _PreviewState();
}

class _PreviewState extends State<Preview> {
  static const channel = MethodChannel('dev.lanternfen/preview');
  int? texture;
  String? error;
  bool playing = true;
  bool userPaused = false;
  bool? sentPlaying;
  static const artWidth = 1440;
  static const artHeight = 810;
  static const maxZoom = 4.0;
  double zoom = 1;
  Offset camera = const Offset(.5, .5);
  double previousScale = 1;
  int previousPointers = 0;
  Offset? previousFocal;
  (int, int, double, double, double)? requestedViewport;

  @override
  void initState() {
    super.initState();
    open();
  }

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    final reducedMotion = MediaQuery.disableAnimationsOf(context);
    playing = !reducedMotion && !userPaused;
    sendPlaying();
  }

  Future<void> open() async {
    try {
      final id = await channel.invokeMethod<int>('open');
      if (id == null) throw StateError('Android did not return a texture.');
      if (!mounted) return;
      setState(() => texture = id);
      sendPlaying();
    } catch (e) {
      if (mounted) setState(() => error = 'Could not open Rainlight.\n$e');
    }
  }

  Future<void> sendPlaying() async {
    if (texture == null || sentPlaying == playing) return;
    sentPlaying = playing;
    try {
      await channel.invokeMethod<void>('setPlaying', {'playing': playing});
    } on PlatformException catch (e) {
      if (mounted) setState(() => error = e.message ?? 'Could not control preview.');
    }
  }

  void requestViewport(int width, int height) {
    if (width <= 0 || height <= 0) return;
    final size = (width, height, zoom, camera.dx, camera.dy);
    if (requestedViewport == size) return;
    requestedViewport = size;
    WidgetsBinding.instance.addPostFrameCallback((_) async {
      if (!mounted || requestedViewport != size) return;
      try {
        await channel.invokeMethod<void>('setViewport', {
          'width': width,
          'height': height,
          'zoom': size.$3,
          'x': size.$4,
          'y': size.$5,
        });
      } on PlatformException catch (e) {
        if (mounted && requestedViewport == size) {
          setState(() => error = e.message ?? 'Could not size the preview.');
        }
      }
    });
  }

  Offset visibleFraction(Size viewport, double magnification) {
    final fit = math.max(viewport.width / artWidth, viewport.height / artHeight);
    return Offset(viewport.width / (artWidth * fit * magnification),
        viewport.height / (artHeight * fit * magnification));
  }

  Offset boundCamera(Offset aim, Offset visible) {
    final halfX = math.min(.5, visible.dx / 2);
    final halfY = math.min(.5, visible.dy / 2);
    return Offset(
      aim.dx.clamp(halfX, 1 - halfX).toDouble(),
      aim.dy.clamp(halfY, 1 - halfY).toDouble(),
    );
  }

  void moveCamera(double next, Offset from, Offset to, Size viewport) {
    if (viewport.isEmpty) return;
    final old = visibleFraction(viewport, zoom);
    final visible = visibleFraction(viewport, next);
    final center = zoom == 1 ? Offset(.5, .64 - .14 * old.dy) : boundCamera(camera, old);
    Offset point(Offset focal, Offset fraction) => Offset(
      (focal.dx / viewport.width - .5) * fraction.dx,
      (focal.dy / viewport.height - .5) * fraction.dy,
    );
    final aim = center + point(from, old) - point(to, visible);
    final target = next == 1 ? const Offset(.5, .5) : boundCamera(aim, visible);
    if (next == zoom && target == camera) return;
    setState(() { zoom = next; camera = target; });
  }

  void buttonZoom(double factor) {
    final size = requestedViewport;
    if (size == null) return;
    final viewport = Size(size.$1.toDouble(), size.$2.toDouble());
    final center = viewport.center(Offset.zero);
    moveCamera((zoom * factor).clamp(1.0, maxZoom).toDouble(), center, center, viewport);
  }

  Widget control(IconData icon, String label, VoidCallback? action) => IconButton(
    style: IconButton.styleFrom(backgroundColor: const Color(0xcc100f1a)),
    color: const Color(0xffdfcfb6),
    tooltip: label,
    onPressed: action,
    icon: Icon(icon),
  );

  @override
  Widget build(BuildContext context) {
    final id = texture;
    final reducedMotion = MediaQuery.disableAnimationsOf(context);
    final landscape = MediaQuery.orientationOf(context) == Orientation.landscape;
    return Scaffold(
      backgroundColor: const Color(0xff100f1a),
      body: Stack(
        fit: StackFit.expand,
        children: [
          if (error != null)
            Center(child: Padding(
              padding: const EdgeInsets.all(24),
              child: Text(error!, style: const TextStyle(color: Colors.white70)),
            ))
          else if (id == null)
            Center(child: Semantics(
              label: 'Opening Lanternfen',
              child: Image.asset('assets/lanternfen-logo.png', width: 240, excludeFromSemantics: true),
            ))
          else
            Semantics(
              image: true,
              label: 'Veyr, the Last Lamplighter, stands in a rain-soaked ravine.',
              child: LayoutBuilder(
                builder: (context, constraints) {
                  final available = constraints.biggest;
                  final fit = math.min(available.width / artWidth, available.height / artHeight);
                  final viewport = landscape ? available : Size(artWidth * fit, artHeight * fit);
                  if (viewport.isEmpty) return const SizedBox.shrink();
                  final dpr = MediaQuery.devicePixelRatioOf(context);
                  requestViewport(
                    landscape ? (viewport.width * dpr).round() : artWidth,
                    landscape ? (viewport.height * dpr).round() : artHeight,
                  );
                  return Center(child: SizedBox.fromSize(
                    size: viewport,
                    child: GestureDetector(
                      behavior: HitTestBehavior.opaque,
                      onScaleStart: (details) {
                        previousFocal = details.localFocalPoint;
                        previousScale = 1;
                        previousPointers = details.pointerCount;
                      },
                      onScaleUpdate: (details) {
                        final focal = details.localFocalPoint;
                        if (previousFocal != null && previousPointers == details.pointerCount &&
                            previousScale > 0 && details.scale > 0) {
                          final next = (zoom * details.scale / previousScale).clamp(1.0, maxZoom).toDouble();
                          moveCamera(next, previousFocal!, focal, viewport);
                        }
                        previousFocal = focal;
                        previousScale = details.scale;
                        previousPointers = details.pointerCount;
                      },
                      onScaleEnd: (_) => previousFocal = null,
                      child: Texture(textureId: id, filterQuality: FilterQuality.none),
                    ),
                  ));
                },
              ),
            ),
          if (id != null && error == null)
            SafeArea(
              minimum: const EdgeInsets.all(8),
              child: Align(
                alignment: Alignment.bottomRight,
                child: Row(
                  mainAxisSize: MainAxisSize.min,
                  children: [
                    control(Icons.remove, 'Zoom out', zoom > 1 ? () => buttonZoom(1 / 1.5) : null),
                    control(Icons.add, 'Zoom in', zoom < maxZoom ? () => buttonZoom(1.5) : null),
                    if (!reducedMotion)
                      control(playing ? Icons.pause : Icons.play_arrow, playing ? 'Pause motion' : 'Resume motion', () {
                        setState(() {
                          userPaused = playing;
                          playing = !userPaused;
                        });
                        sendPlaying();
                      }),
                  ],
                ),
              ),
            ),
        ],
      ),
    );
  }
}
