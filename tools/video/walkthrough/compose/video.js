// Software walkthrough. Every frame is a pure function of time t (seconds).
// Everything shown comes from one recording of the running software
// (capture.py): the native window, both web UIs, the watch's state reports,
// the camera simulator's exchange log, health probes and the firmware build
// log. "Capture time" ct maps each moment of the video into that recording.
"use strict";

const $ = (id) => document.getElementById(id);
const clamp = (x, a = 0, b = 1) => Math.min(b, Math.max(a, x));
const easeOut = (x) => 1 - Math.pow(1 - clamp(x), 3);
const easeInOut = (x) => { x = clamp(x); return x < 0.5 ? 4 * x * x * x : 1 - Math.pow(-2 * x + 2, 3) / 2; };
const ramp = (t, a, d = 0.6) => easeOut((t - a) / d);
const win = (t, a, b, fi = 0.5, fo = 0.45) => Math.min(ramp(t, a, fi), 1 - easeInOut((t - (b - fo)) / fo));
const DPR = 1.5;
const CAP = "../../.work/walkthrough/capture/";
const DURATION = 152;

// video time -> capture time; [video t, capture t] pairs, linear inside a
// segment; a new segment starting at the same video t is a cut.
const SEGMENTS = [
  [[6, 4.0], [20, 18.0]],      // opening
  [[20, 18.0], [36, 34.0]],    // part 1  observe
  [[36, 34.0], [53, 51.0]],    // part 2  count
  [[53, 51.0], [66, 60.0]],    // part 3  synchronize (slowed to 0.7x)
  [[66, 60.0], [76, 70.0]],    // part 4  stop control center
  [[76, 70.0], [86, 90.0]],    // part 4  harvesting offline (2x)
  [[86, 90.0], [102, 106.0]],  // part 4  restart + resync
  [[102, 112.5], [111, 121.0]],// part 5  identical event re-sent
  [[111, 121.0], [126, 136.0]],// part 5  process killed and relaunched
];
function capT(t) {
  for (const [[a, ca], [b, cb]] of SEGMENTS) if (t >= a && t < b) return ca + (cb - ca) * (t - a) / (b - a);
  if (t < 6) return 4.0;
  return 136.0;
}
function speedAt(t) {
  for (const [[a, ca], [b, cb]] of SEGMENTS) if (t >= a && t < b) return (cb - ca) / (b - a);
  return null;
}

const SCENES = [["sc-title", 0, 6], ["sc-open", 6, 20], ["sc-p1", 20, 36], ["sc-p2", 36, 53], ["sc-p3", 53, 66],
                ["sc-p4", 66, 102], ["sc-p5a", 102, 111], ["sc-p5b", 111, 126], ["sc-hand", 126, 144.5],
                ["sc-end", 144.5, 152]];
const PART = { "sc-p1": 1, "sc-p2": 2, "sc-p3": 3, "sc-p4": 4, "sc-p5a": 5, "sc-p5b": 5, "sc-hand": 6 };

const CAPTIONS = [
  [0.6, 6, "", "Recorded on this PC from the running software. Nothing on screen is a mock-up."],
  [6, 20, "The software", "Three independent processes: native watch, camera simulator, mock control center. They only talk HTTP/JSON."],
  [20, 28, "Part 1 · Observe", "The camera posts an observation. The watch evaluates it and answers PICK in the same response."],
  [28, 36, "Part 1 · Observe", "An unripe apple and a damaged one: SKIP, each with its reason code."],
  [36, 44.6, "Part 2 · Count", "Four detections, two of them PICK decisions. The count is still 0."],
  [44.6, 53, "Part 2 · Count", "The camera confirms the harvest. The watch stores it, answers 201, and the count goes up."],
  [53, 66, "Part 3 · Synchronize", "The watch uploads each record. The dashboard lists them with timestamps, and the totals match."],
  [66, 76, "Part 4 · Offline", "The control-center process is stopped. Its port now refuses connections."],
  [76, 86, "Part 4 · Offline", "Harvesting continues on the watch. Confirmed picks are counted and queued locally."],
  [86, 96, "Part 4 · Offline", "The control center is started again, with the same database."],
  [96, 102, "Part 4 · Offline", "The watch retries on its own. The queue drains to zero and the totals match."],
  [102, 111, "Part 5 · Reliability", "The camera re-sends an identical harvest event. Same event id: duplicate, not counted."],
  [111, 126, "Part 5 · Reliability", "The watch process is force-terminated and relaunched. The counts are restored from storage."],
  [126, 131, "Handover", "Source, documentation and tests live in one public repository."],
  [131, 135.5, "Handover", "Every message between camera, watch and control center has a versioned JSON Schema."],
  [135.5, 140, "Handover", "A step-by-step guide covers bringing the software up on the physical watch."],
  [140, 144.5, "Handover", "Three ESP32-S3 firmware variants compile and link. None has been flashed or tested on a board yet."],
];

