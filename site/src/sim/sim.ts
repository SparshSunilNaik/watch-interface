// Browser-only illustration of the watch's counting and synchronization rules.
// Observations and the watch's decisions are replayed from a recording of the
// real software (src/data/fixtures.json); counts, queue and sync state are
// computed here, following docs/PROTOCOL.md section 5. Nothing is sent anywhere.
import fixtures from "../data/fixtures.json";

export type Screen = "READY" | "PICK" | "SKIP" | "PICK_CONFIRMED";

export interface Observation {
  appleId: string;
  variety: string;
  ripeness: number;
  confidence: number;
  damaged: boolean;
  decision: "PICK" | "SKIP";
  reasonCode: string;
  shortReason: string;
  decisionId: string;
}

export interface LogEntry {
  id: number;
  kind: "camera" | "watch" | "sync" | "info";
  text: string;
  tone?: "good" | "bad" | "warn";
}

export interface SimState {
  screen: Screen;
  current: Observation | null;   // apple on screen / last observed
  observed: number;              // observations sent so far
  today: number;
  session: number;
  harvested: string[];           // apple ids recorded (unique)
  lastEventId: string | null;    // last harvest event id (for re-send)
  queue: string[];               // record ids waiting for the control center
  ccReceived: number;
  online: boolean;
  syncing: boolean;
  log: LogEntry[];
  seq: number;
}

interface RecordedObservation {
  request: { apple_id: string; attributes: { ripeness_score: number; detection_confidence: number; damage_detected: boolean; variety: string } };
  response: { decision: "PICK" | "SKIP"; reason_code: string; decision_id: string };
  short_reason: string;
}
const RECORDED = fixtures.observations as unknown as RecordedObservation[];

export const initialState: SimState = {
  screen: "READY", current: null, observed: 0, today: 0, session: 0, harvested: [], lastEventId: null,
  queue: [], ccReceived: 0, online: true, syncing: false, log: [], seq: 0,
};

export type Action =
  | { type: "observe" }
  | { type: "confirm" }
  | { type: "resend" }
  | { type: "toggleOnline" }
  | { type: "syncDone" }
  | { type: "expire" }
  | { type: "reset" };

const pad = (n: number) => String(n).padStart(4, "0");

function log(s: SimState, kind: LogEntry["kind"], text: string, tone?: LogEntry["tone"]): SimState {
  const seq = s.seq + 1;
  return { ...s, seq, log: [{ id: seq, kind, text, tone }, ...s.log].slice(0, 7) };
}

export function nextObservation(n: number): Observation {
  const r = RECORDED[n % RECORDED.length];
  const a = r.request.attributes;
  // Fresh apple id on every pass through the recording, as a real camera would send.
  const prefix = r.request.apple_id.replace(/-\d+$/, "");
  return {
    appleId: `${prefix}-${pad(n + 1)}`,
    variety: a.variety,
    ripeness: a.ripeness_score,
    confidence: a.detection_confidence,
    damaged: a.damage_detected,
    decision: r.response.decision,
    reasonCode: r.response.reason_code,
    shortReason: r.short_reason,
    decisionId: `dec-0001-${String(n + 1).padStart(6, "0")}`,
  };
}

export function canConfirm(s: SimState): boolean {
  return !!s.current && s.current.decision === "PICK" && !s.harvested.includes(s.current.appleId);
}

export function reducer(s: SimState, a: Action): SimState {
  switch (a.type) {
    case "observe": {
      const o = nextObservation(s.observed);
      let n: SimState = { ...s, observed: s.observed + 1, current: o, screen: o.decision };
      n = log(n, "camera", `POST /api/v1/camera/detections  ${o.variety} · ripeness ${o.ripeness.toFixed(2)} · confidence ${o.confidence.toFixed(2)}${o.damaged ? " · damaged" : ""}`);
      return log(n, "watch", `200 ${o.decision} · ${o.reasonCode} · count unchanged (${s.today})`, o.decision === "PICK" ? "good" : "bad");
    }
    case "confirm": {
      if (!canConfirm(s) || !s.current) return s;
      const o = s.current;
      const eventId = `pick-camera-001-${o.appleId.replace(/^apple-/, "")}`;
      const today = s.today + 1;
      let n: SimState = {
        ...s, screen: "PICK_CONFIRMED", today, session: s.session + 1, harvested: [...s.harvested, o.appleId],
        lastEventId: eventId, queue: [...s.queue, `r${pad(today)}`], syncing: s.online,
      };
      n = log(n, "camera", `POST /api/v1/camera/harvest-events  apple.picked · ${o.appleId}`);
      n = log(n, "watch", `201 recorded · counted · picked today ${today}`, "good");
      if (!s.online) n = log(n, "sync", `upload deferred · control center unreachable · ${n.queue.length} queued`, "warn");
      return n;
    }
    case "resend": {
      if (!s.lastEventId) return s;
      const n = log(s, "camera", `POST /api/v1/camera/harvest-events  same event re-sent · ${s.lastEventId}`);
      return log(n, "watch", `200 duplicate · DUPLICATE_EVENT · counted: false · picked today ${s.today}`, "warn");
    }
    case "toggleOnline": {
      const online = !s.online;
      let n: SimState = { ...s, online, syncing: online && s.queue.length > 0 };
      n = log(n, "info", online ? "control center reachable again · watch retries" : "control center unreachable · harvesting continues", online ? "good" : "warn");
      return n;
    }
    case "syncDone": {
      if (!s.online || s.queue.length === 0) return { ...s, syncing: false };
      const k = s.queue.length;
      const n: SimState = { ...s, ccReceived: s.ccReceived + k, queue: [], syncing: false };
      return log(n, "sync", `POST /api/v1/harvest/batches  ${k} record${k > 1 ? "s" : ""} · 200 accepted · all synced`, "good");
    }
    case "expire":
      return s.screen === "READY" ? s : { ...s, screen: "READY" };
    case "reset":
      return initialState;
  }
}

export function footer(s: SimState): { tone: "ok" | "sync" | "offline"; text: string } {
  if (!s.online) return { tone: "offline", text: `Hub offline · ${s.queue.length} queued` };
  if (s.queue.length > 0) return { tone: "sync", text: `Hub syncing · ${s.queue.length} left` };
  return { tone: "ok", text: "Hub OK · all synced" };
}

export const RECORDED_COUNT = RECORDED.length;
