package ai.vinext

/**
 * Kotlin wrapper around ViNext 8.0.0 Omega C11 JNI library + Wasm 1.0 WebView fallback.
 * Telemetry is strictly opt-in (optIn = false by default).
 */
object ViNextBridge {
    init {
        System.loadLibrary("vinext")
    }

    external fun nativeVersion(): String
    external fun nativePhantomContract(): String?
    /** DeviceClass ordinal, width, height -> [columns, minTarget, safeX, safeY, grid, dpad, inputMask]. */
    external fun nativeDeviceProfile(deviceClass: Int, width: Int, height: Int): IntArray?
    /** Normalized device/input/action tuple -> [status, type, x, y, axisX, axisY, consumed]. */
    external fun nativeRouteInput(deviceClass: Int, inputType: Int, action: Int, code: Int,
                                  x: Int, y: Int, axisX: Int, axisY: Int): IntArray?
    /** Returns [language, confidence ppm, codepoints, decisive script points, accepted, conformal p-value ppm, set size]. */
    external fun nativeLanguageRoute(text: String): IntArray?
    external fun nativeTtsSynthesize(text: String, f0Hz: Float = 138f, speed: Float = 1.0f): ShortArray?
    external fun nativeRenderSdfRgba(w: Int, h: Int, yaw: Float, pitch: Float, dist: Float, morph: Float): ByteArray?
    external fun nativeBuildCrashJson(optIn: Boolean, detail: String): String?
}
