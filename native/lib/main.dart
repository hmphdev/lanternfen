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
  (int, int)? requestedViewport;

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
    final size = (width, height);
    if (requestedViewport == size) return;
    requestedViewport = size;
    WidgetsBinding.instance.addPostFrameCallback((_) async {
      if (!mounted || requestedViewport != size) return;
      try {
        await channel.invokeMethod<void>('setViewport', {
          'width': width,
          'height': height,
        });
      } on PlatformException catch (e) {
        if (mounted && requestedViewport == size) {
          setState(() => error = e.message ?? 'Could not size the preview.');
        }
      }
    });
  }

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
                  final frame = Texture(textureId: id, filterQuality: FilterQuality.none);
                  if (landscape) {
                    final dpr = MediaQuery.devicePixelRatioOf(context);
                    requestViewport(
                      (constraints.maxWidth * dpr).round(),
                      (constraints.maxHeight * dpr).round(),
                    );
                    return frame;
                  }
                  requestViewport(1440, 810);
                  return FittedBox(
                    child: SizedBox(width: 1440, height: 810, child: frame),
                  );
                },
              ),
            ),
          if (id != null && error == null && !reducedMotion)
            SafeArea(
              minimum: const EdgeInsets.all(8),
              child: Align(
                alignment: Alignment.bottomRight,
                child: IconButton(
                  style: IconButton.styleFrom(backgroundColor: const Color(0xcc100f1a)),
                  color: const Color(0xffdfcfb6),
                  tooltip: playing ? 'Pause motion' : 'Resume motion',
                  onPressed: () {
                    setState(() {
                      userPaused = playing;
                      playing = !userPaused;
                    });
                    sendPlaying();
                  },
                  icon: Icon(playing ? Icons.pause : Icons.play_arrow),
                ),
              ),
            ),
        ],
      ),
    );
  }
}
