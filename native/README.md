# Lanternfen — Rainlight

A playable Android slice set in a rain-soaked ravine. At the title screen, answer three questions so the online LLM guide can choose Alder Shelter, Rainlight Bank, or Falls Crossing as your starting point. A valid response from the guide is required for every new crossing. From anywhere, guide Veyr to the three unlit waylights. A light catches when Veyr gets close. Rekindle all three to complete the crossing, then keep exploring east or west. Optional waymarks light as you pass them and do not affect the starter objective. Return to the title to begin another crossing.

- **Touch:** Hold the left/right arrows to move. Tap the up arrow for a short hop or hold it to jump higher. Movement and jumping work together.
- **Keyboard:** Left/right arrows or A/D to move; Space, Up, or W to jump. Press R after completing the crossing to return to the title.
- **Camera:** The view follows Veyr in either direction. Pinch on the scene to zoom from 1× to 4×, drag when zoomed in, and double-tap to reset. Moving or jumping returns to the overview. There are no pause or zoom buttons.
- **Reduced motion:** The system setting freezes ambient animation and hides falling particles without stopping platforming. Backgrounding the app suspends gameplay and clears held controls.

This is a native C++17/Flutter app, not a WebView. It composites the original 1440×810 pixel art with bespoke walk and jump poses, waterfall and rain layers, footstep spray, and dynamic lantern light. Android targets 60 FPS, parks the render thread in the background and caps high-DPI output at approximately 1.44 megapixels. Landscape fills the display with nearest sampling; portrait keeps the full composition.

- `lib/main.dart` — touch gestures, keyboard input, HUD, and native texture display.
- `android/app/src/main/kotlin/…/MainActivity.kt` — Android lifecycle, texture registration, JNI, and render-thread pacing.
- `android/app/src/main/cpp/game.cpp` — fixed-step movement, terrain collision, and waylight progression. `rainlight.cpp` renders the scene and `android_bridge.cpp` posts frames to Android.

## How the world streams

The starting ravine keeps its painted banks and original three waylights. Beyond either bank, a deterministic height function joins dry shoals and shallow channels across 128-unit chunks. Collision, wading, and procedural scenery sample the same terrain. The renderer reuses six terrain-strip cache slots and composites only the source region sampled by the viewport; memory does not grow with distance traveled. Optional waymarks are placed deterministically by chunk. Their recent lighting state is bounded, so a waymark may be unlit again on a long return trip.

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

GitHub Actions uploads an **unsigned APK**. Without a hosted guide URL, it uses the personal Surplus setup below. Sign that aligned artifact on the trusted machine with `tools/sign_release.sh`; the workflow never receives the key. Back up both files in `~/.config/lanternfen-signing/` securely and never commit them. The script checks the persistent certificate fingerprint. Android updates require that same certificate, the same application ID, and a version code that does not go backward.

GitHub Actions runs the C++ gameplay and renderer tests, a host benchmark, Dart analysis, and the ARM64 Android build. The C++ checks can also be run without Flutter, Java, or the Android SDK:

```sh
BENCHMARK=1 ./tests/check_renderer.sh /tmp/rainlight.ppm
```

The optional output is a three-frame RGB storyboard (idle, walking, and jumping), plus a `*.motion.ppm` contact sheet showing both halves of the gait, jump and landing poses, braking, idle, and a mirrored start. The tests cover movement, locomotion transitions, alternate character art, variable jumps, bidirectional traversal, wading, waylight progression, replay, cache eviction, deterministic rendering, opaque RGBA output, row stride, and unfiltered landscape crops. The optional host benchmark measures both eastbound and westbound streaming.

## Character locomotion

`locomotion.hpp` chooses semantic poses from resolved travel, velocity, and landing impact; it doesn't depend on a character or affect the movement simulation. `player_art.hpp` bakes Veyr's poses once from the base art, with a planted support boot, cloak and lantern follow-through, and separate jump and landing silhouettes.

