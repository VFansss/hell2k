// Server configuration mapped from server/config.json into runtime units (ms, bytes).
// Supports distinct limit profiles for Memory Card sync and PSP Ad-Hoc multiplayer rooms.

export type RoomKind = 'memory-card' | 'adhoc';

export interface KindLimits {
  readonly guestsPerRoom: number;
  readonly messagesPerSecond: number;
  readonly burst: number;
  readonly messageMaxBytes: number;
  readonly sessionMaxBytes: number;
  readonly roomIdleMs: number;
  readonly roomMaxMs: number;
  readonly maxJoinAttempts: number;
}

export interface NetworkLimits {
  readonly roomsPerIpPerHour: number;
  readonly openRoomsPerIp: number;
  readonly connectionsPerIpPerMinute: number;
  readonly memoryCard: KindLimits;
  readonly adhoc: KindLimits;
}

export interface MonitorSettings {
  readonly days: number;
  readonly recentEvents: number;
  readonly reportMs: number;
  readonly liveMs: number;
  readonly providerDailyRequests: number;
  readonly dailySoftLimit: number;
}

export interface LobbySettings {
  readonly maxRooms: number;
  readonly listMinMs: number;
  readonly staleMs: number;
}

export interface ServerConfig {
  readonly relayVersion: number;
  readonly codeLength: number;
  readonly limits: NetworkLimits;
  readonly monitor: MonitorSettings;
  readonly lobby: LobbySettings;
}

export interface RawKindLimits {
  guests_per_room: number;
  messages_per_second: number;
  burst: number;
  message_max_kb: number;
  session_max_kb: number;
  room_idle_minutes: number;
  room_max_minutes: number;
  max_join_attempts: number;
}

export interface RawServerConfig {
  relay_version: number;
  code_length: number;
  limits: {
    rooms_per_ip_per_hour: number;
    open_rooms_per_ip: number;
    connections_per_ip_per_minute: number;
    memory_card: RawKindLimits;
    adhoc: RawKindLimits;
  };
  monitor: {
    days: number;
    recent_events: number;
    report_seconds: number;
    provider_daily_requests: number;
    daily_soft_limit: number;
  };
  lobby: {
    max_rooms: number;
    list_min_seconds: number;
  };
}

function mapKindLimits(r: RawKindLimits): KindLimits {
  return {
    guestsPerRoom: r.guests_per_room,
    messagesPerSecond: r.messages_per_second,
    burst: r.burst,
    messageMaxBytes: r.message_max_kb * 1024,
    sessionMaxBytes: r.session_max_kb * 1024,
    roomIdleMs: r.room_idle_minutes * 60_000,
    roomMaxMs: r.room_max_minutes * 60_000,
    maxJoinAttempts: r.max_join_attempts,
  };
}

export function limitsForKind(cfg: ServerConfig, kind: RoomKind): KindLimits {
  return kind === 'adhoc' ? cfg.limits.adhoc : cfg.limits.memoryCard;
}

export function maxMessageBytes(cfg: ServerConfig): number {
  return Math.max(cfg.limits.memoryCard.messageMaxBytes, cfg.limits.adhoc.messageMaxBytes);
}

export function mapServerConfig(r: RawServerConfig): ServerConfig {
  const mc = mapKindLimits(r.limits.memory_card);
  const adhoc = mapKindLimits(r.limits.adhoc);
  const maxRoomMs = Math.max(mc.roomMaxMs, adhoc.roomMaxMs);
  return {
    relayVersion: r.relay_version,
    codeLength: r.code_length,
    limits: {
      roomsPerIpPerHour: r.limits.rooms_per_ip_per_hour,
      openRoomsPerIp: r.limits.open_rooms_per_ip,
      connectionsPerIpPerMinute: r.limits.connections_per_ip_per_minute,
      memoryCard: mc,
      adhoc,
    },
    monitor: {
      days: r.monitor.days,
      recentEvents: r.monitor.recent_events,
      reportMs: r.monitor.report_seconds * 1000,
      liveMs: maxRoomMs,
      providerDailyRequests: r.monitor.provider_daily_requests,
      dailySoftLimit: r.monitor.daily_soft_limit,
    },
    lobby: {
      maxRooms: r.lobby.max_rooms,
      listMinMs: r.lobby.list_min_seconds * 1000,
      staleMs: adhoc.roomMaxMs,
    },
  };
}
