# Lanternfen — native Rainlight preview

A first Android port of `../lanternfen-v5.html`, not a WebView. The original artwork is rerasterized into two RGBA plates and five Veyr poses for a 960×540 frame; it ships with the app. In landscape, C++ crops to fill the physical viewport and samples the source with nearest-neighbor filtering. Flutter displays that buffer without a cover transform. Portrait keeps the complete composition. C++ composites those assets and animates rain, ripples, falls, foliage, and lantern light in real time. This slice is still a visual demo, not the combat or simulation game.

- `lib/main.dart` — Flutter/Dart layout, motion toggle, reduced-motion support, and native texture display.
- `android/app/src/main/kotlin/…/MainActivity.kt` — Android lifecycle, texture registration, JNI, and render-thread pacing.
- `android/app/src/main/cpp/rainlight.cpp` — platform-independent C++17 scene renderer. `android_bridge.cpp` posts frames to the Android surface.

## Build the Android app

Use Flutter **3.38.5** (Dart 3.10), a JDK 17 or 21, and a supported Android build host (e.g. Linux x86_64). Install Android platform 36, its build tools, NDK `28.2.13676358`, and CMake `3.22.1` through the Android SDK Manager. Run `flutter doctor`, then from this directory:

```sh
flutter pub get
flutter analyze
flutter build apk --debug --target-platform android-arm64
adb install -r build/app/outputs/flutter-apk/app-debug.apk
adb shell am start -n dev.lanternfen.preview/.MainActivity
```

The C++ renderer can be tested without Flutter, Java, or the Android SDK:

```sh
./tests/check_renderer.sh /tmp/rainlight.ppm
```

The optional output is an RGB reference frame. The test checks deterministic animation, opaque RGBA output and row stride, and landscape crop behavior without blended colors.

## Re-export the artwork

Only needed when changing the source art. With Node, Playwright and Chromium installed, run `node tools/export_art.cjs`. It exports `rainlight.rgba` and `grass.inc`; the app itself has no browser dependency. `PLAYWRIGHT_MODULE` and `CHROMIUM` can override their default locations.
