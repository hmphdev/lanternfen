package dev.lanternfen.preview

import android.content.res.Configuration
import android.os.Build
import java.util.concurrent.locks.LockSupport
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

    companion object {
        private const val WIDTH = 1440
        private const val HEIGHT = 810
        private const val FRAME_NS = 1_000_000_000L / 60
        init { System.loadLibrary("rainlight") }
    }

    private external fun nativeCreate(surface: Surface, pixels: ByteArray, origin: Int): Long
    private external fun nativeConfigure(handle: Long, width: Int, height: Int,
                                         zoom: Double, centerX: Double, centerY: Double): Boolean
    private external fun nativeDraw(handle: Long, dt: Double, move: Int, jumpHeld: Boolean,
                                    jumpPressed: Boolean, reducedMotion: Boolean): Long
    private external fun nativeDestroy(handle: Long)

    override fun configureFlutterEngine(engine: FlutterEngine) {
        super.configureFlutterEngine(engine)
        channel = MethodChannel(engine.dartExecutor.binaryMessenger, "dev.lanternfen/preview").also { bridge ->
            bridge.setMethodCallHandler { call, result ->
                when (call.method) {
                    "open" -> try {
                        val origin = when (call.arguments) {
                            "west" -> 0
                            "bank" -> 1
                            "east" -> 2
                            else -> error("A valid starting point from the guide is required.")
                        }
                        result.success(open(engine.renderer, origin))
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
                            current.setViewport(Viewport(width, height, zoom, x, y))
                            result.success(null)
                        } else {
                            result.error("PREVIEW_VIEWPORT", "Invalid Rainlight viewport.", null)
                        }
                    }
                    "setReducedMotion" -> {
                        session?.reducedMotion = call.arguments == true
                        result.success(null)
                    }
                    "setInput" -> {
                        if (foreground) session?.setInput(call.argument<Int>("move") ?: 0,
                                                          call.argument<Boolean>("jump") == true)
                        result.success(null)
                    }
                    "close" -> {
                        session?.close()
                        session = null
                        result.success(null)
                    }
                    else -> result.notImplemented()
                }
            }
        }
    }

    private fun open(registry: TextureRegistry, origin: Int): Long {
        session?.let { return it.entry.id() }
        val art = assets.open("rainlight.rgba").use { it.readBytes() }
        val entry = registry.createSurfaceTexture()
        entry.surfaceTexture().setDefaultBufferSize(WIDTH, HEIGHT)
        val surface = Surface(entry.surfaceTexture())
        val handle = nativeCreate(surface, art, origin)
        if (handle == 0L) {
            surface.release()
            entry.release()
            error("Could not initialize the Rainlight surface.")
        }
        session = Session(entry, surface, handle).also { it.setActive(foreground); it.start() }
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
        session?.setActive(true)
    }

    override fun onPause() {
        foreground = false
        session?.setActive(false)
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
        @Volatile private var active = false
        @Volatile private var viewport = Viewport()
        @Volatile private var running = true
        @Volatile var reducedMotion = false
        private val renderer = Thread(::render, "Rainlight renderer")
        private val inputLock = Any()
        private var move = 0
        private var jumpHeld = false
        private var jumpPending = false
        private var resumeGeneration = 0

        fun start() = renderer.start()

        fun setActive(value: Boolean) {
            synchronized(inputLock) {
                if (active != value) resumeGeneration++
                if (!value) {
                    move = 0
                    jumpHeld = false
                    jumpPending = false
                }
                active = value
            }
            LockSupport.unpark(renderer)
        }

        fun setViewport(value: Viewport) {
            viewport = value
            // While playing, coalesce pinch updates into the next frame.
            if (!active) LockSupport.unpark(renderer)
        }

        fun setInput(direction: Int, held: Boolean) = synchronized(inputLock) {
            move = direction.coerceIn(-1, 1)
            if (held && !jumpHeld) jumpPending = true
            jumpHeld = held
        }

        fun close() {
            running = false
            LockSupport.unpark(renderer)
            entry.release()
        }

        private fun render() {
            var previousTick = 0L
            var lastProgress = Long.MIN_VALUE
            var applied = Viewport()
            var firstFrame = true
            var generation = -1
            try {
                while (running) {
                    val now = System.nanoTime()
                    val requested = viewport
                    if (!active && !firstFrame && requested == applied) {
                        previousTick = 0L
                        LockSupport.park()
                        continue
                    }
                    if (requested != applied && nativeConfigure(handle, requested.width, requested.height,
                                                                 requested.zoom, requested.x, requested.y)) {
                        applied = requested
                    }
                    val dt: Double
                    val direction: Int
                    val held: Boolean
                    val pressed: Boolean
                    synchronized(inputLock) {
                        val ticking = active && previousTick != 0L && generation == resumeGeneration
                        dt = if (ticking) ((now - previousTick) / 1e9).coerceIn(0.0, .05) else 0.0
                        previousTick = if (active) now else 0L
                        generation = resumeGeneration
                        direction = move
                        held = jumpHeld
                        pressed = ticking && jumpPending
                        if (pressed) jumpPending = false
                    }
                    val progress = nativeDraw(handle, dt, direction, held, pressed, reducedMotion)
                    firstFrame = progress == Long.MIN_VALUE
                    if (!firstFrame && progress != lastProgress) {
                        lastProgress = progress
                        val flags = progress.toInt() and 0xff
                        val waylights = flags and 7
                        runOnUiThread {
                            if (session === this@Session) channel?.invokeMethod("progress", mapOf(
                                "chunk" to (progress shr 8), "waylights" to waylights,
                                "lit" to Integer.bitCount(waylights), "total" to 3,
                                "won" to ((flags and 8) != 0), "waymark" to ((flags and 16) != 0),
                                "waymarkLit" to ((flags and 32) != 0),
                                "streamed" to ((flags and 64) != 0), "water" to ((flags and 128) != 0)))
                        }
                    }
                    if (active || firstFrame || requested != applied) {
                        val wait = FRAME_NS - (System.nanoTime() - now)
                        if (wait > 0) LockSupport.parkNanos(wait)
                    }
                }
            } finally {
                nativeDestroy(handle)
                surface.release()
            }
        }
    }
}