For another character, pass a `CharacterAtlas` to `Scene` with a transparent idle frame and frames indexed by `MotionPose`. Use the same 198×177 canvas and align the standing soles with Veyr's ground baseline (art row 52, measured at the bottom edge of the sole). Missing poses use that character's idle, and each frame can specify a light anchor or leave it absent. Pass the authored distance between alternating foot contacts to `Game` via `LocomotionStyle` to match cadence to the new art. This is a native rendering hook; the Android character picker and runtime asset loading are not implemented.

## Required LLM guide

**Personal build (default):** Choose **Begin the crossing**, paste your Surplus buyer API key (`inf_…`) into the game, and select a model. The default is `claude-opus-4.6`; you can change it in **Guide settings**. The key stays in memory for that app session, is not bundled in the APK or saved to disk, and is sent only to `https://api.surplusintelligence.ai/v1/chat/completions`. Each guide request uses your Surplus account balance. Do not paste your key into chat or GitHub.

For the starting point the game sends only the three predefined choices. The model may select `west`, `bank`, or `east`; it does not control coordinates or write the title-screen text. There is no offline start or skip option. If the guide times out, is unreachable, or returns an invalid result, play stays locked and the player can retry with the same answers. Movement and waylights do not need any further model calls; the optional GM below runs only when you interact with it.

**Hosted guide alternative:**

1. On your server, set `OPENAI_API_KEY` and `LANTERNFEN_MODEL`, then run `python3 tools/route_server.py` from `native/`. The model must support the OpenAI Chat Completions API and `max_completion_tokens`. For a compatible provider, set `OPENAI_BASE_URL` to its HTTPS API base URL. Keep credentials on the server, never in a Flutter define.
2. The service binds to `127.0.0.1:8080`. Place it behind a trusted HTTPS reverse proxy that forwards `POST /route`. Set rate and concurrency limits and a provider spending limit before allowing public access. The sample server does not implement authentication or rate limiting.
3. Build with `--dart-define=LANTERNFEN_ROUTE_URL=https://your-host.example/route`, or set `LANTERNFEN_ROUTE_URL` as a GitHub Actions repository variable for CI builds. The URL is public information inside the app, not a credential.

## In-play AI game master

In the title menu, open **Game master settings**. Enter a trusted HTTPS API base URL (such as `https://api.openai.com/v1`), your key, and a model ID that supports non-streaming Chat Completions function calling. The app connects directly to that endpoint and uses `max_completion_tokens` (`max_tokens` for Surplus). Your key stays in memory for the session; it is not bundled in the APK or saved to disk. With no separate GM settings, a personal Surplus build tries its existing guide key and model; the model still needs tool support. A hosted `/route` build without a GM configured only runs the starting-point guide. Configuring the GM does not change which provider the title-screen guide uses.

Tap **Look around** in the ravine or in the streamed world, then choose a response if a scene opens. Opening and responding each use a short online turn. You can close a failed encounter and keep exploring. The current encounters are text scenes; the GM cannot move Veyr, build scenery, run NPCs, or change the waylight objective.

- `lib/game_master.dart` executes the model's actual `tool_calls` and returns each result as a `role: tool` message with the matching `tool_call_id`. It validates scene IDs and player choices before committing any state; assistant prose or JSON in a text reply has no effect.
- `inspect_world` reads the native chunk snapshot: signed chunk ID, bank or shallows, local waymark, and which starter waylights are lit. It includes nearby recorded outcomes when available. `find_encounters` looks up fitting scenes for the current chunk. `start_encounter`, `inspect_encounter`, and `resolve_encounter` operate on the crossing's local encounter state.
- Add authored scenes in `lib/gm_content.dart`: give each one an ID, a site, an opening, and choices with outcomes. The prompt and tool names do not change. The GM offers at most five candidates and retains only the last 64 resolved chunks in memory for each crossing, so neither the per-turn context nor the runtime history grows with travel distance. A scene can repeat in another chunk or appear again after its old record is evicted.

## Re-export the artwork

Only needed when changing the source art. With Node, Playwright and Chromium installed, run `node tools/export_art.cjs`. It exports `rainlight.rgba`, `grass.inc`, and PNGs from the SVGs in `../branding/`. The exporter is offline tooling; the app itself has no browser or JavaScript dependency. `PLAYWRIGHT_MODULE` and `CHROMIUM` can override their default locations.
