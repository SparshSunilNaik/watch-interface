// Every frame is a pure function of time t (seconds). The watch screen, the
// dashboard and the camera console are frames recorded from the running
// software (capture.py); "capture time" ct maps each moment of the video to
// the recording. Nothing below synthesises application output.
"use strict";

const $ = (id) => document.getElementById(id);
const clamp = (x, a = 0, b = 1) => Math.min(b, Math.max(a, x));
const easeOut = (x) => 1 - Math.pow(1 - clamp(x), 3);
const easeInOut = (x) => { x = clamp(x); return x < 0.5 ? 4 * x * x * x : 1 - Math.pow(-2 * x + 2, 3) / 2; };
const ramp = (t, a, d = 0.7) => easeOut((t - a) / d);
const win = (t, a, b, fi = 0.6, fo = 0.5) => Math.min(ramp(t, a, fi), 1 - easeInOut((t - (b - fo)) / fo));
const lerp = (a, b, x) => a + (b - a) * x;

const SCENES = [["s1", 0, 7], ["s2", 7, 19], ["s3", 19, 32], ["s4", 32, 49], ["s5", 49, 63], ["s6", 63, 81],
                ["s7", 81, 96], ["s8", 96, 110]];
const DURATION = 110;
const DPR = 1.5;               // device scale factor used for browser captures
const CAP = "../.work/capture/";   // tools/video/.work (git-ignored)

// ---------------------------------------------------------------- data lookups
function frameAt(list, ct) {
  let lo = 0, hi = list.length - 1;
  if (ct <= list[0].t) return list[0];
  while (lo < hi) { const mid = (lo + hi + 1) >> 1; if (list[mid].t <= ct) lo = mid; else hi = mid - 1; }
  return list[lo];
}
function stateAt(ct) { return frameAt(STATES, ct); }
const mark = (name) => MARKS.find((m) => m.name === name);

// ---------------------------------------------------------------- image updates
const pending = [];
function setSrc(img, src) {
  if (img.dataset.src === src) return;
  img.dataset.src = src;
  img.src = src;
  pending.push(img.decode().catch(() => {}));
}

// ---------------------------------------------------------------- watch component
const WATCH_W = 1072, BEZEL = 56, PX = 4;
const watches = {};
function makeWatch(slotId) {
  const slot = $(slotId);
  slot.appendChild($("watch-tpl").content.cloneNode(true));
  watches[slotId] = { slot, img: slot.querySelector(".frame") };
}
function placeWatch(slotId, x, y, s, opacity = 1) {
  const w = watches[slotId];
  w.slot.style.transform = `translate(${x}px, ${y}px) scale(${s})`;
  w.slot.style.opacity = opacity;
  w.geom = { x, y, s };
}
function showWatch(slotId, ct) {
  setSrc(watches[slotId].img, CAP + "watch4x/" + frameAt(WATCH, ct).file);
}
// native screen pixel -> stage coordinates
function screenPoint(slotId, nx, ny) {
  const g = watches[slotId].geom;
  return [g.x + g.s * (BEZEL + PX * nx), g.y + g.s * (BEZEL + PX * ny)];
}

// ---------------------------------------------------------------- browser crops
// Show region `rectName` of the page captured at ct inside box (width w).
function showCrop(boxId, page, ct, rectName, w, opts = {}) {
  const box = $(boxId), img = box.querySelector("img");
  const f = frameAt(BROWSER[page], ct);
  const r = f.rects[rectName];
  if (!r) return;
  const pad = opts.pad ?? 12;
  const rw = r[2] * (opts.widthFraction ?? 1);
  const rh = opts.height ?? r[3];
  const s = w / ((rw + 2 * pad) * DPR);
  setSrc(img, CAP + page + "/" + f.file);
  img.style.width = (2160 * s) + "px";
  img.style.transform = `translate(${-(r[0] - pad) * DPR * s}px, ${-(r[1] - pad) * DPR * s}px)`;
  box.style.width = w + "px";
  let h = (rh + 2 * pad) * DPR * s;
  if (opts.maxH) h = Math.min(h, opts.maxH);
  box.style.height = h + "px";
}

