# SignSpeak — Obsidian Signal Design System

## 1. Brand Essence & Aesthetic
SignSpeak is an **offline-first Indian Sign Language (ISL) to Speech Android app** built for real-world daily communication across India (English & Tamil).
Visual inspiration: **Braun industrial instruments, Leica camera UI, Teenage Engineering, and Nothing OS**.
Never resemble a generic dark-mode SaaS template, AI chatbot, purple-accent starter kit, gaming HUD, or student hackathon prototype.

- **Premium through proportion, typography, and restraint** — zero glow, zero blur, zero glassmorphism, zero gradients, zero neon, zero particles.
- **Instant on low-end Android devices** — strictly flat solid surfaces, crisp 1px hairlines, simple 1.75px stroke line icons, locked 60 FPS layout discipline.
- **Accessibility & WCAG AA/AAA first** — high-contrast bone-white text, dark ink on Signal Vermilion buttons, large 48–56px touch targets, unmistakable hierarchy readable at arm's length or across a counter.

## 2. Color System — Obsidian Signal (Strictly NO Purple / Violet / Lavender / Indigo)
- **Canvas (True OLED Graphite):** `#09090B`
- **Primary Surface / Sheet:** `#111113`
- **Tactile Keycap / Raised Control:** `#1A1A1E`
- **Hairline Border:** `#27272C`
- **Active / Focused Border:** `#3D3D45`
- **Primary Ink (Warm Bone White):** `#F5F4F0`
- **Secondary Ink (Muted Pewter):** `#9A9AA2`
- **Tertiary / Mono Label Ink:** `#85858E`
- **Primary Brand Accent (Signal Vermilion):** `#F25C2A` — ALWAYS pair with dark `#09090B` foreground text and icons (never white text on `#F25C2A`, for ~6.0:1 WCAG AA contrast and sharp industrial aesthetic).
- **Verified / Offline-Ready Status (Jade):** `#22C58B` — reserved strictly for tiny status dots, active hand-tracking checks, and live confidence badges.
- **Caution / Low-Light (Amber):** `#F5A623` — subtle warning dot/badge only.

## 3. Typography System (Google Fonts)
- **Display, Headings & Translated Sentences:** `Space Grotesk` (SemiBold 600 / Bold 700, tight tracking `-0.03em`).
- **Body & UI Controls:** `DM Sans` (Regular 400 / Medium 500, crisp legibility).
- **Technical Telemetry, Timestamps, ISL Gloss Tokens & Badges:** `JetBrains Mono` (Medium 500, uppercase micro-labels `11px`, `0.06em` tracking, tabular figures).
- **Tamil Script:** `Noto Sans Tamil` (generous line-height `1.35+`, zero clipping).

Maintain dramatic typographic scale contrast: `11px` mono labels paired with `26px–42px` hero sentences. Never flatten every element into uniform `14px` text.

## 4. Layout & Component Grammar
- Mobile viewport: `390 x 844` Android proportions.
- Horizontal screen padding: `16px` standard (`8px` edge-to-edge margin for camera viewfinder).
- Radii: `20px` hero modules & camera preview · `14px` buttons & tiles · `10px` chips & segmented toggles · `999px` tiny status dots.
- Borders & Elevation: Flat solid colors with `1px solid #27272C` hairlines. Zero drop shadows, zero blur.
- **No box-soup:** Do not nest rounded cards inside rounded cards. Prefer clean whitespace and single `1px` horizontal dividers on lists and settings.
- **Zero dead space:** Fill screens with intentional typographic tension and real functional controls — never float one tiny card inside 65% empty void.
- Icons: Simple uniform `1.75px` Lucide-style line icons.
- Bottom navigation (shown on Home, History, Settings ONLY): 3 clean tabs — `Translate`, `History`, `Settings` — on `#09090B` with `1px` `#27272C` top hairline; active tab uses `#F25C2A` icon/dot and `#F5F4F0` label.
