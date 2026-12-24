# Built-in assets

Files here are embedded into the `af` library at build time (see
`af_embed_asset` in `cmake/AfApplet.cmake`), so applets need no asset files
at run time to use the standard shading modes.

| File | Use | Origin |
|---|---|---|
| `environment.png` | sphere map of the "environment" shading mode | [salvipeter/geo-framework](https://github.com/salvipeter/geo-framework), MIT, © 2023 Peter Salvi |
| `DejaVuSans-subset.ttf` | the text font of the interface (`App::Config::Font::Text`), and the letters that the compact font lacks | [DejaVu Sans](https://dejavu-fonts.github.io) 2.37, a subset; licence in `DejaVuSans-LICENSE.txt` (Bitstream Vera and Arev licences; DejaVu's changes are in the public domain) |

## The font subset

`DejaVuSans-subset.ttf` holds the glyphs of DejaVu Sans for Basic Latin,
Latin-1 Supplement, Latin Extended-A (Hungarian ő and ű among them), Greek and
Coptic, General Punctuation, super- and subscripts (digits and the letters
that formulas use: ᵀ, ᵢ, ⱼ, ...), Letterlike Symbols, Arrows, Mathematical
Operators, Geometric Shapes, the angle brackets ⟨ ⟩ and ✓ ✗ — 1179 characters
in 102 kB,
without hinting, kerning and layout tables, which Dear ImGui does not use. It
was made from `ttf/DejaVuSans.ttf` of the release archive
[dejavu-fonts-ttf-2.37.tar.bz2](https://github.com/dejavu-fonts/dejavu-fonts/releases/download/version_2_37/dejavu-fonts-ttf-2.37.tar.bz2)
(SHA-256 `fa9ca4d13871dd122f61258a80d01751d603b4d3ee14095d65453b4e846e17d7`)
with `pyftsubset` of [fontTools](https://github.com/fonttools/fonttools) 4.51.0:

```sh
pyftsubset DejaVuSans.ttf --output-file=DejaVuSans-subset.ttf \
  --unicodes="U+0020-007E,U+00A0-017F,U+0370-03FF,U+1D2C-1D6A,U+2010-205E,U+2070-209F,U+2100-214F,U+2190-21FF,U+2200-22FF,U+25A0-25FF,U+2713,U+2717,U+27E8,U+27E9" \
  --no-hinting --drop-tables+=GDEF,GPOS,GSUB,MATH,kern,gasp \
  --name-IDs=0,1,2,3,4,5,6,13,14
```

(The names kept are the family, the version, the copyright and the licence.)
To add characters, extend `--unicodes` and run it again; the size of the file
is the only cost, since glyphs are rasterised when they are first shown.
