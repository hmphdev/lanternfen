package dev.lanternfen.preview

import android.content.res.Configuration
import android.os.Build
import android.os.SystemClock
import android.view.Surface
import android.view.View
import android.view.WindowInsets
import android.view.WindowInsetsController
import android.view.WindowManager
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
        private const val WIDTH = 1440
        private const val HEIGHT = 810
        private const val FRAME_MS = 32L
        init { System.loadLibrary("rainlight") }
    }

    private external fun nativeCreate(surface: Surface, pixels: ByteArray): Long
    private external fun nativeConfigure(handle: Long, width: Int, height: Int,
                                         zoom: Double, centerX: Double, centerY: Double): Boolean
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
                    "setViewport" -> {
                        val width = call.argument<Int>("width") ?: WIDTH
                        val height = call.argument<Int>("height") ?: HEIGHT
                        val zoom = call.argument<Double>("zoom") ?: 1.0
                        val x = call.argument<Double>("x") ?: 0.5
                        val y = call.argument<Double>("y") ?: 0.5
                        val current = session
                        if (width in 1..4096 && height in 1..4096 && zoom in 1.0..4.0 &&
                            x in 0.0..1.0 && y in 0.0..1.0 && current != null) {
                            current.viewport = Viewport(width, height, zoom, x, y)
                            result.success(null)
                        } else {
                            result.error("PREVIEW_VIEWPORT", "Invalid Rainlight viewport.", null)
                        }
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

    @Suppress("DEPRECATION")
    private fun applyFullscreen() {
        val landscape = resources.configuration.orientation == Configuration.ORIENTATION_LANDSCAPE
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            val attrs = window.attributes
            attrs.layoutInDisplayCutoutMode = if (landscape) {
                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
            } else {
                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_DEFAULT
            }
            window.attributes = attrs
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            window.setDecorFitsSystemWindows(!landscape)
            window.insetsController?.let { controller ->
                controller.systemBarsBehavior = WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
                if (landscape) controller.hide(WindowInsets.Type.systemBars())
                else controller.show(WindowInsets.Type.systemBars())
            }
        } else {
            window.decorView.systemUiVisibility = if (landscape) {
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE or View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION or
                    View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or
                    View.SYSTEM_UI_FLAG_FULLSCREEN or View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
            } else View.SYSTEM_UI_FLAG_LAYOUT_STABLE
        }
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        applyFullscreen()
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) applyFullscreen()
    }

    override fun onResume() {
        super.onResume()
        applyFullscreen()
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

    private data class Viewport(val width: Int = WIDTH, val height: Int = HEIGHT,
                                val zoom: Double = 1.0, val x: Double = 0.5, val y: Double = 0.5)

    private inner class Session(val entry: TextureRegistry.SurfaceTextureEntry,
                                val surface: Surface, val handle: Long) {
        @Volatile var active = false
        @Volatile var viewport = Viewport()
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
            var applied = Viewport()
            try {
                while (running) {
                    val now = SystemClock.uptimeMillis()
                    val requested = viewport
                    if (requested != applied && nativeConfigure(handle, requested.width, requested.height,
                                                               requested.zoom, requested.x, requested.y)) {
                        applied = requested
                        firstFrame = true
                    }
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
