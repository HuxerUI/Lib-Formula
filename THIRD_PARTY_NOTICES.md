# Third-Party Notices

This repository redistributes the following unmodified third-party font asset when built with
`HUXERUI_FORMULA_EMBED_DEFAULT_FONT=ON` (the default):

## Latin Modern Math (v1.959)

- **File**: `latinmodern-math.otf` (embedded unmodified as read-only bytes in `src/default_math_font_data.cpp`)
- **Copyright**: Copyright 2012--2014 for Latin Modern Math OTF by B. Jackowski, P. Strzelczyk, and P. Pianowski (on behalf of TeX users groups).
- **License**: GUST Font License (GFL), legally equivalent to the LaTeX Project Public License (LPPL) version 1.3c or later.
- **Reference**: https://www.gust.org.pl/projects/e-foundry/lm-math and https://tug.org/fonts/licenses/GUST-FONT-LICENSE.txt

Per the GUST Font License, the font is distributed in unmodified form with its original name and copyright notice preserved. Applications that supply their own OpenType `MATH` font may disable the embedded font at build time via `-DHUXERUI_FORMULA_EMBED_DEFAULT_FONT=OFF`.