// ---------------------------------------------------------------- data lookups
function frameAt(list, ct) {
  let lo = 0, hi = list.length - 1;
  if (ct <= list[0].t) return list[0];
  while (lo < hi) { const mid = (lo + hi + 1) >> 1; if (list[mid].t <= ct) lo = mid; else hi = mid - 1; }
  return list[lo];
}
const BROWSER_OK = {};
function browserAt(page, ct) {
  if (!BROWSER_OK[page]) BROWSER_OK[page] = BROWSER[page].filter((f) => f.file);
  return frameAt(BROWSER_OK[page], ct);
}
const stateAt = (ct) => frameAt(STATES, ct);
const lastUp = (ct) => { for (let i = STATES.length - 1; i >= 0; i--) if (STATES[i].t <= ct && STATES[i].up) return STATES[i]; return STATES[0]; };
const mark = (name) => MARKS.find((m) => m.name === name);
const exBefore = (ct, kind) => EX.filter((e) => e.t <= ct && (!kind || e.kind === kind));
const mmss = (s) => `${String(Math.floor(s / 60)).padStart(2, "0")}:${String(Math.floor(s % 60)).padStart(2, "0")}`;
const esc = (s) => String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;");
const shortApple = (id) => id ? id.replace(/^apple-[0-9a-f]+-/, "apple-…") : "";

// ---------------------------------------------------------------- images
const pending = [];
function setSrc(img, src) {
  if (img.dataset.src === src) return;
  img.dataset.src = src;
  img.src = src;
  pending.push(img.decode().catch(() => {}));
}

// Show region [x, y, w, h] (CSS px of the page captured at ct) in box, width w.
function showCrop(boxId, page, ct, region, w) {
  const box = $(boxId), img = box.querySelector("img");
  const f = browserAt(page, ct);
  const r = typeof region === "function" ? region(f.rects) : region;
  if (!r) return;
  const s = w / r[2];
  box.style.width = `${w}px`;
  box.style.height = `${Math.round(r[3] * s)}px`;
  img.style.transform = `translate(${-r[0] * s}px, ${-r[1] * s}px) scale(${s / DPR})`;
  setSrc(img, `${CAP}${page}/${f.file}`);
}

// ---------------------------------------------------------------- JSON cards
function jsonHtml(v, opts = {}, indent = 0, key = null) {
  const pad = "  ".repeat(indent);
  if (v !== null && typeof v === "object") {
    const ks = Object.keys(v);
    const inner = ks.map((k, i) => `${pad}  <span class="k">"${esc(k)}"</span>: ${jsonHtml(v[k], opts, indent + 1, k).trimStart()}${i < ks.length - 1 ? "," : ""}`);
    return `${pad}{\n${inner.join("\n")}\n${pad}}`;
  }
  const cls = opts.hl && key in opts.hl ? opts.hl[key] : typeof v === "string" ? "s" : typeof v === "number" ? "n" : "b";
  return `${pad}<span class="${cls}">${esc(JSON.stringify(v))}</span>`;
}
function setPre(cardId, obj, opts) {
  const pre = $(cardId).querySelector("pre");
  const html = obj ? jsonHtml(obj, opts) : '<span class="k">waiting for the camera…</span>';
  if (pre.dataset.html !== html) { pre.innerHTML = html; pre.dataset.html = html; }
}

// ---------------------------------------------------------------- native window
function placeNative(x, y, s, o) {
  const n = $("native");
  n.style.transform = `translate(${x}px, ${y}px) scale(${s})`;
  n.style.opacity = o;
}
function showNative(ct, goneText) {
  const f = frameAt(WINDOW, ct);
  const gone = !f.file;
  $("native-gone").style.opacity = gone ? 1 : 0;
  $("native-img").style.opacity = gone ? 0 : 1;
  if (gone) { $("native-gone-text").innerHTML = goneText; return; }
  setSrc($("native-img"), `${CAP}window/${f.file}`);
}