// ---------------------------------------------------------------- JSON cards
const esc = (s) => String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;");
function jsonHtml(obj, highlight = {}) {
  const keys = Object.keys(obj);
  const lines = keys.map((k, i) => {
    const v = obj[k];
    let val;
    if (typeof v === "string") val = `<span class="${highlight[k] || "s"}">"${esc(v)}"</span>`;
    else if (typeof v === "boolean") val = `<span class="b">${v}</span>`;
    else val = `<span class="n">${v}</span>`;
    return `  <span class="k">"${k}"</span>: ${val}${i < keys.length - 1 ? "," : ""}`;
  });
  return "{\n" + lines.join("\n") + "\n}";
}
function requestCard(m) {
  const r = m.request;
  return jsonHtml({ apple_id: m.apple_id, ripeness_score: r.ripeness_score, detection_confidence: r.detection_confidence,
                    damage_detected: r.damage_detected, variety: r.variety });
}
function responseCard(m) {
  const d = m.decision;
  const cls = d.decision === "PICK" ? "pick" : "skip";
  return jsonHtml({ decision: d.decision, reason_code: d.reason_code, reason: d.reason, policy_version: d.policy_version,
                    decision_id: d.decision_id, decided_at: d.decided_at }, { decision: cls });
}

// ---------------------------------------------------------------- architecture paths
function drawPath(id, t, a, d) {
  const p = $(id), len = p.getTotalLength();
  const x = easeInOut((t - a) / d);
  p.style.strokeDasharray = `${len}`;
  p.style.strokeDashoffset = `${len * (1 - x)}`;
  p.style.opacity = x > 0 ? 1 : 0;
}
function moveDot(dotId, pathId, t, a, d) {
  const p = $(pathId), dot = $(dotId), len = p.getTotalLength();
  const x = (t - a) / d;
  if (x <= 0 || x >= 1) { dot.style.opacity = 0; return; }
  const pt = p.getPointAtLength(len * easeInOut(x));
  dot.setAttribute("cx", pt.x); dot.setAttribute("cy", pt.y);
  dot.style.opacity = Math.min(1, x * 6, (1 - x) * 6);
}

function fade(el, o, dy = 0) {
  el = typeof el === "string" ? $(el) : el;
  el.style.opacity = o;
  el.style.transform = dy ? `translateY(${(1 - o) * dy}px)` : "";
}

// ---------------------------------------------------------------- scenes
function chip(text, o) {
  $("chip-text").textContent = text;
  $("chip").style.opacity = o;
}

function s1(t) {
  fade("s1-brand", ramp(t, 0.5, 1.0), 24);
  fade("s1-product", ramp(t, 1.0, 0.9), 18);
  $("s1-rule").style.width = 96 * ramp(t, 1.6, 0.8) + "px";
  fade("s1-tag", ramp(t, 2.0, 0.9), 14);
  const r = ramp(t, 1.2, 1.8);
  placeWatch("s1-watch", 1170, lerp(230, 190, r), lerp(0.52, 0.56, r) + 0.006 * t, r);
  showWatch("s1-watch", 5.5 + t * 0.4);
}

function s2(t) {
  fade("s2-eyebrow", ramp(t, 7.3, 0.6));
  fade("s2-title", ramp(t, 7.5, 0.8), 16);
  fade("n-cam", ramp(t, 7.9, 0.7), 20);
  fade("n-watch", ramp(t, 8.2, 0.7), 20);
  fade("n-cc", ramp(t, 8.5, 0.7), 20);
  drawPath("p-observe", t, 9.2, 0.8);   moveDot("d-observe", "p-observe", t, 9.5, 0.9);   fade("l-observe", ramp(t, 9.4, 0.5));
  drawPath("p-decide", t, 10.6, 0.9);   moveDot("d-decide", "p-decide", t, 10.9, 1.1);    fade("l-decide", ramp(t, 10.8, 0.5));
  drawPath("p-confirm", t, 12.6, 0.8);  moveDot("d-confirm", "p-confirm", t, 12.9, 0.9); fade("l-confirm", ramp(t, 12.8, 0.5));
  drawPath("p-sync", t, 14.2, 0.8);     moveDot("d-sync1", "p-sync", t, 14.5, 1.0);      moveDot("d-sync2", "p-sync", t, 14.9, 1.0);
  fade("l-sync", ramp(t, 14.4, 0.5));
  fade("s2-note", ramp(t, 15.8, 0.8));
  const pulse = Math.max(0, 1 - Math.abs(t - 11.6) / 0.9);
  $("n-watch").style.boxShadow = `0 0 0 1px rgba(62,224,122,${0.15 + 0.35 * pulse}), 0 0 ${80 + 60 * pulse}px rgba(62,224,122,${0.12 + 0.18 * pulse})`;
}

