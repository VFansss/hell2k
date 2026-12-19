import fs from "node:fs";
import path from "node:path";
import basicSsl from "@vitejs/plugin-basic-ssl";
import { defineConfig } from "vite";

const webDir = process.env.HELL2K_WEB_DIR || path.resolve(import.meta.dirname, "build/web-interp");
const useHttps = process.env.HELL2K_HTTPS === "1";

// Emscripten's HTML minifier emits `<!doctypehtml>` (without a space), which makes
// Vite's parse5 HTML transformer fail. Serve index.html directly with COOP/COEP headers.
function serveEmscriptenHtml() {
  return {
    name: "hell2k-emscripten-html",
    configureServer(server) {
      server.middlewares.use((req, res, next) => {
        const urlPath = (req.url || "/").split("?")[0];
        if (urlPath === "/" || urlPath === "/index.html") {
          const htmlPath = path.join(webDir, "index.html");
          if (fs.existsSync(htmlPath)) {
            res.statusCode = 200;
            res.setHeader("Content-Type", "text/html; charset=utf-8");
            res.setHeader("Cross-Origin-Opener-Policy", "same-origin");
            res.setHeader("Cross-Origin-Embedder-Policy", "require-corp");
            res.setHeader("Cross-Origin-Resource-Policy", "cross-origin");
            res.setHeader("Cache-Control", "no-store");
            res.end(fs.readFileSync(htmlPath));
            return;
          }
        }
        next();
      });
    },
  };
}

export default defineConfig({
  root: webDir,
  plugins: [serveEmscriptenHtml(), ...(useHttps ? [basicSsl()] : [])],
  server: {
    port: Number(process.env.HELL2K_DEV_PORT || 5173),
    strictPort: true,
    headers: {
      "Cross-Origin-Opener-Policy": "same-origin",
      "Cross-Origin-Embedder-Policy": "require-corp",
      "Cross-Origin-Resource-Policy": "cross-origin",
      "Cache-Control": "no-store",
    },
    fs: {
      allow: [import.meta.dirname, webDir],
    },
    watch: {
      ignored: ["**/disc/**", "**/CMakeFiles/**"],
    },
  },
  preview: {
    headers: {
      "Cross-Origin-Opener-Policy": "same-origin",
      "Cross-Origin-Embedder-Policy": "require-corp",
      "Cross-Origin-Resource-Policy": "cross-origin",
    },
  },
});
