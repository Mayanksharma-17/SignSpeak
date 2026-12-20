package com.signspeak.app

import android.Manifest
import android.content.pm.PackageManager
import android.graphics.Color
import android.graphics.Typeface
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.text.Editable
import android.text.InputType
import android.text.TextWatcher
import android.util.TypedValue
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.view.inputmethod.InputMethodManager
import android.widget.Button
import android.widget.CheckBox
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AppCompatActivity
import androidx.camera.core.CameraSelector
import androidx.camera.core.ImageAnalysis
import androidx.camera.core.Preview
import androidx.camera.lifecycle.ProcessCameraProvider
import androidx.camera.view.PreviewView
import androidx.core.content.ContextCompat
import androidx.core.view.WindowCompat
import com.signspeak.app.hardware.EmergencyHelper
import com.signspeak.app.hardware.LandmarkAnalyzer
import com.signspeak.app.hardware.SpeechHelper
import com.signspeak.app.nativebridge.SignSpeakBridge
import com.signspeak.app.ui.HoldHelpButton
import com.signspeak.app.ui.ThemePalette
import org.json.JSONArray
import org.json.JSONObject
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors

/**
 * Native Android frontend wired to C++20 libsignspeak_jni.so
 * (Argon2id + SQLite WAL + 35-class BiLSTM+LSTM ISL classifier).
 */
class MainActivity : AppCompatActivity() {

    private lateinit var speechHelper: SpeechHelper
    private val mainHandler = Handler(Looper.getMainLooper())
    private val ioExecutor: ExecutorService = Executors.newSingleThreadExecutor()
    private val cameraExecutor: ExecutorService = Executors.newSingleThreadExecutor()

    private val prefsStore by lazy { getSharedPreferences("signspeak_session", MODE_PRIVATE) }

    // Backend state synced from C++20 bootstrap/prefs.
    private var token: String = ""
    private var username: String = ""
    private var primaryLang: String = "ta"
    private var themeMode: String = "dark"
    private var speechSpeed: Float = 1.0f
    private var autoSpeak: Boolean = true
    private var hapticsEnabled: Boolean = true
    private var mirrorSelfie: Boolean = true
    private var helpHoldMs: Long = 3000L
    private var helpSide: String = "right"
    private var guardianName: String = ""
    private var guardianPhone: String = ""
    private var labelsMap: JSONObject = JSONObject()
    private var quickPhrases: JSONArray = JSONArray()
    private var lexiconList: List<JSONObject> = emptyList()
    private var modelClasses: Int = 35

    private var activeTab: String = "translate"
    private var historyFilter: String = "all"
    private var currentPrimaryCaption: String = ""
    private var currentSecondaryCaption: String = ""
    private var lastAutoSpoken: String = ""
    private var cameraActive: Boolean = false
    private var useFrontCamera: Boolean = true
    private var landmarkAnalyzer: LandmarkAnalyzer? = null

    private lateinit var rootFrame: FrameLayout
    private var helpButtonView: HoldHelpButton? = null
    private var previewView: PreviewView? = null
    private var cameraStatusText: TextView? = null
    private var cameraToggleBtn: Button? = null
    private var primaryCaptionView: TextView? = null
    private var secondaryCaptionView: TextView? = null
    private var modelDebugView: TextView? = null

