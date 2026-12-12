import { useRef } from "react";
import { asset } from "../config";

interface Chapter { t: number; label: string }
interface Props {
  id: string;
  src: string;
  poster: string;
  title: string;
  meta: string;
  chapters?: Chapter[];
}

const fmt = (s: number) => `${Math.floor(s / 60)}:${String(Math.floor(s % 60)).padStart(2, "0")}`;

export function VideoBlock({ id, src, poster, title, meta, chapters }: Props) {
  const ref = useRef<HTMLVideoElement>(null);
  const seek = (t: number) => {
    const v = ref.current;
    if (!v) return;
    v.currentTime = t;
    void v.play().catch(() => {});
    v.focus();
  };
  return (
    <figure className="video">
      <div className="video-frame">
        <video ref={ref} id={id} controls preload="metadata" playsInline poster={asset(poster)}
          aria-label={title} tabIndex={0}>
          <source src={asset(src)} type="video/mp4" />
          Your browser cannot play this video. <a href={asset(src)}>Download the MP4</a>.
        </video>
      </div>
      <figcaption>
        <span className="vt">{title}</span>
        <span className="vm">{meta}</span>
      </figcaption>
      {chapters && (
        <ol className="chapters" aria-label={`${title} chapters`}>
          {chapters.map((c) => (
            <li key={c.t}>
              <button onClick={() => seek(c.t)} aria-controls={id}><span className="mono">{fmt(c.t)}</span>{c.label}</button>
            </li>
          ))}
        </ol>
      )}
    </figure>
  );
}
