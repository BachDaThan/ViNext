package ai.vinext

/**
 * JNI access to the real C11 Phantom modules. Calls that touch persistent native
 * state are serialized by the bridge; the caller supplies this app's private
 * files directory so HDC FlashDB and the bounded language pager stay app-local.
 */
object ViNextBridge {
    init {
        System.loadLibrary("vinext")
    }

    external fun nativeVerifyArtifact(payload: ByteArray, signature: ByteArray?, trustedKey: ByteArray, ota: Boolean): Int
    /** Clipboard text -> NUM-3 / SOMA-PULSE JSON descriptor, or null when neither wire matches. */
    external fun nativeDecodeClipboard(text: String): String?
    /** System-notification text -> NUM-3 / SOMA-PULSE JSON descriptor (same codec, separate audit point). */
    external fun nativeDecodeNotification(text: String): String?
    external fun nativeVersion(): String
    external fun nativePhantomContract(): String?
    /** Opens the HDC FlashDB v2 and the 4 KiB on-demand language pager in filesDir. */
    external fun nativeInitialize(storageDirectory: String): Int

    /** DeviceClass ordinal, width, height -> [columns, minTarget, safeX, safeY, grid, dpad, inputMask]. */
    external fun nativeDeviceProfile(deviceClass: Int, width: Int, height: Int): IntArray?
    /** Normalized device/input/action tuple -> [status, type, x, y, axisX, axisY, consumed]. */
    external fun nativeRouteInput(deviceClass: Int, inputType: Int, action: Int, code: Int,
                                  x: Int, y: Int, axisX: Int, axisY: Int): IntArray?

    /** Calibrated route -> [language, confidence ppm, codepoints, decisive points, accepted, p-value ppm, set size]. */
    external fun nativeLanguageRoute(text: String): IntArray?
    /** Add a user-labeled sample to the rolling conformal calibration and persist it in FlashDB. */
    external fun nativeCalibrateLanguage(text: String, trueLanguage: Int): Int
    external fun nativeLanguageCalibrationStatus(): IntArray?
    external fun nativePhrasebookCount(): Int
    /** Newline-delimited source<TAB>target entries read from the C11 phrasebook. */
    external fun nativePhrasebookEntries(source: Int, target: Int): String?
    /** Returns "OK<TAB>text", "SAFE_SILENCE<TAB>", or "ERROR<TAB>" from the C11 phrasebook. */
    external fun nativeTranslatePhrase(text: String, source: Int, target: Int): String?

    /** Persist, inspect, or clear an explicit per-app source/target language lock. */
    external fun nativeSetLanguageLock(appId: String, source: Int, target: Int): Int
    external fun nativeGetLanguageLock(appId: String): IntArray?
    external fun nativeClearLanguageLock(appId: String): Int
    /** Conformal phrase dubbing -> 16 kHz stereo PCM; null means error or fail-closed silence. */
    external fun nativeDubForApp(appId: String, text: String, persona: Int, context: Int,
                                 role: Int, pan: Float, depth: Float): ShortArray?
    external fun nativeLastDubReport(): String?

    /** Four-channel C11 mixer fader, role order: narrator, thought, off-screen original, system. */
    external fun nativeSetMixerGain(role: Int, gain: Float): Int
    /** Mixes up to three offline speech roles with an optional matched 16 kHz mono original. */
    external fun nativeMixVoiceChannels(narratorText: String, thoughtText: String,
                                        offscreenPcm16kMono: ShortArray?, systemText: String,
                                        pan: Float, depth: Float): ShortArray?
    /** Offline Klatt TTS -> C11 voice channel mixer -> world-projected binaural stereo PCM. */
    external fun nativeSynthesizeVoice(text: String, role: Int, f0Hz: Float, speed: Float,
                                       pan: Float, depth: Float): ShortArray?
    /** Lower-level mono Klatt TTS entry point, retained for platform callers. */
    external fun nativeTtsSynthesize(text: String, f0Hz: Float = 138f, speed: Float = 1.0f): ShortArray?

    /** Explicit microphone enroll/match operations; only the HDC fingerprint is persisted. */
    external fun nativeEnrollSpeaker(identity: String, pcm16kMono: ShortArray): Int
    /** Returns the matched original, passed through C11 off-screen routing/mixer/spatializer, or null. */
    external fun nativeMatchSpeaker(pcm16kMono: ShortArray, pan: Float, depth: Float): ShortArray?
    external fun nativeLastSpeakerMatch(): String?

    /** HDC FlashDB notes and session-scoped profile restore. */
    external fun nativeRemember(text: String): Int
    /** Newline-delimited id<TAB>kind<TAB>similarity<TAB>text records. */
    external fun nativeRecall(query: String): String?
    external fun nativeForgetMemory(id: Int): Int
    external fun nativeCompactMemory(): Int
    /** Response is reset-flag + newline + the restored <=176-byte profile. */
    external fun nativeSessionActivate(sessionId: String, outgoingProfile: String): String?

    /** Executes bounded 10 kHz C11 governor ticks and returns [clock ppm, fps milli, sharpen ppm, throttled]. */
    external fun nativeGovernorUpdate(deviceTempC: Float, batteryTempC: Float,
                                      ambientTempC: Float, sunlightLux: Float,
                                      batteryPercent: Float, steps: Int): IntArray?

    /** v10.6 voice-SDK governor. Create once, update with a reusable four-int
     * result array [threads, cooldownMs, throttled, floatBits], then destroy. */
    external fun nativeVoiceThermalCreate(targetTempC: Double): Long
    external fun nativeVoiceThermalUpdate(handle: Long, batteryTempC: Double,
                                          batteryPercent: Double, dtSeconds: Double,
                                          result: IntArray): Int
    external fun nativeVoiceThermalDestroy(handle: Long)

    /** VAD controls feed actual 16 kHz microphone PCM to ph_audio_vad_process. */
    external fun nativeVadReset(rmsThreshold: Int, silenceFrames: Int, wakeHangoverFrames: Int): Int
    /** Returns [state, sleeping, below frames, above frames, sleep transitions, wake transitions]. */
    external fun nativeVadProcess(pcm: ShortArray): IntArray?

    /** Bounded 3D SDF RGBA renderer. */
    external fun nativeRenderSdfRgba(w: Int, h: Int, yaw: Float, pitch: Float,
                                     dist: Float, morph: Float): ByteArray?
    /** Crash JSON stays opt-in and is not uploaded by this launcher. */
    external fun nativeBuildCrashJson(optIn: Boolean, detail: String): String?
}