// ---------------------------------------------------------------- scenes
function sceneOpen(t, ct) {
  const p = mark("start").processes;
  const pid = (port) => p.find((x) => x.port === port)?.pid;
  $("native-label").innerHTML = `<b>Native watch simulator</b> · C++17 / LVGL 9.4 · pid ${pid(8711)} · :8711`;
  $("open-cam-label").innerHTML = `<b>Camera simulator</b> · Python · pid ${pid(8712)} · :8712`;
  $("open-cc-label").innerHTML = `<b>Mock control center</b> · FastAPI + React · pid ${pid(8710)} · :8710`;
  showCrop("open-console", "console", ct, (r) => [0, 0, 1440, r.watch ? r.watch[1] + r.watch[3] + 14 : 430], 1066);
  showCrop("open-dashboard", "dashboard", ct, (r) => [0, 0, 1440, r.device ? r.device[1] + r.device[3] + 14 : 512], 1066);
}

function sceneP1(t, ct) {
  const det = exBefore(ct, "detection").pop();
  $("p1-req-path").textContent = "POST /api/v1/camera/detections";
  setPre("p1-req", det?.request, { hl: {} });
  const d = det?.response?.decision;
  setPre("p1-res", det?.response, { hl: { decision: d === "PICK" ? "hl" : "hr", reason_code: d === "PICK" ? "hl" : "hr" } });
  $("p1-res-tag").className = `tag ${d === "SKIP" ? "bad" : "good"}`;
  $("p1-res-tag").innerHTML = `watch &rarr; camera · ${det ? det.status : ""}`;
}

function sceneP2(t, ct) {
  const rows = exBefore(ct).filter((e) => e.kind === "detection" || e.kind === "harvest").slice(0, 7);
  const html = rows.map((e) => {
    const r = e.response || {};
    if (e.kind === "detection") {
      const cls = r.decision === "PICK" ? "pick" : "skip";
      const count = lastUp(e.t + 0.2).today;
      return `<tr><td class="mono">${mmss(e.t)}</td><td>Detection</td><td class="mono">${shortApple(r.apple_id)}</td>` +
        `<td><span class="chip ${cls}">${r.decision}</span> <span class="mono dim" style="font-size:16px">${r.reason_code}</span></td>` +
        `<td class="num">${count}</td></tr>`;
    }
    return `<tr class="counted"><td class="mono">${mmss(e.t)}</td><td>apple.picked confirmation</td><td class="mono">${shortApple(r.apple_id)}</td>` +
      `<td><span class="chip rec">${e.status} ${r.status} · counted</span></td>` +
      `<td class="num">${r.totals ? r.totals.today : ""}</td></tr>`;
  }).join("");
  const tb = $("ledger").querySelector("tbody");
  if (tb.dataset.html !== html) { tb.innerHTML = html; tb.dataset.html = html; }
}

function sceneP3(t, ct) {
  showCrop("p3-events", "dashboard", ct, (r) => r.events && [r.events[0], r.events[1], 780, r.events[3]], 1066);
  showCrop("p3-device", "dashboard", ct, (r) => r.device && [r.device[0], r.device[1], r.device[2], r.device[3]], 1066);
  const s = lastUp(ct);
  $("p3-match").innerHTML = `<span class="ok"></span>Watch <b>${s.today}</b> · Control center <b>${s.today - s.pending}</b> · ${s.pending === 0 ? "counts match" : `${s.pending} uploading`}`;
}

function sceneP4(t, ct) {
  const probe = frameAt(PROBES, ct);
  const stopped = mark("cc_stopped"), started = mark("cc_started");
  const pill = $("p4-proc-pill");
  if (ct < stopped.t) { pill.className = "pill run"; pill.textContent = `running · pid ${stopped.pid}`; }
  else if (ct < started.t) { pill.className = "pill down"; pill.textContent = `stopped · pid ${stopped.pid} terminated`; }
  else { pill.className = "pill run"; pill.textContent = `running again · pid ${started.pid}`; }
  const pr = $("p4-probe");
  pr.className = `mono ${probe.status === 200 ? "ok" : "bad"}`;
  pr.textContent = probe.status === 200 ? "→ 200 OK" : `→ ${probe.error}`;
  const s = lastUp(ct);
  $("p4-today").textContent = s.today;
  $("p4-pending").textContent = s.pending;
  $("p4-pending").className = s.pending > 0 ? "warn" : "good";
  $("p4-cc").textContent = s.today - s.pending;
  showCrop("p4-dash", "dashboard", ct, (r) => [20, 0, 860, r.kpis ? r.kpis[1] + r.kpis[3] + 10 : 240], 1066);
  const h = ct >= mark("synced").t - 0.6 ? "Reconnected. <em>The queue drains by itself.</em>"
    : ct >= started.t ? "The control center is back. <em>The watch resynchronizes.</em>"
    : "The control center goes down. <em>Harvesting does not.</em>";
  if ($("p4-h").innerHTML !== h) $("p4-h").innerHTML = h;
}

