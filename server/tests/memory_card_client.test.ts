import { describe, expect, test } from 'bun:test';
import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { startServer } from '../src/bun/server';
import { mapServerConfig, type RawServerConfig } from '../src/core/config';

// Load clean-room browser modules directly in Bun (WebCrypto + TextDecoder are standard globals).
await import('../../web/scripts/savedata_parser.js');
await import('../../web/scripts/memory_card.js');

interface SaveParserApi {
  summarizeSave(bytes: Uint8Array, mtimeMs?: number): {
    playerName: string;
    money: number;
    playTime: number;
    jobsUnlocked: number;
    jobsTotal: number;
    toolsUnlocked: number;
    toolsTotal: number;
    trinketsOwnedUnique: number;
    trinketsOwnedTotal: number;
    trinketsTotal: number;
    titlesUnlocked: number;
    titlesTotal: number;
    updatedAt: string | null;
    latestGameDate: string | null;
    size: number;
    validFooter: boolean;
  };
  sha256Hex(bytes: Uint8Array): Promise<string>;
}

interface MemoryCardApi {
  checkRelayHealth(url: string): Promise<{ online: boolean; latencyMs?: number; error?: string }>;
  generateEcdhPair(): Promise<{ privateKey: CryptoKey; pubB64: string }>;
  derivePairingMaterial(
    priv: CryptoKey,
    peerPubB64: string,
    nonceA: string,
    nonceB: string,
  ): Promise<{ aesKey: CryptoKey; rawAesB64: string; pairId: string; sasCode: string }>;
  deriveSessionKeyFromStored(rawAesB64: string, nonceA: string, nonceB: string): Promise<CryptoKey>;
  encryptEnvelope(key: CryptoKey, obj: unknown): Promise<{ t: string; iv: string; ct: string }>;
  decryptEnvelope(key: CryptoKey, env: { t: string; iv: string; ct: string }): Promise<unknown>;
  formatShortCode(code: string): string;
  normalizeShortCode(code: string): string;
  formatMoney(cents: number): string;
  formatMoneyDelta(diffCents: number): string;
  computeSaveDelta(
    localSum: { money?: number; jobsUnlocked?: number; trinketsOwnedUnique?: number; toolsUnlocked?: number } | null,
    remoteSum: { money?: number; jobsUnlocked?: number; trinketsOwnedUnique?: number; toolsUnlocked?: number } | null,
  ): {
    money: number;
    jobs: number;
    trinkets: number;
    tools: number;
    isPureUpgrade: boolean;
    regressions: string[];
  } | null;
}

const g = globalThis as unknown as {
  Hell2kSaveParser: SaveParserApi;
  Hell2kMemoryCard: MemoryCardApi;
};

