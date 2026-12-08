# Nivea Ink firmware assets

This directory contains the firmware's static portrait resources, the Open Sans UI
font resources, the existing product/CJK font sources, and the generators used to
reproduce them.

## Static portraits

WORK / OVERVIEW uses four approved static portraits: idle, greeting peak, wings
extended, and looking back. The original built-in idle portrait comes from
`ChatGPT_图像_2026年11月28日_12_59_50-3.webp` and is preserved byte for byte.
Each portrait is 288 × 384 with a white background, packed at four bits per pixel,
left pixel in the high nibble. The renderer maps it into the panel's
even-pixel-low framebuffer. All four portraits are read from firmware resources
with one render buffer shared by the application.

`tools/prepare_assets.py` regenerates the original resources.
`tools/prepare_portraits.py` builds the static portrait set from the four approved
NIVEA-02 masters; pass the masters directory, the checked-in `portrait-g4.inc`
and an output directory. The default and alternate images can be selected through
`ArtResources::portraitAt()`. The checked-in assets build with PlatformIO alone.

## Open Sans UI font

Open Sans is a **formal firmware resource**, not a pending or external font.

- Source: `font-source/Open-Sans-2.ttf`; source size 114,520 B.
- Identity: Open Sans Regular 1.10; 883 Unicode mappings; 939 glyphs.
- Source SHA-256: `7b8694e0a2e18b559a06001ab79e41f2deae410eb96a5e7027213820aa6a5559`.
- License: **Apache License 2.0**, as stated in the font's own name table and
  `font-source/Open-Sans-APACHE-2.0.txt`. The newer Open Sans releases use
  OFL 1.1; that is **not** the license of this file. Do not describe this font as
  OFL 1.1.
- Generated 24 px EM atlas payload: 104,775 B; metrics payload: 13,696 B;
  total added resource budget: **118,471 B**. The packed payload is emitted into
  `open-sans-alpha.inc` and `open-sans-metrics.inc`; those C include files are
  larger because they contain array/formatting overhead. Coverage manifest:
  `open-sans-coverage.json`.
- Generator: `tools/prepare_open_sans.py`; reference environment Python 3.12,
  Pillow 11.3.0, fonttools 4.59.2, FreeType 2.13.3.
- The generator writes a sorted 4-bit alpha atlas, baseline-relative metrics, and
  a coverage manifest containing the source SHA-256 and compiled resource budget.
- Large sizes have independent rasterized atlases and metrics:
  - Overview: `open-sans-overview-29/37/60/70-*`
  - Today: `open-sans-today-56/70-*`
  - Calendar: `open-sans-calendar-76/91-*`
  - Focus: `open-sans-focus-166-*`

Font roles:

- **Open Sans:** product marks, WORK/LIFE/SYSTEM navigation, page and module
  headings, status labels, emphasized numbers, and title-like UI text on Music,
  NEWS, Codex, GitHub and Calendar.
- **ProductFont / existing product face:** body text, artist names, NEWS summaries,
  repository descriptions, long text, and general content; CJK continues to use
  the existing regional/product lookup.
- **Fallback:** characters without an Open Sans glyph fall back to the existing
  ProductFont; Japanese continues to use the existing Japanese regional lookup.
  Do not replace all CJK body text with Open Sans merely because headings use it.
- Open Sans lacks some CJK glyphs by design; this is covered by the fallback, not
  by adding CJK glyphs to the Open Sans atlas.

## Product / CJK font sources

- The ASCII/product coverage atlas is generated from the existing `src/roboto12.h`
  glyphs; the preparation script expands the zlib-compressed glyphs without
  changing their original coverage or advance metrics. Product sizes, heavier
  strokes and tabular numbers are composed at render time.
- `font-source/Roboto-Regular.ttf` (Roboto, Apache License 2.0) and
  `font-source/SourceHanSansCN-Regular.otf` / `SourceHanSansJP-Regular.otf`
  are retained source material for the product/CJK faces.
- Source Han Sans SC is the Chinese/CJK source; the Japanese regional face is used
  for Japanese lookup. Keep the existing licensing files and notices when
  distributing derived firmware resources.
- Unsupported text that has no glyph in either face still falls back to the
  existing readable status/placeholder behavior.

## Regeneration

From `firmware/nivea/`:

```powershell
python -m pip install Pillow==11.3.0 fonttools==4.59.2
python tools/prepare_open_sans.py
python tools/prepare_open_sans.py --output path/to/verification
python tools/prepare_assets.py
```

Do not hand-edit generated `.inc` atlases or metrics. Re-run the generator and
review the coverage manifest and resource sizes when changing the source font.

See `font-source/Open-Sans-README.md` for the source font notices and generator
details. The firmware build uses the checked-in generated assets; the source
TTF/OTF files are retained for reproducibility and license compliance.
