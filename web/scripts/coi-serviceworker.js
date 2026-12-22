// Minimal Cross-Origin Isolation service worker for static hosting (e.g. GitHub Pages).
// Adds COOP/COEP headers so WebAssembly pthreads (SharedArrayBuffer) work without server config.
if (typeof window === "undefined") {
  self.addEventListener("install", () => self.skipWaiting());
  self.addEventListener("activate", (e) => e.waitUntil(self.clients.claim()));
  self.addEventListener("fetch", (e) => {
    const req = e.request;
    if (req.cache === "only-if-cached" && req.mode !== "same-origin") return;
    e.respondWith(
      fetch(req).then((res) => {
        if (res.status === 0) return res;
        const headers = new Headers(res.headers);
        headers.set("Cross-Origin-Opener-Policy", "same-origin");
        headers.set("Cross-Origin-Embedder-Policy", "require-corp");
        headers.set("Cross-Origin-Resource-Policy", "cross-origin");
        return new Response(res.body, {
          status: res.status,
          statusText: res.statusText,
          headers,
        });
      })
    );
  });
} else if (!window.crossOriginIsolated && "serviceWorker" in navigator && window.isSecureContext) {
  navigator.serviceWorker.register("./coi-serviceworker.js").then((reg) => {
    if (reg.active && !navigator.serviceWorker.controller) {
      window.location.reload();
    } else {
      reg.addEventListener("updatefound", () => {
        const sw = reg.installing;
        if (!sw) return;
        sw.addEventListener("statechange", () => {
          if (sw.state === "activated" && !window.crossOriginIsolated) {
            window.location.reload();
          }
        });
      });
    }
  }).catch(() => {});
}