    private val permLauncher = registerForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions()
    ) { results ->
        val camGranted = results[Manifest.permission.CAMERA] == true || hasPerm(Manifest.permission.CAMERA)
        renderWorkspace()
        if (camGranted && activeTab == "translate") {
            mainHandler.postDelayed({ startCameraPipeline() }, 250L)
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        rootFrame = FrameLayout(this)
        setContentView(rootFrame)

        speechHelper = SpeechHelper(this) { warn ->
            mainHandler.post { toast(warn) }
        }

        if (!SignSpeakBridge.ensureInitialized(this)) {
            showFatalError("Failed to initialize SignSpeak native C++20 backend.")
            return
        }

        loadBootstrap()

        val savedToken = prefsStore.getString("token", "").orEmpty()
        if (savedToken.isNotBlank()) {
            val check = SignSpeakBridge.call("get_prefs") { put("token", savedToken) }
            if (check.optBoolean("ok", false)) {
                token = savedToken
                username = prefsStore.getString("username", "").orEmpty()
                applyPrefsJson(check.getJSONObject("preferences"))
                syncGuardianFromBackend()
                loadLabels()
                if (!prefsStore.getBoolean("onboarding_done", false)) {
                    renderOnboarding()
                } else {
                    renderWorkspace()
                }
                return
            } else {
                prefsStore.edit().remove("token").apply()
            }
        }
        renderAuthScreen(isSignup = false)
    }

    override fun onDestroy() {
        stopCameraPipeline()
        speechHelper.shutdown()
        ioExecutor.shutdownNow()
        cameraExecutor.shutdownNow()
        super.onDestroy()
    }

    private fun pal(): ThemePalette = ThemePalette.of(themeMode)

    private fun lbl(key: String, fallback: String): String {
        val v = labelsMap.optString(key, "")
        return if (v.isNotBlank()) v else fallback
    }

    private fun hideKeyboard() {
        runCatching {
            val imm = getSystemService(InputMethodManager::class.java)
            val v = currentFocus ?: window.decorView
            imm?.hideSoftInputFromWindow(v.windowToken, 0)
        }
    }

    private fun loadBootstrap() {
        val boot = SignSpeakBridge.call("bootstrap")
        if (boot.optBoolean("ok", false)) {
            primaryLang = boot.optString("default_primary", "ta")
            themeMode = boot.optString("default_theme", "dark")
            helpHoldMs = boot.optLong("default_hold_ms", 3000L)
            mirrorSelfie = boot.optBoolean("mirror_selfie_hands", true)
            modelClasses = boot.optInt("model_classes", 35)
            quickPhrases = boot.optJSONArray("quick_speak") ?: JSONArray()
            val lexArr = boot.optJSONArray("lexicon") ?: JSONArray()
            val list = ArrayList<JSONObject>(lexArr.length())
            for (i in 0 until lexArr.length()) {
                list.add(lexArr.getJSONObject(i))
            }
            lexiconList = list
        }
        loadLabels()
    }

    private fun loadLabels() {
        val res = SignSpeakBridge.call("labels") { put("lang", primaryLang) }
        if (res.optBoolean("ok", false)) {
            labelsMap = res.optJSONObject("labels") ?: JSONObject()
        }
    }

    private fun applyPrefsJson(p: JSONObject) {
        primaryLang = p.optString("primary_language", primaryLang)
        themeMode = p.optString("theme_mode", themeMode)
        speechSpeed = p.optDouble("speech_speed", 1.0).toFloat()
        autoSpeak = p.optBoolean("auto_speak", true)
        hapticsEnabled = p.optBoolean("haptics", true)
        helpHoldMs = p.optLong("help_hold_ms", helpHoldMs)
        helpSide = prefsStore.getString("help_side", "right").orEmpty().ifBlank { "right" }
    }

    private fun syncGuardianFromBackend() {
        if (token.isBlank()) return
        val g = SignSpeakBridge.call("get_guardian") { put("token", token) }
        if (g.optBoolean("ok", false)) {
            val obj = g.optJSONObject("guardian")
            guardianName = obj?.optString("name", "").orEmpty()
            guardianPhone = obj?.optString("phone", "").orEmpty()
        }
    }

    private fun updateSystemBars() {
        val p = pal()
        window.statusBarColor = p.bg
        window.navigationBarColor = p.surface
        val ctrl = WindowCompat.getInsetsController(window, window.decorView)
        ctrl.isAppearanceLightStatusBars = !p.isDark
        ctrl.isAppearanceLightNavigationBars = !p.isDark
    }

    private fun showFatalError(msg: String) {
        val p = pal()
        rootFrame.removeAllViews()
        rootFrame.setBackgroundColor(p.bg)
        rootFrame.addView(TextView(this).apply {
            text = msg
            setTextColor(p.danger)
            textSize = 16f
            gravity = Gravity.CENTER
            setPadding(48, 48, 48, 48)
        })
    }

    // =========================================================================
    // SCREEN 1: AUTH (LOGIN / SIGNUP + GUARDIAN + 1-TAP DEMO LOGIN)
    // =========================================================================
    private fun renderAuthScreen(isSignup: Boolean) {
        updateSystemBars()
        val p = pal()
        rootFrame.removeAllViews()
        rootFrame.setBackgroundColor(p.bg)

        val scroll = ScrollView(this)
        val col = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(p.dp(context, 20f), p.dp(context, 28f), p.dp(context, 20f), p.dp(context, 28f))
        }

        val headerBadge = TextView(this).apply {
            text = "OFFLINE · C++20 ARGON2ID · $modelClasses ISL SIGNS (1-9, A-Z)"
            setTextColor(p.ok)
            textSize = 11f
            typeface = Typeface.DEFAULT_BOLD
            setPadding(p.dp(context, 10f), p.dp(context, 5f), p.dp(context, 10f), p.dp(context, 5f))
            background = p.cardDrawable(context, p.okBg, p.ok, 20f, 1f)
        }
        col.addView(headerBadge, LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT))

        col.addView(TextView(this).apply {
            text = "SignSpeak"
            setTextColor(p.ink)
            textSize = 30f
            typeface = Typeface.DEFAULT_BOLD
            setPadding(0, p.dp(context, 12f), 0, 0)
        })
        col.addView(TextView(this).apply {
            text = lbl("app_tagline", "உங்கள் கைகள். அவர்களின் மொழி.")
            setTextColor(p.ink2)
            textSize = 14f
            setPadding(0, p.dp(context, 4f), 0, p.dp(context, 16f))
        })

        // Mode toggle row
        val modeRow = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            setPadding(p.dp(context, 4f), p.dp(context, 4f), p.dp(context, 4f), p.dp(context, 4f))
            background = p.cardDrawable(context, p.surface, p.border, 12f, 1f)
        }
        modeRow.addView(styledBtn(lbl("sign_in", "Sign in"), !isSignup, p).apply {
            setOnClickListener { renderAuthScreen(false) }
        }, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        modeRow.addView(styledBtn(lbl("sign_up", "Create account"), isSignup, p).apply {
            setOnClickListener { renderAuthScreen(true) }
        }, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        col.addView(modeRow, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))

        val formCard = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(p.dp(context, 16f), p.dp(context, 16f), p.dp(context, 16f), p.dp(context, 16f))
            background = p.cardDrawable(context, p.surface, p.border, 16f, 1f)
        }

        val errLabel = TextView(this).apply {
            setTextColor(p.danger)
            textSize = 13f
            typeface = Typeface.DEFAULT_BOLD
            setPadding(p.dp(context, 10f), p.dp(context, 8f), p.dp(context, 10f), p.dp(context, 8f))
            background = p.cardDrawable(context, p.dangerBg, p.danger, 10f, 1f)
            visibility = View.GONE
        }
        formCard.addView(errLabel, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
            bottomMargin = p.dp(this@MainActivity, 8f)
        })

        val loginInput = makeInput(if (isSignup) "Username (letters/digits, min 3)" else "Username or email", p)
        val emailInput = makeInput("Email address", p)
        val passInput = makeInput("Password (8+ chars with letter & digit)", p, isPassword = true)
        val gNameInput = makeInput("Guardian name (e.g. Amma)", p)
        val gPhoneInput = makeInput("Guardian phone (10 digits or +91...)", p, phone = true)

        formCard.addView(loginInput)
        if (isSignup) formCard.addView(emailInput)
        formCard.addView(passInput)
        if (isSignup) {
            formCard.addView(TextView(this).apply {
                text = "EMERGENCY GUARDIAN (OFFLINE SMS + GPS)"
                setTextColor(p.accent)
                textSize = 11f
                typeface = Typeface.DEFAULT_BOLD
                setPadding(0, p.dp(context, 12f), 0, p.dp(context, 2f))
            })
            formCard.addView(gNameInput)
            formCard.addView(gPhoneInput)
            formCard.addView(TextView(this).apply {
                text = "Password needs 8+ chars (at least 1 letter & 1 digit)."
                setTextColor(p.ink3)
                textSize = 11.5f
                setPadding(0, p.dp(context, 6f), 0, 0)
            })
        } else {
            formCard.addView(TextView(this).apply {
                text = "New on this phone? Switch to Create account or use Quick Test Login below."
                setTextColor(p.ink3)
                textSize = 12f
                setPadding(0, p.dp(context, 8f), 0, 0)
            })
        }

        fun showAuthError(msg: String) {
            errLabel.text = msg
            errLabel.visibility = View.VISIBLE
            scroll.smoothScrollTo(0, 0)
            toast(msg)
        }

        val submitBtn = styledBtn(if (isSignup) "Create Account & Continue" else "Sign In", true, p).apply {
            setOnClickListener {
                hideKeyboard()
                errLabel.visibility = View.GONE
                val u = loginInput.text.toString().trim()
                val pw = passInput.text.toString().trim()
                if (u.isEmpty() || pw.isEmpty()) {
                    showAuthError("Please fill username/email and password.")
                    return@setOnClickListener
                }
                if (isSignup) {
                    val em = emailInput.text.toString().trim()
                    val gn = gNameInput.text.toString().trim()
                    val gp = gPhoneInput.text.toString().trim()
                    if (em.isEmpty() || gn.isEmpty() || gp.isEmpty()) {
                        showAuthError("Please enter email, guardian name, and guardian mobile.")
                        return@setOnClickListener
                    }
                }

                isEnabled = false
                text = if (isSignup) "Securing account..." else "Signing in..."
                ioExecutor.execute {
                    val res = if (isSignup) {
                        val sRes = SignSpeakBridge.call("signup") {
                            put("username", u)
                            put("email", emailInput.text.toString().trim())
                            put("password", pw)
                            put("guardian_name", gNameInput.text.toString().trim())
                            put("guardian_phone", gPhoneInput.text.toString().trim())
                        }
                        if (!sRes.optBoolean("ok", false)) sRes else {
                            SignSpeakBridge.call("login") {
                                put("login", u)
                                put("password", pw)
                            }
                        }
                    } else {
                        SignSpeakBridge.call("login") {
                            put("login", u)
                            put("password", pw)
                        }
                    }
                    mainHandler.post {
                        isEnabled = true
                        text = if (isSignup) "Create Account & Continue" else "Sign In"
                        if (!res.optBoolean("ok", false)) {
                            showAuthError(res.optString("error", "Authentication failed"))
                            return@post
                        }
                        completeAuthSession(res, u)
                    }
                }
            }
        }
        formCard.addView(submitBtn, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, p.dp(this, 48f)).apply {
            topMargin = p.dp(this@MainActivity, 12f)
        })

        // 1-tap Demo account button (backed by real C++20 Argon2id + SQLite session).
        val demoBtn = styledBtn("Quick Test Login (Instant Demo Account)", false, p).apply {
            setOnClickListener {
                hideKeyboard()
                isEnabled = false
                text = "Opening demo..."
                ioExecutor.execute {
                    val demoUser = "signspeak_demo"
                    val demoPass = "SignSpeak123"
                    var loginRes = SignSpeakBridge.call("login") {
                        put("login", demoUser)
                        put("password", demoPass)
                    }
                    if (!loginRes.optBoolean("ok", false)) {
                        SignSpeakBridge.call("signup") {
                            put("username", demoUser)
                            put("email", "demo@signspeak.local")
                            put("password", demoPass)
                            put("guardian_name", "Guardian")
                            put("guardian_phone", "+919876543210")
                        }
                        loginRes = SignSpeakBridge.call("login") {
                            put("login", demoUser)
                            put("password", demoPass)
                        }
                    }
                    mainHandler.post {
                        isEnabled = true
                        text = "Quick Test Login (Instant Demo Account)"
                        if (!loginRes.optBoolean("ok", false)) {
                            showAuthError(loginRes.optString("error", "Demo login failed"))
                            return@post
                        }
                        completeAuthSession(loginRes, demoUser)
                    }
                }
            }
        }
        formCard.addView(demoBtn, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, p.dp(this, 44f)).apply {
            topMargin = p.dp(this@MainActivity, 8f)
        })

        col.addView(formCard, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
            topMargin = p.dp(this@MainActivity, 14f)
        })
        scroll.addView(col)
        rootFrame.addView(scroll)
    }

    private fun completeAuthSession(res: JSONObject, fallbackUser: String) {
        token = res.optString("token", "")
        username = res.optString("username", fallbackUser)
        val onboardingReq = res.optBoolean("onboarding_required", true)
        prefsStore.edit()
            .putString("token", token)
            .putString("username", username)
            .putBoolean("onboarding_done", !onboardingReq)
            .apply()
        val pr = SignSpeakBridge.call("get_prefs") { put("token", token) }
        if (pr.optBoolean("ok", false)) {
            applyPrefsJson(pr.getJSONObject("preferences"))
        }
        syncGuardianFromBackend()
        loadLabels()
        if (onboardingReq) renderOnboarding() else renderWorkspace()
    }

    // =========================================================================
    // SCREEN 2: LANGUAGE ONBOARDING + ANDROID HARDWARE PERMISSIONS
    // =========================================================================
    private fun renderOnboarding() {
        updateSystemBars()
        val p = pal()
        rootFrame.removeAllViews()
        rootFrame.setBackgroundColor(p.bg)

        val scroll = ScrollView(this)
        val col = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(p.dp(context, 20f), p.dp(context, 28f), p.dp(context, 20f), p.dp(context, 28f))
        }

        col.addView(TextView(this).apply {
            text = "வணக்கம், $username"
            setTextColor(p.ink)
            textSize = 24f
            typeface = Typeface.DEFAULT_BOLD
        })
        col.addView(TextView(this).apply {
            text = "Choose your spoken primary language & allow hardware permissions for offline ISL camera + SOS SMS."
            setTextColor(p.ink2)
            textSize = 14f
            setPadding(0, p.dp(context, 6f), 0, p.dp(context, 18f))
        })

        var chosenLang = primaryLang
        val taCard = TextView(this)
        val enCard = TextView(this)

        fun refreshLangCards() {
            taCard.apply {
                text = "தமிழ் முதன்மை · Tamil Primary (Recommended)\nSpoken Tamil audio + English companion text"
                setTextColor(if (chosenLang == "ta") p.accentInk else p.ink)
                textSize = 14f
                typeface = Typeface.DEFAULT_BOLD
                setPadding(p.dp(context, 16f), p.dp(context, 16f), p.dp(context, 16f), p.dp(context, 16f))
                background = p.cardDrawable(context, if (chosenLang == "ta") p.accent else p.surface, p.border, 14f, 1f)
            }
            enCard.apply {
                text = "English Primary + தமிழ் துணை\nSpoken English audio + Tamil companion text"
                setTextColor(if (chosenLang == "en") p.accentInk else p.ink)
                textSize = 14f
                typeface = Typeface.DEFAULT_BOLD
                setPadding(p.dp(context, 16f), p.dp(context, 16f), p.dp(context, 16f), p.dp(context, 16f))
                background = p.cardDrawable(context, if (chosenLang == "en") p.accent else p.surface, p.border, 14f, 1f)
            }
        }
        refreshLangCards()
        taCard.setOnClickListener { chosenLang = "ta"; refreshLangCards() }
        enCard.setOnClickListener { chosenLang = "en"; refreshLangCards() }

        col.addView(taCard, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))
        col.addView(enCard, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
            topMargin = p.dp(this@MainActivity, 10f)
        })

        val permBox = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(p.dp(context, 14f), p.dp(context, 14f), p.dp(context, 14f), p.dp(context, 14f))
            background = p.cardDrawable(context, p.surface, p.border, 14f, 1f)
        }
        permBox.addView(TextView(this).apply {
            text = "REQUIRED ANDROID PERMISSIONS"
            setTextColor(p.accent)
            textSize = 11f
            typeface = Typeface.DEFAULT_BOLD
        })
        permBox.addView(TextView(this).apply {
            text = "• Camera: read ISL signs locally\n• SMS: send direct Guardian SOS without internet\n• Location: attach offline GPS map link to SOS\n• Microphone: optional speech input"
            setTextColor(p.ink2)
            textSize = 13f
            setPadding(0, p.dp(context, 6f), 0, 0)
        })
        col.addView(permBox, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
            topMargin = p.dp(this@MainActivity, 16f)
        })

        val continueBtn = styledBtn("Grant Permissions & Start SignSpeak", true, p).apply {
            setOnClickListener {
                SignSpeakBridge.call("onboard") {
                    put("token", token)
                    put("primary_language", chosenLang)
                }
                primaryLang = chosenLang
                prefsStore.edit().putBoolean("onboarding_done", true).apply()
                loadLabels()
                val reqPerms = arrayOf(
                    Manifest.permission.CAMERA,
                    Manifest.permission.SEND_SMS,
                    Manifest.permission.READ_PHONE_STATE,
                    Manifest.permission.ACCESS_FINE_LOCATION,
                    Manifest.permission.ACCESS_COARSE_LOCATION,
                    Manifest.permission.RECORD_AUDIO
                )
                permLauncher.launch(reqPerms)
            }
        }
        col.addView(continueBtn, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, p.dp(this, 50f)).apply {
            topMargin = p.dp(this@MainActivity, 18f)
        })

        scroll.addView(col)
        rootFrame.addView(scroll)
    }

    // =========================================================================
    // SCREEN 3: MAIN WORKSPACE (TRANSLATE / HISTORY / SETTINGS + HELP RING)
    // =========================================================================
    private fun renderWorkspace() {
        updateSystemBars()
        stopCameraPipeline()
        val p = pal()
        rootFrame.removeAllViews()
        rootFrame.setBackgroundColor(p.bg)

        val outer = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
        }

        // Top App Bar
        val topBar = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(p.dp(context, 16f), p.dp(context, 12f), p.dp(context, 16f), p.dp(context, 10f))
            setBackgroundColor(p.surface)
        }
        topBar.addView(TextView(this).apply {
            text = "SignSpeak"
            setTextColor(p.ink)
            textSize = 19f
            typeface = Typeface.DEFAULT_BOLD
        }, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        topBar.addView(TextView(this).apply {
            text = if (primaryLang == "ta") "தமிழ் ⇄ EN" else "EN ⇄ தமிழ்"
            setTextColor(p.accentInk)
            textSize = 11f
            typeface = Typeface.DEFAULT_BOLD
            setPadding(p.dp(context, 10f), p.dp(context, 5f), p.dp(context, 10f), p.dp(context, 5f))
            background = p.cardDrawable(context, p.accent, p.accent, 14f, 1f)
            setOnClickListener { toggleOutputLanguage() }
        })
        outer.addView(topBar, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))

        // Scrollable Body
        val bodyScroll = ScrollView(this)
        val bodyContainer = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(p.dp(context, 14f), p.dp(context, 12f), p.dp(context, 14f), p.dp(context, 104f))
        }
        when (activeTab) {
            "translate" -> buildTranslateTab(bodyContainer, p)
            "history" -> buildHistoryTab(bodyContainer, p)
            "settings" -> buildSettingsTab(bodyContainer, p)
        }
        bodyScroll.addView(bodyContainer)
        outer.addView(bodyScroll, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))

        // Bottom Navigation Bar
        val bottomNav = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            setPadding(p.dp(context, 8f), p.dp(context, 8f), p.dp(context, 8f), p.dp(context, 10f))
            setBackgroundColor(p.surface)
        }
        fun navBtn(id: String, title: String) {
            val selected = activeTab == id
            val btn = Button(this).apply {
                text = title
                isAllCaps = false
                textSize = 13f
                typeface = Typeface.DEFAULT_BOLD
                setTextColor(if (selected) p.accent else p.ink3)
                setBackgroundColor(Color.TRANSPARENT)
                setOnClickListener {
                    if (activeTab != id) {
                        activeTab = id
                        renderWorkspace()
                    }
                }
            }
            bottomNav.addView(btn, LinearLayout.LayoutParams(0, p.dp(this, 44f), 1f))
        }
        navBtn("translate", lbl("nav_translate", "Translate"))
        navBtn("history", lbl("nav_history", "History"))
        navBtn("settings", lbl("nav_settings", "Settings"))
        outer.addView(bottomNav, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))

        rootFrame.addView(outer, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
        attachHelpButton(p)

        // Automatically open the camera on Translate tab if permission was already granted.
        if (activeTab == "translate" && hasPerm(Manifest.permission.CAMERA)) {
            mainHandler.postDelayed({ startCameraPipeline() }, 200L)
        }
    }

    private fun attachHelpButton(p: ThemePalette) {
        val wrap = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = if (helpSide == "left") Gravity.START else Gravity.END
        }
        val hint = TextView(this).apply {
            text = lbl("help_hold_hint", "Hold ${helpHoldMs / 1000}s for SOS")
            setTextColor(p.ink)
            textSize = 11f
            typeface = Typeface.DEFAULT_BOLD
            setPadding(p.dp(context, 8f), p.dp(context, 4f), p.dp(context, 8f), p.dp(context, 4f))
            background = p.cardDrawable(context, p.raised, p.borderStrong, 10f, 1f)
            visibility = View.GONE
        }

        val btn = HoldHelpButton(this).apply {
            holdDurationMs = helpHoldMs
            hapticsEnabled = this@MainActivity.hapticsEnabled
            labelText = lbl("help_button", "HELP")
            onHoldProgress = { prog ->
                val secLeft = (((1f - prog) * holdDurationMs) / 1000f).coerceAtLeast(0f)
                hint.text = String.format("Sending SOS in %.1fs...", secLeft)
                hint.visibility = View.VISIBLE
            }
            onHoldCancelled = { hint.visibility = View.GONE }
            onHelpTriggered = {
                hint.visibility = View.GONE
                triggerEmergencySos()
            }
        }
        helpButtonView = btn

        val sizePx = p.dp(this, 68f)
        wrap.addView(hint, LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
            bottomMargin = p.dp(this@MainActivity, 6f)
        })
        wrap.addView(btn, LinearLayout.LayoutParams(sizePx, sizePx))

        val flp = FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT,
            ViewGroup.LayoutParams.WRAP_CONTENT,
            (if (helpSide == "left") Gravity.START else Gravity.END) or Gravity.BOTTOM
        ).apply {
            marginEnd = p.dp(this@MainActivity, 14f)
            marginStart = p.dp(this@MainActivity, 14f)
            bottomMargin = p.dp(this@MainActivity, 72f)
        }
        rootFrame.addView(wrap, flp)
    }

    // -------------------------------------------------------------------------
    // TRANSLATE TAB: LIVE CAMERA + 35-CLASS BiLSTM + QUICK SPEAK + 35-SIGN PAD
    // -------------------------------------------------------------------------
    private fun buildTranslateTab(col: LinearLayout, p: ThemePalette) {
        val camCard = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(p.dp(context, 10f), p.dp(context, 10f), p.dp(context, 10f), p.dp(context, 10f))
            background = p.cardDrawable(context, p.surface, p.border, 16f, 1f)
        }

        val pv = PreviewView(this).apply {
            // TextureView mode guarantees live preview renders inside ScrollView & emulators.
            implementationMode = PreviewView.ImplementationMode.COMPATIBLE
            scaleType = PreviewView.ScaleType.FILL_CENTER
        }
        previewView = pv
        val camFrame = FrameLayout(this).apply {
            setBackgroundColor(Color.BLACK)
            addView(pv, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
        }
        camCard.addView(camFrame, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, p.dp(this, 240f)))

        val statusTxt = TextView(this).apply {
            text = if (hasPerm(Manifest.permission.CAMERA)) "Starting live camera..." else "Tap Start Camera & allow Camera permission"
            setTextColor(p.ink2)
            textSize = 12f
            setPadding(0, p.dp(context, 8f), 0, p.dp(context, 6f))
        }
        cameraStatusText = statusTxt
        camCard.addView(statusTxt)

        val camBtns = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        val startCamBtn = styledBtn(lbl("start_camera", "Start Camera"), true, p).apply {
            setOnClickListener {
                if (!cameraActive) {
                    if (!hasPerm(Manifest.permission.CAMERA)) {
                        permLauncher.launch(arrayOf(Manifest.permission.CAMERA))
                    } else {
                        startCameraPipeline()
                    }
                } else {
                    stopCameraPipeline()
                }
            }
        }
        cameraToggleBtn = startCamBtn

        val flipCamBtn = styledBtn("Switch Lens", false, p).apply {
            setOnClickListener {
                useFrontCamera = !useFrontCamera
                if (cameraActive) startCameraPipeline()
                toast(if (useFrontCamera) "Front selfie camera" else "Rear camera")
            }
        }
        camBtns.addView(startCamBtn, LinearLayout.LayoutParams(0, p.dp(this, 42f), 1.3f).apply {
            marginEnd = p.dp(this@MainActivity, 6f)
        })
        camBtns.addView(flipCamBtn, LinearLayout.LayoutParams(0, p.dp(this, 42f), 1f))
        camCard.addView(camBtns)
        col.addView(camCard, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))

        // Live Caption Card
        val capCard = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(p.dp(context, 14f), p.dp(context, 14f), p.dp(context, 14f), p.dp(context, 14f))
            background = p.cardDrawable(context, p.surface, p.borderStrong, 16f, 1f)
        }
        val capHeader = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
        }
        val dbg = TextView(this).apply {
            text = "$modelClasses-class C++20 BiLSTM+LSTM Ready (1-9, A-Z)"
            setTextColor(p.ok)
            textSize = 11f
            typeface = Typeface.DEFAULT_BOLD
        }
        modelDebugView = dbg
        capHeader.addView(dbg, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        capHeader.addView(TextView(this).apply {
            text = if (primaryLang == "ta") "தமிழ்" else "EN"
            setTextColor(p.accentInk)
            textSize = 11f
            typeface = Typeface.DEFAULT_BOLD
            setPadding(p.dp(context, 9f), p.dp(context, 4f), p.dp(context, 9f), p.dp(context, 4f))
            background = p.cardDrawable(context, p.accent, p.accent, 12f, 1f)
            setOnClickListener { toggleOutputLanguage() }
        })
        capCard.addView(capHeader)

        val pri = TextView(this).apply {
            text = currentPrimaryCaption.ifBlank {
                if (primaryLang == "ta") "சைகை காட்டவும் (1-9, A-Z) அல்லது தட்டவும்" else "Show a sign (1-9, A-Z) or tap below"
            }
            setTextColor(p.ink)
            setTextSize(TypedValue.COMPLEX_UNIT_SP, 22f)
            typeface = Typeface.DEFAULT_BOLD
            setPadding(0, p.dp(context, 8f), 0, p.dp(context, 4f))
        }
        primaryCaptionView = pri
        capCard.addView(pri)

        val sec = TextView(this).apply {
            text = currentSecondaryCaption
            setTextColor(p.ink2)
            textSize = 14f
            setPadding(0, 0, 0, p.dp(context, 10f))
        }
        secondaryCaptionView = sec
        capCard.addView(sec)

        val actRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        actRow.addView(styledBtn(lbl("speak", "Speak"), true, p).apply {
            setOnClickListener {
                val spoken = currentPrimaryCaption.ifBlank { lbl("app_tagline", "Your hands. Their language.") }
                speechHelper.speak(spoken, primaryLang, speechSpeed)
            }
        }, LinearLayout.LayoutParams(0, p.dp(this, 42f), 1f).apply { marginEnd = p.dp(this@MainActivity, 6f) })

        actRow.addView(styledBtn("Save", false, p).apply {
            setOnClickListener {
                ioExecutor.execute {
                    val r = SignSpeakBridge.call("commit_sentence") { put("token", token) }
                    mainHandler.post {
                        if (r.optBoolean("ok", false)) toast("Saved to History")
                        else toast(r.optString("error", "Sign letters/words first"))
                    }
                }
            }
        }, LinearLayout.LayoutParams(0, p.dp(this, 42f), 0.8f).apply { marginEnd = p.dp(this@MainActivity, 6f) })

        actRow.addView(styledBtn(lbl("flip_listener", "Flip 180°"), false, p).apply {
            setOnClickListener {
                showFlip180Overlay(currentPrimaryCaption, currentSecondaryCaption)
            }
        }, LinearLayout.LayoutParams(0, p.dp(this, 42f), 1f).apply { marginEnd = p.dp(this@MainActivity, 6f) })

        actRow.addView(styledBtn("Clear", false, p).apply {
            setOnClickListener {
                SignSpeakBridge.call("reset_sentence") { put("token", token) }
                currentPrimaryCaption = ""
                currentSecondaryCaption = ""
                lastAutoSpoken = ""
                pri.text = if (primaryLang == "ta") "சைகை காட்டவும்..." else "Ready for signs..."
                sec.text = ""
            }
        }, LinearLayout.LayoutParams(0, p.dp(this, 42f), 0.7f))

        capCard.addView(actRow)
        col.addView(capCard, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
            topMargin = p.dp(this@MainActivity, 12f)
        })

        // Quick Speak Cards
        col.addView(TextView(this).apply {
            text = "QUICK SPEAK (1-TAP BILINGUAL AUDIO)"
            setTextColor(p.ink3)
            textSize = 11f
            typeface = Typeface.DEFAULT_BOLD
            setPadding(0, p.dp(context, 16f), 0, p.dp(context, 8f))
        })
        for (i in 0 until quickPhrases.length()) {
            val q = quickPhrases.getJSONObject(i)
            val pText = if (primaryLang == "ta") q.optString("ta") else q.optString("en")
            val sText = if (primaryLang == "ta") q.optString("en") else q.optString("ta")
            val tile = LinearLayout(this).apply {
                orientation = LinearLayout.VERTICAL
                setPadding(p.dp(context, 14f), p.dp(context, 12f), p.dp(context, 14f), p.dp(context, 12f))
                background = p.cardDrawable(context, p.surface, p.border, 12f, 1f)
                setOnClickListener {
                    currentPrimaryCaption = pText
                    currentSecondaryCaption = sText
                    pri.text = pText
                    sec.text = sText
                    speechHelper.speak(pText, primaryLang, speechSpeed)
                }
            }
            tile.addView(TextView(this).apply {
                text = pText
                setTextColor(p.ink)
                textSize = 15f
                typeface = Typeface.DEFAULT_BOLD
            })
            tile.addView(TextView(this).apply {
                text = sText
                setTextColor(p.ink2)
                textSize = 12f
            })
            col.addView(tile, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
                bottomMargin = p.dp(this@MainActivity, 8f)
            })
        }

        // Searchable 35-Sign Pad (1-9, A-Z)
        col.addView(TextView(this).apply {
            text = "ALL $modelClasses ISL SIGNS (1-9, A-Z · TAP TO SPELL)"
            setTextColor(p.ink3)
            textSize = 11f
            typeface = Typeface.DEFAULT_BOLD
            setPadding(0, p.dp(context, 12f), 0, p.dp(context, 8f))
        })
        val searchBox = makeInput("Filter 1-9 or A-Z...", p)
        val signResultsCol = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        fun populateSignPad(query: String) {
            signResultsCol.removeAllViews()
            val qLower = query.trim().lowercase()
            val matches = if (qLower.isEmpty()) lexiconList else {
                lexiconList.filter { item ->
                    item.optString("gloss").lowercase().contains(qLower) ||
                        item.optString("en").lowercase().contains(qLower) ||
                        item.optString("ta").contains(qLower)
                }
            }
            for (item in matches) {
                val gloss = item.optString("gloss")
                val rowBtn = Button(this).apply {
                    text = "${item.optString("en")}  ·  ${item.optString("ta")}"
                    isAllCaps = false
                    gravity = Gravity.START or Gravity.CENTER_VERTICAL
                    textSize = 13.5f
                    setTextColor(p.ink)
                    setPadding(p.dp(context, 12f), p.dp(context, 8f), p.dp(context, 12f), p.dp(context, 8f))
                    background = p.cardDrawable(context, p.raised, p.border, 10f, 1f)
                    setOnClickListener {
                        ioExecutor.execute {
                            val r = SignSpeakBridge.call("submit_gloss") {
                                put("token", token)
                                put("gloss", gloss)
                                put("confidence", 0.96)
                                put("repeat", 3)
                            }
                            mainHandler.post { applyPredictionSnapshot(r) }
                        }
                    }
                }
                signResultsCol.addView(rowBtn, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
                    bottomMargin = p.dp(this@MainActivity, 6f)
                })
            }
        }
        populateSignPad("")
        searchBox.addTextChangedListener(object : TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}
            override fun onTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {
                populateSignPad(s?.toString().orEmpty())
            }
            override fun afterTextChanged(s: Editable?) {}
        })
        col.addView(searchBox)
        col.addView(signResultsCol, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
            topMargin = p.dp(this@MainActivity, 8f)
        })
    }

    private fun pickAvailableCamera(provider: ProcessCameraProvider): Pair<CameraSelector, Boolean>? {
        val preferred = if (useFrontCamera) CameraSelector.DEFAULT_FRONT_CAMERA else CameraSelector.DEFAULT_BACK_CAMERA
        if (runCatching { provider.hasCamera(preferred) }.getOrDefault(false)) {
            return preferred to useFrontCamera
        }
        val alternate = if (useFrontCamera) CameraSelector.DEFAULT_BACK_CAMERA else CameraSelector.DEFAULT_FRONT_CAMERA
        if (runCatching { provider.hasCamera(alternate) }.getOrDefault(false)) {
            return alternate to !useFrontCamera
        }
        val firstInfo = provider.availableCameraInfos.firstOrNull() ?: return null
        val fallbackSelector = CameraSelector.Builder()
            .addCameraFilter { list -> list.filter { it == firstInfo } }
            .build()
        return fallbackSelector to false
    }

    private fun startCameraPipeline() {
        val pv = previewView ?: return
        val providerFuture = ProcessCameraProvider.getInstance(this)
        providerFuture.addListener({
            val cameraProvider = runCatching { providerFuture.get() }.getOrElse { err ->
                cameraStatusText?.text = "Camera provider error: ${err.message}"
                return@addListener
            }
            cameraProvider.unbindAll()

            val chosen = pickAvailableCamera(cameraProvider)
            if (chosen == null) {
                cameraStatusText?.text = "No physical or emulated camera detected on this device."
                cameraActive = false
                cameraToggleBtn?.text = lbl("start_camera", "Start Camera")
                return@addListener
            }
            val (selector, actualFront) = chosen
            useFrontCamera = actualFront

            val preview = Preview.Builder().build().also {
                it.setSurfaceProvider(pv.surfaceProvider)
            }

            landmarkAnalyzer?.close()
            landmarkAnalyzer = LandmarkAnalyzer(
                context = applicationContext,
                isFrontCamera = { useFrontCamera },
                shouldMirrorSelfie = { mirrorSelfie },
                sessionToken = { token },
                onPrediction = { snap -> mainHandler.post { applyPredictionSnapshot(snap) } },
                onError = { err -> mainHandler.post { cameraStatusText?.text = err } }
            )

            val analysis = ImageAnalysis.Builder()
                .setOutputImageFormat(ImageAnalysis.OUTPUT_IMAGE_FORMAT_RGBA_8888)
                .setBackpressureStrategy(ImageAnalysis.STRATEGY_KEEP_ONLY_LATEST)
                .build().also {
                    it.setAnalyzer(cameraExecutor, landmarkAnalyzer!!)
                }

            val fullBindOk = runCatching {
                cameraProvider.bindToLifecycle(this, selector, preview, analysis)
            }.isSuccess

            if (fullBindOk) {
                cameraActive = true
                cameraToggleBtn?.text = "Pause Camera"
                cameraStatusText?.text = if (useFrontCamera) {
                    "Live Front Camera · Offline HandLandmarker + BiLSTM active"
                } else {
                    "Live Camera · Offline HandLandmarker + BiLSTM active"
                }
            } else {
                // Fallback: bind visual Preview alone if an emulator rejects concurrent ImageAnalysis.
                runCatching {
                    cameraProvider.unbindAll()
                    cameraProvider.bindToLifecycle(this, selector, preview)
                    cameraActive = true
                    cameraToggleBtn?.text = "Pause Camera"
                    cameraStatusText?.text = "Camera Preview active (use sign pad below on this hardware)"
                }.onFailure { err ->
                    cameraActive = false
                    cameraToggleBtn?.text = lbl("start_camera", "Start Camera")
                    cameraStatusText?.text = "Camera unavailable: ${err.message}"
                }
            }
        }, ContextCompat.getMainExecutor(this))
    }

    private fun stopCameraPipeline() {
        cameraActive = false
        cameraToggleBtn?.text = lbl("start_camera", "Start Camera")
        cameraStatusText?.text = "Camera paused — tap Start Camera"
        runCatching {
            val provider = ProcessCameraProvider.getInstance(this).get()
            provider.unbindAll()
        }
        landmarkAnalyzer?.close()
        landmarkAnalyzer = null
    }

    private fun applyPredictionSnapshot(snap: JSONObject) {
        if (!snap.optBoolean("ok", false)) return
        val priText = snap.optString("primary_text", "")
        val secText = snap.optString("secondary_text", "")
        val leftOk = snap.optBoolean("left_hand_ok", false)
        val rightOk = snap.optBoolean("right_hand_ok", false)
        val conf = (snap.optDouble("confidence", 0.0) * 100.0).toInt()
        val ms = snap.optDouble("inference_ms", 0.0)
        val state = snap.optString("state", "idle")
        val topK = snap.optJSONArray("top_k")

        val topStr = if (topK != null && topK.length() > 0) {
            val top0 = topK.getJSONObject(0)
            "${top0.optString("label")} (${(top0.optDouble("confidence", 0.0) * 100).toInt()}%)"
        } else {
            state
        }

        modelDebugView?.text = String.format(
            "Hands: %s · %.1fms · Top-1: %s · %d%%",
            if (leftOk || rightOk) "DETECTED" else "--",
            ms,
            topStr,
            conf
        )

        if (priText.isNotBlank()) {
            currentPrimaryCaption = priText
            currentSecondaryCaption = secText
            primaryCaptionView?.text = priText
            secondaryCaptionView?.text = secText
            if (autoSpeak && state == "sign_locked" && priText != lastAutoSpoken) {
                lastAutoSpoken = priText
                speechHelper.speak(priText, primaryLang, speechSpeed)
            }
        }
    }

    // -------------------------------------------------------------------------
    // HISTORY TAB
    // -------------------------------------------------------------------------
    private fun buildHistoryTab(col: LinearLayout, p: ThemePalette) {
        val filterRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        fun fBtn(id: String, label: String) {
            filterRow.addView(styledBtn(label, historyFilter == id, p).apply {
                setOnClickListener { historyFilter = id; renderWorkspace() }
            }, LinearLayout.LayoutParams(0, p.dp(this, 38f), 1f).apply { marginEnd = p.dp(this@MainActivity, 5f) })
        }
        fBtn("all", "All")
        fBtn("ta", "தமிழ்")
        fBtn("en", "English")
        fBtn("saved", "Saved")
        col.addView(filterRow)

        val listBox = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        col.addView(listBox, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
            topMargin = p.dp(this@MainActivity, 12f)
        })

        ioExecutor.execute {
            val res = SignSpeakBridge.call("history") {
                put("token", token)
                put("saved_only", historyFilter == "saved")
                put("limit", 50)
            }
            mainHandler.post {
                if (!res.optBoolean("ok", false)) return@post
                val items = res.optJSONArray("items") ?: JSONArray()
                var shown = 0
                for (i in 0 until items.length()) {
                    val it = items.getJSONObject(i)
                    val lang = it.optString("primary_lang", "ta")
                    if (historyFilter == "ta" && lang != "ta") continue
                    if (historyFilter == "en" && lang != "en") continue
                    shown++

                    val id = it.optLong("id")
                    val saved = it.optBoolean("saved", false)
                    val pText = it.optString("primary_text")
                    val sText = it.optString("secondary_text")

                    val card = LinearLayout(this).apply {
                        orientation = LinearLayout.VERTICAL
                        setPadding(p.dp(context, 14f), p.dp(context, 12f), p.dp(context, 14f), p.dp(context, 12f))
                        background = p.cardDrawable(context, p.surface, p.border, 14f, 1f)
                    }
                    card.addView(TextView(this).apply {
                        text = pText
                        setTextColor(p.ink)
                        textSize = 16f
                        typeface = Typeface.DEFAULT_BOLD
                    })
                    if (sText.isNotBlank()) {
                        card.addView(TextView(this).apply {
                            text = sText
                            setTextColor(p.ink2)
                            textSize = 13f
                            setPadding(0, p.dp(context, 2f), 0, p.dp(context, 8f))
                        })
                    }
                    val btns = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
                    btns.addView(styledBtn("Speak", true, p).apply {
                        setOnClickListener { speechHelper.speak(pText, lang, speechSpeed) }
                    }, LinearLayout.LayoutParams(0, p.dp(this, 36f), 1f).apply { marginEnd = p.dp(this@MainActivity, 6f) })
                    btns.addView(styledBtn(if (saved) "Starred ★" else "Save ☆", false, p).apply {
                        setOnClickListener {
                            SignSpeakBridge.call("set_saved") {
                                put("token", token); put("id", id); put("saved", !saved)
                            }
                            renderWorkspace()
                        }
                    }, LinearLayout.LayoutParams(0, p.dp(this, 36f), 1f).apply { marginEnd = p.dp(this@MainActivity, 6f) })
                    btns.addView(styledBtn("Delete", false, p).apply {
                        setOnClickListener {
                            SignSpeakBridge.call("delete_history") { put("token", token); put("id", id) }
                            renderWorkspace()
                        }
                    }, LinearLayout.LayoutParams(0, p.dp(this, 36f), 0.9f))
                    card.addView(btns)
                    listBox.addView(card, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
                        bottomMargin = p.dp(this@MainActivity, 8f)
                    })
                }
                if (shown == 0) {
                    listBox.addView(TextView(this).apply {
                        text = "No saved sentences yet for this filter."
                        setTextColor(p.ink3)
                        textSize = 14f
                        setPadding(p.dp(context, 8f), p.dp(context, 24f), p.dp(context, 8f), 0)
                    })
                }
            }
        }
    }

    // -------------------------------------------------------------------------
    // SETTINGS TAB
    // -------------------------------------------------------------------------
    private fun buildSettingsTab(col: LinearLayout, p: ThemePalette) {
        fun section(title: String) {
            col.addView(TextView(this).apply {
                text = title
                setTextColor(p.accent)
                textSize = 11f
                typeface = Typeface.DEFAULT_BOLD
                setPadding(0, p.dp(context, 14f), 0, p.dp(context, 6f))
            })
        }

        section("PRIMARY AUDIO LANGUAGE")
        val langRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        langRow.addView(styledBtn("தமிழ் (ta)", primaryLang == "ta", p).apply {
            setOnClickListener { updateBackendPref("primary_language", "ta") }
        }, LinearLayout.LayoutParams(0, p.dp(this, 42f), 1f).apply { marginEnd = p.dp(this@MainActivity, 6f) })
        langRow.addView(styledBtn("English (en)", primaryLang == "en", p).apply {
            setOnClickListener { updateBackendPref("primary_language", "en") }
        }, LinearLayout.LayoutParams(0, p.dp(this, 42f), 1f))
        col.addView(langRow)

        section("APPEARANCE THEME")
        val themeRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        themeRow.addView(styledBtn("Obsidian Dark", themeMode == "dark", p).apply {
            setOnClickListener { updateBackendPref("theme_mode", "dark") }
        }, LinearLayout.LayoutParams(0, p.dp(this, 42f), 1f).apply { marginEnd = p.dp(this@MainActivity, 6f) })
        themeRow.addView(styledBtn("Daylight Light", themeMode == "light", p).apply {
            setOnClickListener { updateBackendPref("theme_mode", "light") }
        }, LinearLayout.LayoutParams(0, p.dp(this, 42f), 1f))
        col.addView(themeRow)

        section("SPEECH SPEED & ANDROID VOICE CHECK")
        val spdRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        for (spd in floatArrayOf(0.75f, 1.0f, 1.25f, 1.5f)) {
            val active = kotlin.math.abs(speechSpeed - spd) < 0.05f
            spdRow.addView(styledBtn("${spd}x", active, p).apply {
                setOnClickListener {
                    SignSpeakBridge.call("update_prefs") {
                        put("token", token); put("speech_speed", spd.toDouble())
                    }
                    speechSpeed = spd
                    renderWorkspace()
                }
            }, LinearLayout.LayoutParams(0, p.dp(this, 40f), 1f).apply { marginEnd = p.dp(this@MainActivity, 4f) })
        }
        col.addView(spdRow)
        col.addView(styledBtn("Test Spoken Voice (${if (primaryLang == "ta") "தமிழ் ta-IN" else "English en-IN"})", false, p).apply {
            setOnClickListener {
                val sample = if (primaryLang == "ta") {
                    "வணக்கம். நான் சைன்ஸ்பீக் மூலமாகப் பேசுகிறேன்."
                } else {
                    "Hello. SignSpeak voice output is active."
                }
                speechHelper.speak(sample, primaryLang, speechSpeed)
            }
        }, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, p.dp(this, 42f)).apply {
            topMargin = p.dp(this@MainActivity, 8f)
        })

        section("RECOGNITION & ACCESSIBILITY")
        fun toggleBox(label: String, checked: Boolean, onToggle: (Boolean) -> Unit) {
            val cb = CheckBox(this).apply {
                text = label
                isChecked = checked
                setTextColor(p.ink)
                textSize = 14f
                setOnCheckedChangeListener { _, v -> onToggle(v) }
            }
            col.addView(cb)
        }
        toggleBox("Auto-speak completed words", autoSpeak) { v ->
            autoSpeak = v
            SignSpeakBridge.call("update_prefs") { put("token", token); put("auto_speak", v) }
        }
        toggleBox("Haptic pulses on SOS & lock", hapticsEnabled) { v ->
            hapticsEnabled = v
            helpButtonView?.hapticsEnabled = v
            SignSpeakBridge.call("update_prefs") { put("token", token); put("haptics", v) }
        }
        toggleBox("Mirror selfie camera hands", mirrorSelfie) { v -> mirrorSelfie = v }

        section("SOS HELP RING (HOLD DURATION & HAND SIDE)")
        val durRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        for (ms in longArrayOf(2000L, 3000L, 4000L)) {
            durRow.addView(styledBtn("${ms / 1000}s Hold", helpHoldMs == ms, p).apply {
                setOnClickListener {
                    SignSpeakBridge.call("update_prefs") { put("token", token); put("help_hold_ms", ms) }
                    helpHoldMs = ms
                    renderWorkspace()
                }
            }, LinearLayout.LayoutParams(0, p.dp(this, 38f), 1f).apply { marginEnd = p.dp(this@MainActivity, 4f) })
        }
        col.addView(durRow)

        val sideRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        sideRow.addView(styledBtn("HELP Left Hand", helpSide == "left", p).apply {
            setOnClickListener {
                helpSide = "left"; prefsStore.edit().putString("help_side", "left").apply(); renderWorkspace()
            }
        }, LinearLayout.LayoutParams(0, p.dp(this, 38f), 1f).apply { marginEnd = p.dp(this@MainActivity, 6f) })
        sideRow.addView(styledBtn("HELP Right Hand", helpSide == "right", p).apply {
            setOnClickListener {
                helpSide = "right"; prefsStore.edit().putString("help_side", "right").apply(); renderWorkspace()
            }
        }, LinearLayout.LayoutParams(0, p.dp(this, 38f), 1f))
        col.addView(sideRow, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
            topMargin = p.dp(this@MainActivity, 6f)
        })

        section("EMERGENCY GUARDIAN CONTACT")
        val gNameEdit = makeInput("Guardian name", p).apply { setText(guardianName) }
        val gPhoneEdit = makeInput("Guardian phone (+91...)", p, phone = true).apply { setText(guardianPhone) }
        col.addView(gNameEdit)
        col.addView(gPhoneEdit)
        col.addView(styledBtn("Update Guardian Details", false, p).apply {
            setOnClickListener {
                val r = SignSpeakBridge.call("update_guardian") {
                    put("token", token)
                    put("name", gNameEdit.text.toString().trim())
                    put("phone", gPhoneEdit.text.toString().trim())
                }
                if (r.optBoolean("ok", false)) {
                    syncGuardianFromBackend()
                    toast("Guardian contact updated")
                } else {
                    toast(r.optString("error", "Invalid guardian phone/name"))
                }
            }
        }, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, p.dp(this, 42f)).apply {
            topMargin = p.dp(this@MainActivity, 8f)
        })

        col.addView(styledBtn("Log out ($username)", false, p).apply {
            setTextColor(p.danger)
            setOnClickListener {
                SignSpeakBridge.call("logout") { put("token", token) }
                token = ""
                prefsStore.edit().clear().apply()
                stopCameraPipeline()
                renderAuthScreen(false)
            }
        }, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, p.dp(this, 46f)).apply {
            topMargin = p.dp(this@MainActivity, 20f)
        })
    }

    private fun toggleOutputLanguage(target: String? = null) {
        val next = target ?: if (primaryLang == "ta") "en" else "ta"
        if (next == primaryLang) return
        updateBackendPref("primary_language", next)
        toast(if (next == "ta") "Output: தமிழ் (Tamil TTS)" else "Output: English (EN TTS)")
    }

    private fun updateBackendPref(key: String, value: String) {
        val prevLang = primaryLang
        val r = SignSpeakBridge.call("update_prefs") {
            put("token", token)
            put(key, value)
        }
        if (r.optBoolean("ok", false)) {
            applyPrefsJson(r.getJSONObject("preferences"))
            if (key == "primary_language" && prevLang != primaryLang &&
                (currentPrimaryCaption.isNotBlank() || currentSecondaryCaption.isNotBlank())
            ) {
                val tmp = currentPrimaryCaption
                currentPrimaryCaption = currentSecondaryCaption
                currentSecondaryCaption = tmp
                lastAutoSpoken = currentPrimaryCaption
            }
            loadLabels()
            renderWorkspace()
        }
    }

    // =========================================================================
    // OVERLAY 1: 180° FLIP SHOW & SPEAK FOR ACROSS-THE-COUNTER LISTENERS
    // =========================================================================
    private fun showFlip180Overlay(pri: String, sec: String) {
        val p = pal()
        val overlay = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER
            setBackgroundColor(p.bg)
            setPadding(p.dp(context, 24f), p.dp(context, 24f), p.dp(context, 24f), p.dp(context, 24f))
        }
        val rotatedCard = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER
            rotation = 180f
            setPadding(p.dp(context, 20f), p.dp(context, 28f), p.dp(context, 20f), p.dp(context, 28f))
            background = p.cardDrawable(context, p.surface, p.borderStrong, 18f, 2f)
        }
        val displayPrimary = pri.ifBlank { lbl("bystander_help_title", "நான் காது கேளாதவர் — உதவி தேவை") }
        val displaySec = sec.ifBlank { "I am using SignSpeak to communicate." }
        rotatedCard.addView(TextView(this).apply {
            text = displayPrimary
            setTextColor(p.ink)
            textSize = 26f
            typeface = Typeface.DEFAULT_BOLD
            gravity = Gravity.CENTER
        })
        rotatedCard.addView(TextView(this).apply {
            text = displaySec
            setTextColor(p.ink2)
            textSize = 16f
            gravity = Gravity.CENTER
            setPadding(0, p.dp(context, 10f), 0, 0)
        })
        overlay.addView(rotatedCard, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))

        overlay.addView(styledBtn("Close Listener View", true, p).apply {
            setOnClickListener { rootFrame.removeView(overlay) }
        }, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, p.dp(this, 48f)).apply {
            topMargin = p.dp(this@MainActivity, 14f)
        })
        rootFrame.addView(overlay, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
    }

    // =========================================================================
    // OVERLAY 2: ZERO-CONFIRMATION GUARDIAN SOS SMS + GPS + BYSTANDER CARD
    // =========================================================================
    private fun triggerEmergencySos() {
        val p = pal()
        val overlay = ScrollView(this).apply { setBackgroundColor(p.bg) }
        val col = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(p.dp(context, 20f), p.dp(context, 28f), p.dp(context, 20f), p.dp(context, 28f))
        }

        val banner = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(p.dp(context, 18f), p.dp(context, 20f), p.dp(context, 18f), p.dp(context, 20f))
            background = p.cardDrawable(context, Color.parseColor("#DC2626"), Color.parseColor("#FCA5A5"), 18f, 1.5f)
        }
        banner.addView(TextView(this).apply {
            text = "EMERGENCY · அவசரம்"
            setTextColor(Color.WHITE)
            textSize = 12f
            typeface = Typeface.DEFAULT_BOLD
        })
        banner.addView(TextView(this).apply {
            text = "நான் காது கேளாதவர் — உதவி தேவை"
            setTextColor(Color.WHITE)
            textSize = 24f
            typeface = Typeface.DEFAULT_BOLD
            setPadding(0, p.dp(context, 6f), 0, p.dp(context, 4f))
        })
        banner.addView(TextView(this).apply {
            text = "I am Deaf — Please help me"
            setTextColor(Color.WHITE)
            textSize = 16f
            typeface = Typeface.DEFAULT_BOLD
        })
        col.addView(banner)

        val statusCard = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(p.dp(context, 16f), p.dp(context, 16f), p.dp(context, 16f), p.dp(context, 16f))
            background = p.cardDrawable(context, p.surface, p.border, 16f, 1f)
        }
        val statusTitle = TextView(this).apply {
            text = "Acquiring GPS & dispatching cellular SMS to Guardian..."
            setTextColor(p.ink)
            textSize = 15f
            typeface = Typeface.DEFAULT_BOLD
        }
        val smsBodyView = TextView(this).apply {
            text = ""
            setTextColor(p.ink2)
            textSize = 13f
            setPadding(0, p.dp(context, 8f), 0, p.dp(context, 8f))
        }
        statusCard.addView(statusTitle)
        statusCard.addView(smsBodyView)
        col.addView(statusCard, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
            topMargin = p.dp(this@MainActivity, 14f)
        })

        var resolvedPhone = guardianPhone
        var resolvedSms = ""

        val fallbackBtn = styledBtn("Open SMS App (Fallback)", true, p).apply {
            visibility = View.GONE
            setOnClickListener {
                if (resolvedPhone.isNotBlank() && resolvedSms.isNotBlank()) {
                    EmergencyHelper.openSmsComposer(this@MainActivity, resolvedPhone, resolvedSms)
                }
            }
        }
        col.addView(fallbackBtn, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, p.dp(this, 48f)).apply {
            topMargin = p.dp(this@MainActivity, 12f)
        })

        val callRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        callRow.addView(styledBtn("Call Guardian", false, p).apply {
            setOnClickListener {
                if (resolvedPhone.isNotBlank()) EmergencyHelper.openDialer(this@MainActivity, resolvedPhone)
            }
        }, LinearLayout.LayoutParams(0, p.dp(this, 44f), 1f).apply { marginEnd = p.dp(this@MainActivity, 6f) })
        callRow.addView(styledBtn("Call 112", false, p).apply {
            setOnClickListener { EmergencyHelper.openDialer(this@MainActivity, "112") }
        }, LinearLayout.LayoutParams(0, p.dp(this, 44f), 1f))
        col.addView(callRow, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
            topMargin = p.dp(this@MainActivity, 8f)
        })

        col.addView(styledBtn("Close Emergency Screen", false, p).apply {
            setOnClickListener { rootFrame.removeView(overlay) }
        }, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, p.dp(this, 46f)).apply {
            topMargin = p.dp(this@MainActivity, 16f)
        })

        overlay.addView(col)
        rootFrame.addView(overlay, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))

        EmergencyHelper.resolveQuickLocation(this) { gps ->
            ioExecutor.execute {
                val res = SignSpeakBridge.call("trigger_help") {
                    put("token", token)
                    if (gps.hasFix) {
                        put("latitude", gps.latitude)
                        put("longitude", gps.longitude)
                        put("accuracy_m", gps.accuracyM.toDouble())
                        put("location_stale", gps.isStale)
                    }
                }
                mainHandler.post {
                    if (!res.optBoolean("ok", false)) {
                        statusTitle.text = res.optString("error", "Could not dispatch SOS")
                        statusTitle.setTextColor(p.danger)
                        return@post
                    }
                    resolvedPhone = res.optString("guardian_phone", guardianPhone)
                    resolvedSms = res.optString("sms_preview", "")
                    val gName = res.optString("guardian_name", "Guardian")
                    smsBodyView.text = "Guardian: $gName ($resolvedPhone)\nGPS: ${res.optString("location_status")}\n\n$resolvedSms"

                    EmergencyHelper.sendDirectMultipartSms(
                        context = this@MainActivity,
                        phone = resolvedPhone,
                        body = resolvedSms
                    ) { ok, msg ->
                        mainHandler.post {
                            statusTitle.text = msg
                            statusTitle.setTextColor(if (ok) p.ok else p.danger)
                            fallbackBtn.visibility = if (ok) View.GONE else View.VISIBLE
                        }
                    }
                }
            }
        }
    }

    private fun hasPerm(perm: String): Boolean =
        ContextCompat.checkSelfPermission(this, perm) == PackageManager.PERMISSION_GRANTED

    private fun toast(msg: String) {
        Toast.makeText(this, msg, Toast.LENGTH_SHORT).show()
    }

    private fun makeInput(
        hintText: String,
        p: ThemePalette,
        isPassword: Boolean = false,
        phone: Boolean = false
    ): EditText = EditText(this).apply {
        hint = hintText
        setHintTextColor(p.ink3)
        setTextColor(p.ink)
        textSize = 14f
        setPadding(p.dp(context, 12f), p.dp(context, 11f), p.dp(context, 12f), p.dp(context, 11f))
        background = p.cardDrawable(context, p.raised, p.border, 10f, 1f)
        inputType = when {
            isPassword -> InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_PASSWORD
            phone -> InputType.TYPE_CLASS_PHONE
            else -> InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
        }
        layoutParams = LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
            topMargin = p.dp(this@MainActivity, 8f)
        }
    }

    private fun styledBtn(label: String, primary: Boolean, p: ThemePalette): Button = Button(this).apply {
        text = label
        isAllCaps = false
        textSize = 13f
        typeface = Typeface.DEFAULT_BOLD
        setTextColor(if (primary) p.accentInk else p.ink)
        background = p.cardDrawable(context, if (primary) p.accent else p.raised, p.border, 10f, 1f)
    }
}