function sceneP5a(t, ct) {
  const hv = exBefore(ct, "harvest");
  const last = hv[hv.length - 1];
  const resend = last && last.note.includes("re-sent") ? last : null;
  const ev = resend || EX.filter((e) => e.kind === "harvest" && !e.note.includes("re-sent")).pop();
  const orig = ev ? EX.find((e) => e.kind === "harvest" && e.request.event_id === ev.request.event_id) : null;
  $("p5-req-t").textContent = resend ? `first sent at capture ${mmss(orig.t)}: HTTP ${orig.status}, counted` : `as first sent at capture ${mmss(orig.t)}`;
  setPre("p5-req", ev?.request, { hl: { event_id: "ha" } });
  setPre("p5-res", resend?.response, { hl: { status: "ha", counted: "ha", reason_code: "ha", today: "hl" } });
  $("p5-res-tag").innerHTML = `watch &rarr; camera · ${resend ? resend.status : "…"}`;
  $("p5-res").style.opacity = resend ? 1 : 0.25;
}

function totalsHtml(tt) {
  if (!tt) return `<div><b>–</b><span>Today</span></div><div><b>–</b><span>Session</span></div><div><b>–</b><span>Lifetime</span></div>`;
  return `<div><b>${tt.today}</b><span>Today</span></div><div><b>${tt.session}</b><span>Session</span></div><div><b>${tt.lifetime}</b><span>Lifetime</span></div>`;
}
function sceneP5b(t, ct) {
  const kill = mark("p5_killed"), rel = mark("p5_relaunched"), back = mark("p5_back"), before = mark("p5_before_kill");
  const pill = $("p5-proc-pill"), det = $("p5-proc-detail");
  const s = stateAt(ct);
  if (ct < kill.t) { pill.className = "pill run"; pill.textContent = `running · pid ${kill.pid}`; det.className = "mono dim"; det.textContent = `holds ${before.totals.lifetime} confirmed records in its local ledger`; }
  else if (ct < rel.t) { pill.className = "pill down"; pill.textContent = "terminated"; det.className = "mono bad"; det.textContent = `taskkill /PID ${kill.pid} /F  ·  no graceful shutdown`; }
  else if (!s.up || s.screen === "BOOTING") { pill.className = "pill wait"; pill.textContent = `starting · pid ${rel.pid}`; det.className = "mono dim"; det.textContent = "relaunched with its original command line"; }
  else { pill.className = "pill run"; pill.textContent = `running · pid ${rel.pid}`; det.className = "mono dim"; det.textContent = "relaunched with its original command line · storage ok"; }
  const b = $("p5-before").querySelector(".cmp-v"), a = $("p5-after").querySelector(".cmp-v");
  const bh = totalsHtml(before.totals), ah = totalsHtml(ct >= back.t && s.up ? { today: s.today, session: s.session, lifetime: s.lifetime } : null);
  if (b.innerHTML !== bh) b.innerHTML = bh;
  if (a.innerHTML !== ah) a.innerHTML = ah;
  $("p5-after").className = `cmp ${ct >= back.t && s.up ? "ok" : "wait"}`;
}

const HAND = [
  ["hand-repo", 126, 131, "github/repo.png", [160, 270, 1370, 917], "Public repository", "Watch application, simulators, control center, contracts, firmware and 118 automated tests."],
  ["hand-contracts", 131, 135.5, "github/contracts.png", [490, 270, 1660, 860], "API contracts", "JSON Schema 2020-12 for each request and response, with validated examples."],
  ["hand-porting", 135.5, 140, "github/porting.png", [520, 540, 1620, 810], "Porting guide", "Twelve steps from identifying the board revision to a connected watch."],
];
function sceneHand(t) {
  let title = HAND[0];
  for (const h of HAND) {
    const [id, a, b, src, r] = h;
    const el = $(id), img = el.querySelector("img");
    const s = 1166 / r[2];
    el.style.height = `${Math.min(780, Math.round(r[3] * s))}px`;
    img.style.transform = `translate(${-r[0] * s}px, ${-r[1] * s}px) scale(${s})`;
    if (img.dataset.src !== src) { img.dataset.src = src; img.src = CAP + src; pending.push(img.decode().catch(() => {})); }
    const o = win(t, a, b, 0.5, 0.4);
    el.style.opacity = o;
    el.style.transform = `translateY(${(1 - ramp(t, a, 0.7)) * 24}px)`;
    if (t >= a) title = h;
  }
  const fw = win(t, 140, 144.5, 0.5, 0.4);
  $("hand-fw").style.opacity = fw;
  $("hand-fw").style.transform = `translateY(${(1 - ramp(t, 140, 0.7)) * 24}px)`;
  const [h2, sub] = t >= 140 ? ["Firmware builds", "PlatformIO, Arduino-ESP32. Compiled and linked; physical hardware validation pending."] : [title[5], title[6]];
  if ($("hand-h").textContent !== h2) { $("hand-h").textContent = h2; $("hand-sub").textContent = sub; }
}

