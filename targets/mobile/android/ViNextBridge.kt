package ai.vinext

/**
 * Kotlin wrapper around ViNext 6.0.0 Omega C11 JNI library + Wasm 1.0 WebView fallback.
 * Telemetry is strictly opt-in (optIn = false by default).
 */
object ViNextBridge {
    init {
        System.loadLibrary("vinext")
    }

    external fun nativeVersion(): String
    external fun nativeTtsSynthesize(text: String, f0Hz: Float = 138f, speed: Float = 1.0f): ShortArray?
    external fun nativeRenderSdfRgba(w: Int, h: Int, yaw: Float, pitch: Float, dist: Float, morph: Float): ByteArray?
    external fun nativeBuildCrashJson(optIn: Boolean, detail: String): String?
}
