# Lanternfen — Rainlight

A playable Android slice set in a rain-soaked ravine. Guide Veyr to the three unlit waylights: one to the west, another on the sloping bank, and one beyond the shallows. A light catches when Veyr gets close. Rekindle all three to finish the route and unlock a replay.

- **Touch:** Hold the left/right arrows to move. Tap the up arrow for a short hop or hold it to jump higher. Movement and jumping work together.
- **Keyboard:** Left/right arrows or A/D to move; Space, Up, or W to jump. Press R at the ending to replay.
- **Camera:** Pinch on the scene to zoom from 1× to 4×, drag when zoomed in, and double-tap to reset. Moving or jumping returns to the overview. There are no pause or zoom buttons.
- **Reduced motion:** The system setting freezes ambient animation and hides falling particles without stopping platforming. Backgrounding the app suspends gameplay and clears held controls.

This is a native C++17/Flutter app, not a WebView. It composites the original 1440×810 pixel art with bespoke walk and jump poses, waterfall and rain layers, footstep spray, and dynamic lantern light. Android targets 60 FPS, parks the render thread in the background and caps high-DPI output at approximately 1.44 megapixels. Landscape fills the display with nearest sampling; portrait keeps the full composition.

- `lib/main.dart` — touch gestures, keyboard input, HUD, and native texture display.
- `android/app/src/main/kotlin/…/MainActivity.kt` — Android lifecycle, texture registration, JNI, and render-thread pacing.
- `android/app/src/main/cpp/game.cpp` — fixed-step movement, terrain collision, and waylight progression. `rainlight.cpp` renders the scene and `android_bridge.cpp` posts frames to Android.

## Build the Android app

Use Flutter **3.38.5** (Dart 3.10), a JDK 17 or 21, and a supported Android build host (e.g. Linux x86_64). Install Android platform 36, its build tools, NDK `28.2.13676358`, and CMake `3.22.1` through the Android SDK Manager. Run `flutter doctor`, then from this directory:

```sh
flutter pub get
flutter analyze
flutter build apk --release --target-platform android-arm64
"$ANDROID_HOME/build-tools/36.0.0/zipalign" -P 16 -f 4 \
  build/app/outputs/flutter-apk/app-release.apk build/Lanternfen-unsigned.apk
APKSIGNER="$ANDROID_HOME/build-tools/36.0.0/apksigner" \
  ./tools/sign_release.sh build/Lanternfen-unsigned.apk build/Lanternfen.apk
adb install -r build/Lanternfen.apk
adb shell am start -n dev.lanternfen.preview/.MainActivity
```

Public GitHub Actions builds and uploads an **unsigned release**. Sign that aligned artifact on the trusted machine with `tools/sign_release.sh`; the workflow never receives the key. Back up both files in `~/.config/lanternfen-signing/` securely and never commit them. The script checks the persistent certificate fingerprint. Android updates require that same certificate, the same application ID, and a version code that does not go backward.

GitHub Actions runs the C++ gameplay and renderer tests, a host benchmark, Dart analysis, and the ARM64 Android build. The C++ checks can also be run without Flutter, Java, or the Android SDK:

```sh
BENCHMARK=1 ./tests/check_renderer.sh /tmp/rainlight.ppm
```

The optional output is a three-frame RGB storyboard (idle, walking, and jumping). The tests exercise movement, variable jumps, wading, waylight progression, replay, deterministic rendering, opaque RGBA output, row stride, and unfiltered landscape crops.

## Re-export the artwork

Only needed when changing the source art. With Node, Playwright and Chromium installed, run `node tools/export_art.cjs`. It exports `rainlight.rgba`, `grass.inc`, and PNGs from the SVGs in `../branding/`. The exporter is offline tooling; the app itself has no browser or JavaScript dependency. `PLAYWRIGHT_MODULE` and `CHROMIUM` can override their default locations.
