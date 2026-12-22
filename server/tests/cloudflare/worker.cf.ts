import { spawn, type ChildProcess } from 'node:child_process';
import { resolve } from 'node:path';
import { afterAll, beforeAll, describe, expect, it } from 'vitest';

const SERVER_DIR = resolve(import.meta.dirname, '../..');
const PORT = 18787;
const BASE = `http://127.0.0.1:${PORT}`;
const WS_BASE = `ws://127.0.0.1:${PORT}`;
const TOKEN = 'cf-test-monitor-token';

let proc: ChildProcess | null = null;

async function waitForReady(timeoutMs = 30_000): Promise<void> {
  const deadline = Date.now() + timeoutMs;
  while (Date.now() < deadline) {
    try {
      const r = await fetch(`${BASE}/health`);
      if (r.ok) return;
    } catch {
      // still booting
    }
    await new Promise(r => setTimeout(r, 250));
  }
  throw new Error('wrangler dev did not become ready in time');
}

async function openWs(url: string): Promise<{ ws: WebSocket; next: () => Promise<Record<string, unknown>> }> {
  const queue: Record<string, unknown>[] = [];
  const waiters: ((msg: Record<string, unknown>) => void)[] = [];
  const ws = new WebSocket(url);
  ws.addEventListener('message', ev => {
    const msg = JSON.parse(String(ev.data)) as Record<string, unknown>;
    const w = waiters.shift();
    if (w) w(msg);
    else queue.push(msg);
  });
  await new Promise<void>((res, rej) => {
    ws.addEventListener('open', () => res(), { once: true });
    ws.addEventListener('error', () => rej(new Error('ws open failed')), { once: true });
  });
  return {
    ws,
    next: () =>
      queue.length
        ? Promise.resolve(queue.shift()!)
        : new Promise<Record<string, unknown>>((res, rej) => {
            const t = setTimeout(() => rej(new Error('ws timeout')), 5000);
            waiters.push(m => {
              clearTimeout(t);
              res(m);
            });
          }),
  };
}

describe('Cloudflare Worker + Durable Objects integration (wrangler dev)', () => {
  beforeAll(async () => {
    const isWin = process.platform === 'win32';
    proc = spawn(
      isWin ? 'npx.cmd' : 'npx',
      ['wrangler', 'dev', '--port', String(PORT), '--var', `MONITOR_TOKEN:${TOKEN}`],
      { cwd: SERVER_DIR, stdio: 'pipe', shell: isWin },
    );
    await waitForReady();
  });

  afterAll(() => {
    if (proc && !proc.killed) {
      proc.kill();
    }
  });

  it('handles Memory Card relay, paired rendezvous, /monitor, and /api/health', async () => {
    const apiHealth = await fetch(`${BASE}/api/health`);
    expect(apiHealth.status).toBe(200);
    expect(await apiHealth.json()).toEqual({ ok: true, service: 'hell2k-server' });

    const created = (await (
      await fetch(`${BASE}/rooms`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ kind: 'memory-card' }),
      })
    ).json()) as { code: string; kind: string; role: string; hostKey: string };
    expect(created.code).toHaveLength(6);
    expect(created.role).toBe('host');

    const host = await openWs(`${WS_BASE}/rooms/${created.code}?v=1&key=${created.hostKey}`);
    expect(await host.next()).toMatchObject({ r: 'hello', kind: 'memory-card', role: 'host' });

    const guest = await openWs(`${WS_BASE}/rooms/${created.code}?v=1`);
    expect(await guest.next()).toMatchObject({ r: 'hello', kind: 'memory-card', role: 'guest', link: 'g1' });
    expect(await host.next()).toEqual({ r: 'join', link: 'g1' });

    host.ws.send(JSON.stringify({ r: 'm', link: 'g1', m: { ok: 1 } }));
    expect(await guest.next()).toEqual({ r: 'm', m: { ok: 1 } });

    // Paired rendezvous on Durable Object
    const pairId = 'fedcba9876543210fedcba9876543210';
    const r1 = (await (
      await fetch(`${BASE}/rooms`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ kind: 'memory-card', pairId }),
      })
    ).json()) as { code: string; role: string };
    const r2 = (await (
      await fetch(`${BASE}/rooms`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ kind: 'memory-card', pairId }),
      })
    ).json()) as { code: string; role: string };
    expect(r1.role).toBe('host');
    expect(r2.role).toBe('guest');

    // Monitor endpoints
    expect((await fetch(`${BASE}/monitor/api/live`)).status).toBe(401);
    const liveRes = await fetch(`${BASE}/monitor/api/live`, {
      headers: { Authorization: `Bearer ${TOKEN}` },
    });
    expect(liveRes.status).toBe(200);
    const live = (await liveRes.json()) as { memoryCardRooms: number };
    expect(live.memoryCardRooms).toBeGreaterThanOrEqual(1);

    host.ws.close();
    guest.ws.close();
  });
});
