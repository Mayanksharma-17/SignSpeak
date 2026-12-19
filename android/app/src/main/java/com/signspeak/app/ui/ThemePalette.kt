package com.signspeak.app.ui

import android.content.Context
import android.graphics.Color
import android.graphics.drawable.GradientDrawable

/**
 * Dual-theme palette matching Obsidian Signal (Dark) and Daylight Paper (Light).
 * Uses solid high-contrast surfaces and 1dp crisp borders for zero-lag rendering on low-end GPUs.
 */
data class ThemePalette(
    val isDark: Boolean,
    val bg: Int,
    val surface: Int,
    val raised: Int,
    val border: Int,
    val borderStrong: Int,
    val ink: Int,
    val ink2: Int,
    val ink3: Int,
    val accent: Int,
    val accentInk: Int,
    val ok: Int,
    val okBg: Int,
    val danger: Int,
    val dangerBg: Int
) {
    companion object {
        fun of(mode: String): ThemePalette {
            return if (mode == "light") {
                ThemePalette(
                    isDark = false,
                    bg = Color.parseColor("#F6F4EE"),
                    surface = Color.parseColor("#ECE9E1"),
                    raised = Color.parseColor("#E2DED4"),
                    border = Color.parseColor("#CFCAC0"),
                    borderStrong = Color.parseColor("#141417"),
                    ink = Color.parseColor("#111114"),
                    ink2 = Color.parseColor("#3F3F46"),
                    ink3 = Color.parseColor("#595963"),
                    accent = Color.parseColor("#D94116"),
                    accentInk = Color.parseColor("#FFFFFF"),
                    ok = Color.parseColor("#0D7A56"),
                    okBg = Color.parseColor("#DCEEE6"),
                    danger = Color.parseColor("#DC2626"),
                    dangerBg = Color.parseColor("#FEE2E2")
                )
            } else {
                ThemePalette(
                    isDark = true,
                    bg = Color.parseColor("#0A0A0C"),
                    surface = Color.parseColor("#141417"),
                    raised = Color.parseColor("#1D1D22"),
                    border = Color.parseColor("#2D2D35"),
                    borderStrong = Color.parseColor("#484854"),
                    ink = Color.parseColor("#F8F7F4"),
                    ink2 = Color.parseColor("#BCBCC6"),
                    ink3 = Color.parseColor("#9696A2"),
                    accent = Color.parseColor("#F25C2A"),
                    accentInk = Color.parseColor("#0A0A0C"),
                    ok = Color.parseColor("#22C58B"),
                    okBg = Color.parseColor("#11261E"),
                    danger = Color.parseColor("#EF4444"),
                    dangerBg = Color.parseColor("#2B1111")
                )
            }
        }
    }

    fun dp(ctx: Context, value: Float): Int =
        (value * ctx.resources.displayMetrics.density).toInt()

    fun cardDrawable(
        ctx: Context,
        fill: Int = surface,
        stroke: Int = border,
        radiusDp: Float = 16f,
        strokeDp: Float = 1f
    ): GradientDrawable = GradientDrawable().apply {
        shape = GradientDrawable.RECTANGLE
        cornerRadius = valuePx(ctx, radiusDp)
        setColor(fill)
        if (strokeDp > 0f) {
            setStroke(dp(ctx, strokeDp).coerceAtLeast(1), stroke)
        }
    }

    private fun valuePx(ctx: Context, dpVal: Float): Float =
        dpVal * ctx.resources.displayMetrics.density
}
