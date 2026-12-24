# Test fixtures

| File | Used by | What |
|---|---|---|
| `pyodide_test.py` | `tools/test-web.mjs python` | the script the Python console runs |
| `clip.webm` | `tools/test-web.mjs media`, `app/tests/test_platform.cc` | a video: one second of 64 x 48 pixels at ten frames a second (WebM / VP8, under 1 kB), a white square of 16 pixels on black that moves to the right — its left edge is at column 4 + 40 t after t seconds |

`clip.webm` was made with ffmpeg 8.0:

```sh
ffmpeg -f lavfi -i "color=c=black:s=64x48:r=10:d=1" -f lavfi -i "color=c=white:s=16x16:r=10:d=1" \
  -filter_complex "overlay=x=4+40*t:y=16" -c:v libvpx -b:v 200k -an clip.webm
```
