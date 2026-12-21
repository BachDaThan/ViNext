package ai.vinext

import android.Manifest
import android.app.Activity
import android.content.ActivityNotFoundException
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.content.pm.ResolveInfo
import android.graphics.Bitmap
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioFocusRequest
import android.media.AudioManager
import android.media.AudioRecord
import android.media.AudioTrack
import android.media.MediaRecorder
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.WindowManager
import android.widget.ArrayAdapter
import android.widget.Button
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.SeekBar
import android.widget.Spinner
import android.widget.TextView
import android.widget.Toast
import android.widget.ScrollView
import android.content.pm.ApplicationInfo
import android.text.Editable
import android.text.TextWatcher
import android.os.BatteryManager
import java.io.ByteArrayOutputStream
import java.util.Locale
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.math.max
import kotlin.math.min
import kotlin.math.roundToInt

/**
 * Interactive, offline-first Phantom launcher. External apps are discovered and
 * opened only with standard Android launcher intents. The app never inspects,
 * attaches to, or changes another app's process. Microphone use is user-initiated
 * and temporary; raw audio is not persisted or uploaded.
 */
class PhantomLauncherActivity : Activity(), SensorEventListener {
    private data class LaunchApp(val label: String, val packageName: String, val icon: android.graphics.drawable.Drawable)
    private enum class CaptureMode { VAD, ENROLL_SPEAKER, MATCH_SPEAKER }

    private val backgroundExecutor: ExecutorService = Executors.newSingleThreadExecutor()
    private val renderExecutor: ExecutorService = Executors.newSingleThreadExecutor()
    private val captureExecutor: ExecutorService = Executors.newSingleThreadExecutor()
    private val mainHandler = Handler(Looper.getMainLooper())
    private val captureActive = AtomicBoolean(false)
    private val captureCancelled = AtomicBoolean(false)

    private val colorBackground = Color.rgb(7, 12, 19)
    private val colorPanel = Color.rgb(14, 22, 32)
    private val colorPanelRaised = Color.rgb(18, 29, 42)
    private val colorStroke = Color.rgb(34, 49, 65)
    private val colorText = Color.rgb(235, 243, 249)
    private val colorMuted = Color.rgb(150, 169, 187)
    private val colorAccent = Color.rgb(100, 231, 205)
    private val colorBlue = Color.rgb(120, 174, 255)
    private val colorDanger = Color.rgb(255, 151, 148)

    private val languageNames = arrayOf(
        "Vietnamese · vi", "English · en", "Japanese · ja", "Korean · ko",
        "Chinese · zh", "Arabic · ar", "Russian · ru", "Spanish · es"
    )
    private val voiceRoles = arrayOf("Narrator", "Inner thought", "Off-screen original", "System")
    private val voiceRoleValues = floatArrayOf(1f, 1f, 1f, 1f)
    private val faderBars = arrayOfNulls<SeekBar>(4)

    private lateinit var rootContent: LinearLayout
    private lateinit var appSearch: EditText
    private lateinit var appRows: LinearLayout
    private lateinit var selectedAppLabel: TextView
    private lateinit var appPackageField: EditText
    private lateinit var sessionIdField: EditText
    private lateinit var sessionStatus: TextView
    private lateinit var runtimeStatus: TextView
    private lateinit var deviceProfileStatus: TextView

    private lateinit var voiceText: EditText
    private lateinit var mixNarratorText: EditText
    private lateinit var mixThoughtText: EditText
    private lateinit var mixSystemText: EditText
    private lateinit var voiceRoleStatus: TextView
    private lateinit var voiceStatus: TextView
    private lateinit var voiceMixStatus: TextView
    private lateinit var panBar: SeekBar
    private lateinit var depthBar: SeekBar
    private lateinit var roleButtons: List<TextView>
    private var selectedRole = 0
    private var currentPan = 0f
    private var currentDepth = 3.6f

    private lateinit var sourceSpinner: Spinner
    private lateinit var targetSpinner: Spinner
    private lateinit var calibrationSpinner: Spinner
    private lateinit var personaSpinner: Spinner
    private lateinit var contextSpinner: Spinner
    private lateinit var languageText: EditText
    private lateinit var languageRouteStatus: TextView
    private lateinit var phrasePreviewStatus: TextView
    private lateinit var dubStatus: TextView
    private lateinit var phrasebookRows: LinearLayout
    private lateinit var calibrationStatus: TextView

    private lateinit var memoryNote: EditText
    private lateinit var memoryQuery: EditText
    private lateinit var memoryResults: LinearLayout
    private lateinit var speakerIdField: EditText
    private lateinit var speakerStatus: TextView
    private lateinit var lastMatchedPcmStatus: TextView
    private var lastMatchedPcm: ShortArray? = null
    private var lastOffscreenInput: ShortArray? = null

    private lateinit var batterySummary: TextView
    private lateinit var governorOutput: TextView
    private lateinit var deviceTempField: EditText
    private lateinit var batteryTempField: EditText
    private lateinit var ambientTempField: EditText
    private lateinit var sunlightField: EditText
    private lateinit var vadStatus: TextView
    private lateinit var vadThresholdBar: SeekBar
    private lateinit var vadSilenceBar: SeekBar
    private lateinit var vadWakeBar: SeekBar
    private var vadThreshold = 420
    private var vadSilenceFrames = 30
    private var vadWakeFrames = 3

    private lateinit var sdfImage: ImageView
    private lateinit var sdfDistanceBar: SeekBar
    private lateinit var sdfMorphBar: SeekBar
    private lateinit var sdfViewStatus: TextView
    private var sdfYaw = 0.72f
    private var sdfPitch = 0.18f
    private var sdfDistance = 3.6f
    private var sdfMorph = 0.35f
    @Volatile private var sdfGeneration = 0
    private var sdfTouchX = 0f
    private var sdfTouchY = 0f

    private var runtimeReady = false
    private var minimumTargetPixels = 48
    private var selectedPackage: String? = null
    private var currentSessionId = "vinext.launcher"
    private var pendingCapture: CaptureMode? = null
    @Volatile private var activeRecorder: AudioRecord? = null
    @Volatile private var activeTrack: AudioTrack? = null
    @Volatile private var playbackThread: Thread? = null
    @Volatile private var playbackGeneration = 0
    private var audioManager: AudioManager? = null
    private var focusRequest: AudioFocusRequest? = null
    private var receiverRegistered = false
    private var lightLux: Float? = null
    private var ambientTemperatureC: Float? = null
    private var batteryTemperatureC: Float? = null
    private var batteryPercent: Float? = null

    private val sensorManager by lazy { getSystemService(SENSOR_SERVICE) as SensorManager }
    private val lightSensor by lazy { sensorManager.getDefaultSensor(Sensor.TYPE_LIGHT) }
    private val ambientSensor by lazy { sensorManager.getDefaultSensor(Sensor.TYPE_AMBIENT_TEMPERATURE) }

