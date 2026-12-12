import { asset, doc } from "../config";

const STEPS = [
  { n: "1", t: "Normal connectivity", img: "synced-2", d: "Two confirmed picks, uploaded within seconds. Hub OK, all synced." },
  { n: "2", t: "Control center disconnected", img: "offline-0", d: "The control-center process is stopped. The watch reports the hub offline and keeps working." },
  { n: "3", t: "Local event queueing", img: "offline-3", d: "Three more confirmed picks are counted and stored on the watch, queued for upload." },
  { n: "4", t: "Reconnection", img: null, d: "The control center restarts. The watch retries with backoff; here it reconnected 12 s later." },
  { n: "5", t: "Synchronization", img: "synced-5", d: "The queue drains in one batch. Watch and control center both report five." },
];
const DASH = [
  { img: "dash-normal", c: "Before the outage: 2 confirmed picks received." },
  { img: "dash-down", c: "Process stopped: the dashboard cannot reach its server." },
  { img: "dash-back", c: "Restarted with the same database, still 2 — waiting for the watch." },
  { img: "dash-restored", c: "After the watch's retry: 5, matching the watch." },
];

export function Reliability() {
  return (
    <div className="rel">
      <ol className="rel-steps">
        {STEPS.map((s) => (
          <li key={s.n} data-reveal>
            {s.img ? (
              <div className="rel-screen"><img src={asset(`images/screens/${s.img}.webp`)} alt={`Watch screen during step ${s.n}: ${s.t}`} width={720} height={840} loading="lazy" decoding="async" /></div>
            ) : (
              <div className="rel-screen rel-log" aria-label="Recorded reconnection timeline">
                <span><i className="mono">+0 s</i>control center process started, same database</span>
                <span><i className="mono">GET</i><b className="mono">/health → 200</b></span>
                <span><i className="mono">watch</i>still offline · 3 queued, waiting for its next retry</span>
                <span><i className="mono">+12 s</i><b className="mono">batch → accepted</b>queue empty</span>
              </div>
            )}
            <span className="rel-n">{s.n}</span>
            <b>{s.t}</b>
            <p>{s.d}</p>
          </li>
        ))}
      </ol>
      <div className="rel-dash" data-reveal>
        <p className="kicker">The mock control center, as recorded during the same test</p>
        <div className="dash-grid">
          {DASH.map((d) => (
            <figure key={d.img}>
              <img src={asset(`images/reliability/${d.img}.webp`)} alt={`Control-center dashboard: ${d.c}`} width={1290} height={d.img === "dash-down" ? 369 : 287} loading="lazy" decoding="async" />
              <figcaption>{d.c}</figcaption>
            </figure>
          ))}
        </div>
      </div>
      <p className="claim" data-reveal>
        Tested here: a stopped and restarted control-center process, a force-terminated watch process, and re-sent events,
        plus the automated suite. Not claimed: power loss, storage wear-out or every failure mode on real hardware — see{" "}
        <a href={doc("KNOWN_LIMITATIONS.md")}>known limitations</a>.
      </p>
    </div>
  );
}
