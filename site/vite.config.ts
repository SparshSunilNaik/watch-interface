import { defineConfig } from "vite";
import react from "@vitejs/plugin-react";

// Served by GitHub Pages at https://sparshsunilnaik.github.io/watch-interface/
// Override with SITE_BASE=/ for a root-hosted preview.
export default defineConfig({
  plugins: [react()],
  base: process.env.SITE_BASE ?? "/watch-interface/",
  build: { outDir: "dist", sourcemap: false, assetsInlineLimit: 0, chunkSizeWarningLimit: 600 },
  server: { host: "127.0.0.1", port: 5174 },
  preview: { host: "127.0.0.1", port: 4173 },
});