    private val batteryReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context?, intent: Intent?) {
            if (intent == null) return
            val level = intent.getIntExtra(BatteryManager.EXTRA_LEVEL, -1)
            val scale = intent.getIntExtra(BatteryManager.EXTRA_SCALE, -1)
            if (level >= 0 && scale > 0) batteryPercent = level * 100f / scale
            val tempTenths = intent.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, Int.MIN_VALUE)
            if (tempTenths != Int.MIN_VALUE) {
                batteryTemperatureC = tempTenths / 10f
                if (::batteryTempField.isInitialized && !batteryTempField.hasFocus())
                    batteryTempField.setText("%.1f".format(Locale.US, batteryTemperatureC))
            }
            refreshBatterySummary()
        }
    }

    private val sdfDebounce = Runnable { renderSdfNow() }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.statusBarColor = colorBackground
        window.navigationBarColor = colorBackground
        window.decorView.systemUiVisibility = 0
        window.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE)
        audioManager = getSystemService(AUDIO_SERVICE) as? AudioManager

        val initResult = try {
            ViNextBridge.nativeInitialize(filesDir.absolutePath)
        } catch (_: Throwable) {
            -99
        }
        runtimeReady = initResult == 0
        val metrics = resources.displayMetrics
        val deviceProfile = try {
            ViNextBridge.nativeDeviceProfile(0, metrics.widthPixels.coerceIn(1, 65535),
                metrics.heightPixels.coerceIn(1, 65535))
        } catch (_: Throwable) { null }
        if (deviceProfile != null && deviceProfile.size >= 4) minimumTargetPixels = deviceProfile[1]

        buildUi(deviceProfile)
        runtimeStatus.text = if (runtimeReady) {
            "C11 runtime ready · private FlashDB + bounded language pager"
        } else {
            "Native runtime unavailable (code $initResult) · Android app launching remains available"
        }
        updateCalibrationStatus()
        refreshPhrasebook()
        refreshInstalledApps()
        activateSession("vinext.launcher", updateField = false)
        renderSdfSoon()
        refreshBatterySummary()
    }

    private fun buildUi(deviceProfile: IntArray?) {
        val scroll = ScrollView(this).apply {
            setFillViewport(true)
            clipToPadding = false
            setBackgroundColor(colorBackground)
        }
        rootContent = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(18), dp(18), dp(18), dp(32))
            setBackgroundColor(colorBackground)
        }
        scroll.addView(rootContent, FrameLayout.LayoutParams(
            FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.WRAP_CONTENT
        ))
        setContentView(scroll)

        buildHero()
        buildAppLauncher()
        buildVoicePanel()
        buildLanguagePanel()
        buildMemoryPanel()
        buildArtifactVerifier()
        buildThermalVadPanel()
        buildSdfPanel()

        if (deviceProfile != null && deviceProfile.size >= 7) {
            deviceProfileStatus.text = "C11 phone profile · ${deviceProfile[0]} column(s) · " +
                "${deviceProfile[1]} px minimum target · safe insets ${deviceProfile[2]}×${deviceProfile[3]} px"
        } else {
            deviceProfileStatus.text = "Device profile not available"
        }
    }

    private fun buildHero() {
        val hero = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(2), dp(6), dp(2), dp(18))
        }
        addText(hero, "PHANTOM  /  ANDROID", 11, colorAccent, true)
        addText(hero, "A calmer way\nto move through apps.", 30, colorText, true, top = 8)
        addText(hero,
            "Offline voice · C11 routing · local profiles · standard Android intents only",
            14, colorMuted, top = 8)
        runtimeStatus = textView("Loading native runtime…", 13, colorAccent, true).apply {
            background = rounded(colorPanelRaised, colorStroke, 14)
            setPadding(dp(12), dp(10), dp(12), dp(10))
        }
        addView(hero, rootContent)
        addView(runtimeStatus, rootContent, top = 8)
        deviceProfileStatus = textView("", 12, colorMuted)
        addView(deviceProfileStatus, rootContent, top = 8)
        val contract = try { ViNextBridge.nativePhantomContract().orEmpty() } catch (_: Throwable) { "" }
        addText(rootContent,
            "${try { ViNextBridge.nativeVersion() } catch (_: Throwable) { "ViNext" }}   ·   " +
                if (contract.isBlank()) "Edition contract unavailable" else "Edition ABI $contract",
            11, colorMuted, top = 8)
    }

    private fun buildAppLauncher() {
        val body = section("Launch installed apps", "Choose an app, then open it through Android's normal launcher intent.")
        selectedAppLabel = textView("No app selected · choose an installed launcher app below", 13, colorAccent, true)
        addView(selectedAppLabel, body)
        appSearch = editText("Filter installed apps")
        addView(appSearch, body, top = 12)
        appRows = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        addView(appRows, body, top = 10)
        appSearch.addTextChangedListener(object : TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) = Unit
            override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) = renderAppRows()
            override fun afterTextChanged(s: Editable?) = Unit
        })
        addText(body,
            "Package visibility is limited to launcher activities. No root, process inspection, injection, or memory access.",
            12, colorMuted, top = 10)
    }

    private fun buildVoicePanel() {
        val body = section("Voice studio", "Offline Klatt TTS → four-channel C11 mixer → world-projected binaural audio.")
        voiceText = editText("Text to speak", "Xin chào! Hello, Phantom.", multiline = true)
        addView(voiceText, body)
        addText(body, "SPEECH CHANNEL", 11, colorAccent, true, top = 14)
        val chipRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        val roleViews = ArrayList<TextView>(4)
        for (i in voiceRoles.indices) {
            val chip = textView(voiceRoles[i], 11, colorMuted, true).apply {
                gravity = Gravity.CENTER
                minHeight = targetMinHeight()
                background = rounded(colorPanelRaised, colorStroke, 12)
                setPadding(dp(7), dp(8), dp(7), dp(8))
                setOnClickListener { selectVoiceRole(i) }
                contentDescription = "Select ${voiceRoles[i]} audio channel"
            }
            roleViews.add(chip)
            val lp = LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f)
            if (i < voiceRoles.lastIndex) lp.marginEnd = dp(6)
            chipRow.addView(chip, lp)
        }
        roleButtons = roleViews
        addView(chipRow, body, top = 8)
        voiceRoleStatus = textView("Narrator channel selected", 12, colorMuted)
        addView(voiceRoleStatus, body, top = 8)

        for (role in voiceRoles.indices) {
            val initial = 100
            val row = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
            val label = textView("${voiceRoles[role]} · 100%", 12, colorText)
            addView(label, row)
            val seek = SeekBar(this).apply {
                max = 200
                progress = initial
                contentDescription = "${voiceRoles[role]} mixer gain"
                setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                    override fun onProgressChanged(seekBar: SeekBar?, progress: Int, fromUser: Boolean) {
                        voiceRoleValues[role] = progress / 100f
                        label.text = "${voiceRoles[role]} · $progress%"
                        if (runtimeReady) ViNextBridge.nativeSetMixerGain(role, progress / 100f)
                    }
                    override fun onStartTrackingTouch(seekBar: SeekBar?) = Unit
                    override fun onStopTrackingTouch(seekBar: SeekBar?) = Unit
                })
            }
            faderBars[role] = seek
            addView(seek, row)
            addView(row, body, top = if (role == 0) 8 else 2)
        }

        addSlider(body, "Pan · left ↔ right", 0, 200, 100, "center") { value ->
            currentPan = value / 100f - 1f
            "${(currentPan * 100).roundToInt()}%"
        }.also { panBar = it }
        addSlider(body, "Depth · near ↔ far", 0, 100, 31, "3.6 m") { value ->
            currentDepth = 0.5f + value * 0.095f
            "${"%.1f".format(Locale.US, currentDepth)} m"
        }.also { depthBar = it }
        voiceStatus = textView("Ready · output uses Android AudioTrack after transient navigation audio focus.", 12, colorMuted)
        addView(voiceStatus, body, top = 8)
        addButton(body, "Speak on this channel", colorAccent) { synthesizeAndPlay() }
        addText(body,
            "Off-screen dialogue is original-PCM pass-through only; this button will not resynthesize that channel.",
            11, colorMuted, top = 8)

        addText(body, "SIMULTANEOUS CHANNEL MIX", 11, colorAccent, true, top = 16)
        addText(body, "Fill any combination of text channels. A confidently matched off-screen original may be mixed unchanged.",
            11, colorMuted, top = 4)
        mixNarratorText = editText("Narrator channel text (optional)", multiline = true)
        mixThoughtText = editText("Inner-thought channel text (optional)", multiline = true)
        mixSystemText = editText("System-notification channel text (optional)", multiline = true)
        addView(mixNarratorText, body, top = 7)
        addView(mixThoughtText, body, top = 6)
        addView(mixSystemText, body, top = 6)
        voiceMixStatus = textView("No simultaneous mix queued.", 11, colorMuted)
        addView(voiceMixStatus, body, top = 7)
        addButton(body, "Mix active channels", colorBlue) { mixVoiceChannels() }
        selectVoiceRole(0)
    }

    private fun buildLanguagePanel() {
        val body = section("Language routing & dubbing", "Conformal routing is calibrated on labeled samples; translation is the bounded offline phrasebook, not general machine translation.")
        languageText = editText("Text to route, preview, or dub", "Hello, thank you.", multiline = true)
        addView(languageText, body)

        val sourceTarget = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        sourceSpinner = spinner(languageNames, 0) { refreshPhrasebook() }
        targetSpinner = spinner(languageNames, 1) { refreshPhrasebook() }
        sourceTarget.addView(sourceSpinner, LinearLayout.LayoutParams(0, targetMinHeight(), 1f).apply { marginEnd = dp(8) })
        sourceTarget.addView(targetSpinner, LinearLayout.LayoutParams(0, targetMinHeight(), 1f))
        addView(sourceTarget, body, top = 10)

        val routeButtons = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        routeButtons.addView(button("Analyze route") { analyzeLanguageRoute() }, weightParams(1f, end = 8))
        routeButtons.addView(button("Preview phrase") { previewPhrase() }, weightParams(1f))
        addView(routeButtons, body, top = 8)
        languageRouteStatus = textView("No route analyzed yet.", 12, colorMuted)
        addView(languageRouteStatus, body, top = 8)
        phrasePreviewStatus = textView("Phrase preview appears here.", 12, colorMuted)
        addView(phrasePreviewStatus, body, top = 5)

        addText(body, "PER-APP LANGUAGE LOCK", 11, colorAccent, true, top = 15)
        appPackageField = editText("Select an app above or enter its package ID")
        addView(appPackageField, body, top = 7)
        val lockButtons = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        lockButtons.addView(button("Save language lock") { saveLanguageLock() }, weightParams(1f, end = 8))
        lockButtons.addView(button("Clear lock") { clearLanguageLock() }, weightParams(1f))
        addView(lockButtons, body, top = 8)

        personaSpinner = spinner(arrayOf("Narrator", "Companion", "Coach", "Announcer"), 0) { }
        contextSpinner = spinner(arrayOf("Game", "Video", "Call"), 1) { }
        val dubOptions = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        dubOptions.addView(personaSpinner, LinearLayout.LayoutParams(0, targetMinHeight(), 1f).apply { marginEnd = dp(8) })
        dubOptions.addView(contextSpinner, LinearLayout.LayoutParams(0, targetMinHeight(), 1f))
        addView(dubOptions, body, top = 9)
        addButton(body, "Dub phrase for this app", colorBlue) { dubForSelectedApp() }
        dubStatus = textView("Unknown phrases and rejected conformal routes produce safe silence.", 12, colorMuted)
        addView(dubStatus, body, top = 8)

        addText(body, "CALIBRATION · USER-LABELED SAMPLES", 11, colorAccent, true, top = 16)
        calibrationSpinner = spinner(languageNames, 0) { }
        addView(calibrationSpinner, body, top = 7)
        val calibrateButton = button("Add this text as a labeled sample") { calibrateLanguage() }
        addView(calibrateButton, body, top = 8)
        calibrationStatus = textView("No calibration loaded.", 12, colorMuted)
        addView(calibrationStatus, body, top = 7)

        addText(body, "OFFLINE PHRASEBOOK · ${try { ViNextBridge.nativePhrasebookCount() } catch (_: Throwable) { 0 }} entries",
            11, colorAccent, true, top = 16)
        phrasebookRows = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        addView(phrasebookRows, body, top = 6)
    }

    private var artifactModule: Uri? = null
    private var artifactSignature: Uri? = null
    private var artifactDelta: Uri? = null
    private lateinit var artifactKey: EditText
    private lateinit var artifactStatus: TextView
    private var artifactBusy = false

    private fun buildArtifactVerifier() {
        val body = section("Post-quantum verifier", "Offline SLH-DSA-SHAKE-128f verification. Paste a public key you obtained from a trusted source. No code is executed or installed.")
        artifactKey = editText("Trusted public key (64 hex characters)")
        addView(artifactKey, body)
        addButton(body, "Select .vn module") { pickArtifact(REQUEST_PQ_MODULE) }
        addButton(body, "Select detached .slhsig") { pickArtifact(REQUEST_PQ_SIGNATURE) }
        addButton(body, "Verify module") { verifyArtifact(false) }
        addButton(body, "Select .vndelta") { pickArtifact(REQUEST_PQ_DELTA) }
        addButton(body, "Verify OTA signature and payload") { verifyArtifact(true) }
        artifactStatus = textView("No files selected. OTA verification does not check or patch the installed base.", 13, colorAccent)
        addView(artifactStatus, body)
    }

    @Suppress("DEPRECATION")
    private fun pickArtifact(request: Int) {
        if (artifactBusy) return
        val pick = Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
            addCategory(Intent.CATEGORY_OPENABLE)
            type = "*/*"
        }
        try { startActivityForResult(pick, request) }
        catch (_: ActivityNotFoundException) { artifactStatus.text = "No document picker available." }
    }

    @Deprecated("Uses the platform document picker without external storage permissions.")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (resultCode != RESULT_OK) return
        val uri = data?.data ?: return
        when (requestCode) {
            REQUEST_PQ_MODULE -> { artifactModule = uri; artifactStatus.text = "Module selected." }
            REQUEST_PQ_SIGNATURE -> { artifactSignature = uri; artifactStatus.text = "Signature selected." }
            REQUEST_PQ_DELTA -> { artifactDelta = uri; artifactStatus.text = "OTA delta selected." }
        }
    }

    private fun readArtifact(uri: Uri, maxBytes: Int): ByteArray {
        return contentResolver.openInputStream(uri)?.use { input ->
            val out = ByteArrayOutputStream()
            val chunk = ByteArray(8192)
            while (true) {
                val n = input.read(chunk)
                if (n < 0) break
                if (n == 0 || n > maxBytes - out.size()) throw IllegalArgumentException("Unreadable or oversized artifact")
                out.write(chunk, 0, n)
            }
            out.toByteArray()
        } ?: throw IllegalArgumentException("Cannot open selected artifact")
    }

    private fun verifyArtifact(ota: Boolean) {
        if (artifactBusy) return
        val selected = if (ota) artifactDelta else artifactModule
        val sig = artifactSignature
        val hex = artifactKey.text.toString().trim()
        if (selected == null || (!ota && sig == null) || !Regex("[0-9a-fA-F]{64}").matches(hex)) {
            artifactStatus.text = "Select the required files and paste a trusted 64-character hex key."
            return
        }
        val key = ByteArray(32) { i -> hex.substring(2 * i, 2 * i + 2).toInt(16).toByte() }
        artifactBusy = true
        artifactStatus.text = "Verifying locally…"
        backgroundExecutor.execute {
            val message = try {
                val payload = readArtifact(selected, if (ota) 16 * 1024 * 1024 else 16384)
                val envelope = if (ota) null else readArtifact(requireNotNull(sig), 4 + 32 + 17088)
                if (ViNextBridge.nativeVerifyArtifact(payload, envelope, key, ota) == 1) {
                    if (ota) "Verified publisher and OTA payload. Installed base not checked; nothing applied."
                    else "Verified module bytes against the supplied trusted key. Nothing executed."
                } else "Verification failed. Check the files and trusted key."
            } catch (_: Exception) { "Could not read the selected files within the verification limits." }
            catch (_: LinkageError) { "Native verifier unavailable." }
            runOnUiThread {
                artifactBusy = false
                if (!isDestroyed) artifactStatus.text = message
            }
        }
    }

    private fun buildMemoryPanel() {
        val body = section("HDC memory & profiles", "Notes, voice fingerprints, language locks, calibration, and per-session preferences are stored in this app's private FlashDB.")
        memoryNote = editText("A note to remember", multiline = true)
        addView(memoryNote, body)
        addButton(body, "Remember note in HDC FlashDB") {
            val note = memoryNote.text.toString().trim()
            if (note.isEmpty()) {
                toast("Enter a note first")
            } else {
                backgroundExecutor.execute {
                    val id = try { ViNextBridge.nativeRemember(note) } catch (_: Throwable) { -1 }
                    runOnUiThread {
                        if (id > 0) {
                            memoryNote.setText("")
                            toast("Saved as FlashDB record $id")
                        } else toast("FlashDB could not save this note")
                    }
                }
            }
        }
        memoryQuery = editText("Search related notes")
        addView(memoryQuery, body, top = 12)
        val memoryButtons = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        memoryButtons.addView(button("Recall by HDC similarity") { recallMemory() }, weightParams(1f, end = 8))
        memoryButtons.addView(button("Compact FlashDB") { compactMemory() }, weightParams(1f))
        addView(memoryButtons, body, top = 8)
        memoryResults = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        addView(memoryResults, body, top = 9)
        addText(body, "Speaker identity is a spectral heuristic, not authentication. Enrollment stores only a fingerprint; microphone PCM is never written to FlashDB.",
            11, colorMuted, top = 13)
        speakerIdField = editText("Speaker profile ID (letters, digits, . _ - /)")
        addView(speakerIdField, body, top = 7)
        val speakerButtons = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        speakerButtons.addView(button("Enroll · record 3 seconds") { requestMicrophone(CaptureMode.ENROLL_SPEAKER) },
            weightParams(1f, end = 8))
        speakerButtons.addView(button("Match · record 3 seconds") { requestMicrophone(CaptureMode.MATCH_SPEAKER) },
            weightParams(1f))
        addView(speakerButtons, body, top = 8)
        speakerStatus = textView("Microphone is idle; capture starts only after an explicit tap and permission.", 12, colorMuted)
        addView(speakerStatus, body, top = 8)
        lastMatchedPcmStatus = textView("No matched sample in memory.", 11, colorMuted)
        addView(lastMatchedPcmStatus, body, top = 5)
        addButton(body, "Play last matched original through off-screen channel", colorBlue) {
            val pcm = lastMatchedPcm
            if (pcm == null) toast("Capture and match a known enrolled speaker first") else playPcm(pcm, 2)
        }
        addButton(body, "Clear buffered speaker audio") { clearBufferedSpeakerAudio() }

        addText(body, "SESSION PROFILE", 11, colorAccent, true, top = 16)
        sessionIdField = editText("Session ID · app package or video key", currentSessionId)
        addView(sessionIdField, body, top = 7)
        addButton(body, "Switch session · save outgoing / restore matching profile") {
            val id = sessionIdField.text.toString().trim()
            if (id.isEmpty()) toast("Enter a session ID") else activateSession(id, updateField = false)
        }
        sessionStatus = textView("Active session: $currentSessionId", 12, colorMuted)
        addView(sessionStatus, body, top = 8)
    }

    private fun buildThermalVadPanel() {
        val body = section("Battery, thermal & VAD", "The C11 governor computes recommendations. Android does not let a normal app set CPU/GPU clocks or force device deep sleep.")
        batterySummary = textView("Battery telemetry is loading…", 13, colorAccent, true)
        addView(batterySummary, body)
        deviceTempField = editText("Device temperature estimate · °C")
        batteryTempField = editText("Battery temperature · °C (system value when available)")
        ambientTempField = editText("Ambient temperature · °C (sensor or manual)")
        sunlightField = editText("Sunlight · lux (sensor or manual)")
        addView(deviceTempField, body, top = 10)
        addView(batteryTempField, body, top = 7)
        addView(ambientTempField, body, top = 7)
        addView(sunlightField, body, top = 7)
        addButton(body, "Run 10 kHz C11 governor step", colorAccent) { updateGovernor() }
        governorOutput = textView("Enter measured estimates when a sensor value is unavailable.", 12, colorMuted)
        addView(governorOutput, body, top = 8)
        addText(body, "Battery charge/temperature use Android sticky telemetry when supplied. Ambient light/temperature use device sensors when present; all fields remain editable. The output is a software recommendation only.",
            11, colorMuted, top = 8)

        addText(body, "VOICE ACTIVITY DETECTION · 16 kHz MICROPHONE PCM", 11, colorAccent, true, top = 17)
        addSlider(body, "RMS threshold", 100, 6000, vadThreshold - 100, "420") { progress ->
            vadThreshold = 100 + progress
            vadThreshold.toString()
        }.also { vadThresholdBar = it; it.max = 5900; it.progress = vadThreshold - 100 }
        addSlider(body, "Silence window · 10 ms blocks", 10, 200, vadSilenceFrames - 10, "30 blocks") { progress ->
            vadSilenceFrames = 10 + progress
            "$vadSilenceFrames blocks · ${vadSilenceFrames * 10} ms"
        }.also { vadSilenceBar = it; it.max = 190; it.progress = vadSilenceFrames - 10 }
        addSlider(body, "Wake hangover · 10 ms blocks", 1, 50, vadWakeFrames - 1, "3 blocks") { progress ->
            vadWakeFrames = 1 + progress
            "$vadWakeFrames blocks · ${vadWakeFrames * 10} ms"
        }.also { vadWakeBar = it; it.max = 49; it.progress = vadWakeFrames - 1 }
        addButton(body, "Analyze 3 seconds of microphone audio", colorBlue) { requestMicrophone(CaptureMode.VAD) }
        vadStatus = textView("VAD is idle. Sleep/wake results are C11 state transitions only; Android hardware sleep is not invoked.",
            12, colorMuted)
        addView(vadStatus, body, top = 8)
        addText(body, "Recording is temporary and stays in memory. Android microphone permission is requested only when an enrollment or VAD action is tapped.",
            11, colorMuted, top = 8)
    }

    private fun buildSdfPanel() {
        val body = section("Live 3D SDF viewport", "A real C11 ray-marched signed-distance scene. Drag to orbit; use the controls to change depth and morph.")
        sdfImage = ImageView(this).apply {
            scaleType = ImageView.ScaleType.FIT_XY
            contentDescription = "Interactive C11 signed-distance-field 3D scene"
            background = rounded(Color.rgb(8, 14, 25), colorStroke, 16)
            minimumHeight = dp(190)
        }
        addView(sdfImage, body, top = 2, height = dp(210))
        sdfViewStatus = textView("Rendering native SDF…", 11, colorMuted)
        addView(sdfViewStatus, body, top = 7)
        sdfImage.setOnTouchListener { _, event ->
            when (event.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    sdfTouchX = event.x
                    sdfTouchY = event.y
                    routeTouch(1, event.x, event.y)
                    true
                }
                MotionEvent.ACTION_MOVE -> {
                    routeTouch(0, event.x, event.y)
                    val dx = event.x - sdfTouchX
                    val dy = event.y - sdfTouchY
                    sdfTouchX = event.x
                    sdfTouchY = event.y
                    sdfYaw += dx * 0.009f
                    sdfPitch = (sdfPitch + dy * 0.008f).coerceIn(-1.35f, 1.35f)
                    renderSdfSoon()
                    true
                }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                    routeTouch(2, event.x, event.y)
                    true
                }
                else -> true
            }
        }
        addSlider(body, "Camera distance", 0, 100, 34, "3.6") { progress ->
            sdfDistance = 1.6f + progress * 0.055f
            renderSdfSoon()
            "${"%.1f".format(Locale.US, sdfDistance)}"
        }.also { sdfDistanceBar = it; it.max = 100; it.progress = ((sdfDistance - 1.6f) / 0.055f).roundToInt() }
        addSlider(body, "Scene morph", 0, 100, 68, "0.35") { progress ->
            sdfMorph = -0.8f + progress * 0.016f
            renderSdfSoon()
            "${"%.2f".format(Locale.US, sdfMorph)}"
        }.also { sdfMorphBar = it; it.max = 100; it.progress = ((sdfMorph + 0.8f) / 0.016f).roundToInt() }
    }

    private fun section(title: String, caption: String): LinearLayout {
        val card = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            background = rounded(colorPanel, colorStroke, 20)
            setPadding(dp(16), dp(16), dp(16), dp(16))
        }
        addText(card, title, 19, colorText, true)
        addText(card, caption, 12, colorMuted, top = 5)
        val body = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
        }
        val bodyParams = LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT,
            LinearLayout.LayoutParams.WRAP_CONTENT).apply { topMargin = dp(14) }
        card.addView(body, bodyParams)
        val params = LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT,
            LinearLayout.LayoutParams.WRAP_CONTENT).apply { bottomMargin = dp(12) }
        rootContent.addView(card, params)
        return body
    }

    private fun rounded(fill: Int, stroke: Int, radiusDp: Int): GradientDrawable = GradientDrawable().apply {
        shape = GradientDrawable.RECTANGLE
        cornerRadius = dp(radiusDp).toFloat()
        setColor(fill)
        setStroke(dp(1), stroke)
    }

    private fun textView(value: String, size: Int, color: Int, bold: Boolean = false): TextView = TextView(this).apply {
        text = value
        textSize = size.toFloat()
        setTextColor(color)
        if (bold) typeface = Typeface.DEFAULT_BOLD
        setLineSpacing(dp(2).toFloat(), 1.0f)
    }

    private fun addText(container: LinearLayout, value: String, size: Int, color: Int,
                        bold: Boolean = false, top: Int = 0) {
        addView(textView(value, size, color, bold), container, top = top)
    }

    private fun addView(view: View, container: LinearLayout, top: Int = 0,
                        height: Int = LinearLayout.LayoutParams.WRAP_CONTENT) {
        val params = LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, height)
        if (top > 0) params.topMargin = dp(top)
        container.addView(view, params)
    }

    private fun editText(hint: String, initial: String = "", multiline: Boolean = false): EditText = EditText(this).apply {
        this.hint = hint
        setText(initial)
        setTextColor(colorText)
        setHintTextColor(colorMuted)
        textSize = 14f
        setPadding(dp(13), dp(10), dp(13), dp(10))
        background = rounded(colorPanelRaised, colorStroke, 13)
        minHeight = targetMinHeight()
        if (multiline) {
            minLines = 2
            maxLines = 5
            gravity = Gravity.TOP or Gravity.START
            inputType = android.text.InputType.TYPE_CLASS_TEXT or android.text.InputType.TYPE_TEXT_FLAG_MULTI_LINE or
                android.text.InputType.TYPE_TEXT_FLAG_CAP_SENTENCES
        } else {
            setSingleLine(true)
            inputType = android.text.InputType.TYPE_CLASS_TEXT
        }
    }

    private fun button(label: String, fill: Int = colorPanelRaised, onClick: () -> Unit): Button = Button(this).apply {
        text = label
        isAllCaps = false
        textSize = 13f
        setTextColor(if (fill == colorAccent) colorBackground else colorText)
        background = rounded(fill, if (fill == colorAccent) colorAccent else colorStroke, 13)
        minHeight = targetMinHeight()
        setPadding(dp(10), dp(7), dp(10), dp(7))
        setOnClickListener { onClick() }
    }

    private fun addButton(container: LinearLayout, label: String, fill: Int = colorPanelRaised,
                          onClick: () -> Unit) {
        addView(button(label, fill, onClick), container, top = 8)
    }

    private fun weightParams(weight: Float, end: Int = 0): LinearLayout.LayoutParams =
        LinearLayout.LayoutParams(0, targetMinHeight(), weight).apply { if (end > 0) marginEnd = dp(end) }

    private fun spinner(items: Array<String>, initial: Int, onSelect: (Int) -> Unit): Spinner {
        val result = Spinner(this).apply {
            background = rounded(colorPanelRaised, colorStroke, 12)
            minimumHeight = targetMinHeight()
            adapter = ArrayAdapter(this@PhantomLauncherActivity,
                android.R.layout.simple_spinner_item, items).also {
                it.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item)
            }
            setSelection(initial)
        }
        result.onItemSelectedListener = object : android.widget.AdapterView.OnItemSelectedListener {
            override fun onItemSelected(parent: android.widget.AdapterView<*>?, view: View?, position: Int, id: Long) {
                onSelect(position)
            }
            override fun onNothingSelected(parent: android.widget.AdapterView<*>?) = Unit
        }
        return result
    }

    private fun addSlider(container: LinearLayout, label: String, minValue: Int, maxValue: Int,
                          initialValue: Int, initialDisplay: String,
                          display: (Int) -> String): SeekBar {
        val wrapper = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        val labelView = textView("$label · $initialDisplay", 12, colorText)
        addView(labelView, wrapper)
        val seek = SeekBar(this).apply {
            max = maxValue - minValue
            progress = (initialValue - minValue).coerceIn(0, max)
            contentDescription = label
            setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                override fun onProgressChanged(bar: SeekBar?, progress: Int, fromUser: Boolean) {
                    val value = minValue + progress
                    labelView.text = "$label · ${display(value)}"
                }
                override fun onStartTrackingTouch(bar: SeekBar?) = Unit
                override fun onStopTrackingTouch(bar: SeekBar?) = Unit
            })
        }
        addView(seek, wrapper)
        addView(wrapper, container, top = 9)
        return seek
    }

    private fun targetMinHeight(): Int = max(dp(48), minimumTargetPixels)
    private fun dp(value: Int): Int = (value * resources.displayMetrics.density).roundToInt()

    private fun selectVoiceRole(role: Int) {
        if (role !in voiceRoles.indices) return
        selectedRole = role
        if (::roleButtons.isInitialized) {
            roleButtons.forEachIndexed { index, view ->
                val selected = index == role
                view.setTextColor(if (selected) colorBackground else colorMuted)
                view.background = rounded(if (selected) colorAccent else colorPanelRaised,
                    if (selected) colorAccent else colorStroke, 12)
            }
        }
        if (::voiceRoleStatus.isInitialized) {
            voiceRoleStatus.text = when (role) {
                1 -> "Inner thought · C11 channel adds its configured light reverb."
                2 -> "Off-screen original · accepts only a confident HDC match and never synthesizes."
                3 -> "System channel · separate notification-voice fader."
                else -> "Narrator channel · local Klatt synthesis."
            }
        }
    }

    private fun refreshInstalledApps() {
        if (!::appRows.isInitialized) return
        val apps = queryLaunchableApps()
        renderAppRows(apps)
    }

    @Suppress("DEPRECATION")
    private fun queryLaunchableApps(): List<LaunchApp> {
        val launchIntent = Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER)
        val results: List<ResolveInfo> = try { packageManager.queryIntentActivities(launchIntent, 0) }
            catch (_: Throwable) { emptyList() }
        val seen = HashSet<String>()
        return results.mapNotNull { info ->
            val appInfo: ApplicationInfo = info.activityInfo?.applicationInfo ?: return@mapNotNull null
            val packageName = appInfo.packageName ?: return@mapNotNull null
            if (packageName == applicationContext.packageName || !seen.add(packageName)) return@mapNotNull null
            try {
                LaunchApp(info.loadLabel(packageManager)?.toString() ?: packageName,
                    packageName, info.loadIcon(packageManager))
            } catch (_: Throwable) { null }
        }.sortedBy { it.label.lowercase() }
    }

    private fun renderAppRows(apps: List<LaunchApp> = queryLaunchableApps()) {
        if (!::appRows.isInitialized) return
        appRows.removeAllViews()
        val query = if (::appSearch.isInitialized) appSearch.text.toString().trim().lowercase() else ""
        val filtered = apps.filter { query.isEmpty() || it.label.lowercase().contains(query) ||
            it.packageName.lowercase().contains(query) }
        if (filtered.isEmpty()) {
            addText(appRows, if (query.isEmpty()) "No launchable apps are visible to this launcher." else "No matching installed app.",
                12, colorMuted)
            return
        }
        for (app in filtered) {
            val row = LinearLayout(this).apply {
                orientation = LinearLayout.HORIZONTAL
                gravity = Gravity.CENTER_VERTICAL
                background = rounded(colorPanelRaised, colorStroke, 14)
                setPadding(dp(10), dp(8), dp(8), dp(8))
            }
            val icon = ImageView(this).apply {
                setImageDrawable(app.icon)
                contentDescription = "${app.label} icon"
            }
            row.addView(icon, LinearLayout.LayoutParams(dp(38), dp(38)).apply { marginEnd = dp(10) })
            val details = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
            addText(details, app.label, 13, colorText, true)
            addText(details, app.packageName, 10, colorMuted, top = 2)
            row.addView(details, LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f))
            row.addView(button("Open", colorAccent) {
                selectApp(app)
                launchExternalPackage(app.packageName)
            },
                LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, targetMinHeight()).apply { marginStart = dp(6) })
            row.setOnClickListener { selectApp(app) }
            row.contentDescription = "Select ${app.label}, package ${app.packageName}; Open uses Android launcher intent"
            addView(row, appRows, top = 7)
        }
    }

    private fun selectApp(app: LaunchApp) {
        selectedPackage = app.packageName
        selectedAppLabel.text = "Selected · ${app.label}"
        appPackageField.setText(app.packageName)
        sessionIdField.setText(app.packageName)
        activateSession(app.packageName, updateField = false)
        refreshLanguageLock()
    }

    /** Launch an external package using the standard Android launcher intent only. */
    fun launchExternalPackage(packageName: String): Boolean {
        if (packageName.isBlank()) return false
        val intent: Intent = packageManager.getLaunchIntentForPackage(packageName) ?: run {
            toast("Android did not provide a launcher intent for $packageName")
            return false
        }
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        return try {
            startActivity(intent)
            true
        } catch (_: ActivityNotFoundException) {
            toast("Android could not open $packageName")
            false
        } catch (_: SecurityException) {
            toast("Android denied the launch intent")
            false
        }
    }

    private fun analyzeLanguageRoute() {
        val text = languageText.text.toString()
        if (!runtimeReady || text.isBlank()) { toast("Enter text and make sure the C11 runtime is ready"); return }
        // v9.0 OMNI-BRIDGE: a NUM-3 / SOMA-PULSE wire pasted from the clipboard
        // decodes locally through the C11 codec (0 LLM tokens) instead of going
        // through language routing; non-wire text falls through unchanged.
        val wire = try { ViNextBridge.nativeDecodeClipboard(text) } catch (_: Throwable) { null }
        if (wire != null) {
            languageRouteStatus.text = "Wire decoded · $wire"
            return
        }
        backgroundExecutor.execute {
            val route = try { ViNextBridge.nativeLanguageRoute(text) } catch (_: Throwable) { null }
            runOnUiThread {
                if (route == null || route.size < 7) {
                    languageRouteStatus.text = "Route unavailable · check the text and native runtime."
                    return@runOnUiThread
                }
                val lang = languageNames.getOrNull(route[0])?.substringBefore(" · ") ?: "Unknown"
                val confidence = route[1] / 1_000_000f
                val pValue = route[5] / 1_000_000f
                val accepted = route[4] == 1
                languageRouteStatus.text = "$lang · score ${"%.2f".format(Locale.US, confidence)} · conformal p=${"%.2f".format(Locale.US, pValue)} · set ${route[6]} · " +
                    if (accepted) "accepted" else "not uniquely calibrated · fail-closed"
            }
        }
    }

    private fun previewPhrase() {
        if (!runtimeReady) { toast("C11 runtime is unavailable"); return }
        val response = try {
            ViNextBridge.nativeTranslatePhrase(languageText.text.toString(),
                sourceSpinner.selectedItemPosition, targetSpinner.selectedItemPosition)
        } catch (_: Throwable) { null }
        val parts = response?.split('\t', limit = 2)
        phrasePreviewStatus.text = when (parts?.getOrNull(0)) {
            "OK" -> "Phrasebook match · ${parts.getOrNull(1).orEmpty()}"
            "SAFE_SILENCE" -> "Safe silence · this exact phrase is not in the local phrasebook."
            else -> "Phrase preview failed."
        }
    }

    private fun refreshPhrasebook() {
        if (!::phrasebookRows.isInitialized || !::sourceSpinner.isInitialized || !::targetSpinner.isInitialized) return
        val raw = try { ViNextBridge.nativePhrasebookEntries(sourceSpinner.selectedItemPosition,
            targetSpinner.selectedItemPosition).orEmpty() } catch (_: Throwable) { "" }
        phrasebookRows.removeAllViews()
        raw.lineSequence().filter { it.isNotBlank() }.forEach { line ->
            val pair = line.split('\t', limit = 2)
            if (pair.size != 2) return@forEach
            val item = textView("${pair[0]}   →   ${pair[1]}", 12, colorText).apply {
                background = rounded(colorPanelRaised, colorStroke, 10)
                setPadding(dp(10), dp(9), dp(10), dp(9))
                isClickable = true
                setOnClickListener {
                    languageText.setText(pair[0])
                    phrasePreviewStatus.text = "Selected local phrase · ${pair[0]} → ${pair[1]}"
                }
            }
            addView(item, phrasebookRows, top = 5)
        }
    }

    private fun calibrateLanguage() {
        if (!runtimeReady) { toast("C11 runtime is unavailable"); return }
        val text = languageText.text.toString()
        if (text.isBlank()) { toast("Enter a clear sample in the selected language"); return }
        val truth = calibrationSpinner.selectedItemPosition
        backgroundExecutor.execute {
            val rc = try { ViNextBridge.nativeCalibrateLanguage(text, truth) } catch (_: Throwable) { -1 }
            runOnUiThread {
                calibrationStatus.text = if (rc == 0)
                    "Labeled ${languageNames[truth]} sample added and persisted in FlashDB."
                else "Calibration failed · check sample length and private storage."
                updateCalibrationStatus()
            }
        }
    }

    private fun updateCalibrationStatus() {
        if (!::calibrationStatus.isInitialized || !runtimeReady) return
        val counts = try { ViNextBridge.nativeLanguageCalibrationStatus() } catch (_: Throwable) { null }
        calibrationStatus.text = if (counts == null || counts.size < languageNames.size) {
            "Calibration data unavailable."
        } else {
            languageNames.indices.joinToString("   ·   ") { i ->
                "${languageNames[i].substringAfter("· ")} ${counts[i]}/32"
            }
        }
    }

    private fun saveLanguageLock() {
        val appId = appPackageField.text.toString().trim()
        if (appId.isEmpty()) { toast("Select an installed app or enter its package ID"); return }
        val rc = try { ViNextBridge.nativeSetLanguageLock(appId,
            sourceSpinner.selectedItemPosition, targetSpinner.selectedItemPosition) } catch (_: Throwable) { -1 }
        dubStatus.text = if (rc == 0) "Saved explicit ${languageNames[sourceSpinner.selectedItemPosition]} → " +
            "${languageNames[targetSpinner.selectedItemPosition]} lock for $appId in FlashDB."
        else "Could not save the language lock (package IDs are limited to 95 safe characters)."
    }

    private fun clearLanguageLock() {
        val appId = appPackageField.text.toString().trim()
        if (appId.isEmpty()) { toast("Enter an app package ID first"); return }
        val rc = try { ViNextBridge.nativeClearLanguageLock(appId) } catch (_: Throwable) { -1 }
        dubStatus.text = if (rc == 0) "Cleared the explicit lock for $appId."
            else "No saved lock was found for $appId."
    }

    private fun refreshLanguageLock() {
        if (!::appPackageField.isInitialized || !::dubStatus.isInitialized) return
        val appId = appPackageField.text.toString().trim()
        if (appId.isEmpty()) return
        backgroundExecutor.execute {
            val lock = try { ViNextBridge.nativeGetLanguageLock(appId) } catch (_: Throwable) { null }
            runOnUiThread {
                if (lock != null && lock.size >= 2) {
                    dubStatus.text = "Saved lock · ${languageNames.getOrNull(lock[0]) ?: "?"} → " +
                        "${languageNames.getOrNull(lock[1]) ?: "?"} for $appId."
                } else {
                    dubStatus.text = "No explicit lock for $appId · calibrated routing must be a singleton before auto-dubbing."
                }
            }
        }
    }

    private fun dubForSelectedApp() {
        if (!runtimeReady) { toast("C11 runtime is unavailable"); return }
        val appId = appPackageField.text.toString().trim()
        val text = languageText.text.toString()
        if (appId.isEmpty() || text.isBlank()) { toast("Select an app and enter a phrase"); return }
        val role = selectedRole
        if (role == 2) { dubStatus.text = "Off-screen original cannot synthesize; choose Narrator, Thought, or System."; return }
        dubStatus.text = "Running calibrated C11 phrase route…"
        backgroundExecutor.execute {
            val pcm = try { ViNextBridge.nativeDubForApp(appId, text,
                personaSpinner.selectedItemPosition, contextSpinner.selectedItemPosition,
                role, currentPan, currentDepth) } catch (_: Throwable) { null }
            val report = try { ViNextBridge.nativeLastDubReport().orEmpty() } catch (_: Throwable) { "" }
            runOnUiThread {
                dubStatus.text = report.ifBlank { "Native dubbing returned no report." }
                if (pcm != null && pcm.isNotEmpty()) playPcm(pcm, 2)
            }
        }
    }

    private fun synthesizeAndPlay() {
        if (!runtimeReady) { toast("C11 runtime is unavailable"); return }
        if (selectedRole == 2) {
            voiceStatus.text = "Off-screen original is pass-through only; enroll and match PCM below."
            return
        }
        val text = voiceText.text.toString()
        if (text.isBlank()) { toast("Enter text to speak"); return }
        voiceStatus.text = "Synthesizing offline Klatt speech through the C11 mixer…"
        val role = selectedRole
        val pan = currentPan
        val depth = currentDepth
        backgroundExecutor.execute {
            val pcm = try { ViNextBridge.nativeSynthesizeVoice(text, role, 138f, 1.0f,
                pan, depth) } catch (_: Throwable) { null }
            runOnUiThread {
                if (pcm == null || pcm.isEmpty()) {
                    voiceStatus.text = "Synthesis failed or exceeded the native PCM bound."
                } else {
                    voiceStatus.text = "Playing ${pcm.size / 2} stereo frames at 16 kHz via AudioTrack."
                    playPcm(pcm, 2)
                }
            }
        }
    }

    private fun mixVoiceChannels() {
        if (!runtimeReady) { voiceMixStatus.text = "C11 runtime is unavailable."; return }
        val narrator = mixNarratorText.text.toString().trim()
        val thought = mixThoughtText.text.toString().trim()
        val system = mixSystemText.text.toString().trim()
        val offscreen = lastOffscreenInput?.copyOf()
        if (narrator.isEmpty() && thought.isEmpty() && system.isEmpty() && offscreen == null) {
            voiceMixStatus.text = "Add text to a channel or first match an enrolled off-screen speaker."
            return
        }
        val pan = currentPan
        val depth = currentDepth
        voiceMixStatus.text = "Mixing active voice roles through the four-channel C11 mixer…"
        backgroundExecutor.execute {
            val pcm = try {
                ViNextBridge.nativeMixVoiceChannels(narrator, thought, offscreen, system, pan, depth)
            } catch (_: Throwable) { null }
            runOnUiThread {
                if (pcm == null || pcm.isEmpty()) {
                    voiceMixStatus.text = "Mix failed or exceeded the native bound; unknown off-screen speakers fail closed."
                } else {
                    voiceMixStatus.text = "Mixed ${pcm.size / 2} binaural frames at 16 kHz."
                    playPcm(pcm, 2)
                }
            }
        }
    }

    /** Request transient navigation guidance focus so other audio can duck. */
    fun requestNavDuckFocus(): Boolean {
        val manager = audioManager ?: return false
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val request = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK)
                .setAudioAttributes(
                    AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_ASSISTANCE_NAVIGATION_GUIDANCE)
                        .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
                        .build()
                )
                .setWillPauseWhenDucked(false)
                .build()
            focusRequest = request
            manager.requestAudioFocus(request) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED
        } else {
            @Suppress("DEPRECATION")
            manager.requestAudioFocus(null, AudioManager.STREAM_MUSIC,
                AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED
        }
    }

    private fun abandonNavDuckFocus() {
        val manager = audioManager ?: return
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            focusRequest?.let { request ->
                try { manager.abandonAudioFocusRequest(request) } catch (_: Throwable) { }
            }
            focusRequest = null
        } else {
            @Suppress("DEPRECATION")
            manager.abandonAudioFocus(null)
        }
    }

    private fun playPcm(pcm: ShortArray, channels: Int) {
        if (pcm.isEmpty() || (channels != 1 && channels != 2)) return
        stopPlayback(abandonFocus = false)
        if (!requestNavDuckFocus()) {
            abandonNavDuckFocus()
            voiceStatus.text = "Audio focus was denied; playback was not started."
            return
        }
        val playbackId = playbackGeneration
        val channelMask = if (channels == 2) AudioFormat.CHANNEL_OUT_STEREO else AudioFormat.CHANNEL_OUT_MONO
        val minBuffer = AudioTrack.getMinBufferSize(16000, channelMask, AudioFormat.ENCODING_PCM_16BIT)
        if (minBuffer <= 0) {
            abandonNavDuckFocus()
            voiceStatus.text = "This device could not allocate a 16 kHz PCM AudioTrack."
            return
        }
        val track = try {
            AudioTrack.Builder()
                .setAudioAttributes(
                    AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_ASSISTANCE_NAVIGATION_GUIDANCE)
                        .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
                        .build()
                )
                .setAudioFormat(
                    AudioFormat.Builder()
                        .setSampleRate(16000)
                        .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                        .setChannelMask(channelMask)
                        .build()
                )
                .setBufferSizeInBytes(max(minBuffer, 8192))
                .setTransferMode(AudioTrack.MODE_STREAM)
                .build()
        } catch (_: Throwable) {
            abandonNavDuckFocus()
            voiceStatus.text = "Android AudioTrack could not be created."
            return
        }
        if (track.state != AudioTrack.STATE_INITIALIZED) {
            track.release()
            abandonNavDuckFocus()
            voiceStatus.text = "Android AudioTrack did not initialize."
            return
        }
        activeTrack = track
        val thread = Thread({
            var offset = 0
            try {
                track.play()
                while (offset < pcm.size && !Thread.currentThread().isInterrupted) {
                    val count = min(4096, pcm.size - offset)
                    val written = track.write(pcm, offset, count, AudioTrack.WRITE_BLOCKING)
                    if (written <= 0) break
                    offset += written
                }
                val totalFrames = pcm.size / channels
                while (!Thread.currentThread().isInterrupted && track.playbackHeadPosition < totalFrames) {
                    Thread.sleep(20)
                }
            } catch (_: InterruptedException) {
                Thread.currentThread().interrupt()
            } catch (_: Throwable) {
                // Device audio route changes can terminate an active AudioTrack.
            } finally {
                try { if (track.playState == AudioTrack.PLAYSTATE_PLAYING) track.stop() } catch (_: Throwable) { }
                try { track.release() } catch (_: Throwable) { }
                if (activeTrack === track) activeTrack = null
                if (playbackThread === Thread.currentThread()) playbackThread = null
                if (playbackId == playbackGeneration) {
                    abandonNavDuckFocus()
                    runOnUiThread {
                        if (!isFinishing) voiceStatus.text = "Playback finished · PCM stayed on device."
                    }
                }
            }
        }, "vinext-audiotrack")
        playbackThread = thread
        thread.start()
    }

    private fun stopPlayback(abandonFocus: Boolean = true) {
        playbackGeneration++
        playbackThread?.interrupt()
        val track = activeTrack
        if (track != null) {
            try { track.pause() } catch (_: Throwable) { }
            try { track.flush() } catch (_: Throwable) { }
        }
        if (abandonFocus) abandonNavDuckFocus()
    }

    private fun recallMemory() {
        if (!runtimeReady) { toast("C11 runtime is unavailable"); return }
        val query = memoryQuery.text.toString().trim()
        if (query.isEmpty()) { toast("Enter a search query"); return }
        backgroundExecutor.execute {
            val result = try { ViNextBridge.nativeRecall(query).orEmpty() } catch (_: Throwable) { "" }
            runOnUiThread {
                memoryResults.removeAllViews()
                val records = result.lineSequence().filter { it.isNotBlank() }.toList()
                if (records.isEmpty()) {
                    addText(memoryResults, "No related notes found.", 12, colorMuted)
                } else {
                    for (line in records) {
                        val fields = line.split('\t', limit = 4)
                        if (fields.size < 4) continue
                        val id = fields[0].toIntOrNull() ?: continue
                        val item = LinearLayout(this).apply {
                            orientation = LinearLayout.HORIZONTAL
                            gravity = Gravity.CENTER_VERTICAL
                            background = rounded(colorPanelRaised, colorStroke, 12)
                            setPadding(dp(10), dp(8), dp(8), dp(8))
                        }
                        val info = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
                        addText(info, "#${fields[0]} · ${fields[2]} similarity", 11, colorAccent, true)
                        addText(info, fields[3], 12, colorText, top = 3)
                        item.addView(info, LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f))
                        item.addView(button("Forget") {
                            backgroundExecutor.execute {
                                val rc = try { ViNextBridge.nativeForgetMemory(id) } catch (_: Throwable) { -1 }
                                runOnUiThread { toast(if (rc == 0) "FlashDB record forgotten" else "Could not forget that record") }
                            }
                        }, LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, targetMinHeight()))
                        addView(item, memoryResults, top = 6)
                    }
                }
            }
        }
    }

    private fun compactMemory() {
        if (!runtimeReady) { toast("C11 runtime is unavailable"); return }
        backgroundExecutor.execute {
            val rc = try { ViNextBridge.nativeCompactMemory() } catch (_: Throwable) { -1 }
            runOnUiThread { toast(if (rc == 0) "HDC FlashDB compacted" else "FlashDB compaction failed") }
        }
    }

    private fun serializedProfile(): String {
        val gains = faderBars.indices.joinToString(";") { i -> "g$i=${faderBars[i]?.progress ?: 100}" }
        val pan = panBar.progress
        val depth = depthBar.progress
        return "v1;$gains;pan=$pan;depth=$depth;src=${sourceSpinner.selectedItemPosition};" +
            "dst=${targetSpinner.selectedItemPosition};role=$selectedRole;" +
            "persona=${personaSpinner.selectedItemPosition};context=${contextSpinner.selectedItemPosition}"
    }

    private fun activateSession(id: String, updateField: Boolean) {
        if (!runtimeReady) { sessionStatus.text = "Native session store unavailable."; return }
        if (id.length !in 1..95 || id.any { !(it.isLetterOrDigit() || it in "._-/") }) {
            sessionStatus.text = "Session ID must use 1–95 letters, digits, dot, underscore, hyphen, or slash."
            return
        }
        val outgoing = serializedProfile()
        backgroundExecutor.execute {
            val response = try { ViNextBridge.nativeSessionActivate(id, outgoing) } catch (_: Throwable) { null }
            runOnUiThread {
                if (response == null) {
                    sessionStatus.text = "Could not switch to session $id."
                    return@runOnUiThread
                }
                val split = response.split('\n', limit = 2)
                val reset = split.firstOrNull() == "1"
                val restored = split.getOrNull(1).orEmpty()
                currentSessionId = id
                if (updateField) sessionIdField.setText(id)
                if (!reset && restored.isNotBlank()) applySessionProfile(restored)
                sessionStatus.text = if (reset) "Active session: $id · first visit, clean context"
                    else "Active session: $id · saved profile restored"
            }
        }
    }

    private fun applySessionProfile(profile: String) {
        val values = profile.split(';').drop(1).mapNotNull { token ->
            val index = token.indexOf('=')
            if (index <= 0) null else token.substring(0, index) to token.substring(index + 1)
        }.toMap()
        for (i in faderBars.indices) values["g$i"]?.toIntOrNull()?.let { value ->
            faderBars[i]?.progress = value.coerceIn(0, 200)
        }
        values["pan"]?.toIntOrNull()?.let { panBar.progress = it.coerceIn(0, 200) }
        values["depth"]?.toIntOrNull()?.let { depthBar.progress = it.coerceIn(0, 100) }
        values["src"]?.toIntOrNull()?.let { sourceSpinner.setSelection(it.coerceIn(0, languageNames.lastIndex)) }
        values["dst"]?.toIntOrNull()?.let { targetSpinner.setSelection(it.coerceIn(0, languageNames.lastIndex)) }
        values["role"]?.toIntOrNull()?.let { selectVoiceRole(it.coerceIn(0, voiceRoles.lastIndex)) }
        values["persona"]?.toIntOrNull()?.let { personaSpinner.setSelection(it.coerceIn(0, 3)) }
        values["context"]?.toIntOrNull()?.let { contextSpinner.setSelection(it.coerceIn(0, 2)) }
    }

    private fun refreshBatterySummary() {
        if (!::batterySummary.isInitialized) return
        val charge = batteryPercent?.let { "${it.roundToInt()}%" } ?: "unknown charge"
        val temp = batteryTemperatureC?.let { " · battery ${"%.1f".format(Locale.US, it)}°C" } ?: " · battery temperature unavailable"
        batterySummary.text = "Android telemetry · $charge$temp"
    }

    private fun updateGovernor() {
        if (!runtimeReady) { toast("C11 runtime is unavailable"); return }
        val deviceTemp = deviceTempField.text.toString().toFloatOrNull()
        val batteryTemp = batteryTempField.text.toString().toFloatOrNull()
        val ambient = ambientTempField.text.toString().toFloatOrNull()
        val sunlight = sunlightField.text.toString().toFloatOrNull()
        val battery = batteryPercent
        if (deviceTemp == null || batteryTemp == null || ambient == null || sunlight == null || battery == null) {
            governorOutput.text = "Enter device, battery, ambient temperature, and lux estimates; battery charge must be available."
            return
        }
        governorOutput.text = "Evaluating C11 thermal/battery PID…"
        backgroundExecutor.execute {
            val result = try { ViNextBridge.nativeGovernorUpdate(deviceTemp, batteryTemp,
                ambient, sunlight, battery, 10000) } catch (_: Throwable) { null }
            runOnUiThread {
                if (result == null || result.size < 4) {
                    governorOutput.text = "Governor update failed."
                } else {
                    val clock = result[0] / 1_000_000f
                    val fps = result[1] / 1000f
                    val sharpen = result[2] / 1_000_000f
                    governorOutput.text = "Recommendation · clock multiplier ${"%.2f".format(Locale.US, clock)} · " +
                        "FPS cap ${"%.1f".format(Locale.US, fps)} · sharpening ${"%.2f".format(Locale.US, sharpen)} · " +
                        if (result[3] != 0) "thermal/battery throttle advised" else "no throttle advised"
                }
            }
        }
    }

    private fun requestMicrophone(mode: CaptureMode) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M &&
            checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            pendingCapture = mode
            requestPermissions(arrayOf(Manifest.permission.RECORD_AUDIO), REQUEST_RECORD_AUDIO)
            return
        }
        captureMicrophone(mode)
    }

    @Deprecated("Permission callback retained for minSdk 24")
    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>,
                                            grantResults: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode != REQUEST_RECORD_AUDIO) return
        val mode = pendingCapture
        pendingCapture = null
        if (mode == null) return
        if (grantResults.isNotEmpty() && grantResults[0] == PackageManager.PERMISSION_GRANTED) captureMicrophone(mode)
        else {
            speakerStatus.text = "Microphone permission denied; no audio was captured."
            vadStatus.text = "Microphone permission denied; no VAD input was captured."
        }
    }

    private fun captureMicrophone(mode: CaptureMode) {
        if (!captureActive.compareAndSet(false, true)) { toast("Microphone capture is already active"); return }
        captureCancelled.set(false)
        if (mode == CaptureMode.VAD) vadStatus.text = "Recording a short in-memory VAD sample…"
        else speakerStatus.text = "Recording a short in-memory speaker sample…"
        captureExecutor.execute {
            var recorder: AudioRecord? = null
            var failure: String? = null
            val targetSamples = 16000 * 3
            val output = ShortArray(targetSamples)
            var used = 0
            try {
                val minBuffer = AudioRecord.getMinBufferSize(16000, AudioFormat.CHANNEL_IN_MONO,
                    AudioFormat.ENCODING_PCM_16BIT)
                if (minBuffer <= 0) throw IllegalStateException("16 kHz microphone format unavailable")
                val local = AudioRecord(MediaRecorder.AudioSource.MIC, 16000,
                    AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT,
                    max(minBuffer, 6400))
                recorder = local
                activeRecorder = local
                if (local.state != AudioRecord.STATE_INITIALIZED) throw IllegalStateException("AudioRecord did not initialize")
                local.startRecording()
                val block = ShortArray(320)
                val deadline = SystemClock.elapsedRealtime() + 4500L
                while (used < targetSamples && !captureCancelled.get() &&
                    SystemClock.elapsedRealtime() < deadline) {
                    val count = local.read(block, 0, min(block.size, targetSamples - used), AudioRecord.READ_BLOCKING)
                    if (count < 0) throw IllegalStateException("AudioRecord read failed ($count)")
                    if (count > 0) {
                        System.arraycopy(block, 0, output, used, count)
                        used += count
                    }
                }
                if (captureCancelled.get()) throw InterruptedException("capture cancelled")
                if (used < 256) throw IllegalStateException("microphone returned too little audio")
            } catch (interrupted: InterruptedException) {
                failure = "Microphone capture was cancelled."
            } catch (error: Throwable) {
                failure = error.message ?: "Microphone capture failed."
            } finally {
                try { if (recorder?.recordingState == AudioRecord.RECORDSTATE_RECORDING) recorder.stop() } catch (_: Throwable) { }
                try { recorder?.release() } catch (_: Throwable) { }
                activeRecorder = null
                captureActive.set(false)
            }
            val pcm = output.copyOf(used)
            runOnUiThread {
                if (failure != null) {
                    if (mode == CaptureMode.VAD) vadStatus.text = failure else speakerStatus.text = failure
                    return@runOnUiThread
                }
                when (mode) {
                    CaptureMode.VAD -> processVadCapture(pcm)
                    CaptureMode.ENROLL_SPEAKER -> enrollSpeakerCapture(pcm)
                    CaptureMode.MATCH_SPEAKER -> matchSpeakerCapture(pcm)
                }
            }
        }
    }

    private fun processVadCapture(pcm: ShortArray) {
        if (!runtimeReady) { vadStatus.text = "C11 runtime is unavailable."; return }
        val threshold = vadThreshold
        val silence = vadSilenceFrames
        val wake = vadWakeFrames
        vadStatus.text = "Running ph_audio_vad_process over ${pcm.size / 160} real 10 ms microphone frames…"
        backgroundExecutor.execute {
            var rc = try { ViNextBridge.nativeVadReset(threshold, silence, wake) } catch (_: Throwable) { -1 }
            var report: IntArray? = null
            var start = 0
            while (rc == 0 && start < pcm.size) {
                val end = min(start + 160, pcm.size)
                report = try { ViNextBridge.nativeVadProcess(pcm.copyOfRange(start, end)) } catch (_: Throwable) { null }
                if (report == null) { rc = -1; break }
                start = end
            }
            runOnUiThread {
                if (rc != 0 || report == null || report.size < 6) {
                    vadStatus.text = "C11 VAD analysis failed."
                } else {
                    vadStatus.text = "C11 state · ${if (report[1] != 0) "sleep requested" else "awake"} · " +
                        "sleep transitions ${report[4]} · wake transitions ${report[5]} · " +
                        "threshold $threshold RMS. No Android hardware sleep was invoked."
                }
            }
        }
    }

    private fun enrollSpeakerCapture(pcm: ShortArray) {
        if (!runtimeReady) { speakerStatus.text = "C11 runtime is unavailable."; return }
        val identity = speakerIdField.text.toString().trim()
        if (identity.isEmpty()) { speakerStatus.text = "Enter a speaker profile ID before enrollment."; return }
        speakerStatus.text = "Computing 32-band HDC fingerprint…"
        backgroundExecutor.execute {
            val record = try { ViNextBridge.nativeEnrollSpeaker(identity, pcm) } catch (_: Throwable) { -1 }
            runOnUiThread {
                speakerStatus.text = if (record > 0)
                    "Fingerprint for '$identity' persisted as FlashDB record $record. Raw microphone PCM was discarded."
                else "Enrollment failed · use a valid ID and a non-silent 3-second sample."
            }
        }
    }

    private fun matchSpeakerCapture(pcm: ShortArray) {
        if (!runtimeReady) { speakerStatus.text = "C11 runtime is unavailable."; return }
        speakerStatus.text = "Matching HDC voice profile; an unknown voice fails closed…"
        val pan = currentPan
        val depth = currentDepth
        backgroundExecutor.execute {
            val routed = try { ViNextBridge.nativeMatchSpeaker(pcm, pan, depth) } catch (_: Throwable) { null }
            val report = try { ViNextBridge.nativeLastSpeakerMatch().orEmpty() } catch (_: Throwable) { "" }
            runOnUiThread {
                lastMatchedPcm?.fill(0)
                lastOffscreenInput?.fill(0)
                lastMatchedPcm = routed
                lastOffscreenInput = if (routed != null) pcm.copyOf() else null
                speakerStatus.text = report.ifBlank { "No HDC match report." }
                lastMatchedPcmStatus.text = if (routed != null)
                    "Matched original PCM is buffered in memory for playback/mixing only; it is not saved."
                else "No matched PCM is available to play or mix."
            }
        }
    }

    private fun clearBufferedSpeakerAudio() {
        lastMatchedPcm?.fill(0)
        lastOffscreenInput?.fill(0)
        lastMatchedPcm = null
        lastOffscreenInput = null
        if (::lastMatchedPcmStatus.isInitialized) lastMatchedPcmStatus.text = "Buffered speaker audio cleared from memory."
        if (::speakerStatus.isInitialized) speakerStatus.text = "Speaker audio buffer cleared; enrolled fingerprints remain in FlashDB."
    }

    @Suppress("DEPRECATION")
    private fun updateSensorsAndRegister() {
        lightSensor?.let { sensorManager.registerListener(this, it, SensorManager.SENSOR_DELAY_NORMAL) }
        ambientSensor?.let { sensorManager.registerListener(this, it, SensorManager.SENSOR_DELAY_NORMAL) }
        val filter = IntentFilter(Intent.ACTION_BATTERY_CHANGED)
        try {
            if (Build.VERSION.SDK_INT >= 33) registerReceiver(batteryReceiver, filter, Context.RECEIVER_EXPORTED)
            else registerReceiver(batteryReceiver, filter)
            receiverRegistered = true
        } catch (_: Throwable) {
            receiverRegistered = false
        }
    }

    override fun onSensorChanged(event: SensorEvent?) {
        if (event == null || event.values.isEmpty()) return
        when (event.sensor.type) {
            Sensor.TYPE_LIGHT -> {
                lightLux = event.values[0].coerceAtLeast(0f)
                if (::sunlightField.isInitialized && !sunlightField.hasFocus()) sunlightField.setText("%.1f".format(Locale.US, lightLux))
            }
            Sensor.TYPE_AMBIENT_TEMPERATURE -> {
                ambientTemperatureC = event.values[0]
                if (::ambientTempField.isInitialized && !ambientTempField.hasFocus())
                    ambientTempField.setText("%.1f".format(Locale.US, ambientTemperatureC))
            }
        }
    }

    override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) = Unit

    private fun routeTouch(action: Int, x: Float, y: Float) {
        try {
            ViNextBridge.nativeRouteInput(0, 0, action, 0,
                x.roundToInt().coerceIn(Short.MIN_VALUE.toInt(), Short.MAX_VALUE.toInt()),
                y.roundToInt().coerceIn(Short.MIN_VALUE.toInt(), Short.MAX_VALUE.toInt()), 0, 0)
        } catch (_: Throwable) { }
    }

    private fun renderSdfSoon() {
        if (!::sdfImage.isInitialized) return
        mainHandler.removeCallbacks(sdfDebounce)
        mainHandler.postDelayed(sdfDebounce, 70L)
    }

    private fun renderSdfNow() {
        if (!::sdfImage.isInitialized) return
        val request = ++sdfGeneration
        val yaw = sdfYaw
        val pitch = sdfPitch
        val distance = sdfDistance
        val morph = sdfMorph
        renderExecutor.execute {
            val width = 320
            val height = 200
            val bytes = try { ViNextBridge.nativeRenderSdfRgba(width, height, yaw, pitch, distance, morph) }
                catch (_: Throwable) { null }
            if (bytes == null || bytes.size != width * height * 4) {
                runOnUiThread { if (request == sdfGeneration) sdfViewStatus.text = "Native SDF render failed." }
                return@execute
            }
            val colors = IntArray(width * height)
            for (i in colors.indices) {
                val at = i * 4
                colors[i] = Color.rgb(bytes[at].toInt() and 0xff,
                    bytes[at + 1].toInt() and 0xff, bytes[at + 2].toInt() and 0xff)
            }
            val bitmap = Bitmap.createBitmap(colors, width, height, Bitmap.Config.ARGB_8888)
            runOnUiThread {
                if (request == sdfGeneration && !isFinishing) {
                    sdfImage.setImageBitmap(bitmap)
                    sdfViewStatus.text = "C11 SDF · ${width}×$height · drag to orbit · depth ${"%.1f".format(Locale.US, distance)}"
                }
            }
        }
    }

    override fun onResume() {
        super.onResume()
        if (::rootContent.isInitialized) updateSensorsAndRegister()
    }

    override fun onPause() {
        captureCancelled.set(true)
        try { activeRecorder?.stop() } catch (_: Throwable) { }
        if (receiverRegistered) {
            try { unregisterReceiver(batteryReceiver) } catch (_: Throwable) { }
            receiverRegistered = false
        }
        try { sensorManager.unregisterListener(this) } catch (_: Throwable) { }
        stopPlayback()
        super.onPause()
    }

    override fun onDestroy() {
        captureCancelled.set(true)
        stopPlayback()
        mainHandler.removeCallbacksAndMessages(null)
        backgroundExecutor.shutdownNow()
        captureExecutor.shutdownNow()
        renderExecutor.shutdownNow()
        lastMatchedPcm?.fill(0)
        lastOffscreenInput?.fill(0)
        lastMatchedPcm = null
        lastOffscreenInput = null
        super.onDestroy()
    }

    private fun toast(message: String) = Toast.makeText(this, message, Toast.LENGTH_SHORT).show()

    companion object {
        private const val REQUEST_RECORD_AUDIO = 304
        private const val REQUEST_PQ_MODULE = 305
        private const val REQUEST_PQ_SIGNATURE = 306
        private const val REQUEST_PQ_DELTA = 307
    }
}
