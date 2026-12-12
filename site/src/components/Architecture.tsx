import { Camera, Cpu, Database, FileJson, Layers, MonitorDot, RefreshCw, TriangleAlert, Watch } from "lucide-react";
import { doc, tree } from "../config";

const PILLARS = [
  { icon: Layers, t: "C++17 shared core", d: "One application — policy, counting, storage, sync, protocol and UI — compiled unchanged for the Windows simulator and the ESP32-S3 firmware." },
  { icon: Watch, t: "LVGL 9.4 interface", d: "A 240 × 280 high-contrast watch face: icon and text for every state, never colour alone." },
  { icon: Cpu, t: "ESP32-S3 target", d: "PlatformIO firmware for the Waveshare 1.69\" board family: three variants, board pins in one file." },
  { icon: Database, t: "Persistent event storage", d: "An append-only, CRC-checked ledger. A pick is acknowledged to the camera only after it is stored." },
  { icon: FileJson, t: "Versioned API contracts", d: "JSON Schema 2020-12 for every message, schema_version 1.0, validated by tests on both sides." },
  { icon: RefreshCw, t: "Offline synchronization", d: "Batched uploads with idempotent acknowledgements and exponential backoff from 1 to 30 seconds." },
];

export function Architecture() {
  return (
    <div className="arch">
      <div className="arch-diagram" data-reveal role="img"
        aria-label="Head-mounted camera, connected over HTTP/JSON to the ESP32-S3 watch application, which synchronizes over Wi-Fi with the Elma control center.">
        <div className="tier">
          <Camera size={26} strokeWidth={1.6} aria-hidden />
          <div><b>Head-mounted camera</b><span>Observes apples · confirms picks</span></div>
          <em>Simulated in this demonstration</em>
        </div>
        <div className="link"><span>HTTP / JSON</span><small>observation → decision · confirmation → 201</small></div>
        <div className="tier main">
          <Watch size={26} strokeWidth={1.6} aria-hidden />
          <div><b>ESP32-S3 watch application</b><span>Decides PICK / SKIP · counts confirmed picks · stores events</span></div>
          <em>Runs as a Windows simulator · firmware compiled</em>
        </div>
        <div className="link"><span>Wi-Fi synchronization</span><small>batched records · acknowledgements · retry</small></div>
        <div className="tier">
          <MonitorDot size={26} strokeWidth={1.6} aria-hidden />
          <div><b>Elma control center</b><span>Receives harvest records · daily totals</span></div>
          <em>Mock (FastAPI + React) in this demonstration</em>
        </div>
      </div>

      <div className="arch-side">
        <div className="layers" data-reveal aria-label="Shared application architecture">
          <div className="layer-row">
            <a className="platform" href={tree("simulator/watch")}>Windows simulator<small>SDL2 · cpp-httplib</small></a>
            <a className="platform" href={tree("firmware")}>ESP32-S3 firmware<small>Arduino-ESP32 · LittleFS · Wi-Fi</small></a>
          </div>
          <a className="layer core" href={tree("shared")}>
            Shared application · C++17
            <small>core · policy · storage · sync · protocol · ui</small>
          </a>
        </div>
        <ul className="pillars">
          {PILLARS.map(({ icon: Icon, t, d }) => (
            <li key={t} data-reveal><Icon size={20} strokeWidth={1.7} aria-hidden /><div><b>{t}</b><p>{d}</p></div></li>
          ))}
        </ul>
      </div>

      <div className="results" data-reveal>
        <div className="result"><b>118</b><span>automated test cases passed</span><small>51 C++ · 62 integration · 5 end-to-end, 0 failed</small></div>
        <div className="result"><b>964</b><span>C++ test assertions</span><small>doctest, all passing</small></div>
        <div className="result"><b>3</b><span>ESP32-S3 firmware variants compiled</span><small>LCD 1.69" v1, v2 and touch v2 · compiled and linked</small></div>
        <p className="results-src">Figures from the final run of <code>scripts\test-all.ps1</code> and <code>build-firmware.ps1 -All</code>; see <a href={doc("TESTING.md")}>TESTING.md</a>.</p>
      </div>
      <p className="limit" data-reveal><TriangleAlert size={18} aria-hidden /> Firmware has been compiled but has not been validated on physical hardware.</p>
    </div>
  );
}
