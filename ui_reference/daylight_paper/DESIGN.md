---
name: Daylight Paper
colors:
  surface: '#fcf8fb'
  surface-dim: '#dcd9dc'
  surface-bright: '#fcf8fb'
  surface-container-lowest: '#ffffff'
  surface-container-low: '#f6f3f5'
  surface-container: '#f0edf0'
  surface-container-high: '#eae7ea'
  surface-container-highest: '#e5e1e4'
  on-surface: '#1b1b1d'
  on-surface-variant: '#5b403a'
  inverse-surface: '#313032'
  inverse-on-surface: '#f3f0f2'
  outline: '#8f7068'
  outline-variant: '#e4beb5'
  surface-tint: '#b32a00'
  primary: '#af2900'
  on-primary: '#ffffff'
  primary-container: '#d63c10'
  on-primary-container: '#fffbff'
  inverse-primary: '#ffb4a2'
  secondary: '#006c4b'
  on-secondary: '#ffffff'
  secondary-container: '#95f2c6'
  on-secondary-container: '#00714e'
  tertiary: '#005da6'
  on-tertiary: '#ffffff'
  tertiary-container: '#0076d0'
  on-tertiary-container: '#fdfcff'
  error: '#ba1a1a'
  on-error: '#ffffff'
  error-container: '#ffdad6'
  on-error-container: '#93000a'
  primary-fixed: '#ffdbd2'
  primary-fixed-dim: '#ffb4a2'
  on-primary-fixed: '#3c0800'
  on-primary-fixed-variant: '#891e00'
  secondary-fixed: '#98f5c9'
  secondary-fixed-dim: '#7cd9ae'
  on-secondary-fixed: '#002114'
  on-secondary-fixed-variant: '#005138'
  tertiary-fixed: '#d3e4ff'
  tertiary-fixed-dim: '#a3c9ff'
  on-tertiary-fixed: '#001c38'
  on-tertiary-fixed-variant: '#004882'
  background: '#fcf8fb'
  on-background: '#1b1b1d'
  surface-variant: '#e5e1e4'
typography:
  headline-xl:
    fontFamily: Space Grotesk
    fontSize: 40px
    fontWeight: '700'
    lineHeight: 44px
    letterSpacing: -0.03em
  headline-xl-mobile:
    fontFamily: Space Grotesk
    fontSize: 32px
    fontWeight: '700'
    lineHeight: 36px
    letterSpacing: -0.03em
  headline-lg:
    fontFamily: Space Grotesk
    fontSize: 28px
    fontWeight: '700'
    lineHeight: 32px
    letterSpacing: -0.02em
  headline-md:
    fontFamily: Space Grotesk
    fontSize: 22px
    fontWeight: '700'
    lineHeight: 28px
    letterSpacing: -0.02em
  headline-sm:
    fontFamily: Space Grotesk
    fontSize: 18px
    fontWeight: '700'
    lineHeight: 24px
    letterSpacing: -0.01em
  body-lg:
    fontFamily: DM Sans
    fontSize: 18px
    fontWeight: '500'
    lineHeight: 26px
    letterSpacing: 0em
  body-md:
    fontFamily: DM Sans
    fontSize: 16px
    fontWeight: '400'
    lineHeight: 24px
    letterSpacing: 0em
  body-sm:
    fontFamily: DM Sans
    fontSize: 14px
    fontWeight: '400'
    lineHeight: 20px
    letterSpacing: 0em
  label-lg:
    fontFamily: JetBrains Mono
    fontSize: 13px
    fontWeight: '600'
    lineHeight: 16px
    letterSpacing: 0.08em
  label-md:
    fontFamily: JetBrains Mono
    fontSize: 11px
    fontWeight: '500'
    lineHeight: 14px
    letterSpacing: 0.08em
  label-sm:
    fontFamily: JetBrains Mono
    fontSize: 10px
    fontWeight: '500'
    lineHeight: 12px
    letterSpacing: 0.1em
rounded:
  sm: 0.125rem
  DEFAULT: 0.25rem
  md: 0.375rem
  lg: 0.5rem
  xl: 0.75rem
  full: 9999px
spacing:
  gutter: 0.75rem
  margin: 1rem
  space-xs: 0.25rem
  space-sm: 0.5rem
  space-md: 1rem
  space-lg: 1.5rem
  space-xl: 2rem
---

## Brand & Style
This design system powers an offline-first Indian Sign Language (ISL) to Speech Android application engineered for bright, direct sunlight on Chennai streets. The target audience relies on immediate, unambiguous, one-handed or rapid-glance communication in high-glare outdoor environments where screen washout is a constant barrier.

The aesthetic fuses Braun industrial utility, Teenage Engineering tactile precision, and Japanese transit-signage clarity. Every surface, label, and control is stripped of decorative ornament to prioritize legibility, instant state recognition, and zero-latency interaction.

- **Style:** Minimalism + High-Contrast Industrial Utility. Strictly flat, light-mode only. Zero shadows, zero backdrop blurs, zero gradients.
- **Emotional Response:** Calm authority, mechanical reliability, and effortless legibility under harsh daylight.

## Colors
The palette is calibrated for maximum contrast against a warm, glare-reducing archival paper canvas (`#F4F2EC`). Pure white (`#FFFFFF`) is avoided to prevent harsh specular glare outdoors.

- **Canvas & Surfaces:**
  - Primary Canvas: `#F4F2EC` (Warm Archival Paper)
  - Elevated Surface / Keycaps: `#ECE9E0` (Tactile Keycap)
  - Hairline Borders: `#D6D2C7` (Archival Rule)
