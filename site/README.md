# Showcase website

Static site published with GitHub Pages at
<https://sparshsunilnaik.github.io/watch-interface/>. It is separate from the
control-center dashboard and talks to no backend: the interactive watch is a
browser-only simulation that replays decisions recorded from the real watch
software.

Stack: React 19, TypeScript, Vite, plain CSS, Lucide icons, Barlow fonts
(`@fontsource`, OFL).

## Develop

```powershell
cd site
npm ci
npm run dev        # http://127.0.0.1:5174/watch-interface/
npm run build      # type-check and build to site/dist
npm run preview    # serve the production build on http://127.0.0.1:4173/watch-interface/
```

The base path is `/watch-interface/`; set `SITE_BASE=/` to build for a root host.

## Test

Browser tests (Playwright, installed Google Chrome for H.264 playback) run
against the preview server or the deployed site:

```powershell
$env:SITE_URL = "http://127.0.0.1:4173/watch-interface/"
.venv\Scripts\python -m pytest site\tests -q
```

They cover every section, layouts at 375/768/1440/1920 px with no horizontal
overflow, broken images or console errors, navigation and the mobile menu,
the simulation's counting rules (detections and PICK decisions never count, a
confirmed pick counts once, re-sends are duplicates, offline picks queue and
drain on reconnection), both videos (metadata, playback, seeking,
fullscreen) and every external documentation link.

## Content and assets

| Path | Source |
|---|---|
| `public/images/screens/` | actual LVGL frames from the native watch simulator, from the walkthrough recording |
| `public/images/reliability/` | mock control-center dashboard, recorded during the same outage test |
| `src/data/fixtures.json` | the camera requests and the watch's real responses from that recording |
| `public/videos/` | web copies of the product film (110 s) and the software walkthrough (152 s), H.264/AAC, faststart |

`scripts/prepare_assets.py` regenerates images and fixtures from a walkthrough
capture (`tools/video/walkthrough/capture.py`).

## Deployment

`.github/workflows/deploy-pages.yml` builds only this directory and deploys it
with GitHub's Pages actions on every push to `main` that touches `site/`.
The repository's Pages source must be set to **GitHub Actions**
(Settings → Pages → Build and deployment → Source).