// ---------------------------------------------------------------- frame
function renderAt(t) {
  pending.length = 0;
  const ct = capT(t);

  let active = null;
  for (const [id, a, b] of SCENES) {
    const o = id === "sc-title" ? win(t, 0.3, b) : id === "sc-end" ? ramp(t, a, 0.8) : win(t, a, b);
    $(id).style.opacity = o;
    $(id).style.visibility = o > 0.001 ? "visible" : "hidden";
    if (t >= a && t < b) active = id;
  }

  // rail + caption
  const part = PART[active] || 0;
  document.querySelectorAll("#chapters li").forEach((li) => {
    const p = +li.dataset.part;
    li.className = p === part ? "on" : p < part ? "done" : "";
  });
  $("rail").style.opacity = win(t, 5.6, 144.6, 0.6, 0.5);
  const sp = speedAt(t);
  $("rec-text").textContent = sp ? `capture ${mmss(ct)} · ${sp > 1.2 ? "2× speed" : sp < 0.9 ? "0.7× speed" : "real time"}` : "recorded live";
  const cap = CAPTIONS.find(([a, b]) => t >= a && t < b);
  $("caption").style.opacity = cap ? Math.min(win(t, cap[0], cap[1], 0.35, 0.3), 1) : 0;
  if (cap) {
    if ($("cap-text").textContent !== cap[3]) { $("cap-text").textContent = cap[3]; $("cap-part").textContent = cap[2]; }
    $("cap-part").style.display = cap[2] ? "" : "none";
  }

  // native window (opening .. part 5)
  const no = win(t, 6.1, 126, 0.7, 0.5);
  const k = easeInOut((t - 19.4) / 1.0);
  placeNative(96, 160 - 24 * k, 0.97 + 0.03 * k, no);
  if (no > 0) {
    if (t >= 20) $("native-label").innerHTML = "<b>Native watch simulator</b> · C++17 / LVGL 9.4 · Windows build";
    showNative(ct, "process terminated<br>taskkill /F");
  }

  if (t >= 5.5 && t < 20.5) sceneOpen(t, ct);
  if (t >= 19.5 && t < 36.5) sceneP1(t, ct);
  if (t >= 35.5 && t < 53.5) sceneP2(t, ct);
  if (t >= 52.5 && t < 66.5) sceneP3(t, ct);
  if (t >= 65.5 && t < 102.5) sceneP4(t, ct);
  if (t >= 101.5 && t < 111.5) sceneP5a(t, ct);
  if (t >= 110.5 && t < 126.5) sceneP5b(t, ct);
  if (t >= 125.5 && t < 145) sceneHand(t);
  return Promise.all(pending);
}

async function setup() {
  const body = $("fw-body");
  body.innerHTML = FIRMWARE.map((f) =>
    `<div><span class="env">${f.env}</span>  <span class="ok">${f.status}</span>  ${f.duration}</div>` +
    `<div class="dim">${esc(f.ram)}</div><div class="dim">${esc(f.flash)}</div><div class="gap"></div>`).join("") +
    `<div class="ok">${FIRMWARE.filter((f) => f.status === "SUCCESS").length} succeeded · ${FIRMWARE.filter((f) => f.status !== "SUCCESS").length} failed</div>`;
  await document.fonts.ready;
  await Promise.all(["Barlow", "Barlow Condensed"].flatMap((f) => [document.fonts.load(`500 20px "${f}"`), document.fonts.load(`600 20px "${f}"`), document.fonts.load(`700 20px "${f}"`)]));
  await renderAt(0);
}
