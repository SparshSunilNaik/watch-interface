import { useCallback, useEffect, useRef, useState } from "react";
import { api, Device, HarvestEvent, Health, Outage, RequestLogEntry, Summary } from "./api";

const POLL_MS = 1500;
const ONLINE_WINDOW_MS = 15_000; // watch heartbeats every 5 s

interface Data {
  health: Health | null;
  summary: Summary | null;
  devices: Device[];
  serverTime: string | null;
  events: HarvestEvent[];
  requests: RequestLogEntry[];
  outage: Outage | null;
}

const empty: Data = { health: null, summary: null, devices: [], serverTime: null, events: [], requests: [], outage: null };

function ms(iso: string | null | undefined): number | null {
  if (!iso) return null;
  const t = Date.parse(iso);
  return Number.isNaN(t) ? null : t;
}

function ago(iso: string | null | undefined, now: string | null): string {
  const a = ms(iso);
  const b = ms(now) ?? Date.now();
  if (a === null) return "never";
  const s = Math.max(0, Math.round((b - a) / 1000));
  if (s < 60) return `${s}s ago`;
  if (s < 3600) return `${Math.floor(s / 60)}m ${s % 60}s ago`;
  return `${Math.floor(s / 3600)}h ago`;
}

function clock(iso: string | null | undefined): string {
  const t = ms(iso);
  if (t === null) return "—";
  return new Date(t).toISOString().slice(11, 19);
}

function pct(v: unknown): string {
  return typeof v === "number" ? v.toFixed(2) : "—";
}

function DecisionBadge({ decision }: { decision: string }) {
  const cls = decision === "PICK" ? "badge pick" : decision === "SKIP" ? "badge skip" : "badge unknown";
  const icon = decision === "PICK" ? "✓" : decision === "SKIP" ? "✕" : "?";
  return (
    <span className={cls} title={`Watch decision before the pick: ${decision}`}>
      <span aria-hidden="true">{icon}</span> {decision}
    </span>
  );
}

function Kpi({ label, value, sub, tone }: { label: string; value: number | string; sub?: string; tone?: string }) {
  return (
    <div className={`kpi ${tone ?? ""}`}>
      <div className="kpi-value">{value}</div>
      <div className="kpi-label">{label}</div>
      {sub && <div className="kpi-sub">{sub}</div>}
    </div>
  );
}

function DeviceCard({ d, serverTime, ccToday }: { d: Device; serverTime: string | null; ccToday: number }) {
  const hb = d.heartbeat;
  const age = (ms(serverTime) ?? Date.now()) - (ms(d.last_heartbeat_at) ?? 0);
  const online = d.last_heartbeat_at !== null && age < ONLINE_WINDOW_MS;
  const cam = hb?.camera.status ?? "unknown";
  const pending = hb?.sync.pending ?? 0;
  const watchToday = hb?.totals.today;
  const parity =
    watchToday === undefined ? null : pending === 0 && watchToday === ccToday ? "match" : pending > 0 ? "pending" : "differs";
  return (
    <article className="device" data-testid={`device-${d.device_id}`}>
      <header>
        <div>
          <h3>{d.device_id}</h3>
          <div className="muted small">
            {hb?.hardware_model ?? "unknown model"} · fw {hb?.firmware_version ?? "?"} · {d.last_client_ip ?? "?"}
          </div>
        </div>
        <span className={`status ${online ? "ok" : "bad"}`}>
          <i /> {online ? "Online" : "Offline"} · heartbeat {ago(d.last_heartbeat_at, serverTime)}
        </span>
      </header>
      <dl className="grid">
        <dt>Camera</dt>
        <dd>
          <span className={`status inline ${cam === "connected" ? "ok" : cam === "disconnected" ? "bad" : "warn"}`}>
            <i /> {cam}
          </span>
          {hb?.camera.camera_id ? <span className="muted"> · {hb.camera.camera_id}</span> : null}
        </dd>
        <dt>Watch totals</dt>
        <dd>
          today <b>{watchToday ?? "—"}</b> · session <b>{hb?.totals.session ?? "—"}</b> · lifetime{" "}
          <b>{hb?.totals.lifetime ?? "—"}</b>
        </dd>
        <dt>Sync</dt>
        <dd>
          {pending === 0 ? "all records uploaded" : `${pending} record(s) queued on the watch`}
          {(hb?.sync.rejected ?? 0) > 0 && <span className="warn-text"> · {hb?.sync.rejected} rejected</span>}
          {parity === "match" && <span className="pill-ok"> ✓ counts match</span>}
          {parity === "differs" && <span className="warn-text"> · counts differ</span>}
        </dd>
        <dt>Session</dt>
        <dd>
          {hb?.session.session_id ? (
            <>
              {hb.session.session_id} {hb.session.active ? <span className="pill-ok">active</span> : <span className="muted">(ended)</span>}
              <span className="muted">
                {" "}
                · {hb.session.pick_decisions ?? 0} PICK / {hb.session.skip_decisions ?? 0} SKIP decisions
              </span>
            </>
          ) : (
            <span className="muted">no session</span>
          )}
        </dd>
        <dt>Current decision</dt>
        <dd>
          {hb?.current_decision ? (
            <>
              <DecisionBadge decision={hb.current_decision.decision} /> {hb.current_decision.reason_code}{" "}
              <span className="muted">· {hb.current_decision.apple_id}</span>
            </>
          ) : (
            <span className="muted">none</span>
          )}
        </dd>
        <dt>Received here</dt>
        <dd>
          {d.records_received} record(s), {d.policy_deviations} policy deviation(s) · last batch {ago(d.last_batch_at, serverTime)}
        </dd>
        <dt>Battery</dt>
        <dd>
          {hb?.battery.available ? (
            <>
              {hb.battery.percent}%{" "}
              {hb.battery.simulated && <span className="sim" title="Value produced by the desktop simulator">SIMULATED</span>}
            </>
          ) : (
            <span className="muted">not reported</span>
          )}
        </dd>
        <dt>Clock / policy</dt>
        <dd>
          {hb?.watch_clock_valid ? "watch clock valid" : <span className="warn-text">watch clock NOT synchronised</span>} · policy{" "}
          {hb?.policy_version ?? "?"} · storage {hb?.storage_ok === false ? <span className="warn-text">problem</span> : "ok"}
        </dd>
      </dl>
    </article>
  );
}

