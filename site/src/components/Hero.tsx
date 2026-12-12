import { useEffect, useState } from "react";
import { ArrowRight, Play } from "lucide-react";
import { asset, REPO } from "../config";
import { useReducedMotion } from "../hooks";
import { GitHubMark } from "./GitHubMark";

// Actual frames from the native LVGL application, recorded from the simulator.
const SEQUENCE = [
  { src: "images/screens/ready.webp", alt: "Watch screen: READY, look at the next apple. Picked today 0." },
  { src: "images/screens/pick.webp", alt: "Watch screen: PICK, ripe and clean, with the apple id." },
  { src: "images/screens/confirmed.webp", alt: "Watch screen: +1 PICKED, harvest recorded." },
  { src: "images/screens/synced-2.webp", alt: "Watch screen: READY with picked today 2, hub OK, all synced." },
];

export function Hero() {
  const reduced = useReducedMotion();
  const [i, setI] = useState(1);
  useEffect(() => {
    if (reduced) return;
    const id = window.setInterval(() => setI((k) => (k + 1) % SEQUENCE.length), 2800);
    return () => window.clearInterval(id);
  }, [reduced]);

  return (
    <section className="hero" id="top" aria-labelledby="hero-title">
      <div className="wrap hero-grid">
        <div className="hero-copy">
          <p className="eyebrow">ELMA / FIELD TECHNOLOGY</p>
          <h1 id="hero-title">Every apple. Every decision. <span>Accounted for.</span></h1>
          <p className="lede">
            An intelligent harvesting companion connecting field observations, real-time decisions, and operational visibility.
          </p>
          <div className="actions">
            <a className="btn primary lg" href="#film"><Play size={18} aria-hidden /> Watch the Demo</a>
            <a className="btn lg" href="#workflow">Explore the System <ArrowRight size={18} aria-hidden /></a>
          </div>
          <a className="repo-link" href={REPO}><GitHubMark size={16} /> SparshSunilNaik/watch-interface</a>
          <p className="scope-inline">Independent software demonstration · physical hardware validation pending</p>
        </div>

        <div className="hero-visual" aria-label="Actual screens of the native watch application">
          <div className="display back left" aria-hidden="true"><img src={asset("images/screens/skip-unripe.webp")} alt="" width={720} height={840} /></div>
          <div className="display back right" aria-hidden="true"><img src={asset("images/screens/offline-3.webp")} alt="" width={720} height={840} /></div>
          <div className="display main">
            {SEQUENCE.map((f, k) => (
              <img key={f.src} src={asset(f.src)} alt={f.alt} width={720} height={840}
                className={k === i ? "on" : ""} aria-hidden={k !== i} fetchPriority={k === 1 ? "high" : "auto"} />
            ))}
          </div>
          <p className="display-note"><span className="dot" />Actual frames from the native C++ / LVGL application · 240 × 280</p>
        </div>
      </div>
    </section>
  );
}
