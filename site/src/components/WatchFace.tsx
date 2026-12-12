import { Apple, Check, CircleCheck, CircleX, Eye, TriangleAlert, Upload } from "lucide-react";
import type { Observation, Screen } from "../sim/sim";

// HTML recreation of the native 240x280 LVGL layout (shared/ui/theme.h) for
// the browser simulation. Geometry and colours follow the C++ theme.
interface Props {
  screen: Screen;
  current: Observation | null;
  today: number;
  session: number;
  footer: { tone: "ok" | "sync" | "offline"; text: string };
}

export function WatchFace({ screen, current, today, session, footer }: Props) {
  return (
    <div className="lv" data-testid="watch-face" data-screen={screen} role="img" aria-label={`Simulated watch screen: ${label(screen, current)}. Picked today ${today}. ${footer.text}.`}>
      <div className="lv-status">
        <span className="lv-brand">ELMA</span>
        <span className="lv-cam">CAM<Check size={17} strokeWidth={3.4} /></span>
        <span className="lv-bat">SIM 87%</span>
      </div>

      <div className={`lv-panel ${screen.toLowerCase()}`}>
        {screen === "READY" && (
          <>
            <div className="lv-row"><Eye size={34} strokeWidth={2.4} /><b className="lv-ready">READY</b></div>
            <span className="lv-line">Look at the next apple</span>
          </>
        )}
        {(screen === "PICK" || screen === "SKIP") && current && (
          <>
            <div className="lv-row">
              {screen === "PICK" ? <CircleCheck size={40} strokeWidth={2.8} /> : <CircleX size={40} strokeWidth={2.8} />}
              <b className="lv-big">{screen}</b>
            </div>
            <span className="lv-line strong">{current.shortReason}</span>
            <span className="lv-id">{current.appleId}</span>
          </>
        )}
        {screen === "PICK_CONFIRMED" && current && (
          <>
            <div className="lv-row"><Apple size={34} strokeWidth={2.4} /><b className="lv-plus">+1 PICKED</b></div>
            <span className="lv-line">Harvest recorded</span>
            <span className="lv-id">{current.appleId}</span>
          </>
        )}
      </div>

      <div className="lv-counts">
        <div className="lv-today">
          <span className="lv-cap"><Apple size={14} strokeWidth={2.6} /> PICKED TODAY</span>
          <b data-testid="lv-today">{today}</b>
        </div>
        <div className="lv-sep" />
        <div className="lv-session">
          <span className="lv-cap">SESSION</span>
          <b className={session ? "" : "none"}>{session || "--"}</b>
        </div>
      </div>

      <div className={`lv-footer ${footer.tone}`} data-testid="lv-footer">
        {footer.tone === "ok" && <Check size={17} strokeWidth={3.2} />}
        {footer.tone === "sync" && <Upload size={16} strokeWidth={2.8} />}
        {footer.tone === "offline" && <TriangleAlert size={16} strokeWidth={2.8} />}
        <span>{footer.text}</span>
      </div>
    </div>
  );
}

function label(screen: Screen, o: Observation | null): string {
  if (screen === "READY") return "ready, look at the next apple";
  if (screen === "PICK_CONFIRMED") return `plus one picked, harvest recorded for ${o?.appleId}`;
  return `${screen}, ${o?.shortReason}, ${o?.appleId}`;
}