- **Ink & Typography:**
  - Primary Ink: `#0E0E10` (Carbon Ink) — used for all primary headlines, body text, and active icons.
  - Secondary Ink: `#52525B` (Slate Ink) — used for supporting descriptions and secondary metadata.
  - Micro-label Ink: `#666670` (Mono Label Ink) — used for uppercase technical labels, timestamps, and status codes.
- **Semantic & Action:**
  - Primary CTA: `#E04318` (Brand Vermilion) paired strictly with `#F4F2EC` text/icons for high-urgency actions such as live translation triggers and speech playback.
  - Offline Verified: `#0D7A56` (Forest Jade) — indicates on-device model readiness, offline verification, and successful recognition states.

## Typography
The typographic system pairs geometric authority with technical precision and bilingual clarity:

- **Headlines (`Space Grotesk`):** Bold, tightly tracked (`-0.02em` to `-0.03em`) for immediate visual anchoring in transit-signage style.
- **Body (`DM Sans`):** Clean, open-counter geometric sans for effortless reading of translated phrases and instructions.
- **Micro-Labels (`JetBrains Mono`):** Always rendered in uppercase with wide tracking (`0.08em`–`0.1em`) for status indicators, offline model badges, and hardware-style keycap labels.
- **Tamil Script (`Noto Sans Tamil`):** Used as the mandatory fallback/companion font for all Tamil translations and bilingual UI elements, matched in weight and optical scale to `DM Sans` and `Space Grotesk` so English and Tamil sit harmoniously side by side.

## Layout & Spacing
The layout uses a **fluid grid** engineered for Android mobile viewports, maximizing usable screen area for the live camera viewfinder and large, thumb-friendly speech output controls.

- **Grid & Rhythm:** A 4-column fluid grid on mobile (expanding to 8 columns on tablet) with `12px` (`0.75rem`) gutters and `16px` (`1rem`) outer margins.
- **Touch Targets:** All interactive elements must maintain a minimum `48dp` × `48dp` hit area, with `space-sm` (`0.5rem`) minimum separation between adjacent controls to prevent mis-taps while walking.
- **Adaptation:**
  - **Mobile (< 600dp):** Single-column stacked layout; camera viewfinder and primary Vermilion CTA anchored in the lower thumb zone.
  - **Tablet (≥ 600dp):** Split-pane layout with the live ISL camera feed on the left and the bilingual transcript/speech controls on the right, using `1.5rem` outer margins.

## Elevation & Depth
This design system is strictly flat: **zero shadows, zero backdrop blurs, and zero gradients**.

Visual hierarchy and spatial separation are achieved exclusively through:
1. **Tonal Surface Stepping:** Placing `#ECE9E0` keycap surfaces on top of the `#F4F2EC` archival paper canvas.
2. **Hairline Borders:** `1px` solid `#D6D2C7` structural rules that define card boundaries, list dividers, and input frames with crisp, architectural precision.
3. **High-Contrast Ink & Fill:** Using `#0E0E10` carbon ink and `#E04318` Brand Vermilion fills to pull primary actions forward without artificial depth.

## Shapes
The shape language is **Soft (`roundedness: 1`)**, featuring crisp `4px` (`0.25rem`) corner radii on standard buttons, inputs, and keycaps, and `8px` (`0.5rem`) on larger cards and camera viewfinders. This subtle softening echoes machined hardware keycaps while preserving the taut, grid-aligned discipline of Japanese transit signage.

## Components

- **Buttons:**
  - *Primary CTA:* Solid `#E04318` (Brand Vermilion) fill, `#F4F2EC` text in `Space Grotesk` Bold, `0.25rem` radius, `1px` solid `#E04318` border. Zero shadow.
  - *Secondary / Keycap Button:* `#ECE9E0` fill, `#0E0E10` text, `1px` solid `#D6D2C7` hairline border, `0.25rem` radius.
  - *Pressed State:* Instantaneous inversion or 10% darker fill (`#D8D4C9` for keycaps, `#C43812` for Vermilion) with no transition lag.
- **Chips (Language & Status):**
  - Compact `0.25rem` radius pills with `1px` solid `#D6D2C7` border.
  - *Offline Verified Chip:* `#0D7A56` (Forest Jade) dot/icon paired with `JetBrains Mono` uppercase label (`OFFLINE READY`) in `#0D7A56` on `#ECE9E0` or `#F4F2EC`.
- **Lists:**
  - Full-width rows on `#F4F2EC` separated by `1px` solid `#D6D2C7` horizontal rules. Generous `space-md` (`1rem`) vertical padding for easy scanning.
- **Checkboxes & Radio Buttons:**
  - `1px` solid `#0E0E10` square (`0.25rem` radius) or circular frames. Selected state fills with `#0E0E10` or `#E04318` with a crisp `#F4F2EC` checkmark/dot.
- **Input Fields:**
  - `#ECE9E0` background, `1px` solid `#D6D2C7` border, `0.25rem` radius. Focused state switches border to `2px` solid `#0E0E10` (no glow).
- **Cards:**
  - `#ECE9E0` surface with `1px` solid `#D6D2C7` border and `0.5rem` radius. Used for translated phrase history and quick-phrase tiles.
- **Product-Specific Components:**
  - *Live ISL Viewfinder Frame:* `0.5rem` radius container with `1px` solid `#0E0E10` border and corner-bracket reticles in `#E04318` when actively signing.
  - *Speech Output Bar:* High-contrast `#ECE9E0` bottom sheet with large `DM Sans` / `Noto Sans Tamil` text, a `JetBrains Mono` confidence/offline badge, and a prominent `#E04318` replay button.