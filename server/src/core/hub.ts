// Server front door: creates rooms, applies per-IP network limits & daily soft ceiling,
// feeds the Monitor, and manages the public Ad-Hoc Lobby.

import type { RoomKind, ServerConfig } from './config';
import { Gate, type LimitKind } from './limits';
import type { Lobby } from './lobby';
import type { Monitor } from './monitor';
import { newRoomCode, type Listing, type LobbiesAnswer } from './protocol';
import type { RoomReport, RoomState } from './room';

export type RandomBytes = (n: number) => Uint8Array;

const KEY_BYTES = 16;
const hex = (b: Uint8Array): string => [...b].map(x => x.toString(16).padStart(2, '0')).join('');

export class Hub {
  private readonly gate: Gate;

  constructor(
    private readonly cfg: ServerConfig,
    readonly monitor: Monitor,
    private readonly random: RandomBytes,
    private readonly now: () => number,
    private readonly lobby: Lobby,
  ) {
    this.gate = new Gate(cfg.limits);
  }

  createRoom(
    ip: string,
    kind: RoomKind = 'memory-card',
    opts: { pairCode?: string; taken?: (code: string) => boolean } = {},
  ): RoomState | { refused: LimitKind } {
    const now = this.now();
    const busy = this.monitor.busy();
    this.monitor.add({ requests: 1 }, now);
    if (busy) return this.refuse('daily', now);

    const taken = opts.taken ?? (() => false);
    let code: string;
    if (opts.pairCode) {
      code = opts.pairCode;
    } else {
      code = newRoomCode(this.random(this.cfg.codeLength));
      while (taken(code)) code = newRoomCode(this.random(this.cfg.codeLength));
    }

    const limit = this.gate.room(ip, code, now);
    if (limit) return this.refuse(limit, now);

    return {
      code,
      kind,
      hostKey: hex(this.random(KEY_BYTES)),
      createdAt: now,
      nextLink: 1,
      sessionBytes: 0,
      joinAttempts: 0,
    };
  }

  /** Releases a creator's open-room slot when a room failed to initialize (e.g., paired rendezvous already open). */
  cancelRoom(code: string): void {
    this.gate.roomClosed(code);
  }

  connect(ip: string): LimitKind | null {
    const now = this.now();
    const limit = this.gate.connect(ip, now);
    if (limit) this.monitor.record({ at: now, kind: 'limit', detail: limit });
    return limit;
  }

  report(r: RoomReport): void {
    this.monitor.ingest(r);
    if (r.live === null) {
      this.gate.roomClosed(r.room);
      this.lobby.remove(r.room);
    }
  }

  list(code: string, listing: Listing | null): void {
    this.monitor.add({ requests: 1 }, this.now());
    this.lobby.put(code, listing);
  }

  lobbies(): LobbiesAnswer {
    this.monitor.add({ requests: 1 }, this.now());
    const live = this.monitor.live();
    return {
      rooms: this.lobby.rooms(),
      playing: { rooms: live.adhocRooms, players: live.adhocRooms + live.adhocGuests },
    };
  }

  sweep(): void {
    this.monitor.prune();
    this.gate.sweep(this.now());
  }

  private refuse(limit: LimitKind, at: number): { refused: LimitKind } {
    this.monitor.record({ at, kind: 'limit', detail: limit });
    return { refused: limit };
  }
}