const S3_CALLOUTS = [["c-cam", 21.0, 20], ["c-dec", 22.6, 103], ["c-count", 24.2, 212], ["c-hub", 25.8, 256]];
function s3(t) {
  fade("s3-copy", ramp(t, 19.3, 0.9), 16);
  const s = lerp(0.70, 0.735, easeInOut((t - 19) / 13));
  const x = 760 - (s - 0.70) * 400, y = 540 - (1232 * s) / 2;
  placeWatch("s3-watch", x, y, s, ramp(t, 19.1, 0.9));
  showWatch("s3-watch", 35.0 + (t - 19) * 0.5);
  for (const [id, at, ny] of S3_CALLOUTS) {
    const [ex] = screenPoint("s3-watch", 240, 0);
    const [, py] = screenPoint("s3-watch", 0, ny);
    const el = $(id), o = ramp(t, at, 0.6);
    const labelX = 1600;
    el.style.left = labelX + "px";
    el.style.top = (py - 16) + "px";
    el.style.opacity = o;
    const line = el.querySelector(".cl-line");
    const startX = ex + 8;
    line.style.left = (startX - labelX) + "px";
    line.style.width = Math.max(0, (labelX - 18 - startX) * easeOut((t - at) / 0.6)) + "px";
  }
  chip("Native desktop watch simulator · actual LVGL frames", win(t, 19.2, 32));
}

function s4(t) {
  const partB = t >= 40.6;
  const ct = partB ? Math.min(21.9 + (t - 40.6), 28.9) : Math.min(10.4 + (t - 32), 17.35);
  placeWatch("s4-watch", 150, 540 - 1232 * 0.62 / 2, 0.62, ramp(t, 32.1, 0.8));
  showWatch("s4-watch", ct);
  fade("s4-l1", ramp(t, 32.5, 0.7), 14);
  fade("s4-l2", ramp(t, 33.9, 0.7), 14);
  const m = mark(partB ? "observe_skip_1" : "observe_pick_1");
  $("s4-req-body").innerHTML = requestCard(m);
  $("s4-res-body").innerHTML = responseCard(m);
  const pill = $("s4-res-pill");
  pill.className = "pill " + (m.decision.decision === "PICK" ? "green" : "red");
  const swap = 1 - Math.max(0, 1 - Math.abs(t - 40.6) / 0.35);  // brief dip while content swaps
  const reqAt = partB ? 41.0 : 33.2, resAt = partB ? 41.5 : 33.6;
  fade("s4-req", Math.min(ramp(t, reqAt, 0.5), swap), 12);
  fade("s4-res", Math.min(ramp(t, resAt, 0.5), swap), 12);
  fade("s4-policy", ramp(t, 35.6, 0.8));
  chip("Watch simulator  ·  Simulated camera", win(t, 32.2, 49));
}

function s5(t) {
  const ct = Math.min(28.8 + (t - 49), 35.2);
  placeWatch("s5-watch", 150, 540 - 1232 * 0.62 / 2, 0.62, ramp(t, 49.1, 0.8));
  showWatch("s5-watch", ct);
  const copyOut = 1 - easeInOut((t - 55.2) / 0.5);
  $("s5-l1").style.opacity = Math.min(ramp(t, 49.4, 0.7), copyOut);
  $("s5-l2").style.opacity = Math.min(ramp(t, 50.1, 0.7), copyOut);
  const steps = [["s5-st1", 50.7, 49.7], ["s5-st2", 52.2, 52.3], ["s5-st3", 52.7, 52.7]];
  for (const [id, at, on] of steps) {
    fade(id, Math.min(ramp(t, at, 0.5), copyOut), 10);
    $(id).classList.toggle("on", t >= on);
  }
  const dashO = ramp(t, 55.9, 0.7);
  $("s5-dash").style.opacity = dashO;
  $("s5-dash").style.transform = `translateY(${(1 - dashO) * 16}px)`;
  const dct = 35.6 + Math.max(0, t - 56) * 0.4;
  showCrop("s5-device", "dashboard", dct, "device", 960, { pad: 2 });
  showCrop("s5-events", "dashboard", dct, "events", 960, { pad: 2, widthFraction: 0.5 });
  fade("s5-match", ramp(t, 57.4, 0.6));
  chip(t < 55.6 ? "Watch simulator  ·  Simulated camera" : "Watch simulator  ·  Mock control center", win(t, 49.2, 63));
}

