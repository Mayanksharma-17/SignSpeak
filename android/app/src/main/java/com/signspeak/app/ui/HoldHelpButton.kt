package com.signspeak.app.ui

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.view.MotionEvent
import android.view.View
import kotlin.math.min

/**
 * Tactile 2s-4s hold-to-send SOS button with a smoothly rotating circular progress ring
 * and escalating hardware vibration pulses. Sends directly upon reaching 100%.
 */
class HoldHelpButton(context: Context) : View(context) {

    var holdDurationMs: Long = 3000L
    var hapticsEnabled: Boolean = true
    var labelText: String = "HELP"
        set(value) {
            field = value
            invalidate()
        }
    var onHoldProgress: ((Float) -> Unit)? = null
    var onHoldCancelled: (() -> Unit)? = null
    var onHelpTriggered: (() -> Unit)? = null

    private val handler = Handler(Looper.getMainLooper())
    private var holding = false
    private var completed = false
    private var startMs = 0L
    private var progress = 0f
    private var lastTickStep = -1

    private val bgPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.parseColor("#DC2626")
        style = Paint.Style.FILL
    }
    private val ringBgPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.parseColor("#44FFFFFF")
        style = Paint.Style.STROKE
    }
    private val ringPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.parseColor("#FDE047")
        style = Paint.Style.STROKE
        strokeCap = Paint.Cap.ROUND
    }
    private val textPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.WHITE
        textAlign = Paint.Align.CENTER
        isFakeBoldText = true
    }
    private val arcRect = RectF()

    private val tickRunnable = object : Runnable {
        override fun run() {
            if (!holding) return
            val elapsed = System.currentTimeMillis() - startMs
            progress = (elapsed.toFloat() / holdDurationMs.coerceAtLeast(1500L)).coerceIn(0f, 1f)
            onHoldProgress?.invoke(progress)

            // Fire subtle escalating haptics every ~350ms while holding.
            val step = (elapsed / 350L).toInt()
            if (step > lastTickStep) {
                lastTickStep = step
                pulse((18 + step * 8).coerceAtMost(70))
            }

            invalidate()
            if (progress >= 1f && !completed) {
                completed = true
                holding = false
                pulse(180)
                onHelpTriggered?.invoke()
                progress = 0f
                invalidate()
                return
            }
            handler.postDelayed(this, 16L)
        }
    }

    init {
        isClickable = true
        contentDescription = "Emergency HELP button. Press and hold for 3 seconds to alert guardian."
        setOnTouchListener { _, ev ->
            when (ev.actionMasked) {
                MotionEvent.ACTION_DOWN -> {
                    parent?.requestDisallowInterceptTouchEvent(true)
                    holding = true
                    completed = false
                    startMs = System.currentTimeMillis()
                    lastTickStep = -1
                    progress = 0f
                    pulse(24)
                    handler.removeCallbacks(tickRunnable)
                    handler.post(tickRunnable)
                    true
                }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                    parent?.requestDisallowInterceptTouchEvent(false)
                    if (holding && !completed) {
                        holding = false
                        progress = 0f
                        handler.removeCallbacks(tickRunnable)
                        onHoldCancelled?.invoke()
                        invalidate()
                    }
                    true
                }
                else -> false
            }
        }
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        val cx = width / 2f
        val cy = height / 2f
        val density = resources.displayMetrics.density
        val strokeW = 4.5f * density
        ringBgPaint.strokeWidth = strokeW
        ringPaint.strokeWidth = strokeW

        val outerR = min(cx, cy) - strokeW
        canvas.drawCircle(cx, cy, outerR - 3f * density, bgPaint)

        arcRect.set(cx - outerR, cy - outerR, cx + outerR, cy + outerR)
        canvas.drawArc(arcRect, 0f, 360f, false, ringBgPaint)

        if (progress > 0f) {
            val startAngle = -90f + (progress * 360f * 0.65f)
            canvas.drawArc(arcRect, startAngle, progress * 360f, false, ringPaint)
        }

        textPaint.textSize = 13.5f * density
        val textY = cy - (textPaint.descent() + textPaint.ascent()) / 2f
        canvas.drawText(labelText, cx, textY, textPaint)
    }

    @Suppress("DEPRECATION")
    private fun pulse(ms: Int) {
        if (!hapticsEnabled) return
        runCatching {
            val vib: Vibrator? = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                context.getSystemService(VibratorManager::class.java)?.defaultVibrator
            } else {
                context.getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator
            }
            vib?.let {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                    it.vibrate(VibrationEffect.createOneShot(ms.toLong(), VibrationEffect.DEFAULT_AMPLITUDE))
                } else {
                    it.vibrate(ms.toLong())
                }
            }
        }
    }
}
