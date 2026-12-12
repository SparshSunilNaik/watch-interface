import { useEffect, useState } from "react";
import { Camera, MonitorDot, Watch } from "lucide-react";
import { useInView, useReducedMotion } from "../hooks";

const STEPS = [
  { n: "01", key: "observe", title: "Observe", text: "The head-mounted camera detects an apple and sends its observations.", msg: "POST /api/v1/camera/detections" },
  { n: "02", key: "decide", title: "Decide", text: "The watch evaluates the observations and returns PICK or SKIP.", msg: "200 · decision in the same response" },
  { n: "03", key: "confirm", title: "Confirm", text: "The camera recognizes when the apple has actually been harvested.", msg: "POST /api/v1/camera/harvest-events" },
  { n: "04", key: "sync", title: "Sync", text: "The watch records the confirmed event and synchronizes it to the control center.", msg: "POST /api/v1/harvest/batches" },
] as const;
type Key = (typeof STEPS)[number]["key"];

// Two geometries: horizontal (wide screens) and vertical (phones).
const H = {
  vb: "0 0 1000 380",
  nodes: { cam: [140, 190], watch: [500, 190], cc: [860, 190] },
  paths: {
    observe: "M 205 150 C 300 70, 400 70, 440 140",
    decide: "M 440 240 C 400 320, 300 320, 205 230",
    confirm: "M 210 190 L 430 190",
    sync: "M 570 190 L 790 190",
  },
  labels: { observe: [322, 82], decide: [322, 322], confirm: [320, 176], sync: [680, 176] },
};
const V = {
  vb: "0 0 360 760",
  nodes: { cam: [180, 110], watch: [180, 390], cc: [180, 670] },
  paths: {
    observe: "M 120 170 C 60 230, 70 290, 130 335",
    decide: "M 230 335 C 290 290, 300 230, 240 170",
    confirm: "M 180 175 L 180 325",
    sync: "M 180 455 L 180 605",
  },
  labels: { observe: [78, 236], decide: [282, 236], confirm: [180, 284], sync: [180, 534] },
};

export function Workflow() {
  const reduced = useReducedMotion();
  const [ref, inView] = useInView<HTMLDivElement>("-10% 0px");
  const [active, setActive] = useState<Key>("observe");
  const [pinned, setPinned] = useState(false);

  useEffect(() => {
    if (reduced || pinned || !inView) return;
    const id = window.setInterval(() => {
      setActive((k) => STEPS[(STEPS.findIndex((s) => s.key === k) + 1) % STEPS.length].key);
    }, 2600);
    return () => window.clearInterval(id);
  }, [reduced, pinned, inView]);

  return (
    <div className="flow" ref={ref}>
      <div className="flow-figure" role="img" aria-label="Flow: the camera sends an observation to the watch; the watch returns PICK or SKIP in the same response; the camera confirms the harvest to the watch; the watch synchronizes the record to the control center.">
        <Diagram g={H} cls="flow-h" active={active} reduced={reduced} />
        <Diagram g={V} cls="flow-v" active={active} reduced={reduced} />
      </div>
      <ol className="flow-steps">
        {STEPS.map((s) => (
          <li key={s.key} className={s.key === active ? "on" : ""}>
            <button onClick={() => { setActive(s.key); setPinned(true); }} aria-pressed={s.key === active}>
              <span className="n">{s.n}</span>
              <span className="t">{s.title.toUpperCase()}</span>
              <span className="d">{s.text}</span>
              <code>{s.msg}</code>
            </button>
          </li>
        ))}
      </ol>
    </div>
  );
}

function Diagram({ g, cls, active, reduced }: { g: typeof H; cls: string; active: Key; reduced: boolean }) {
  const node = (id: keyof typeof g.nodes, label: string, sub: string, Icon: typeof Camera, hero = false) => {
    const [x, y] = g.nodes[id];
    return (
      <g className={`node ${hero ? "main" : ""}`} transform={`translate(${x} ${y})`}>
        <rect x={-74} y={-62} width={148} height={124} rx={22} />
        <Icon x={-15} y={-44} width={30} height={30} strokeWidth={1.6} />
        <text y={14} textAnchor="middle" className="nl">{label}</text>
        <text y={38} textAnchor="middle" className="ns">{sub}</text>
      </g>
    );
  };
  const label: Record<Key, string> = { observe: "01 Observe", decide: "02 PICK / SKIP", confirm: "03 Confirm", sync: "04 Sync" };
  return (
    <svg className={cls} viewBox={g.vb} aria-hidden="true">
      <defs>
        <marker id={`ah-${cls}`} viewBox="0 0 10 10" refX="8" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse">
          <path d="M0 0 L10 5 L0 10 z" className="ah" />
        </marker>
      </defs>
      {(Object.keys(g.paths) as Key[]).map((k) => (
        <g key={k} className={`edge ${k} ${k === active ? "on" : ""}`}>
          <path id={`${cls}-${k}`} d={g.paths[k]} markerEnd={`url(#ah-${cls})`} />
          <text x={g.labels[k][0]} y={g.labels[k][1]} textAnchor="middle" className="el">{label[k]}</text>
          {!reduced && k === active && (
            <circle r={6} className="packet">
              <animateMotion dur="1.6s" repeatCount="indefinite" rotate="auto">
                <mpath href={`#${cls}-${k}`} />
              </animateMotion>
            </circle>
          )}
        </g>
      ))}
      {node("cam", "Camera", "head-mounted", Camera)}
      {node("watch", "Watch", "decides · counts", Watch, true)}
      {node("cc", "Control center", "records · totals", MonitorDot)}
    </svg>
  );
}
