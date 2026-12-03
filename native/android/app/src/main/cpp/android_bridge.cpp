#include "rainlight.hpp"

#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <jni.h>

#include <memory>
#include <utility>

namespace {
struct WindowDeleter {
    void operator()(ANativeWindow* window) const { ANativeWindow_release(window); }
};
struct Preview {
    std::unique_ptr<ANativeWindow, WindowDeleter> window;
    rainlight::Scene scene;
    rainlight::CoverViewport viewport;
    std::vector<std::uint8_t> frame;
    int width = rainlight::width, height = rainlight::height;
    bool mapped = false;
};
Preview* preview(jlong handle) { return reinterpret_cast<Preview*>(handle); }
}

extern "C" JNIEXPORT jlong JNICALL
Java_dev_lanternfen_preview_MainActivity_nativeCreate(JNIEnv* env, jobject, jobject surface, jbyteArray pixels) {
    if (!surface || !pixels || env->GetArrayLength(pixels) != static_cast<jsize>(rainlight::assetSize)) return 0;
    try {
        std::unique_ptr<ANativeWindow, WindowDeleter> window(ANativeWindow_fromSurface(env, surface));
        if (!window || ANativeWindow_setBuffersGeometry(window.get(), rainlight::width, rainlight::height, WINDOW_FORMAT_RGBA_8888) != 0) return 0;
        std::vector<std::uint8_t> art(rainlight::assetSize);
        env->GetByteArrayRegion(pixels, 0, static_cast<jsize>(art.size()), reinterpret_cast<jbyte*>(art.data()));
        if (env->ExceptionCheck()) return 0;
        return reinterpret_cast<jlong>(new Preview{std::move(window), rainlight::Scene(std::move(art)), {}, {}});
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
        const bool mapped = width != rainlight::width || height != rainlight::height || zoom != 1;
        rainlight::CoverViewport viewport;
        if (mapped && !viewport.resize(width, height, zoom, centerX, centerY)) return JNI_FALSE;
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

extern "C" JNIEXPORT jboolean JNICALL
Java_dev_lanternfen_preview_MainActivity_nativeDraw(JNIEnv*, jobject, jlong handle, jdouble seconds) {
    auto* p = preview(handle);
    if (!p) return JNI_FALSE;
    auto* window = p->window.get();
    ANativeWindow_Buffer buffer{};
    if (ANativeWindow_lock(window, &buffer, nullptr) != 0) return JNI_FALSE;
    bool rendered = false;
    if (buffer.width == p->width && buffer.height == p->height && buffer.format == WINDOW_FORMAT_RGBA_8888) {
        auto* out = static_cast<std::uint8_t*>(buffer.bits);
        if (!p->mapped) {
            rendered = p->scene.render(out, buffer.stride, seconds);
        } else {
            rendered = p->scene.render(p->frame.data(), rainlight::width, seconds) &&
                       p->viewport.blit(p->frame.data(), rainlight::width, out, buffer.stride);
        }
    }
    const int posted = ANativeWindow_unlockAndPost(window);
    return rendered && posted == 0 ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_dev_lanternfen_preview_MainActivity_nativeDestroy(JNIEnv*, jobject, jlong handle) {
    delete preview(handle);
}
