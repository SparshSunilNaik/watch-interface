# Font sources and licences

The LVGL bitmap fonts in `shared/assets/fonts/*.c` are generated from these
files by `scripts/generate_fonts.mjs` (lv_font_conv).

| File | Font | Licence |
|---|---|---|
| `Barlow-Medium.ttf`, `Barlow-SemiBold.ttf`, `BarlowCondensed-Bold.ttf`, `BarlowCondensed-SemiBold.ttf` | Barlow, © 2017 The Barlow Project Authors (https://github.com/jpt/barlow) | SIL Open Font License 1.1 (`OFL.txt`) |
| `FontAwesome5-Solid+Brands+Regular.woff` | Font Awesome Free 5 (the merged file distributed with LVGL's font tooling), © Fonticons, Inc. | fonts: SIL Open Font License 1.1; icons: CC BY 4.0 (https://fontawesome.com/license/free) |

Only a small set of glyphs (ASCII and a handful of UI symbols) is converted
into the firmware.
