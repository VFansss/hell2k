// Public Ad-Hoc lobby listings (SQLite-backed on both Bun and Cloudflare HubObject).

import type { LobbySettings } from './config';
import type { Sql } from './monitor';
import type { Listing, LobbyRoom } from './protocol';

export class Lobby {
  constructor(
    private readonly sql: Sql,
    private readonly cfg: LobbySettings,
    private readonly now: () => number,
  ) {
    sql.exec(
      'CREATE TABLE IF NOT EXISTS lobby (' +
        'code TEXT PRIMARY KEY, ' +
        'host TEXT NOT NULL, ' +
        'mode TEXT NOT NULL, ' +
        'title TEXT NOT NULL, ' +
        'free INTEGER NOT NULL, ' +
        'players INTEGER NOT NULL, ' +
        'in_match INTEGER NOT NULL, ' +
        'at INTEGER NOT NULL)',
    );
  }

  put(code: string, listing: Listing | null): void {
    if (listing === null) {
      this.remove(code);
      return;
    }
    this.sql.exec(
      'INSERT INTO lobby (code, host, mode, title, free, players, in_match, at) VALUES (?, ?, ?, ?, ?, ?, ?, ?) ' +
        'ON CONFLICT (code) DO UPDATE SET ' +
        'host = excluded.host, mode = excluded.mode, title = excluded.title, ' +
        'free = excluded.free, players = excluded.players, in_match = excluded.in_match, at = excluded.at',
      code,
      listing.host,
      listing.mode,
      listing.title,
      listing.free,
      listing.players,
      listing.inMatch ? 1 : 0,
      this.now(),
    );
  }

  remove(code: string): void {
    this.sql.exec('DELETE FROM lobby WHERE code = ?', code);
  }

  rooms(): LobbyRoom[] {
    this.sql.exec('DELETE FROM lobby WHERE at < ?', this.now() - this.cfg.staleMs);
    return this.sql
      .exec(
        'SELECT code, host, mode, title, free, players, in_match, at FROM lobby WHERE free > 0 ORDER BY at DESC LIMIT ?',
        this.cfg.maxRooms,
      )
      .map(r => ({
        code: String(r.code),
        host: String(r.host),
        mode: String(r.mode),
        title: String(r.title),
        free: Number(r.free),
        players: Number(r.players),
        inMatch: Number(r.in_match) !== 0,
        at: Number(r.at),
      }));
  }
}
