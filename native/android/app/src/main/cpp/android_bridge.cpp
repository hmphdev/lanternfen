#include "rainlight.hpp"
#include "game.hpp"

#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <jni.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace {
struct WindowDeleter {
    void operator()(ANativeWindow* window) const { ANativeWindow_release(window); }
};
struct Preview {
    Preview(std::unique_ptr<ANativeWindow, WindowDeleter> surface, std::vector<std::uint8_t> art,
            rainlight::Origin start)
        : window(std::move(surface)), origin(start), scene(initGame(std::move(art))) {}

    std::vector<std::uint8_t> initGame(std::vector<std::uint8_t> art) {
        game.setTerrain(art.data() + rainlight::width*rainlight::height*4);
        game.reset(origin);
        return art;
    }

    std::unique_ptr<ANativeWindow, WindowDeleter> window;
    rainlight::Game game;
    rainlight::Origin origin;
    rainlight::Scene scene;
    rainlight::CoverViewport viewport;
    std::vector<std::uint8_t> frame;
    int width = rainlight::width, height = rainlight::height;
    bool mapped = false;
    double seconds = 0;
};
Preview* preview(jlong handle) { return reinterpret_cast<Preview*>(handle); }
}

extern "C" JNIEXPORT jlong JNICALL
Java_dev_lanternfen_preview_MainActivity_nativeCreate(JNIEnv* env, jobject, jobject surface, jbyteArray pixels, jint start) {
    if (!surface || !pixels || env->GetArrayLength(pixels) != static_cast<jsize>(rainlight::assetSize)) return 0;
    try {
        std::unique_ptr<ANativeWindow, WindowDeleter> window(ANativeWindow_fromSurface(env, surface));
        if (!window || ANativeWindow_setBuffersGeometry(window.get(), rainlight::width, rainlight::height, WINDOW_FORMAT_RGBA_8888) != 0) return 0;
        std::vector<std::uint8_t> art(rainlight::assetSize);
        env->GetByteArrayRegion(pixels, 0, static_cast<jsize>(art.size()), reinterpret_cast<jbyte*>(art.data()));
        if (env->ExceptionCheck()) return 0;
        const auto origin = start == 0 ? rainlight::Origin::west :
                            start == 2 ? rainlight::Origin::east : rainlight::Origin::bank;
        return reinterpret_cast<jlong>(new Preview(std::move(window), std::move(art), origin));
    } catch (...) {
        return 0;
    }
}

extern "C" JNIEXPORT jboolean JNICALL
Java_dev_lanternfen_preview_MainActivity_nativeConfigure(JNIEnv*, jobject, jlong handle, jint width, jint height,
                                                          jdouble zoom, jdouble centerX, jdouble centerY) {
    auto* p = preview(handle);
    if (!p) return JNI_FALSE;
    try {
        // Bound software fill and SurfaceTexture bandwidth on high-DPI
        // devices. Flutter presents the result with nearest filtering.
        if (width < 1 || height < 1 || width > 4096 || height > 4096) return JNI_FALSE;
        const double density = std::min(1.0, std::sqrt((1600.0*900)/(double(width)*height)));
        width = std::max(1, int(std::round(width*density)));
        height = std::max(1, int(std::round(height*density)));
        const bool mapped = width != rainlight::width || height != rainlight::height || zoom != 1;
        rainlight::CoverViewport viewport;
        if (mapped && !viewport.resize(width, height, zoom, centerX, centerY, .86)) return JNI_FALSE;
        if (mapped && p->frame.empty()) p->frame.resize(rainlight::width * rainlight::height * 4);
        if ((p->width != width || p->height != height) &&
            ANativeWindow_setBuffersGeometry(p->window.get(), width, height, WINDOW_FORMAT_RGBA_8888) != 0) return JNI_FALSE;
        p->viewport = std::move(viewport);
        p->mapped = mapped;
        p->width = width;
        p->height = height;
        return JNI_TRUE;
    } catch (...) {
        return JNI_FALSE;
    }
}

extern "C" JNIEXPORT jint JNICALL
Java_dev_lanternfen_preview_MainActivity_nativeDraw(JNIEnv*, jobject, jlong handle, jdouble dt, jint move,
       jboolean jumpHeld, jboolean jumpPressed, jboolean reducedMotion, jboolean restart) {
    auto* p = preview(handle);
    if (!p) return -1;
    if (restart) {
        p->game.reset(p->origin);
        p->seconds = 0;
    } else if (dt > 0) {
        rainlight::GameInput input{};
        input.moveX = move;
        input.jumpHeld = jumpHeld;
        input.jumpPressed = jumpPressed;
        p->game.step(input, dt);
        p->seconds += dt;
    }
    if (p->mapped && !p->scene.renderGame(p->frame.data(), rainlight::width, p->seconds,
                                          p->game, reducedMotion)) return -1;
    auto* window = p->window.get();
    ANativeWindow_Buffer buffer{};
    if (ANativeWindow_lock(window, &buffer, nullptr) != 0) return -1;
    bool rendered = false;
    if (buffer.width == p->width && buffer.height == p->height && buffer.format == WINDOW_FORMAT_RGBA_8888) {
        auto* out = static_cast<std::uint8_t*>(buffer.bits);
        rendered = p->mapped ? p->viewport.blit(p->frame.data(), rainlight::width, out, buffer.stride)
            : p->scene.renderGame(out, buffer.stride, p->seconds, p->game, reducedMotion);
    }
    const int posted = ANativeWindow_unlockAndPost(window);
    if (!rendered || posted != 0) return -1;
    int lit = 0;
    for (const auto& b : p->game.beacons()) if (b.lit) ++lit;
    return lit | (int(p->game.beacons().size()) << 8) | (p->game.won() ? (1 << 16) : 0);
}

extern "C" JNIEXPORT void JNICALL
Java_dev_lanternfen_preview_MainActivity_nativeDestroy(JNIEnv*, jobject, jlong handle) {
    delete preview(handle);
}