/** Builds a minimal valid BH2000.BIN container with TBB 151 sections matching SAVEDATA.md. */
function buildSyntheticSave(): Uint8Array {
  const enc = new TextEncoder();

  function buildTbb(
    basePtr: number,
    cols: { name: string; type: number }[],
    rows: Record<string, string | number>[],
  ): Uint8Array {
    const strChunks: number[] = [];
    const strOffsets = new Map<string, number>();
    const strOff = 20 + cols.length * 16;
    const strBase = basePtr + strOff + 4;

    function intern(s: string): number {
      if (strOffsets.has(s)) return strOffsets.get(s)!;
      const off = strChunks.length;
      for (const b of enc.encode(s)) strChunks.push(b);
      strChunks.push(0);
      strOffsets.set(s, strBase + off);
      return strBase + off;
    }

    for (const r of rows) {
      for (const c of cols) {
        if (c.type === 3 && typeof r[c.name] === 'string') intern(r[c.name] as string);
      }
    }

    const rpos = (strOff + 4 + strChunks.length + 3) & ~3;
    const bodySize = rpos + 20 + rows.length * cols.length * 4;
    const buf = new Uint8Array(bodySize);
    const dv = new DataView(buf.buffer);

    dv.setUint32(0, basePtr, true);
    buf.set(enc.encode('151\0'), 4);
    dv.setUint32(8, 3, true);
    dv.setUint32(12, 1, true);
    dv.setUint32(16, cols.length, true);

    cols.forEach((c, i) => {
      const off = 20 + i * 16;
      dv.setUint32(off, c.type, true);
      buf.set(enc.encode(c.name).slice(0, 11), off + 4);
    });

    dv.setUint32(strOff, strChunks.length, true);
    buf.set(strChunks, strOff + 4);

    dv.setUint32(rpos, 1, true);
    buf.set(enc.encode('data'), rpos + 4);
    dv.setUint32(rpos + 16, rows.length, true);

    rows.forEach((r, ri) => {
      cols.forEach((c, ci) => {
        const cellOff = rpos + 20 + (ri * cols.length + ci) * 4;
        const val = r[c.name];
        if (c.type === 3 && typeof val === 'string') {
          dv.setUint32(cellOff, intern(val), true);
        } else {
          dv.setUint32(cellOff, Number(val || 0) >>> 0, true);
        }
      });
    });
    return buf;
  }

  const sections: [string, Uint8Array][] = [
    [
      'main_db',
      buildTbb(
        0x09000000,
        [
          { name: 'name', type: 3 },
          { name: 'money', type: 1 },
          { name: 'play_time', type: 1 },
        ],
        [{ name: 'Alex', money: 12345, play_time: 7200 }],
      ),
    ],
    [
      'beit_db',
      buildTbb(
        0x09010000,
        [
          { name: 'name', type: 3 },
          { name: 'getyear', type: 1 },
        ],
        [
          { name: 'Pendemonium', getyear: 20261220 },
          { name: 'Lumberjack', getyear: 20261219 },
          { name: 'Locked Job', getyear: 0 },
          { name: '\uFF22', getyear: 0 },
        ],
      ),
    ],
    [
      'dougu_db',
      buildTbb(
        0x09020000,
        [
          { name: 'name', type: 3 },
          { name: 'getyear', type: 1 },
        ],
        [
          { name: 'Eye Spy', getyear: 20261218 },
          { name: 'Counter', getyear: 0 },
        ],
      ),
    ],
    [
      'hazure_db',
      buildTbb(
        0x09030000,
        [
          { name: 'name', type: 3 },
          { name: 'number', type: 1 },
          { name: 'getyear0', type: 1 },
          { name: 'getyear1', type: 1 },
          { name: 'getyear2', type: 1 },
        ],
        [
          { name: 'Toy Robot', number: 3, getyear0: 20261220, getyear1: 0, getyear2: 0 },
          { name: 'Mini Penlight', number: 0, getyear0: 20261220, getyear1: 20261219, getyear2: 0 },
          { name: 'Unowned', number: 0, getyear0: 0, getyear1: 0, getyear2: 0 },
        ],
      ),
    ],
  ];

  let total = 16;
  for (const [, body] of sections) {
    total = (total + 32 + body.length + 15) & ~15;
  }
  total += 16; // footer

  const out = new Uint8Array(total);
  const dv = new DataView(out.buffer);
  dv.setUint32(0, 100, true);
  dv.setUint32(4, total, true);
  dv.setUint32(8, sections.length, true);

  let pos = 16;
  for (const [name, body] of sections) {
    out.set(enc.encode(name).slice(0, 15), pos);
    dv.setUint32(pos + 16, body.length, true);
    dv.setUint32(pos + 20, body.length, true);
    out.set(body, pos + 32);
    pos = (pos + 32 + body.length + 15) & ~15;
  }
  out.set(enc.encode('*********FOOTER\0'), total - 16);
  return out;
}

describe('web/scripts/savedata_parser.js', () => {
  test('extracts player name, date, money, jobs, tools, and trinkets accurately', async () => {
    const bin = buildSyntheticSave();
    const mtime = Date.UTC(2026, 11, 20, 14, 30, 0);
    const sum = g.Hell2kSaveParser.summarizeSave(bin, mtime);
    expect(sum.playerName).toBe('Alex');
    expect(sum.money).toBe(12345);
    expect(sum.playTime).toBe(7200);
    expect(sum.jobsUnlocked).toBe(2);
    expect(sum.jobsTotal).toBe(3); // excludes placeholder '\uFF22'
    expect(sum.toolsUnlocked).toBe(1);
    expect(sum.toolsTotal).toBe(2);
    expect(sum.trinketsOwnedUnique).toBe(2);
    expect(sum.trinketsOwnedTotal).toBe(5);
    expect(sum.trinketsTotal).toBe(3);
    expect(sum.updatedAt).toBe('2026-12-20T14:30:00.000Z');
    expect(sum.latestGameDate).toBe('2026-12-20');
    expect(sum.validFooter).toBe(true);

    const hash = await g.Hell2kSaveParser.sha256Hex(bin);
    expect(hash).toMatch(/^[0-9a-f]{64}$/);
  });
});

