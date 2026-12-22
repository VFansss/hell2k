# hell2k-server

Unified stateless WebSocket relay and live monitor for **hell2k**, serving:

- **Memory Card Sync (`kind: "memory-card"`):** ephemeral 2-peer E2EE savegame sync (short 6-char pairing codes + symmetric paired auto-reconnect rendezvous). Zero save bytes are ever persisted on the server.
- **PSP Ad-Hoc Multiplayer (`kind: "adhoc"`):** prepared 2–4 peer rooms with public lobby listings and WebRTC signaling passthrough for future Trinket Exchange, `sceNetAdhocMatching`, `GameMode`, and Job Share.
- **Live & Rolling Monitor (`/monitor`):** protected by `MONITOR_TOKEN`, showing live rooms by kind, hourly/7d/30d rolling charts, daily free-tier request quota meter, and recent events (zero PII).
- **Preserved Mock API (`/api/*`):** `/api/health`, `/api/daily`, `/api/leaderboard/:game`, `/api/rooms`.

## Layout

```
src/core/        Pure TypeScript: config, limits, protocol, room, hub, lobby, monitor (+ dashboard), mock api
src/bun/         Bun adapter (Bun.serve + bun:sqlite) for local dev, tests, and self-hosting
src/cloudflare/  Cloudflare Workers adapter (LIMITER + HubObject + RoomObject SQLite DO + WebSocket Hibernation)
tests/           Core unit tests, Bun integration tests, and Cloudflare wrangler dev tests
config.json      Limit profiles (memory_card, adhoc, monitor, lobby)
wrangler.jsonc   Cloudflare Workers + Durable Objects + Rate Limiting config
```

## Commands

| Command | Purpose |
|---|---|
| `npm test` (or `bun test`) | Run core, mock API, and Bun integration tests |
| `npm run test:cloudflare` | Run end-to-end scenario against local `wrangler dev` |
| `npm run typecheck` | Generate `worker-configuration.d.ts` and typecheck core, Bun, Cloudflare, and tests |
| `npm run dev:bun` | Local Bun server on `http://127.0.0.1:8787` |
| `npm run dev:cloudflare` | Local Cloudflare Worker via `wrangler dev` |
| `npm run deploy` | Deploy to Cloudflare Workers (`npx wrangler deploy`) |

## HTTP & WebSocket Endpoints

| Endpoint | Description |
|---|---|
| `GET /health` | Relay health (`{ok: true, service: "hell2k-server", relayVersion: 1}`) |
| `POST /rooms` | Create room (`{kind?: "memory-card" \| "adhoc", pairId?: "<32-hex>"}`) |
| `GET /rooms/<code>` (WS) | WebSocket relay (`?v=1`, `&key=<hostKey>` for host) |
| `GET /lobbies` | Public Ad-Hoc rooms and live player counts |
| `GET /monitor` | Live & rolling dashboard HTML (asks for `MONITOR_TOKEN`) |
| `GET /monitor/api/{live,summary,events}` | Monitor JSON endpoints (`Authorization: Bearer <MONITOR_TOKEN>`) |
| `GET/POST /api/*` | Preserved mock endpoints (`/api/health`, `/api/daily`, `/api/leaderboard/:game`, `/api/rooms`) |

## Monitor Token

- Local Bun: set `MONITOR_TOKEN=...` in `.env` or environment.
- Local Wrangler: set `MONITOR_TOKEN=...` in `.dev.vars`.
- Cloudflare Production: `npx wrangler secret put MONITOR_TOKEN`.