export default function App() {
  const [data, setData] = useState<Data>(empty);
  const [error, setError] = useState<string | null>(null);
  const [updated, setUpdated] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);
  const [newIds, setNewIds] = useState<Set<number>>(new Set());
  const lastMax = useRef<number>(0);

  const refresh = useCallback(async () => {
    try {
      const [health, summary, devices, events, requests, outage] = await Promise.all([
        api.health(),
        api.summary(),
        api.devices(),
        api.events(60),
        api.requests(40),
        api.outage().catch(() => null),
      ]);
      const max = events.events.reduce((m, e) => Math.max(m, e.id), 0);
      if (lastMax.current > 0) {
        setNewIds(new Set(events.events.filter((e) => e.id > lastMax.current).map((e) => e.id)));
      }
      lastMax.current = Math.max(lastMax.current, max);
      setData({
        health,
        summary,
        devices: devices.devices,
        serverTime: devices.server_time,
        events: events.events,
        requests: requests.requests,
        outage,
      });
      setError(null);
      setUpdated(new Date().toISOString());
    } catch (e) {
      setError(e instanceof Error ? e.message : String(e));
    }
  }, []);

  useEffect(() => {
    void refresh();
    const t = setInterval(() => void refresh(), POLL_MS);
    return () => clearInterval(t);
  }, [refresh]);

  const toggleOutage = async () => {
    if (!data.outage) return;
    setBusy(true);
    try {
      await api.setOutage(!data.outage.enabled);
      await refresh();
    } catch (e) {
      setError(e instanceof Error ? e.message : String(e));
    } finally {
      setBusy(false);
    }
  };

  const s = data.summary;
  const outageOn = data.outage?.enabled ?? data.health?.outage_simulation ?? false;
  const ccTodayByDevice = new Map((s?.by_device ?? []).map((d) => [d.device_id, d.today]));

  return (
    <div className="app">
      <header className="top">
        <h1>
          <b>ELMA</b> control center <span className="tag">MOCK · demonstration receiver, not production</span>
        </h1>
        <div className="top-right">
          <span className={`status ${error ? "bad" : "ok"}`} data-testid="server-status">
            <i /> {error ? "Server unreachable" : `Server ok · v${data.health?.version ?? "?"}`}
          </span>
          {data.outage && (
            <button
              className={outageOn ? "danger active" : ""}
              onClick={toggleOutage}
              disabled={busy}
              data-testid="outage-toggle"
              title="Demo control: makes this server answer 503 to watches (only from this computer)"
            >
              {outageOn ? "End simulated outage" : "Simulate outage"}
            </button>
          )}
          <span className="muted small">updated {clock(updated)} UTC</span>
        </div>
      </header>

      {outageOn && (
        <div className="banner" role="status">
          Simulated outage is ON: watch uploads and heartbeats are refused with HTTP 503. Watches keep counting and queue
          their records.
        </div>
      )}
      {error && <div className="banner bad">Cannot load data: {error}</div>}

      <section className="kpis" aria-label="Key figures">
        <Kpi label={`Confirmed picks today (${s?.today.reporting_day ?? "—"} UTC)`} value={s?.today.confirmed ?? "—"} tone="green" />
        <Kpi
          label="Policy deviations today"
          value={s?.today.policy_deviations ?? "—"}
          sub="picked although the watch said SKIP"
          tone={(s?.today.policy_deviations ?? 0) > 0 ? "amber" : ""}
        />
        <Kpi label="Confirmed picks (all time)" value={s?.total_confirmed ?? "—"} />
        <Kpi
          label="Batches received"
          value={s?.batches.received ?? "—"}
          sub={`${s?.batches.duplicate_records ?? 0} duplicate records ignored · ${s?.batches.rejected_records ?? 0} rejected`}
        />
        <Kpi
          label="Decision before pick"
          value={`${s?.by_decision.PICK ?? 0} / ${s?.by_decision.SKIP ?? 0}`}
          sub={`PICK / SKIP${s?.by_decision.UNKNOWN ? ` · ${s.by_decision.UNKNOWN} unknown` : ""}`}
        />
      </section>

      <div className="cols">
        <section className="panel">
          <h2>Watches</h2>
          {data.devices.length === 0 ? (
            <p className="muted">No watch has contacted this control center yet.</p>
          ) : (
            data.devices.map((d) => (
              <DeviceCard key={d.device_id} d={d} serverTime={data.serverTime} ccToday={ccTodayByDevice.get(d.device_id) ?? 0} />
            ))
          )}
          <h2 className="mt">Sessions</h2>
          <table>
            <thead>
              <tr>
                <th>Session</th>
                <th>Watch</th>
                <th className="num">Picks</th>
                <th className="num">Deviations</th>
                <th>First → last pick (UTC)</th>
              </tr>
            </thead>
            <tbody>
              {(s?.sessions ?? []).map((x) => (
                <tr key={`${x.device_id}/${x.session_id}`}>
                  <td className="mono">{x.session_id ?? "—"}</td>
                  <td className="mono">{x.device_id}</td>
                  <td className="num">{x.picked}</td>
                  <td className="num">{x.deviations}</td>
                  <td className="mono">
                    {clock(x.first_pick_at)} → {clock(x.last_pick_at)}
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </section>

        <section className="panel">
          <h2>Network requests from watches</h2>
          <table className="log" data-testid="request-log">
            <thead>
              <tr>
                <th>Time</th>
                <th>Request</th>
                <th className="num">Status</th>
                <th>Summary</th>
              </tr>
            </thead>
            <tbody>
              {data.requests.map((r) => (
                <tr key={r.id}>
                  <td className="mono">{clock(r.at)}</td>
                  <td className="mono">
                    {r.method} {r.path}
                  </td>
                  <td className={`num mono st${String(r.status)[0]}`}>{r.status}</td>
                  <td className="small">{r.summary || <span className="muted">{r.device_id ?? ""}</span>}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </section>
      </div>

      <section className="panel">
        <h2>Confirmed harvest records (newest first)</h2>
        <table data-testid="events-table">
          <thead>
            <tr>
              <th>Picked (UTC)</th>
              <th>Apple</th>
              <th>Watch decision</th>
              <th>Reason</th>
              <th className="num">Ripeness</th>
              <th className="num">Det. conf.</th>
              <th>Damage</th>
              <th>Session</th>
              <th>Record</th>
              <th className="num">Upload delay</th>
            </tr>
          </thead>
          <tbody>
            {data.events.length === 0 && (
              <tr>
                <td colSpan={10} className="muted">
                  No confirmed harvest records yet.
                </td>
              </tr>
            )}
            {data.events.map((e) => {
              const delay = (ms(e.ingested_at) ?? 0) - (ms(e.occurred_at) ?? 0);
              return (
                <tr key={e.id} className={newIds.has(e.id) ? "fresh" : ""}>
                  <td className="mono">{clock(e.occurred_at)}</td>
                  <td className="mono">{e.apple_id}</td>
                  <td>
                    <DecisionBadge decision={e.decision} />
                    {e.policy_deviation && (
                      <span className="badge dev" title="Picked although the watch decided SKIP">
                        ⚠ deviation
                      </span>
                    )}
                  </td>
                  <td className="small">{e.decision_reason_code ?? "—"}</td>
                  <td className="num mono">{pct(e.attributes.ripeness_score)}</td>
                  <td className="num mono">{pct(e.attributes.detection_confidence)}</td>
                  <td>{e.attributes.damage_detected === undefined ? "—" : e.attributes.damage_detected ? "yes" : "no"}</td>
                  <td className="mono small">{e.session_id ?? "—"}</td>
                  <td className="mono small">{e.record_id}</td>
                  <td className="num mono">{delay > 0 ? `${(delay / 1000).toFixed(1)} s` : "—"}</td>
                </tr>
              );
            })}
          </tbody>
        </table>
      </section>
      <footer className="muted small">
        Records are counted once per (watch, record id) and once per (watch, harvest event id). Times are stored in UTC; the
        source time (occurred_at) and receipt times are kept separately.
      </footer>
    </div>
  );
}
