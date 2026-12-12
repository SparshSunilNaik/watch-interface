# Product video tooling

Scripts that produced the demonstration video. The video is cut from **real
recordings of the running software**; nothing in it is a mock-up of the UI.
The rendered MP4 is deliberately **not** stored in this repository.

| File | Purpose |
|---|---|
| `capture.py` | Drives a live demo through the camera console API and records watch frames, watch state and dashboard/console screenshots, with timestamps and a marks file of every scripted action and the real response. |
| `render.py` | `upscale` (watch frames 240×280 → 960×1120, Lanczos), `data` (bundle the capture metadata for the composition), `stills` (review frames), `video` (H.264 render). |
| `compose/` | HTML composition. Each frame is a pure function of time: `renderAt(t)`. Uses the repository's Barlow fonts (`shared/assets/fonts/src`, OFL). |
| `music.py` | Synthesises the ambient score from scratch with NumPy (no samples), so it is royalty-free by construction. |

Everything under `tools/video/.work/` (captures, renders) and the generated
`compose/data.js` are git-ignored.

## What the recording shows

* the native watch simulator's actual LVGL frames (desktop build);
* the **simulated** camera (camera simulator console);
* the **mock** control center dashboard;
* a genuine control-center outage (`/api/hub-outage`), offline queueing and
  automatic resynchronisation.

No hardware footage is shown: the ESP32-S3 firmware compiles but has not been
run on a physical board.

## Reproduce

Requirements: the repo bootstrapped (`scripts\bootstrap.ps1`), FFmpeg on
`PATH`, and a Python 3.11 environment with `playwright`, `httpx`, `pillow`
and `numpy` plus a Playwright Chromium (`python -m playwright install
chromium`). Set `ELMA_VIDEO_CHROME` to a Chromium executable only if you need a
specific build.

```powershell
# 1. fresh, deterministic demo (watch, camera simulator, control center)
.\start-demo.ps1 -Fresh -Headless -NoBrowser

# 2. record (about 85 s; the scenario is scripted, do not interact)
python tools\video\capture.py . tools\video\.work\capture

# 3. prepare and review
python tools\video\render.py upscale
python tools\video\render.py data
python tools\video\render.py stills tools\video\.work\stills 6 16.5 38 58 79 101

# 4. render (about 3,300 frames at 30 fps) and add the score
python tools\video\render.py video tools\video\.work\video.mp4 30
python tools\video\music.py tools\video\.work\music.wav
ffmpeg -i tools\video\.work\video.mp4 -i tools\video\.work\music.wav -map 0:v -map 1:a `
  -c:v copy -c:a aac -b:a 192k -af "volume=-5dB" -shortest -movflags +faststart demo.mp4
```

The composition's scene timings (`compose/video.js`) assume the capture
timeline produced by `capture.py`'s scripted sequence. A new capture keeps
the same order and approximately the same timing. Check the stills before
rendering.
