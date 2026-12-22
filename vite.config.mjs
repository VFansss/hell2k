import fs from "node:fs";
import path from "node:path";
import basicSsl from "@vitejs/plugin-basic-ssl";
import { defineConfig } from "vite";

const repoRoot = import.meta.dirname;
const webSrcDir = path.resolve(repoRoot, "web");
const portalConfigPath = path.resolve(repoRoot, "config/web-portal.json");
const assetManifestPath = path.join(webSrcDir, "assets.json");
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

function readJson(file) {
  return JSON.parse(fs.readFileSync(file, "utf-8"));
}

function escapeHtml(value) {
  const entities = { "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" };
  return String(value).replace(/[&<>"]/g, (character) => entities[character]);
}

// Serve the same template, config, and asset manifest CMake uses, with the built WASM.
function serveLiveWebPortal() {
  const watched = [webSrcDir, path.resolve(repoRoot, "config"), path.resolve(repoRoot, "packaging/web")];
  const logo = path.resolve(repoRoot, "media/logo.svg");
  return {
    name: "hell2k-live-web-portal",
    configureServer(server) {
      server.watcher.add([...watched, logo]);
      server.watcher.on("change", (changed) => {
        if (changed === logo || watched.some((dir) => changed.startsWith(dir + path.sep))) {
          server.ws.send({ type: "full-reload", path: "*" });
        }
      });

      server.middlewares.use((req, res, next) => {
        const urlPath = (req.url || "/").split("?")[0];
        if (urlPath === "/" || urlPath === "/index.html") {
          const config = readJson(portalConfigPath);
          const themeLink = config.theme ? '<link rel="stylesheet" href="./styles/theme.css">' : "";
          const html = fs.readFileSync(path.join(webSrcDir, "index.html"), "utf-8")
            .replace(/@([a-zA-Z]+)@/g, (_, key) => key === "themeLink" ? themeLink : escapeHtml(config[key]))
            .replace(
              "{{{ SCRIPT }}}",
              '<script type="module" src="/@vite/client"></script>\n<script async src="./index.js"></script>'
            );
          res.setHeader("Content-Type", "text/html; charset=utf-8");
          setIsolationHeaders(res);
          res.end(html);
          return;
        }

        const rel = urlPath.slice(1);
        const assets = readJson(assetManifestPath);
        let source = Object.hasOwn(assets, rel) ? assets[rel] : null;
        if (rel === "styles/theme.css") {
          const { theme } = readJson(portalConfigPath);
          if (!/^[a-z0-9-]+$/.test(theme)) {
            res.statusCode = 404;
            res.end();
            return;
          }
          source = `web/themes/${theme}.css`;
        }
        if (source) {
          res.setHeader("Content-Type", MIME_TYPES[path.extname(source)]);
          setIsolationHeaders(res);
          res.end(fs.readFileSync(path.join(repoRoot, source)));
          return;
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
