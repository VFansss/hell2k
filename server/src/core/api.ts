// Pure runtime-agnostic API core for hell2k online features:
// Daily Challenge seeds, Global Leaderboards, and Race / Head-to-Head rooms.
// Runs identically on local Bun (src/bun/main.ts) and Cloudflare Workers (src/cloudflare/worker.ts).

export interface ScoreEntry {
  player: string;
  score: number;
  mode: "zero" | "aot";
  submittedAt: string;
}

export interface RaceRoom {
  code: string;
  minigameId: string;
  seed: number;
  host: string;
  createdAt: string;
  players: string[];
}

export interface ServerStore {
  leaderboards: Map<string, ScoreEntry[]>;
  rooms: Map<string, RaceRoom>;
}

const MINIGAME_POOL = [
  "b00", "b02", "b04", "b80", "b81",
  "b01", "b03", "b05", "b06", "b07",
];

export function createStore(): ServerStore {
  return {
    leaderboards: new Map(),
    rooms: new Map(),
  };
}

export function dailyChallengeForDate(isoDate: string): { date: string; seed: number; minigameId: string } {
  // Deterministic FNV-1a 32-bit hash of YYYY-MM-DD
  let h = 2166136261 >>> 0;
  for (let i = 0; i < isoDate.length; i++) {
    h ^= isoDate.charCodeAt(i);
    h = Math.imul(h, 16777619) >>> 0;
  }
  const minigameId = MINIGAME_POOL[h % MINIGAME_POOL.length] ?? "b00";
  return { date: isoDate, seed: h, minigameId };
}

function json(data: unknown, status = 200): Response {
  return new Response(JSON.stringify(data), {
    status,
    headers: {
      "Content-Type": "application/json; charset=utf-8",
      "Access-Control-Allow-Origin": "*",
      "Access-Control-Allow-Methods": "GET, POST, OPTIONS",
      "Access-Control-Allow-Headers": "Content-Type",
    },
  });
}

function randomRoomCode(): string {
  const alphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
  let out = "";
  for (let i = 0; i < 4; i++) {
    out += alphabet[Math.floor(Math.random() * alphabet.length)];
  }
  return out;
}

export async function handleRequest(req: Request, store: ServerStore): Promise<Response> {
  if (req.method === "OPTIONS") return json({ ok: true }, 204);
  const url = new URL(req.url);
  const path = url.pathname.replace(/\/+$/, "") || "/";

  if (req.method === "GET" && path === "/api/health") {
    return json({ ok: true, service: "hell2k-server" });
  }

  if (req.method === "GET" && path === "/api/daily") {
    const date = url.searchParams.get("date") || new Date().toISOString().slice(0, 10);
    return json(dailyChallengeForDate(date));
  }

  const lbMatch = path.match(/^\/api\/leaderboard\/([a-z0-9_-]{1,24})$/i);
  if (lbMatch && lbMatch[1]) {
    const game = lbMatch[1].toLowerCase();
    if (req.method === "GET") {
      return json({ minigameId: game, entries: store.leaderboards.get(game) ?? [] });
    }
    if (req.method === "POST") {
      let body: Record<string, unknown>;
      try {
        body = (await req.json()) as Record<string, unknown>;
      } catch {
        return json({ error: "Invalid JSON" }, 400);
      }
      const player = String(body.player ?? "").trim().slice(0, 24);
      const score = Number(body.score);
      const mode = body.mode === "aot" ? "aot" : "zero";
      if (!player || !Number.isFinite(score) || score < 0) {
        return json({ error: "Invalid player or score" }, 400);
      }
      const list = store.leaderboards.get(game) ?? [];
      list.push({ player, score: Math.floor(score), mode, submittedAt: new Date().toISOString() });
      list.sort((a, b) => b.score - a.score);
      store.leaderboards.set(game, list.slice(0, 100));
      return json({ ok: true, minigameId: game, rank: list.findIndex((e) => e.player === player && e.score === Math.floor(score)) + 1 }, 201);
    }
  }

  if (req.method === "POST" && path === "/api/rooms") {
    let body: Record<string, unknown> = {};
    try {
      body = (await req.json()) as Record<string, unknown>;
    } catch {}
    const host = String(body.host ?? "Player1").trim().slice(0, 24) || "Player1";
    const minigameId = String(body.minigameId ?? "b02").trim().slice(0, 16) || "b02";
    const seed = Number.isInteger(body.seed) ? Number(body.seed) : (Date.now() & 0xFFFFFFFF) >>> 0;
    const code = randomRoomCode();
    const room: RaceRoom = {
      code,
      minigameId,
      seed,
      host,
      createdAt: new Date().toISOString(),
      players: [host],
    };
    store.rooms.set(code, room);
    return json(room, 201);
  }

  const roomMatch = path.match(/^\/api\/rooms\/([A-Z0-9]{4})$/i);
  if (roomMatch && roomMatch[1]) {
    const code = roomMatch[1].toUpperCase();
    const room = store.rooms.get(code);
    if (!room) return json({ error: "Room not found" }, 404);
    if (req.method === "GET") return json(room);
    if (req.method === "POST") {
      let body: Record<string, unknown> = {};
      try { body = (await req.json()) as Record<string, unknown>; } catch {}
      const player = String(body.player ?? "").trim().slice(0, 24);
      if (player && !room.players.includes(player) && room.players.length < 8) {
        room.players.push(player);
      }
      return json(room);
    }
  }

  return json({ error: "Not found" }, 404);
}
