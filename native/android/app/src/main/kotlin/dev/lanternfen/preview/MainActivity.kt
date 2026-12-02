package dev.lanternfen.preview

import android.os.SystemClock
import android.view.Surface
import io.flutter.embedding.android.FlutterActivity
import io.flutter.embedding.engine.FlutterEngine
import io.flutter.plugin.common.MethodChannel
import io.flutter.view.TextureRegistry

class MainActivity : FlutterActivity() {
    private var channel: MethodChannel? = null
    private var session: Session? = null
    private var foreground = false
    private var playing = true

    companion object {
        private const val WIDTH = 480
        private const val HEIGHT = 270
        private const val FRAME_MS = 32L
        init { System.loadLibrary("rainlight") }
    }

    private external fun nativeCreate(surface: Surface, pixels: ByteArray): Long
    private external fun nativeDraw(handle: Long, seconds: Double): Boolean
    private external fun nativeDestroy(handle: Long)

    override fun configureFlutterEngine(engine: FlutterEngine) {
        super.configureFlutterEngine(engine)
        channel = MethodChannel(engine.dartExecutor.binaryMessenger, "dev.lanternfen/preview").also { bridge ->
            bridge.setMethodCallHandler { call, result ->
                when (call.method) {
                    "open" -> try {
                        result.success(open(engine.renderer))
                    } catch (e: Exception) {
                        result.error("PREVIEW_INIT", e.message, null)
                    }
                    "setPlaying" -> {
                        playing = call.argument<Boolean>("playing") ?: true
                        session?.active = foreground && playing
                        result.success(null)
                    }
                    else -> result.notImplemented()
                }
            }
        }
    }

    private fun open(registry: TextureRegistry): Long {
        session?.let { return it.entry.id() }
        val art = assets.open("rainlight.rgba").use { it.readBytes() }
        val entry = registry.createSurfaceTexture()
        entry.surfaceTexture().setDefaultBufferSize(WIDTH, HEIGHT)
        val surface = Surface(entry.surfaceTexture())
        val handle = nativeCreate(surface, art)
        if (handle == 0L) {
            surface.release()
            entry.release()
            error("Could not initialize the Rainlight surface.")
        }
        session = Session(entry, surface, handle).also { it.active = foreground && playing; it.start() }
        return entry.id()
    }

    override fun onResume() {
        super.onResume()
        foreground = true
        session?.active = playing
    }

    override fun onPause() {
        foreground = false
        session?.active = false
        super.onPause()
    }

    override fun cleanUpFlutterEngine(engine: FlutterEngine) {
        channel?.setMethodCallHandler(null)
        channel = null
        session?.close()
        session = null
        super.cleanUpFlutterEngine(engine)
    }

    private inner class Session(val entry: TextureRegistry.SurfaceTextureEntry,
                                val surface: Surface, val handle: Long) {
        @Volatile var active = false
        @Volatile private var running = true
        private val renderer = Thread(::render, "Rainlight renderer")

        fun start() = renderer.start()

        fun close() {
            running = false
            entry.release()
        }

        private fun render() {
            var sceneMs = 0L
            var previousTick = 0L
            var firstFrame = true
            try {
                while (running) {
                    val now = SystemClock.uptimeMillis()
                    if (active || firstFrame) {
                        if (active && previousTick > 0) sceneMs += (now - previousTick).coerceAtMost(100L)
                        firstFrame = !nativeDraw(handle, sceneMs / 1000.0)
                        previousTick = if (active) now else 0L
                    } else {
                        previousTick = 0L
                    }
                    SystemClock.sleep((FRAME_MS - (SystemClock.uptimeMillis() - now)).coerceAtLeast(1L))
                }
            } finally {
                nativeDestroy(handle)
                surface.release()
            }
        }
    }
}
