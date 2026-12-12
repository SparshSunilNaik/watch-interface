import { useEffect, useReducer } from "react";
import { Info, RotateCcw, ScanLine, Send, Wifi, WifiOff, CheckCheck } from "lucide-react";
import { WatchFace } from "./WatchFace";
import { canConfirm, footer, initialState, reducer, RECORDED_COUNT } from "../sim/sim";
import { REPO } from "../config";

// Timings from shared/core/config.h: a displayed decision is hidden after 10 s,
// the "+1 PICKED" banner shows for 2.5 s; uploads are retried every 1.5 s.
const DECISION_TTL = 10000;
const CONFIRMED_MS = 2500;
const SYNC_MS = 1300;

export function WatchSim() {
  const [s, dispatch] = useReducer(reducer, initialState);

  useEffect(() => {
    if (s.screen === "READY") return;
    const id = window.setTimeout(() => dispatch({ type: "expire" }), s.screen === "PICK_CONFIRMED" ? CONFIRMED_MS : DECISION_TTL);
    return () => window.clearTimeout(id);
  }, [s.screen, s.observed, s.today]);

  useEffect(() => {
    if (!s.online || s.queue.length === 0) return;
    const id = window.setTimeout(() => dispatch({ type: "syncDone" }), SYNC_MS);
    return () => window.clearTimeout(id);
  }, [s.online, s.queue.length]);

  const f = footer(s);
  const o = s.current;
  const confirmable = canConfirm(s);

  return (
    <div className="sim" data-testid="sim">
      <div className="sim-stage">
        <div className="sim-badge"><Info size={15} aria-hidden /> Interactive browser simulation</div>
        <div className="sim-device">
          <WatchFace screen={s.screen} current={o} today={s.today} session={s.session} footer={f} />
        </div>
        <p className="sim-caption">Recreation of the native 240 × 280 LVGL screen. Not the watch program itself.</p>
      </div>

      <div className="sim-panel">
        <div className="sim-controls" role="group" aria-label="Simulation controls">
          <button className="btn primary" onClick={() => dispatch({ type: "observe" })}>
            <ScanLine size={18} aria-hidden /> Observe next apple
          </button>
          <button className="btn" onClick={() => dispatch({ type: "confirm" })} disabled={!confirmable}
            aria-describedby="confirm-hint">
            <CheckCheck size={18} aria-hidden /> Confirm harvest
          </button>
          <button className="btn" onClick={() => dispatch({ type: "resend" })} disabled={!s.lastEventId}>
            <Send size={17} aria-hidden /> Re-send confirmation
          </button>
          <button className={`btn toggle ${s.online ? "" : "off"}`} onClick={() => dispatch({ type: "toggleOnline" })}
            aria-pressed={!s.online}>
            {s.online ? <Wifi size={18} aria-hidden /> : <WifiOff size={18} aria-hidden />}
            Control center: {s.online ? "online" : "offline"}
          </button>
          <button className="btn ghost" onClick={() => dispatch({ type: "reset" })}>
            <RotateCcw size={17} aria-hidden /> Reset
          </button>
        </div>
        <p className="sim-hint" id="confirm-hint">
          {confirmable ? "The camera saw this apple picked? Confirm it — only now does the count change."
            : o?.decision === "SKIP" ? "SKIP: the camera does not confirm a pick. Observe the next apple."
            : o && s.harvested.includes(o.appleId) ? "Recorded. Try re-sending the same confirmation, or take the control center offline."
            : "Start by observing an apple. A PICK decision alone never changes the count."}
        </p>

        <div className="sim-obs" aria-live="polite">
          {o ? (
            <>
              <div className="kv"><span>Apple</span><b className="mono">{o.appleId}</b></div>
              <div className="kv"><span>Variety</span><b>{o.variety}</b></div>
              <div className="kv"><span>Ripeness</span><b className="mono">{o.ripeness.toFixed(2)}</b></div>
              <div className="kv"><span>Detection confidence</span><b className="mono">{o.confidence.toFixed(2)}</b></div>
              <div className="kv"><span>Damage</span><b>{o.damaged ? "detected" : "none"}</b></div>
              <div className="kv"><span>Watch decision</span><b className={o.decision === "PICK" ? "good" : "bad"}>{o.decision} · <span className="mono">{o.reasonCode}</span></b></div>
            </>
          ) : (
            <p className="muted">No observation yet. Each one replays a camera message and the watch's actual answer from a recorded run ({RECORDED_COUNT} in sequence, policy <span className="mono">demo-1.0</span>).</p>
          )}
        </div>

        <div className="sim-stats">
          <div><b data-testid="stat-today">{s.today}</b><span>Picked today</span></div>
          <div><b data-testid="stat-queued" className={s.queue.length ? "warn" : ""}>{s.queue.length}</b><span>Queued on the watch</span></div>
          <div><b data-testid="stat-cc">{s.ccReceived}</b><span>Received by control center</span></div>
        </div>

        <ol className="sim-log" aria-label="Simulated message log" data-testid="sim-log">
          {s.log.length === 0 && <li className="muted">Messages appear here.</li>}
          {s.log.map((e) => (
            <li key={e.id} className={`${e.kind} ${e.tone ?? ""}`}><span className="who">{e.kind}</span><span className="mono">{e.text}</span></li>
          ))}
        </ol>
        <p className="fine">
          Runs entirely in your browser: nothing is sent to hardware or to a server. Decisions are replayed from the real
          watch software; counting follows the <a href={`${REPO}/blob/main/docs/PROTOCOL.md#5-counting-rules-normative`}>protocol's counting rules</a>.
        </p>
      </div>
    </div>
  );
}
