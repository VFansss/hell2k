// SPDX-License-Identifier: MIT
// Cross-platform Memory Card Sync client for hell2k (Web / Mobile / Desktop browser).
// Streamlined linear UX: Your savegame -> Sync with another device -> Paired / Add new -> Compare & Receive.
(function (root) {
  "use strict";

  var SAVE_ROOT = "/hell2k/ms0/PSP/SAVEDATA";
  var SLOT_DIR = SAVE_ROOT + "/ULUS10172DATA00";
  var SAVE_PATH = SLOT_DIR + "/BH2000.BIN";
  var BACKUP_PATH = SLOT_DIR + "/BH2000.BIN.bak";
  var RELAY_VERSION = 1;
  var CHUNK_CHARS = 44000;
  var PEERS_KEY = "hell2k-mc-peers-v1";
  var DEVICE_NAME_KEY = "hell2k-mc-device-name";
  var DEFAULT_RELAY_URL = root.HELL2K_RELAY_URL || "https://relay-save-now.sss-net.workers.dev/v1/games/hell2k";

  var encoder = new TextEncoder();
  var decoder = new TextDecoder();

  function u8ToB64(u8) {
    var bin = "";
    var chunk = 0x8000;
    for (var i = 0; i < u8.length; i += chunk) {
      bin += String.fromCharCode.apply(null, u8.subarray(i, i + chunk));
    }
    return btoa(bin);
  }

  function b64ToU8(b64) {
    var bin = atob(b64);
    var out = new Uint8Array(bin.length);
    for (var i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
    return out;
  }

  function u8ToHex(u8) {
    var out = "";
    for (var i = 0; i < u8.length; i++) out += u8[i].toString(16).padStart(2, "0");
    return out;
  }

  function randomBytes(n) {
    var out = new Uint8Array(n);
    crypto.getRandomValues(out);
    return out;
  }

  function formatShortCode(code) {
    var c = String(code || "").toUpperCase().replace(/[^A-Z0-9]/g, "");
    return c.length === 6 ? c.slice(0, 3) + "-" + c.slice(3) : c;
  }

  function normalizeShortCode(code) {
    return String(code || "").toUpperCase().replace(/[^A-Z0-9]/g, "");
  }

  /** Formats in-game money stored in cents: 147 -> "$1.47", 14 -> "$0.14", 0 -> "$0.00". */
  function formatMoney(cents) {
    var n = Math.trunc(Number(cents) || 0);
    var sign = n < 0 ? "-" : "";
    var abs = Math.abs(n);
    var dollars = Math.floor(abs / 100);
    var rem = abs % 100;
    return sign + "$" + dollars.toLocaleString("en") + "." + String(rem).padStart(2, "0");
  }

  function formatMoneyDelta(diffCents) {
    var n = Math.trunc(Number(diffCents) || 0);
    if (n === 0) return "";
    return (n > 0 ? "+" : "") + formatMoney(n);
  }

  function computeSaveDelta(localSum, remoteSum) {
    if (!remoteSum) return null;
    if (!localSum) {
      return {
        money: remoteSum.money || 0,
        jobs: remoteSum.jobsUnlocked || 0,
        trinkets: remoteSum.trinketsOwnedUnique || 0,
        tools: remoteSum.toolsUnlocked || 0,
        isPureUpgrade: true,
        regressions: [],
      };
    }
    var dm = (remoteSum.money || 0) - (localSum.money || 0);
    var dj = (remoteSum.jobsUnlocked || 0) - (localSum.jobsUnlocked || 0);
    var dk = (remoteSum.trinketsOwnedUnique || 0) - (localSum.trinketsOwnedUnique || 0);
    var dt = (remoteSum.toolsUnlocked || 0) - (localSum.toolsUnlocked || 0);
    var regressions = [];
    if (dm < 0) regressions.push(formatMoneyDelta(dm));
    if (dj < 0) regressions.push(dj + " jobs");
    if (dk < 0) regressions.push(dk + " trinkets");
    if (dt < 0) regressions.push(dt + " tools");
    var hasGain = dm > 0 || dj > 0 || dk > 0 || dt > 0;
    return {
      money: dm,
      jobs: dj,
      trinkets: dk,
      tools: dt,
      isPureUpgrade: regressions.length === 0 && hasGain,
      regressions: regressions,
    };
  }

  function getDeviceName() {
    try {
      var saved = localStorage.getItem(DEVICE_NAME_KEY) || "";
      if (saved) return saved;
    } catch (e) {}
    var ua = navigator.userAgent || "";
    if (/Android/i.test(ua)) return "Android Browser";
    if (/iPhone|iPad|iPod/i.test(ua)) return "iOS Browser";
    if (/Windows/i.test(ua)) return "Windows Browser";
    if (/Mac OS X/i.test(ua)) return "macOS Browser";
    if (/Linux/i.test(ua)) return "Linux Browser";
    return "Web Browser";
  }

  function getRelayUrl() {
    try {
      var qp = new URLSearchParams(location.search).get("relay");
      if (qp && /^https?:\/\//i.test(qp)) return qp.replace(/\/+$/, "");
    } catch (e) {}
    return DEFAULT_RELAY_URL.replace(/\/+$/, "");
  }

  function loadPairedPeers() {
    try {
      var raw = localStorage.getItem(PEERS_KEY);
      var parsed = raw ? JSON.parse(raw) : [];
      return Array.isArray(parsed) ? parsed : [];
    } catch (e) {
      return [];
    }
  }

  function savePairedPeers(list) {
    try {
      localStorage.setItem(PEERS_KEY, JSON.stringify(list));
    } catch (e) {}
  }

  function upsertPairedPeer(peer) {
    var list = loadPairedPeers().filter(function (p) { return p.pairId !== peer.pairId; });
    list.unshift(peer);
    savePairedPeers(list.slice(0, 12));
    return list;
  }

  function removePairedPeer(pairId) {
    var list = loadPairedPeers().filter(function (p) { return p.pairId !== pairId; });
    savePairedPeers(list);
    return list;
  }

  async function compressSave(bytes) {
    if (typeof CompressionStream === "function") {
      try {
        var cs = new CompressionStream("gzip");
        var out = new Uint8Array(await new Response(new Blob([bytes]).stream().pipeThrough(cs)).arrayBuffer());
        if (out.length < bytes.length) return { encoding: "gzip", data: out };
      } catch (e) {}
    }
    return { encoding: "raw", data: bytes };
  }

  async function decompressSave(bytes, encoding) {
    if (encoding === "gzip") {
      if (typeof DecompressionStream !== "function") {
        throw new Error("Browser does not support gzip decompression");
      }
      var ds = new DecompressionStream("gzip");
      return new Uint8Array(await new Response(new Blob([bytes]).stream().pipeThrough(ds)).arrayBuffer());
    }
    return bytes;
  }

  async function generateEcdhPair() {
    var pair = await crypto.subtle.generateKey({ name: "ECDH", namedCurve: "P-256" }, true, ["deriveBits"]);
    var rawPub = new Uint8Array(await crypto.subtle.exportKey("raw", pair.publicKey));
    return { privateKey: pair.privateKey, pubB64: u8ToB64(rawPub) };
  }

  async function hkdfBytes(ikmBytes, saltBytes, infoStr, lengthBytes) {
    var key = await crypto.subtle.importKey("raw", ikmBytes, "HKDF", false, ["deriveBits"]);
    var bits = await crypto.subtle.deriveBits(
      { name: "HKDF", hash: "SHA-256", salt: saltBytes, info: encoder.encode(infoStr) },
      key,
      lengthBytes * 8,
    );
    return new Uint8Array(bits);
  }

  async function importAesKey(rawBytes) {
    return crypto.subtle.importKey("raw", rawBytes, { name: "AES-GCM" }, false, ["encrypt", "decrypt"]);
  }

  async function derivePairingMaterial(privateKey, peerPubB64, nonceA, nonceB) {
    var peerPub = await crypto.subtle.importKey(
      "raw",
      b64ToU8(peerPubB64),
      { name: "ECDH", namedCurve: "P-256" },
      false,
      [],
    );
    var sharedBits = new Uint8Array(
      await crypto.subtle.deriveBits({ name: "ECDH", public: peerPub }, privateKey, 256),
    );
    var sorted = [nonceA, nonceB].sort().join(":");
    var salt = new Uint8Array(await crypto.subtle.digest("SHA-256", encoder.encode(sorted)));
    var rawAes = await hkdfBytes(sharedBits, salt, "hell2k-mc-enc-v1", 32);
    var pairIdBytes = await hkdfBytes(sharedBits, salt, "hell2k-mc-room-v1", 16);
    var sasBytes = await hkdfBytes(sharedBits, salt, "hell2k-mc-sas-v1", 4);
    var sasVal =
      (((sasBytes[0] << 24) | (sasBytes[1] << 16) | (sasBytes[2] << 8) | sasBytes[3]) >>> 0) % 10000;
    return {
      aesKey: await importAesKey(rawAes),
      rawAesB64: u8ToB64(rawAes),
      pairId: u8ToHex(pairIdBytes),
      sasCode: String(sasVal).padStart(4, "0"),
    };
  }

  async function deriveSessionKeyFromStored(rawAesB64, nonceA, nonceB) {
    var baseKey = b64ToU8(rawAesB64);
    var sorted = [nonceA, nonceB].sort().join(":");
    var salt = new Uint8Array(await crypto.subtle.digest("SHA-256", encoder.encode(sorted)));
    var sessionRaw = await hkdfBytes(baseKey, salt, "hell2k-mc-session-v1", 32);
    return importAesKey(sessionRaw);
  }

  async function encryptEnvelope(aesKey, obj) {
    var iv = randomBytes(12);
    var pt = encoder.encode(JSON.stringify(obj));
    var ct = new Uint8Array(await crypto.subtle.encrypt({ name: "AES-GCM", iv: iv }, aesKey, pt));
    return { t: "enc", iv: u8ToB64(iv), ct: u8ToB64(ct) };
  }

  async function decryptEnvelope(aesKey, env) {
    if (!env || env.t !== "enc" || typeof env.iv !== "string" || typeof env.ct !== "string") {
      throw new Error("Invalid encrypted envelope");
    }
    var pt = await crypto.subtle.decrypt(
      { name: "AES-GCM", iv: b64ToU8(env.iv) },
      aesKey,
      b64ToU8(env.ct),
    );
    return JSON.parse(decoder.decode(new Uint8Array(pt)));
  }

  async function checkRelayHealth(relayUrl) {
    var started = Date.now();
    var ctrl = typeof AbortController === "function" ? new AbortController() : null;
    var timer = ctrl ? setTimeout(function () { ctrl.abort(); }, 4000) : 0;
    try {
      var res = await fetch(relayUrl + "/health", {
        method: "GET",
        cache: "no-store",
        signal: ctrl ? ctrl.signal : undefined,
      });
      if (!res.ok) return { online: false, error: "HTTP " + res.status };
      var data = await res.json();
      if (!data || data.ok !== true) return { online: false, error: "Invalid health payload" };
      return { online: true, latencyMs: Math.max(1, Date.now() - started), relayVersion: Number(data.relayVersion || 1) };
    } catch (e) {
      return { online: false, error: e && e.name === "AbortError" ? "Timeout" : (e && e.message) || "Unreachable" };
    } finally {
      if (timer) clearTimeout(timer);
    }
  }

  function fsReady() {
    return typeof root.FS !== "undefined" && typeof root.FS.readFile === "function";
  }

  async function syncFsFromIdb() {
    if (!fsReady() || typeof root.FS.syncfs !== "function") return;
    await new Promise(function (resolve) {
      try { root.FS.syncfs(true, function () { resolve(); }); } catch (e) { resolve(); }
    });
  }

  async function flushFsToIdb() {
    if (!fsReady() || typeof root.FS.syncfs !== "function") return;
    await new Promise(function (resolve, reject) {
      try { root.FS.syncfs(false, function (err) { if (err) reject(err); else resolve(); }); } catch (e) { resolve(); }
    });
  }

  async function readLocalSave() {
    if (!fsReady()) return null;
    try {
      var st = root.FS.stat(SAVE_PATH);
      var bytes = root.FS.readFile(SAVE_PATH);
      var mtimeMs = st && st.mtime ? new Date(st.mtime).getTime() : Date.now();
      var summary = root.Hell2kSaveParser.summarizeSave(bytes, mtimeMs);
      summary.sha256 = await root.Hell2kSaveParser.sha256Hex(bytes);
      return { bytes: bytes, mtimeMs: mtimeMs, summary: summary };
    } catch (e) {
      return null;
    }
  }

  async function readBackupInfo() {
    if (!fsReady()) return null;
    try {
      var st = root.FS.stat(BACKUP_PATH);
      var bytes = root.FS.readFile(BACKUP_PATH);
      var mtimeMs = st && st.mtime ? new Date(st.mtime).getTime() : Date.now();
      var summary = root.Hell2kSaveParser.summarizeSave(bytes, mtimeMs);
      return { bytes: bytes, mtimeMs: mtimeMs, summary: summary };
    } catch (e) {
      return null;
    }
  }

  async function writeLocalSave(bytes) {
    if (!fsReady()) throw new Error("Browser storage is not ready yet");
    var summary = root.Hell2kSaveParser.summarizeSave(bytes, Date.now());
    summary.sha256 = await root.Hell2kSaveParser.sha256Hex(bytes);
    root.FS.mkdirTree(SLOT_DIR);
    try {
      var prev = root.FS.readFile(SAVE_PATH);
      if (prev && prev.length >= 32) root.FS.writeFile(BACKUP_PATH, prev);
    } catch (e) {}
    root.FS.writeFile(SAVE_PATH, bytes);
    await flushFsToIdb();
    if (root.hell2kStorage) root.hell2kStorage.protect();
    return summary;
  }

  async function restoreBackupSave() {
    if (!fsReady()) throw new Error("Browser storage is not ready yet");
    var bak = root.FS.readFile(BACKUP_PATH);
    if (!bak || bak.length < 32) throw new Error("No backup found");
    root.FS.writeFile(SAVE_PATH, bak);
    await flushFsToIdb();
    var summary = root.Hell2kSaveParser.summarizeSave(bak, Date.now());
    summary.sha256 = await root.Hell2kSaveParser.sha256Hex(bak);
    return summary;
  }

  function MemoryCardSession(callbacks) {
    this.cb = callbacks || {};
    this.ws = null;
    this.role = null;
    this.link = null;
    this.code = null;
    this.mode = null;
    this.pairedPeer = null;
    this.ecdh = null;
    this.myNonce = null;
    this.peerDevice = null;
    this.pendingMaterial = null;
    this.aesKey = null;
    this.localApproved = false;
    this.peerApproved = false;
    this.secureReady = false;
    this.remoteMeta = null;
    this.closed = false;
  }

  MemoryCardSession.prototype.emit = function (name, payload) {
    if (this.cb && typeof this.cb[name] === "function") this.cb[name](payload);
  };

  MemoryCardSession.prototype.close = function () {
    this.closed = true;
    if (this.ws) {
      try { this.ws.close(1000, "user_closed"); } catch (e) {}
      this.ws = null;
    }
  };

  MemoryCardSession.prototype.sendRelay = function (frame) {
    if (!this.ws || this.ws.readyState !== WebSocket.OPEN) return;
    this.ws.send(JSON.stringify(frame));
  };

  MemoryCardSession.prototype.sendPeer = function (payload) {
    if (this.role === "host") {
      if (!this.link) return;
      this.sendRelay({ r: "m", link: this.link, m: payload });
    } else {
      this.sendRelay({ r: "m", m: payload });
    }
  };

  MemoryCardSession.prototype.sendEncrypted = async function (obj) {
    if (!this.aesKey) throw new Error("Encrypted channel is not ready");
    this.sendPeer(await encryptEnvelope(this.aesKey, obj));
  };

  MemoryCardSession.prototype.startCreateCode = async function (relayUrl) {
    this.mode = "host-code";
    this.emit("status", "Generating pairing code...");
    var res = await fetch(relayUrl + "/rooms", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ kind: "memory-card" }),
    });
    var data = await res.json();
    if (!res.ok || data.refused) {
      throw new Error(data.refused ? "Sync server limit: " + data.refused : "Failed to create room (HTTP " + res.status + ")");
    }
    this.code = data.code;
    this.role = "host";
    this.ecdh = await generateEcdhPair();
    this.myNonce = u8ToB64(randomBytes(16));
    this.emit("code", formatShortCode(data.code));
    this.openSocket(relayUrl, data.code, data.hostKey);
  };

  MemoryCardSession.prototype.startJoinCode = async function (relayUrl, shortCode) {
    var clean = normalizeShortCode(shortCode);
    if (clean.length !== 6) throw new Error("Enter a valid 6-character code (e.g. K7M-4QP)");
    this.mode = "join-code";
    this.code = clean;
    this.role = "guest";
    this.ecdh = await generateEcdhPair();
    this.myNonce = u8ToB64(randomBytes(16));
    this.emit("status", "Connecting to " + formatShortCode(clean) + "...");
    this.openSocket(relayUrl, clean, null);
  };

  MemoryCardSession.prototype.startPairedReconnect = async function (relayUrl, peer) {
    this.mode = "paired";
    this.pairedPeer = peer;
    this.myNonce = u8ToB64(randomBytes(16));
    this.emit("status", "Waiting for " + peer.name + "...");
    var res = await fetch(relayUrl + "/rooms", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ kind: "memory-card", pairId: peer.pairId }),
    });
    var data = await res.json();
    if (!res.ok || data.refused) {
      throw new Error(data.refused ? "Sync server limit: " + data.refused : "Rendezvous failed (HTTP " + res.status + ")");
    }
    this.code = data.code;
    this.role = data.role;
    this.openSocket(relayUrl, data.code, data.hostKey || null);
  };

  MemoryCardSession.prototype.openSocket = function (relayUrl, code, hostKey) {
    var self = this;
    var wsBase = relayUrl.replace(/^http/i, "ws");
    var url = wsBase + "/rooms/" + encodeURIComponent(code) + "?v=" + RELAY_VERSION;
    if (hostKey) url += "&key=" + encodeURIComponent(hostKey);
    var ws = new WebSocket(url);
    this.ws = ws;
    ws.onopen = function () {
      if (self.role === "host") {
        self.emit(
          "status",
          self.mode === "paired"
            ? "Waiting for " + self.pairedPeer.name + " to select this device..."
            : "Waiting for your other device to enter " + formatShortCode(code) + "...",
        );
      }
    };
    ws.onmessage = function (ev) {
      self.onFrame(String(ev.data)).catch(function (err) {
        self.emit("error", err.message || String(err));
        self.close();
      });
    };
    ws.onclose = function (ev) {
      if (!self.closed) self.emit("closed", ev.reason || "Connection closed");
    };
    ws.onerror = function () {
      if (!self.closed) self.emit("error", "WebSocket connection failed");
    };
  };

  MemoryCardSession.prototype.onFrame = async function (raw) {
    var f = JSON.parse(raw);
    if (f.r === "closed") {
      this.closed = true;
      var map = {
        not_found: "Room not found or expired",
        full: "Room already has 2 devices connected",
        host_left: "Other device disconnected",
        idle: "Room timed out due to inactivity",
        expired: "Pairing code expired (5 min limit)",
        limit: "Transfer or rate limit reached",
        version: "Protocol version mismatch",
      };
      this.emit("closed", map[f.reason] || f.reason);
      return;
    }
    if (f.r === "hello") {
      this.role = f.role;
      if (f.role === "guest") {
        this.link = f.link || null;
        this.beginHandshake();
      }
      return;
    }
    if (f.r === "join") {
      this.link = f.link;
      this.beginHandshake();
      return;
    }
    if (f.r === "gone") {
      this.link = null;
      this.secureReady = false;
      this.remoteMeta = null;
      this.emit("peerGone");
      return;
    }
    if (f.r === "m") await this.onPeerMessage(f.m);
  };

  MemoryCardSession.prototype.beginHandshake = function () {
    if (this.mode === "paired") {
      this.emit("status", "Authenticating paired device...");
      this.sendPeer({ t: "pair_resume", nonce: this.myNonce, device: getDeviceName() });
    } else {
      this.emit("status", "Establishing encrypted connection...");
      this.sendPeer({ t: "pair_hello", pub: this.ecdh.pubB64, nonce: this.myNonce, device: getDeviceName() });
    }
  };

  MemoryCardSession.prototype.onPeerMessage = async function (m) {
    if (!m || typeof m !== "object") return;
    if (m.t === "pair_hello" && this.mode !== "paired" && this.ecdh) {
      this.peerDevice = String(m.device || "Other device").slice(0, 32);
      this.pendingMaterial = await derivePairingMaterial(
        this.ecdh.privateKey,
        String(m.pub || ""),
        this.myNonce,
        String(m.nonce || ""),
      );
      this.emit("verify", { peerDevice: this.peerDevice, sasCode: this.pendingMaterial.sasCode });
      return;
    }
    if (m.t === "pair_resume" && this.mode === "paired" && this.pairedPeer) {
      this.peerDevice = String(m.device || this.pairedPeer.name).slice(0, 32);
      this.aesKey = await deriveSessionKeyFromStored(this.pairedPeer.keyB64, this.myNonce, String(m.nonce || ""));
      await this.sendEncrypted({ kind: "auth_ok", device: getDeviceName() });
      return;
    }
    if (m.t === "enc") {
      var key = this.aesKey || (this.pendingMaterial && this.pendingMaterial.aesKey);
      if (!key) throw new Error("Encrypted message arrived before handshake");
      var plain = await decryptEnvelope(key, m);
      if (plain.kind === "pair_ack") {
        if (!this.pendingMaterial || plain.sas !== this.pendingMaterial.sasCode) {
          throw new Error("Verification code mismatch");
        }
        this.peerApproved = true;
        await this.maybeFinalizePairing();
        return;
      }
      if (plain.kind === "pair_reject") {
        this.emit("closed", "Pairing was rejected by the other device");
        this.close();
        return;
      }
      if (plain.kind === "auth_ok" && this.mode === "paired") {
        if (!this.secureReady) {
          this.secureReady = true;
          this.emit("connected", { peerDevice: this.peerDevice });
          await this.sendLocalMeta();
        }
        return;
      }
      if (!this.secureReady) return;
      await this.onSecureMessage(plain);
    }
  };

  MemoryCardSession.prototype.approvePairing = async function () {
    if (!this.pendingMaterial) return;
    this.localApproved = true;
    this.aesKey = this.pendingMaterial.aesKey;
    await this.sendEncrypted({ kind: "pair_ack", sas: this.pendingMaterial.sasCode, remember: true });
    this.emit("status", "Waiting for " + this.peerDevice + " to confirm...");
    await this.maybeFinalizePairing();
  };

  MemoryCardSession.prototype.rejectPairing = async function () {
    if (this.pendingMaterial) {
      try { this.sendPeer(await encryptEnvelope(this.pendingMaterial.aesKey, { kind: "pair_reject" })); } catch (e) {}
    }
    this.close();
    this.emit("closed", "Pairing cancelled");
  };

  MemoryCardSession.prototype.maybeFinalizePairing = async function () {
    if (!this.localApproved || !this.peerApproved || this.secureReady) return;
    this.secureReady = true;
    if (this.pendingMaterial) {
      upsertPairedPeer({
        pairId: this.pendingMaterial.pairId,
        name: this.peerDevice || "Paired device",
        keyB64: this.pendingMaterial.rawAesB64,
        pairedAt: new Date().toISOString(),
      });
    }
    this.emit("connected", { peerDevice: this.peerDevice });
    await this.sendLocalMeta();
  };

  MemoryCardSession.prototype.sendLocalMeta = async function () {
    var local = await readLocalSave();
    await this.sendEncrypted({
      kind: "meta",
      device: getDeviceName(),
      hasSave: !!local,
      supportsGzip: typeof DecompressionStream === "function",
      summary: local ? local.summary : null,
    });
  };

  MemoryCardSession.prototype.sendSaveToPeer = async function () {
    var local = await readLocalSave();
    if (!local) throw new Error("No local savegame to send");
    this.emit("status", "Sending encrypted savegame...");
    var peerGzip = !this.remoteMeta || this.remoteMeta.supportsGzip !== false;
    var packed = peerGzip ? await compressSave(local.bytes) : { encoding: "raw", data: local.bytes };
    var dataB64 = u8ToB64(packed.data);
    if (dataB64.length <= CHUNK_CHARS) {
      await this.sendEncrypted({
        kind: "save_data",
        encoding: packed.encoding,
        dataB64: dataB64,
        sha256: local.summary.sha256,
        size: local.bytes.length,
      });
    } else {
      var total = Math.ceil(dataB64.length / CHUNK_CHARS);
      for (var i = 0; i < total; i++) {
        await this.sendEncrypted({
          kind: "save_chunk",
          index: i,
          total: total,
          encoding: packed.encoding,
          sha256: local.summary.sha256,
          dataB64: dataB64.slice(i * CHUNK_CHARS, (i + 1) * CHUNK_CHARS),
        });
      }
    }
    this.emit("status", "Savegame sent, waiting for verification...");
  };

  MemoryCardSession.prototype.requestSaveFromPeer = async function () {
    this.emit("status", "Receiving savegame from " + (this.peerDevice || "remote device") + "...");
    await this.sendEncrypted({ kind: "request_save" });
  };

  MemoryCardSession.prototype.onSecureMessage = async function (msg) {
    if (msg.kind === "meta") {
      this.remoteMeta = msg;
      this.emit("remoteMeta", msg);
      return;
    }
    if (msg.kind === "request_save") {
      await this.sendSaveToPeer();
      return;
    }
    if (msg.kind === "save_data") {
      await this.handleIncomingPackedSave(msg.dataB64, msg.encoding, msg.sha256);
      return;
    }
    if (msg.kind === "save_chunk") {
      if (!this._chunks || msg.index === 0) this._chunks = new Array(msg.total);
      this._chunks[msg.index] = msg.dataB64;
      for (var i = 0; i < msg.total; i++) if (typeof this._chunks[i] !== "string") return;
      var joined = this._chunks.join("");
      this._chunks = null;
      await this.handleIncomingPackedSave(joined, msg.encoding, msg.sha256);
      return;
    }
    if (msg.kind === "save_ack") {
      if (this.role === "host") this.sendRelay({ r: "note", kind: "mc_transfer" });
      this.emit("transferComplete", { direction: "sent" });
      await this.sendLocalMeta();
    }
  };

  MemoryCardSession.prototype.handleIncomingPackedSave = async function (dataB64, encoding, expectedSha) {
    var packed = b64ToU8(dataB64);
    var raw = await decompressSave(packed, encoding);
    var actualSha = await root.Hell2kSaveParser.sha256Hex(raw);
    if (expectedSha && actualSha !== expectedSha) throw new Error("Save integrity check failed (SHA-256 mismatch)");
    var summary = await writeLocalSave(raw);
    await this.sendEncrypted({ kind: "save_ack", ok: true, sha256: summary.sha256 });
    if (this.role === "host") this.sendRelay({ r: "note", kind: "mc_transfer" });
    this.emit("transferComplete", { direction: "received", summary: summary });
    await this.sendLocalMeta();
  };

  // ---- UI Rendering ----

  function esc(s) {
    return String(s == null ? "" : s).replace(/[&<>"]/g, function (c) {
      return { "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" }[c];
    });
  }

  function formatDate(summary) {
    if (!summary) return "Unknown";
    if (summary.updatedAt) {
      try {
        return new Date(summary.updatedAt).toLocaleString("en-US", { dateStyle: "medium", timeStyle: "short" });
      } catch (e) {}
    }
    return summary.latestGameDate || "Unknown";
  }

  function deltaBadge(val, suffix, isMoney) {
    if (!val) return "";
    var cls = val > 0 ? "pos" : "neg";
    var text = isMoney ? formatMoneyDelta(val) : (val > 0 ? "+" + val : String(val)) + (suffix ? " " + suffix : "");
    return '<span class="mc-delta ' + cls + '">' + esc(text) + "</span>";
  }

  function barRow(label, have, total, barClass, diff) {
    var denom = Math.max(1, total || 1);
    var pct = Math.min(100, Math.round((have / denom) * 100));
    return (
      '<div class="mc-bar-row">' +
      '<div class="mc-bar-lbl"><span>' + esc(label) + "</span><span><b>" + have + " / " + denom + "</b> (" + pct + "%)" +
      deltaBadge(diff, "", false) + "</span></div>" +
      '<div class="mc-bar-track"><div class="mc-bar-fill ' + barClass + '" style="width:' + pct + '%"></div></div>' +
      "</div>"
    );
  }

  function renderSaveCardHtml(title, summary, delta) {
    if (!summary) {
      return (
        '<div class="mc-card-head"><b>' + esc(title) + "</b></div>" +
        '<div class="mc-none">No savegame found on this device.</div>'
      );
    }
    return (
      '<div class="mc-card-head"><b>' + esc(title) + "</b></div>" +
      '<div class="mc-player-row"><span class="mc-player">' + esc(summary.playerName) + '</span>' +
      '<span class="mc-money">' + esc(formatMoney(summary.money)) +
      (delta ? deltaBadge(delta.money, "", true) : "") + "</span></div>" +
      '<div class="mc-date">Saved: ' + esc(formatDate(summary)) + "</div>" +
      '<div class="mc-bars">' +
      barRow("Jobs", summary.jobsUnlocked, summary.jobsTotal || 40, "mc-bar-jobs", delta ? delta.jobs : 0) +
      barRow("Trinkets", summary.trinketsOwnedUnique, summary.trinketsTotal || 255, "mc-bar-trinkets", delta ? delta.trinkets : 0) +
      barRow("Tools", summary.toolsUnlocked, summary.toolsTotal || 10, "mc-bar-tools", delta ? delta.tools : 0) +
      "</div>"
    );
  }
  if (typeof window !== "undefined") {
    window.hell2kRenderSaveCardHtml = renderSaveCardHtml;
  }

  function initMemoryCardUi() {
    var modal = document.getElementById("mc-modal");
    if (!modal || document.documentElement.dataset.memoryCardSync === "false") return;

    var openBtn = document.getElementById("memory-card-btn");
    var closeBtn = document.getElementById("mc-close");
    var healthBadge = document.getElementById("mc-health");
    var healthRetryBtn = document.getElementById("mc-health-retry");
    var errorBox = document.getElementById("mc-error-box");
    var statusEl = document.getElementById("mc-status");
    var cardsWrap = document.getElementById("mc-cards-wrap");
    var localCard = document.getElementById("mc-local-card");
    var remoteCard = document.getElementById("mc-remote-card");
    var stageHome = document.getElementById("mc-stage-home");
    var stageDevices = document.getElementById("mc-stage-devices");
    var stagePair = document.getElementById("mc-stage-pair");
    var stageVerify = document.getElementById("mc-stage-verify");
    var stageConnected = document.getElementById("mc-stage-connected");
    var startSyncBtn = document.getElementById("mc-start-sync-btn");
    var peersBox = document.getElementById("mc-peers");
    var newDeviceBtn = document.getElementById("mc-new-device-btn");
    var backHomeBtn = document.getElementById("mc-back-home-btn");
    var codeBox = document.getElementById("mc-code-box");
    var joinForm = document.getElementById("mc-join-form");
    var joinInput = document.getElementById("mc-join-input");
    var joinSubmit = document.getElementById("mc-join-submit");
    var cancelPairBtn = document.getElementById("mc-cancel-pair-btn");
    var verifyBox = document.getElementById("mc-verify-box");
    var recvBtn = document.getElementById("mc-recv-btn");
    var disconnectBtn = document.getElementById("mc-disconnect-btn");
    var backupBar = document.getElementById("mc-backup-bar");

    var session = null;
    var localData = null;
    var remoteMeta = null;
    var relayOnline = false;
    var currentStage = "home";

    function showError(msg) {
      if (!msg) {
        errorBox.hidden = true;
        errorBox.textContent = "";
      } else {
        errorBox.hidden = false;
        errorBox.textContent = "Error: " + msg;
      }
    }

    function setStatus(msg, ok) {
      statusEl.textContent = msg || "";
      statusEl.className = "mc-status" + (ok ? " ok" : "");
    }

    function setStage(stage) {
      currentStage = stage;
      stageHome.hidden = stage !== "home";
      stageDevices.hidden = stage !== "devices";
      stagePair.hidden = stage !== "pair";
      stageVerify.hidden = stage !== "verify";
      stageConnected.hidden = stage !== "connected";
      var showRemote = stage === "connected";
      remoteCard.hidden = !showRemote;
      cardsWrap.classList.toggle("mc-dual", showRemote);
    }

    function applyOnlineState() {
      startSyncBtn.disabled = !relayOnline;
      newDeviceBtn.disabled = !relayOnline;
      joinInput.disabled = !relayOnline;
      joinSubmit.disabled = !relayOnline;
      peersBox.querySelectorAll("[data-connect-pair]").forEach(function (btn) {
        btn.disabled = !relayOnline;
      });
    }

    async function refreshHealth() {
      relayOnline = false;
      applyOnlineState();
      healthBadge.textContent = "\u25CB Checking\u2026";
      healthBadge.className = "mc-health";
      var res = await checkRelayHealth(getRelayUrl());
      relayOnline = !!res.online;
      if (relayOnline) {
        healthBadge.textContent = "\u25CF Online (" + res.latencyMs + " ms)";
        healthBadge.className = "mc-health ok";
        showError("");
        if (!session) setStatus("Ready for encrypted peer-to-peer sync.", true);
      } else {
        healthBadge.textContent = "\u25CF Offline";
        healthBadge.className = "mc-health err";
        showError("Sync service is offline (" + (res.error || "unreachable") + "). Sync actions are disabled.");
        setStatus("Offline. Local save recap is still available.");
      }
      applyOnlineState();
    }

    async function refreshLocal() {
      await syncFsFromIdb();
      localData = await readLocalSave();
      localCard.innerHTML = renderSaveCardHtml(
        "Your savegame (" + getDeviceName() + ")",
        localData ? localData.summary : null,
        null,
      );
      var bak = await readBackupInfo();
      if (bak) {
        backupBar.hidden = false;
        backupBar.innerHTML =
          '<span>Local safety backup: <b>' + esc(bak.summary.playerName) + "</b> (" +
          esc(formatMoney(bak.summary.money)) + ", " + bak.summary.jobsUnlocked + " jobs)</span>" +
          '<button id="mc-restore-bak" type="button">Restore backup</button>';
        document.getElementById("mc-restore-bak").addEventListener("click", async function () {
          if (!window.confirm("Restore previous local safety backup?")) return;
          try {
            await restoreBackupSave();
            saveModified = true;
            await refreshLocal();
            if (session && session.secureReady) await session.sendLocalMeta();
            setStatus("Previous backup restored! Close to reload the game.", true);
          } catch (e) {
            showError("Backup restore failed: " + e.message);
          }
        });
      } else {
        backupBar.hidden = true;
      }
      renderRemoteCard();
    }

    function renderRemoteCard() {
      if (currentStage !== "connected") return;
      if (!remoteMeta) {
        remoteCard.innerHTML = '<div class="mc-card-head"><b>Remote device</b></div><div class="mc-none">Reading remote savegame...</div>';
        recvBtn.disabled = true;
        return;
      }
      var localSum = localData ? localData.summary : null;
      var remSum = remoteMeta.hasSave ? remoteMeta.summary : null;
      var delta = computeSaveDelta(localSum, remSum);
      remoteCard.innerHTML = renderSaveCardHtml(remoteMeta.device || "Remote device", remSum, delta);

      var same = !!(localSum && remSum && localSum.sha256 && localSum.sha256 === remSum.sha256);
      recvBtn.disabled = !remSum || same;
      recvBtn.textContent = same ? "Already in sync" : "Receive this save";
      if (same) setStatus("Both devices already have the exact same savegame.", true);
    }

    function renderPeers() {
      var peers = loadPairedPeers();
      if (!peers.length) {
        peersBox.innerHTML =
          '<div class="mc-card"><div class="mc-none">This device doesn\'t know any other devices yet. Press <b>+ Add new device</b> below to pair one.</div></div>';
        applyOnlineState();
        return;
      }
      peersBox.innerHTML = peers
        .map(function (p) {
          return (
            '<div class="mc-peer-row">' +
            '<span><b>' + esc(p.name) + "</b></span>" +
            '<span class="mc-peer-btns">' +
            '<button type="button" class="primary" data-connect-pair="' + esc(p.pairId) + '">Sync</button>' +
            '<button type="button" data-forget-pair="' + esc(p.pairId) + '" title="Remove device">\u00D7</button>' +
            "</span></div>"
          );
        })
        .join("");
      peersBox.querySelectorAll("[data-connect-pair]").forEach(function (btn) {
        btn.addEventListener("click", function () {
          var id = btn.getAttribute("data-connect-pair");
          var peer = loadPairedPeers().find(function (p) { return p.pairId === id; });
          if (peer) startSession("paired", peer);
        });
      });
      peersBox.querySelectorAll("[data-forget-pair]").forEach(function (btn) {
        btn.addEventListener("click", function () {
          removePairedPeer(btn.getAttribute("data-forget-pair"));
          renderPeers();
        });
      });
      applyOnlineState();
    }

    function closeSession() {
      if (session) {
        session.close();
        session = null;
      }
      remoteMeta = null;
    }

    function startSession(mode, arg) {
      if (!relayOnline) {
        showError("Sync service is offline. Click Retry to check again.");
        return;
      }
      showError("");
      closeSession();
      session = new MemoryCardSession({
        status: function (msg) { setStatus(msg); },
        code: function (formatted) {
          codeBox.innerHTML =
            '<div class="mc-muted">Share this code with your other device:</div>' +
            '<div class="mc-code-val">' + esc(formatted) + "</div>" +
            '<div class="mc-muted">Expires in 5 minutes · End-to-end encrypted</div>';
        },
        verify: function (info) {
          setStage("verify");
          verifyBox.innerHTML =
            '<div>Pair permanently with <b>' + esc(info.peerDevice) + "</b>?</div>" +
            '<div class="mc-sas">' + esc(info.sasCode) + "</div>" +
            '<div class="mc-muted">Confirm this 4-digit code matches on both screens.</div>' +
            '<div class="mc-row-btns" style="margin-top:10px">' +
            '<button id="mc-confirm-pair" type="button" class="primary">Confirm &amp; Pair</button>' +
            '<button id="mc-reject-pair" type="button">Cancel</button>' +
            "</div>";
          document.getElementById("mc-confirm-pair").addEventListener("click", function () {
            session.approvePairing();
          });
          document.getElementById("mc-reject-pair").addEventListener("click", function () {
            session.rejectPairing();
          });
        },
        connected: function (info) {
          renderPeers();
          setStage("connected");
          renderRemoteCard();
          setStatus("Connected to " + info.peerDevice + " (E2EE).", true);
        },
        remoteMeta: function (meta) {
          remoteMeta = meta;
          renderRemoteCard();
        },
        transferComplete: async function (info) {
          await refreshLocal();
          if (info.direction === "received") {
            saveModified = true;
            setStatus("Savegame received! Close to reload the game with your new save.", true);
          } else {
            setStatus("Savegame sent and verified by the other device!", true);
          }
        },
        peerGone: function () {
          remoteMeta = null;
          renderRemoteCard();
          setStatus("The other device disconnected.");
        },
        closed: function (reason) {
          session = null;
          remoteMeta = null;
          setStage("devices");
          setStatus("Session ended: " + reason);
        },
        error: function (msg) {
          showError(msg);
          session = null;
          remoteMeta = null;
          setStage("devices");
        },
      });

      var p =
        mode === "create"
          ? session.startCreateCode(getRelayUrl())
          : mode === "join"
            ? session.startJoinCode(getRelayUrl(), arg)
            : session.startPairedReconnect(getRelayUrl(), arg);

      p.catch(function (err) {
        showError(err.message || String(err));
        closeSession();
        setStage("devices");
      });
    }

    var saveModified = false;

    function openModal() {
      if (root.hell2kSaveSyncAllowed && !root.hell2kSaveSyncAllowed()) return;
      saveModified = false;
      modal.hidden = false;
      root.hell2kMemoryCardOpen = true;
      showError("");
      setStage("home");
      renderPeers();
      refreshLocal();
      refreshHealth();
    }

    function closeModal() {
      closeSession();
      modal.hidden = true;
      root.hell2kMemoryCardOpen = false;
      if (saveModified && root.Module && root.Module.calledRun) {
        saveModified = false;
        window.location.reload();
      }
    }

    if (openBtn) openBtn.addEventListener("click", openModal);
    if (closeBtn) closeBtn.addEventListener("click", closeModal);
    if (healthRetryBtn) healthRetryBtn.addEventListener("click", refreshHealth);
    modal.addEventListener("click", function (e) { if (e.target === modal) closeModal(); });

    startSyncBtn.addEventListener("click", function () {
      showError("");
      renderPeers();
      setStage("devices");
    });
    backHomeBtn.addEventListener("click", function () {
      closeSession();
      setStage("home");
    });
    newDeviceBtn.addEventListener("click", function () {
      joinInput.value = "";
      codeBox.innerHTML = '<div class="mc-muted">Generating code...</div>';
      setStage("pair");
      startSession("create");
    });
    joinForm.addEventListener("submit", function (e) {
      e.preventDefault();
      var code = joinInput.value.trim();
      if (!code) return;
      startSession("join", code);
    });
    cancelPairBtn.addEventListener("click", function () {
      closeSession();
      setStage("devices");
      setStatus("Cancelled.");
    });
    disconnectBtn.addEventListener("click", function () {
      closeSession();
      setStage("devices");
      setStatus("Disconnected.");
    });
    recvBtn.addEventListener("click", async function () {
      if (!session || !remoteMeta || !remoteMeta.hasSave) return;
      var delta = computeSaveDelta(localData ? localData.summary : null, remoteMeta.summary);
      if (delta && !delta.isPureUpgrade) {
        var warn = delta.regressions.length
          ? "Warning: receiving this save will lose " + delta.regressions.join(", ") + " compared to your current save. Continue?"
          : "This save does not contain additional progress over your current save. Overwrite anyway? (A safety backup will be kept.)";
        if (!window.confirm(warn)) return;
      }
      try {
        await session.requestSaveFromPeer();
      } catch (e) {
        showError("Receive failed: " + e.message);
      }
    });

    root.hell2kOpenMemoryCard = openModal;
    root.hell2kCloseMemoryCard = closeModal;
  }

  root.Hell2kMemoryCard = {
    MemoryCardSession: MemoryCardSession,
    checkRelayHealth: checkRelayHealth,
    formatMoney: formatMoney,
    formatMoneyDelta: formatMoneyDelta,
    computeSaveDelta: computeSaveDelta,
    generateEcdhPair: generateEcdhPair,
    derivePairingMaterial: derivePairingMaterial,
    deriveSessionKeyFromStored: deriveSessionKeyFromStored,
    encryptEnvelope: encryptEnvelope,
    decryptEnvelope: decryptEnvelope,
    formatShortCode: formatShortCode,
    normalizeShortCode: normalizeShortCode,
    initUi: initMemoryCardUi,
  };

  if (typeof document !== "undefined") {
    if (document.readyState === "loading") document.addEventListener("DOMContentLoaded", initMemoryCardUi);
    else initMemoryCardUi();
  }
  if (typeof module !== "undefined" && module.exports) {
    module.exports = root.Hell2kMemoryCard;
  }
})(typeof globalThis !== "undefined" ? globalThis : window);