const S6_SEGMENTS = [[63.0, 40.0], [66.5, 45.4], [70.0, 57.6], [73.0, 63.4], [76.0, 71.9]];
function s6(t) {
  let seg = S6_SEGMENTS[0];
  for (const s of S6_SEGMENTS) if (t >= s[0]) seg = s;
  const ct = seg[1] + (t - seg[0]);
  placeWatch("s6-watch", 150, 540 - 1232 * 0.62 / 2, 0.62, ramp(t, 63.1, 0.8));
  showWatch("s6-watch", ct);
  fade("s6-l1", ramp(t, 66.6, 0.7), 12);
  fade("s6-l2", ramp(t, 73.2, 0.7), 12);
  fade("s6-l3", ramp(t, 77.3, 0.7), 12);
  const st = stateAt(ct);
  const pendingN = st.sync.pending, today = st.totals.today;
  $("s6-wn").textContent = today;
  $("s6-qn").textContent = pendingN;
  $("s6-qn").className = "stat-n " + (pendingN > 0 ? "warn" : "ok");
  $("s6-cn").textContent = today - pendingN;
  const outage = ct < mark("outage_off").t;
  $("s6-badge").className = "outage" + (outage ? "" : " ok");
  $("s6-badge-text").textContent = outage ? "Outage · mock answers HTTP 503"
                                          : "Restored · queue delivered";
  showCrop("s6-kpi", "dashboard", ct, "kpis", 430, { widthFraction: 0.198, pad: 2 });
  fade("s6-kpi", ramp(t, 63.6, 0.7));
  const since = ct - mark("outage_on").t;
  const mm = String(Math.floor(since / 60)).padStart(2, "0"), ss = String(Math.floor(since % 60)).padStart(2, "0");
  $("s6-rec").textContent = `recorded live · outage +${mm}:${ss} · condensed`;
  chip("Watch simulator  ·  Mock control center", win(t, 63.2, 81));
}

function s7(t) {
  fade("s7-eyebrow", ramp(t, 81.3, 0.6));
  fade("s7-title", ramp(t, 81.5, 0.8), 14);
  ["t1", "t2", "t3", "t4", "t5", "t6"].forEach((id, i) => fade(id, ramp(t, 82.3 + i * 0.22, 0.6), 14));
  const counts = [["r1", 84.4, 118], ["r2", 85.2, 964], ["r3", 86.0, 3]];
  for (const [id, at, n] of counts) {
    fade(id, ramp(t, at, 0.6), 12);
    $(id + "n").textContent = Math.round(n * easeOut((t - at) / 1.2));
  }
  fade("s7-pending", ramp(t, 88.4, 0.8), 10);
}

function s8(t) {
  const listOut = 1 - easeInOut((t - 102.4) / 0.6);
  $("s8-eyebrow").style.opacity = Math.min(ramp(t, 96.3, 0.6), listOut);
  $("s8-title").style.opacity = Math.min(ramp(t, 96.5, 0.8), listOut);
  ["d1", "d2", "d3", "d4", "d5", "d6"].forEach((id, i) => fade(id, Math.min(ramp(t, 97.2 + i * 0.32, 0.6), listOut), 12));
  const o = $("outro");
  o.style.opacity = ramp(t, 103.4, 1.0);
  const kids = o.children;
  $("s8-repo").style.opacity = Math.min(ramp(t, 99.4, 0.8), listOut);
  fade(kids[0], ramp(t, 103.4, 1.0), 20);
  fade(kids[1], ramp(t, 103.9, 0.9), 14);
  kids[2].style.width = 96 * ramp(t, 104.4, 0.8) + "px";
  fade(kids[3], ramp(t, 104.7, 0.9), 10);
  fade(kids[4], ramp(t, 105.4, 0.9), 8);
}

const RENDER = { s1, s2, s3, s4, s5, s6, s7, s8 };

window.renderAt = async function (t) {
  pending.length = 0;
  chip("", 0);
  for (const [id, a, b] of SCENES) {
    const el = $(id);
    const fi = id === "s1" ? 0.01 : 0.6, fo = id === "s8" ? 1.2 : 0.5;
    const o = t >= a && t < b ? win(t, a, b, fi, fo) : 0;
    el.style.display = o > 0.001 ? "block" : "none";
    el.style.opacity = o;
    if (o > 0.001) RENDER[id](t);
  }
  $("glow").style.opacity = 0.75 + 0.25 * Math.sin(t * 0.35);
  $("stage").style.opacity = Math.min(1, t / 0.8, (DURATION - t) / 0.6);
  await Promise.all(pending);
  return true;
};

window.setup = async function () {
  ["s1-watch", "s3-watch", "s4-watch", "s5-watch", "s6-watch"].forEach(makeWatch);
  await document.fonts.ready;
  await Promise.all(["Barlow", "Barlow Condensed"].flatMap((f) => [document.fonts.load(`500 20px "${f}"`), document.fonts.load(`600 20px "${f}"`)]));
  return true;
};
