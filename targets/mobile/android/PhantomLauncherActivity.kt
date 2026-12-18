package ai.vinext

import android.app.Activity
import android.content.Intent
import android.media.AudioAttributes
import android.media.AudioFocusRequest
import android.media.AudioManager
import android.os.Build
import android.os.Bundle
import android.widget.LinearLayout
import android.widget.TextView

/**
 * ViNext v6.0 Omega — Non-Invasive Phantom App/Game Launcher (Android)
 *
 * ANTI-CHEAT SAFE: Launches external apps strictly via standard Android
 * PackageManager.getLaunchIntentForPackage() intents and coordinates audio
 * ducking via AudioManager.requestAudioFocus(). Never attaches to, injects
 * into, or inspects any target application's code or memory.
 */
class PhantomLauncherActivity : Activity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val root = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(32, 48, 32, 32) }
        root.addView(TextView(this).apply {
            text = "ViNext Phantom Launcher (${ViNextBridge.nativeVersion()})\nNon-invasive mode: 100% anti-cheat safe"
            textSize = 18f
        })
        setContentView(root)
    }

    /** Launch an external package using standard OS intent (0 code/memory modification). */
    fun launchExternalPackage(packageName: String): Boolean {
        val intent: Intent = packageManager.getLaunchIntentForPackage(packageName) ?: return false
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        startActivity(intent)
        return true
    }

    /** Request transient audio ducking for navigation voice / order chime alerts. */
    fun requestNavDuckFocus(): Boolean {
        val am = getSystemService(AUDIO_SERVICE) as? AudioManager ?: return false
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val req = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK)
                .setAudioAttributes(
                    AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_ASSISTANCE_NAVIGATION_GUIDANCE)
                        .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
                        .build()
                ).build()
            am.requestAudioFocus(req) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED
        } else {
            @Suppress("DEPRECATION")
            am.requestAudioFocus(null, AudioManager.STREAM_NOTIFICATION, AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED
        }
    }
}
