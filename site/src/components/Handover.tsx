import { ArrowUpRight, BookOpen, Files, Cpu, FileJson, FlaskConical, Plug, RefreshCw, Watch } from "lucide-react";
import { doc, DOCS, tree } from "../config";

const ITEMS = [
  { icon: Watch, t: "Native watch software", d: "The C++17 / LVGL application shared by simulator and firmware.", href: tree("shared"), link: "shared/" },
  { icon: Plug, t: "Camera integration endpoints", d: "Detection and harvest-event endpoints, authentication and error codes.", href: doc("API.md"), link: "docs/API.md" },
  { icon: FileJson, t: "Versioned JSON schemas", d: "Schemas and validated examples for every request and response.", href: tree("contracts"), link: "contracts/" },
  { icon: RefreshCw, t: "Synchronization implementation", d: "Counting rules, idempotency and the upload protocol.", href: doc("PROTOCOL.md"), link: "docs/PROTOCOL.md" },
  { icon: FlaskConical, t: "Simulation environment", d: "Watch simulator, camera simulator and mock control center, one command to start.", href: doc("DEMO.md"), link: "docs/DEMO.md" },
  { icon: Cpu, t: "Reference firmware builds", d: "PlatformIO project for three ESP32-S3 board variants.", href: tree("firmware"), link: "firmware/" },
  { icon: BookOpen, t: "Hardware porting guide", d: "Twelve steps from identifying the board to a connected watch.", href: doc("PORTING.md"), link: "docs/PORTING.md" },
  { icon: Files, t: "All documentation", d: "Architecture, testing, known limitations, handover notes and the demo script.", href: DOCS, link: "docs/" },
];

export function Handover() {
  return (
    <ul className="hand">
      {ITEMS.map(({ icon: Icon, t, d, href, link }) => (
        <li key={t} data-reveal>
          <a href={href}>
            <Icon size={22} strokeWidth={1.6} aria-hidden />
            <b>{t}</b>
            <p>{d}</p>
            <span className="mono">{link} <ArrowUpRight size={14} aria-hidden /></span>
          </a>
        </li>
      ))}
    </ul>
  );
}
