import { defineConfig } from "vite";
import react from "@vitejs/plugin-react";

// `npm run dev` proxies API calls to a locally running mock control center.
const backend = process.env.ELMA_CC_URL ?? "http://127.0.0.1:8710";

export default defineConfig({
  plugins: [react()],
  base: "/",
  build: { outDir: "dist", sourcemap: false, chunkSizeWarningLimit: 600 },
  server: {
    host: "127.0.0.1",
    port: 5173,
    proxy: { "/api": backend, "/admin": backend, "/health": backend },
  },
});
