import fs from "node:fs";
import path from "node:path";
import basicSsl from "@vitejs/plugin-basic-ssl";
import { defineConfig } from "vite";

const repoRoot = import.meta.dirname;
const webSrcDir = path.resolve(repoRoot, "web");
const configDir = path.resolve(repoRoot, "config");
const webDir = process.env.HELL2K_WEB_DIR || path.resolve(repoRoot, "build/web-zero");
const useHttps = process.env.HELL2K_HTTPS === "1";

const MIME_TYPES = {
  ".css": "text/css; charset=utf-8",
  ".js": "application/javascript; charset=utf-8",
  ".json": "application/json; charset=utf-8",
  ".svg": "image/svg+xml",
  ".png": "image/png",
  ".ico": "image/x-icon",
};

function setIsolationHeaders(res) {
  res.setHeader("Cross-Origin-Opener-Policy", "same-origin");
  res.setHeader("Cross-Origin-Embedder-Policy", "require-corp");
  res.setHeader("Cross-Origin-Resource-Policy", "cross-origin");
  res.setHeader("Cache-Control", "no-store");
}

// Live-serve web/shell.html, web/style.css, web/*.js, and config/controls.json directly
// from the repo during dev so CSS/HTML/JS edits hot-reload immediately without relinking WASM.
function serveLiveWebPortal() {
  return {
    name: "hell2k-live-web-portal",
    configureServer(server) {
      server.watcher.add([webSrcDir, path.join(configDir, "controls.json")]);
      server.watcher.on("change", (changed) => {
        if (changed.startsWith(webSrcDir) || changed.endsWith("controls.json")) {
          server.ws.send({ type: "full-reload", path: "*" });
        }
      });

      server.middlewares.use((req, res, next) => {
        const urlPath = (req.url || "/").split("?")[0];
        if (urlPath === "/" || urlPath === "/index.html") {
          const shellPath = path.join(webSrcDir, "shell.html");
          if (fs.existsSync(shellPath)) {
            const html = fs
              .readFileSync(shellPath, "utf-8")
              .replace(
                "{{{ SCRIPT }}}",
                '<script type="module" src="/@vite/client"></script>\n<script async type="text/javascript" src="./index.js"></script>'
              );
            res.statusCode = 200;
            res.setHeader("Content-Type", "text/html; charset=utf-8");
            setIsolationHeaders(res);
            res.end(html);
            return;
          }
        }
        const rel = urlPath.replace(/^\/+/, "");
        if (rel && !rel.includes("..")) {
          const srcCandidate =
            rel === "controls.json"
              ? path.join(configDir, "controls.json")
              : path.join(webSrcDir, rel);
          if (fs.existsSync(srcCandidate) && fs.statSync(srcCandidate).isFile()) {
            const ext = path.extname(srcCandidate).toLowerCase();
            res.statusCode = 200;
            if (MIME_TYPES[ext]) res.setHeader("Content-Type", MIME_TYPES[ext]);
            setIsolationHeaders(res);
            res.end(fs.readFileSync(srcCandidate));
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
  plugins: [serveLiveWebPortal(), ...(useHttps ? [basicSsl()] : [])],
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
      allow: [repoRoot, webDir],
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
