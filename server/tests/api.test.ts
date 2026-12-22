import { describe, expect, test } from "bun:test";
import { createStore, dailyChallengeForDate, handleRequest } from "../src/core/api";

describe("hell2k server API", () => {
  test("health endpoint returns ok", async () => {
    const store = createStore();
    const res = await handleRequest(new Request("http://localhost/api/health"), store);
    expect(res.status).toBe(200);
    expect(await res.json()).toEqual({ ok: true, service: "hell2k-server" });
  });

  test("daily challenge is deterministic for a given date", async () => {
    const a = dailyChallengeForDate("2026-12-19");
    const b = dailyChallengeForDate("2026-12-19");
    expect(a).toEqual(b);
    expect(a.minigameId.startsWith("b")).toBe(true);
  });

  test("leaderboard submits and sorts descending", async () => {
    const store = createStore();
    await handleRequest(
      new Request("http://localhost/api/leaderboard/b04", {
        method: "POST",
        body: JSON.stringify({ player: "Alice", score: 120, mode: "zero" }),
      }),
      store
    );
    await handleRequest(
      new Request("http://localhost/api/leaderboard/b04", {
        method: "POST",
        body: JSON.stringify({ player: "Bob", score: 350, mode: "aot" }),
      }),
      store
    );
    const res = await handleRequest(new Request("http://localhost/api/leaderboard/b04"), store);
    const data = (await res.json()) as { entries: { player: string; score: number }[] };
    expect(data.entries.map((e) => e.player)).toEqual(["Bob", "Alice"]);
    expect(data.entries[0]?.score).toBe(350);
  });

  test("race room creation and join", async () => {
    const store = createStore();
    const created = await handleRequest(
      new Request("http://localhost/api/rooms", {
        method: "POST",
        body: JSON.stringify({ host: "Alex", minigameId: "b00", seed: 42 }),
      }),
      store
    );
    expect(created.status).toBe(201);
    const room = (await created.json()) as { code: string; players: string[] };
    expect(room.code.length).toBe(4);
    expect(room.players).toEqual(["Alex"]);

    const joined = await handleRequest(
      new Request(`http://localhost/api/rooms/${room.code}`, {
        method: "POST",
        body: JSON.stringify({ player: "Guest2" }),
      }),
      store
    );
    const updated = (await joined.json()) as { players: string[] };
    expect(updated.players).toEqual(["Alex", "Guest2"]);
  });
});
