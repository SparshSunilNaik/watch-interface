# Running the demo (Windows)

Everything runs on one Windows 10/11 PC; nothing is installed system-wide.

## 1. One-time setup

```powershell
powershell -ExecutionPolicy Bypass -File scripts\bootstrap.ps1 -WithBrowserTests
```

Downloads (with SHA-256 verification) a project-local GCC (WinLibs 16.2.0)
and SDL2 2.32.10 into `.tools\`, creates `.venv\` (Python 3.11 required, via
the `py` launcher) with pinned packages, installs the dashboard's npm
packages (Node.js 20.19+ required) and the Playwright Chromium used by the
browser tests. Add `-WithFirmware` for PlatformIO.

## 2. Start

```powershell
powershell -ExecutionPolicy Bypass -File scripts\start-demo.ps1
```

The script builds what is missing, checks that ports 8710–8712 are free (it
never stops a program it did not start), generates bearer tokens into
`.demo\secrets.env`, starts the three services, waits until each one is
healthy and opens two browser tabs.

| What | Where |
|---|---|
| Watch simulator | its own window (240×280 display at 2×, with side buttons) |
| Control-center dashboard | http://127.0.0.1:8710/ |
| Camera simulator console | http://127.0.0.1:8712/ |
| Watch API | http://127.0.0.1:8711/ |
| Logs | `.demo\logs\` |

Options:

| Option | Effect |
|---|---|
| `-Scenario demo` | run the deterministic demo scenario right away (seed 42) |
| `-Auto` | camera starts in continuous automatic mode |
| `-Seed 7` | seed for `-Auto` / `-Scenario` |
| `-Fresh` | wipe previous demo data first |
| `-Headless` | no watch window (the camera console mirrors the display) |
| `-Lan` | watch API and control center listen on the LAN (see below) |
| `-NoBrowser` | do not open browser tabs |
| `-Rebuild` | rebuild simulator and dashboard |

Stop:

```powershell
powershell -ExecutionPolicy Bypass -File scripts\stop-demo.ps1
```

Demo data stays in `.demo\` (watch ledger, control-center database) so counts
survive a stop/start; `-Fresh` resets it.

## 3. Watch controls

| Input | Action |
|---|---|
| Space / Enter / → or click the upper side button | button A (primary): next page; hold = long press |
| Esc / Backspace / ← or click the lower side button | button B: back to Home |
| Click on the display | touch (same as button A) |
| F12 | save a screenshot to `screenshots\` |

On the Session page, hold button A twice within 5 s to start or end a
session. Sessions also start automatically with the first confirmed pick.

## 4. A five-minute walkthrough

1. `start-demo.ps1 -Fresh`. The watch shows **READY** ("Look at the next
   apple") once the camera console's heartbeats arrive; the dashboard lists
   `watch-sim-01` as Online with the camera connected.
2. Camera console → **Scenarios → demo → Run**. Watch the sequence on the
   watch: green **PICK** for ripe apples, red **SKIP** with the reason ("Not
   ripe yet", "Damaged apple", "Unsure detection"), "+1 PICKED" after each
   confirmation. The console log shows every request and the watch's answer.
3. The dashboard fills in: 4 confirmed picks and **1 policy deviation** (the
   damaged apple picked anyway, marked ⚠). The camera re-sends one
   confirmation (simulated network retry); the watch answers `duplicate` and
   counts the apple once.
4. **Simulate outage** on the dashboard (or "Start control-center outage" in
   the console). Run **normal**. The watch keeps deciding and counting; its
   footer turns amber: "Hub offline · N queued". Requests in the dashboard's
   network log show `503`.
5. End the outage. Within a few seconds the queue drains, the footer returns
   to "Hub OK · all synced" and the dashboard shows "✓ counts match".
6. Console → **Disconnect camera**. After 5 s the watch shows **NO CAMERA**
   (amber) and drops any displayed decision. Reconnect.
7. Console → **Restart watch** (or close the watch window and run
   `start-demo.ps1` again after `stop-demo.ps1`). The totals are unchanged
   after the restart.
8. Press button A on the watch: Session page (picked, duration, PICK/SKIP
   decisions, deviations, unsynced) and Device page (firmware, API address,
   control center, camera, policy, clock, storage, **SIM** battery).

## 5. Manual mode

In the console's *Manual observation* panel choose ripeness, confidence,
damage (or omit values) and press **Observe apple**: the decision shown is
the watch's response. **Confirm pick** reports the pick (allowed after SKIP:
recorded as a deviation); **Re-send same confirmation** demonstrates
idempotency.

The CLI offers the same:

```powershell
$env:ELMA_CAMERA_TOKEN = (Get-Content .demo\secrets.env | Select-String 'ELMA_CAMERA_TOKEN=(.*)').Matches[0].Groups[1].Value
.venv\Scripts\elma-camera list
.venv\Scripts\elma-camera scenario hub-outage
.venv\Scripts\elma-camera observe --ripeness 0.95 --confidence 0.97 --no-damage --pick
```

## 6. LAN mode (real watch or camera on the network)

`start-demo.ps1 -Lan` makes the watch simulator API (8711) and the control
center (8710) listen on all interfaces and prints the PC's addresses. The
camera console stays on 127.0.0.1. No firewall rule is created; if Windows
asks, allow access for **private** networks only, and use LAN mode only on a
trusted network (traffic is plain HTTP). The simulator's debug endpoints stay
loopback-only.

## 7. Troubleshooting

| Problem | Fix |
|---|---|
| "Port 87xx is already in use by …" | close that program, or stop the previous demo with `stop-demo.ps1` |
| "A demo is already running" | `stop-demo.ps1` |
| Dashboard shows "Dashboard not built" | install Node.js, run `start-demo.ps1 -Rebuild` |
| Watch says "Hub login failed" | tokens differ: delete `.demo\secrets.env` and restart the demo (both sides get the new token) |
| Nothing happens on the watch | check `.demo\logs\watch.log`; the camera console must show "Watch online" |
