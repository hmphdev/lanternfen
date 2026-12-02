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
        return reinterpret_cast<jlong>(new Preview{std::move(window), rainlight::Scene(std::move(art))});
    } catch (...) {
        return 0;
    }
}

extern "C" JNIEXPORT jboolean JNICALL
Java_dev_lanternfen_preview_MainActivity_nativeDraw(JNIEnv*, jobject, jlong handle, jdouble seconds) {
    auto* p = preview(handle);
    if (!p) return JNI_FALSE;
    auto* window = p->window.get();
    ANativeWindow_Buffer buffer{};
    if (ANativeWindow_lock(window, &buffer, nullptr) != 0) return JNI_FALSE;
    const bool rendered = buffer.width == rainlight::width && buffer.height == rainlight::height &&
                          buffer.format == WINDOW_FORMAT_RGBA_8888 &&
                          p->scene.render(static_cast<std::uint8_t*>(buffer.bits), buffer.stride, seconds);
    const int posted = ANativeWindow_unlockAndPost(window);
    return rendered && posted == 0 ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_dev_lanternfen_preview_MainActivity_nativeDestroy(JNIEnv*, jobject, jlong handle) {
    delete preview(handle);
}
