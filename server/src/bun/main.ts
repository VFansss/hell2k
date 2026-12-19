import { createStore, handleRequest } from "../core/api";

const host = process.env.HOST || "127.0.0.1";
const port = Number(process.env.PORT || 8787);
const store = createStore();

const server = Bun.serve({
  hostname: host,
  port,
  fetch(req) {
    return handleRequest(req, store);
  },
});

console.log(`hell2k server listening on http://${server.hostname}:${server.port}`);