describe('web/scripts/memory_card.js E2EE crypto', () => {
  test('ECDH P-256 derives identical AES-256-GCM key, pairId, and 4-digit SAS on both peers', async () => {
    const a = await g.Hell2kMemoryCard.generateEcdhPair();
    const b = await g.Hell2kMemoryCard.generateEcdhPair();
    const nonceA = 'nonce-device-a-1234';
    const nonceB = 'nonce-device-b-5678';

    const matA = await g.Hell2kMemoryCard.derivePairingMaterial(a.privateKey, b.pubB64, nonceA, nonceB);
    const matB = await g.Hell2kMemoryCard.derivePairingMaterial(b.privateKey, a.pubB64, nonceB, nonceA);

    expect(matA.pairId).toBe(matB.pairId);
    expect(matA.pairId).toMatch(/^[0-9a-f]{32}$/);
    expect(matA.sasCode).toBe(matB.sasCode);
    expect(matA.sasCode).toMatch(/^[0-9]{4}$/);
    expect(matA.rawAesB64).toBe(matB.rawAesB64);

    // Encrypt on A, decrypt on B
    const env = await g.Hell2kMemoryCard.encryptEnvelope(matA.aesKey, { kind: 'meta', money: 9999 });
    expect(env.t).toBe('enc');
    expect(await g.Hell2kMemoryCard.decryptEnvelope(matB.aesKey, env)).toEqual({ kind: 'meta', money: 9999 });

    // Session key re-derivation for subsequent paired auto-reconnect
    const sessA = await g.Hell2kMemoryCard.deriveSessionKeyFromStored(matA.rawAesB64, 'n1', 'n2');
    const sessB = await g.Hell2kMemoryCard.deriveSessionKeyFromStored(matB.rawAesB64, 'n2', 'n1');
    const env2 = await g.Hell2kMemoryCard.encryptEnvelope(sessB, { kind: 'save_ack', ok: true });
    expect(await g.Hell2kMemoryCard.decryptEnvelope(sessA, env2)).toEqual({ kind: 'save_ack', ok: true });
  });

  test('formats and normalizes 6-character codes', () => {
    expect(g.Hell2kMemoryCard.formatShortCode('k7m4qp')).toBe('K7M-4QP');
    expect(g.Hell2kMemoryCard.normalizeShortCode('k7m-4qp')).toBe('K7M4QP');
  });

  test('formats money in cents and computes save upgrade/regression deltas', () => {
    expect(g.Hell2kMemoryCard.formatMoney(0)).toBe('$0.00');
    expect(g.Hell2kMemoryCard.formatMoney(14)).toBe('$0.14');
    expect(g.Hell2kMemoryCard.formatMoney(147)).toBe('$1.47');
    expect(g.Hell2kMemoryCard.formatMoney(123456)).toBe('$1,234.56');
    expect(g.Hell2kMemoryCard.formatMoneyDelta(147)).toBe('+$1.47');
    expect(g.Hell2kMemoryCard.formatMoneyDelta(-50)).toBe('-$0.50');

    const local = { money: 147, jobsUnlocked: 5, trinketsOwnedUnique: 12, toolsUnlocked: 2 };
    const better = { money: 300, jobsUnlocked: 6, trinketsOwnedUnique: 12, toolsUnlocked: 2 };
    const mixed = { money: 300, jobsUnlocked: 4, trinketsOwnedUnique: 15, toolsUnlocked: 2 };

    const dUp = g.Hell2kMemoryCard.computeSaveDelta(local, better);
    expect(dUp?.isPureUpgrade).toBe(true);
    expect(dUp?.regressions).toEqual([]);
    expect(dUp?.money).toBe(153);
    expect(dUp?.jobs).toBe(1);

    const dMixed = g.Hell2kMemoryCard.computeSaveDelta(local, mixed);
    expect(dMixed?.isPureUpgrade).toBe(false);
    expect(dMixed?.regressions).toEqual(['-1 jobs']);

    const dEmpty = g.Hell2kMemoryCard.computeSaveDelta(null, local);
    expect(dEmpty?.isPureUpgrade).toBe(true);
  });

  test('checkRelayHealth detects online and offline relay states', async () => {
    const raw = JSON.parse(readFileSync(resolve(import.meta.dir, '../config.json'), 'utf8')) as RawServerConfig;
    const srv = startServer({ config: mapServerConfig(raw), port: 0, tickMs: 100 });
    const url = srv.url;
    try {
      const up = await g.Hell2kMemoryCard.checkRelayHealth(url);
      expect(up.online).toBe(true);
      expect(up.latencyMs).toBeGreaterThanOrEqual(1);
    } finally {
      await srv.close();
    }
    const down = await g.Hell2kMemoryCard.checkRelayHealth(url);
    expect(down.online).toBe(false);
  });
});

// Sanity check: server/config.json matches expected schema
describe('server config sanity', () => {
  test('config.json is valid JSON with memory_card and adhoc limits', () => {
    const cfg = JSON.parse(readFileSync(resolve(import.meta.dir, '../config.json'), 'utf8')) as {
      limits: { memory_card: { guests_per_room: number }; adhoc: { guests_per_room: number } };
    };
    expect(cfg.limits.memory_card.guests_per_room).toBe(1);
    expect(cfg.limits.adhoc.guests_per_room).toBe(3);
  });
});
