import { useEffect, useState } from "react";
import { ArrowUp, Menu, X } from "lucide-react";
import { Hero } from "./components/Hero";
import { Workflow } from "./components/Workflow";
import { VideoBlock } from "./components/VideoBlock";
import { WatchSim } from "./components/WatchSim";
import { Architecture } from "./components/Architecture";
import { Reliability } from "./components/Reliability";
import { Handover } from "./components/Handover";
import { GitHubMark } from "./components/GitHubMark";
import { DOCS, REPO } from "./config";
import { useReveal } from "./hooks";

const NAV = [
  ["#workflow", "Workflow"],
  ["#film", "Film"],
  ["#simulator", "Try it"],
  ["#walkthrough", "Walkthrough"],
  ["#architecture", "Architecture"],
  ["#reliability", "Reliability"],
  ["#handover", "Handover"],
] as const;

export default function App() {
  const ref = useReveal<HTMLDivElement>();
  const [open, setOpen] = useState(false);
  const [scrolled, setScrolled] = useState(false);

  useEffect(() => {
    const on = () => setScrolled(window.scrollY > 24);
    on();
    window.addEventListener("scroll", on, { passive: true });
    return () => window.removeEventListener("scroll", on);
  }, []);
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => { if (e.key === "Escape") setOpen(false); };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, []);

  return (
    <div ref={ref}>
      <a className="skip-link" href="#main">Skip to content</a>
      <header className={`nav ${scrolled || open ? "solid" : ""}`}>
        <div className="wrap nav-in">
          <a className="mark" href="#top" aria-label="Elma Harvesting Watch, back to top"><b>ELMA</b><span>Harvesting Watch</span></a>
          <nav aria-label="Sections">
            <ul id="nav-links" className={open ? "open" : ""}>
              {NAV.map(([href, label]) => (
                <li key={href}><a href={href} onClick={() => setOpen(false)}>{label}</a></li>
              ))}
              <li className="gh"><a href={REPO} onClick={() => setOpen(false)}><GitHubMark size={17} /> <span>GitHub</span></a></li>
            </ul>
          </nav>
          <button className="menu" aria-expanded={open} aria-controls="nav-links" aria-label={open ? "Close menu" : "Open menu"}
            onClick={() => setOpen((o) => !o)}>
            {open ? <X size={22} /> : <Menu size={22} />}
          </button>
        </div>
      </header>

      <main id="main">
        <Hero />

        <section className="sec" id="workflow" aria-labelledby="wf-h">
          <div className="wrap">
            <header className="sec-head" data-reveal>
              <p className="eyebrow">02 · The harvesting workflow</p>
              <h2 id="wf-h">The camera observes. <span>The watch decides.</span></h2>
              <p className="sub">Four messages carry an apple from first sight to a confirmed, synchronized record. The decision travels back to the camera in the same HTTP response.</p>
            </header>
            <Workflow />
          </div>
        </section>

        <section className="sec film" id="film" aria-labelledby="film-h">
          <div className="wrap">
            <header className="sec-head center" data-reveal>
              <p className="eyebrow">03 · Product film</p>
              <h2 id="film-h">The Vision</h2>
              <p className="sub">A cinematic introduction to the connected harvesting experience.</p>
            </header>
            <div data-reveal>
              <VideoBlock id="film-video" src="videos/elma-harvesting-watch-film.mp4" poster="images/poster-film.webp"
                title="Elma Harvesting Watch — product film" meta="1:50 · real application footage · desktop simulation" />
            </div>
          </div>
        </section>

        <section className="sec" id="simulator" aria-labelledby="sim-h">
          <div className="wrap">
            <header className="sec-head" data-reveal>
              <p className="eyebrow">04 · Interactive watch experience</p>
              <h2 id="sim-h">Count what is harvested. <span>Not what is detected.</span></h2>
              <p className="sub">Observe apples, confirm a pick, re-send it, take the control center offline and bring it back. The count only moves when a unique pick is confirmed.</p>
            </header>
            <div data-reveal><WatchSim /></div>
          </div>
        </section>

        <section className="sec film" id="walkthrough" aria-labelledby="wt-h">
          <div className="wrap">
            <header className="sec-head center" data-reveal>
              <p className="eyebrow">05 · Actual software demonstration</p>
              <h2 id="wt-h">See It Working</h2>
              <p className="sub">From camera observation to confirmed harvest and control-center synchronization.</p>
            </header>
            <div data-reveal>
              <VideoBlock id="walkthrough-video" src="videos/elma-harvesting-watch-walkthrough.mp4" poster="images/poster-walkthrough.webp"
                title="Software walkthrough — recorded end to end" meta="2:32 · native simulator, camera simulator and mock control center, recorded live"
                chapters={[
                  { t: 20, label: "Observe" }, { t: 36, label: "Count" }, { t: 53, label: "Synchronize" },
                  { t: 66, label: "Offline" }, { t: 102, label: "Reliability" }, { t: 126, label: "Handover" },
                ]} />
            </div>
          </div>
        </section>

        <section className="sec" id="architecture" aria-labelledby="arch-h">
          <div className="wrap">
            <header className="sec-head" data-reveal>
              <p className="eyebrow">06 · Engineering architecture</p>
              <h2 id="arch-h">One application. <span>Desktop and embedded.</span></h2>
              <p className="sub">The same C++ core runs in the desktop simulator used for every test and in the ESP32-S3 firmware. Only the platform layer differs.</p>
            </header>
            <Architecture />
          </div>
        </section>

        <section className="sec" id="reliability" aria-labelledby="rel-h">
          <div className="wrap">
            <header className="sec-head" data-reveal>
              <p className="eyebrow">07 · Reliability</p>
              <h2 id="rel-h">Harvesting continues. <span>Data waits safely.</span></h2>
              <p className="sub">One recorded outage, start to finish. Every screen below is an actual frame from the watch software during the test.</p>
            </header>
            <Reliability />
          </div>
        </section>

        <section className="sec" id="handover" aria-labelledby="hand-h">
          <div className="wrap">
            <header className="sec-head" data-reveal>
              <p className="eyebrow">08 · Integration and handover</p>
              <h2 id="hand-h">Ready for the receiving team.</h2>
              <p className="sub">Everything needed to integrate a camera, connect a control center and bring the software up on the physical watch, in one public repository.</p>
            </header>
            <Handover />
          </div>
        </section>
      </main>

      <footer className="foot">
        <div className="wrap foot-in">
          <div className="foot-brand">
            <b>ELMA</b>
            <span>Harvesting Watch</span>
            <p>Prepared by Sparsh Naik.</p>
          </div>
          <ul className="foot-links">
            <li><a href={REPO}><GitHubMark size={16} /> GitHub repository</a></li>
            <li><a href={DOCS}>Documentation</a></li>
            <li><a href="#top"><ArrowUp size={16} aria-hidden /> Back to top</a></li>
          </ul>
        </div>
        <div className="wrap">
          <p className="scope-note">Independent software demonstration prepared for Elma Labs evaluation. Not an official product release. Physical hardware validation pending.</p>
        </div>
      </footer>
    </div>
  );
}
