// SPDX-License-Identifier: MIT
// Cross-platform Memory Card Sync client for hell2k (Web / Mobile / Desktop browser).
// Uses ephemeral WebSocket relay rooms + ECDH P-256 + 4-digit SAS verification + AES-256-GCM E2EE.
// Zero save bytes are stored on the server; paired devices auto-reconnect via HMAC room rendezvous.
(function (root) {
  "use strict";

  var SAVE_ROOT = "/game/ms0/PSP/SAVEDATA";
  var SLOT_DIR = SAVE_ROOT + "/ULUS10172DATA00";
  var SAVE_PATH = SLOT_DIR + "/BH2000.BIN";
  var BACKUP_PATH = SLOT_DIR + "/BH2000.BIN.bak";
  var RELAY_VERSION = 1;
  var PEERS_KEY = "hell2k-mc-peers-v1";
  var RELAY_URL_KEY = "hell2k-mc-relay-url";
  var DEVICE_NAME_KEY = "hell2k-mc-device-name";
  var DEFAULT_RELAY_URL = root.HELL2K_RELAY_URL || "https://hell2k-server.sss-net.workers.dev";

  var encoder = new TextEncoder();
  var decoder = new TextDecoder();

  // ---- Base64 & hex helpers ----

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

  function defaultDeviceName() {
    var saved = "";
    try {
      saved = localStorage.getItem(DEVICE_NAME_KEY) || "";
    } catch (e) {}
    if (saved) return saved;
    var ua = navigator.userAgent || "";
    if (/Android/i.test(ua)) return "Android Browser";
    if (/iPhone|iPad|iPod/i.test(ua)) return "iOS Browser";
    if (/Windows/i.test(ua)) return "Windows Browser";
    if (/Mac OS X/i.test(ua)) return "macOS Browser";
    if (/Linux/i.test(ua)) return "Linux Browser";
    return "Web Browser";
  }

  function getDeviceName() {
    return defaultDeviceName();
  }

  function setDeviceName(name) {
    var clean = String(name || "").trim().slice(0, 24);
    try {
      if (clean) localStorage.setItem(DEVICE_NAME_KEY, clean);
      else localStorage.removeItem(DEVICE_NAME_KEY);
    } catch (e) {}
    return clean || defaultDeviceName();
  }

  function getRelayUrl() {
    try {
      var qp = new URLSearchParams(location.search).get("relay");
      if (qp && /^https?:\/\//i.test(qp)) return qp.replace(/\/+$/, "");
    } catch (e) {}
    try {
      var stored = localStorage.getItem(RELAY_URL_KEY);
      if (stored && /^https?:\/\//i.test(stored)) return stored.replace(/\/+$/, "");
    } catch (e) {}
    return DEFAULT_RELAY_URL.replace(/\/+$/, "");
  }

  function setRelayUrl(url) {
    var clean = String(url || "").trim().replace(/\/+$/, "");
    try {
      if (clean && /^https?:\/\//i.test(clean)) localStorage.setItem(RELAY_URL_KEY, clean);
      else localStorage.removeItem(RELAY_URL_KEY);
    } catch (e) {}
    return getRelayUrl();
  }

  // ---- Paired peers storage ----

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
    var list = loadPairedPeers().filter(function (p) {
      return p.pairId !== peer.pairId;
    });
    list.unshift(peer);
    savePairedPeers(list.slice(0, 12));
    return list;
  }

  function removePairedPeer(pairId) {
    var list = loadPairedPeers().filter(function (p) {
      return p.pairId !== pairId;
    });
    savePairedPeers(list);
    return list;
  }

  // ---- Compression helpers (gzip via CompressionStream, raw fallback) ----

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

  // ---- WebCrypto E2EE (ECDH P-256 + HKDF-SHA256 + AES-256-GCM) ----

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
      return {
        online: true,
        latencyMs: Math.max(1, Date.now() - started),
        relayVersion: Number(data.relayVersion || 1),
      };
    } catch (e) {
      return { online: false, error: e && e.name === "AbortError" ? "Timeout" : (e && e.message) || "Unreachable" };
    } finally {
      if (timer) clearTimeout(timer);
    }
  }

  // ---- Local Emscripten FS / IDBFS save access ----

  function fsReady() {
    return typeof root.FS !== "undefined" && typeof root.FS.readFile === "function";
  }

  async function syncFsFromIdb() {
    if (!fsReady() || typeof root.FS.syncfs !== "function") return;
    await new Promise(function (resolve) {
      try {
        root.FS.syncfs(true, function () {
          resolve();
        });
      } catch (e) {
        resolve();
      }
    });
  }

  async function flushFsToIdb() {
    if (!fsReady() || typeof root.FS.syncfs !== "function") return;
    await new Promise(function (resolve, reject) {
      try {
        root.FS.syncfs(false, function (err) {
          if (err) reject(err);
          else resolve();
        });
      } catch (e) {
        resolve();
      }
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
    if (!fsReady()) throw new Error("Browser filesystem is not ready yet");
    // Validate BH2000.BIN structure before touching disk
    var summary = root.Hell2kSaveParser.summarizeSave(bytes, Date.now());
    summary.sha256 = await root.Hell2kSaveParser.sha256Hex(bytes);

    root.FS.mkdirTree(SLOT_DIR);
    // Keep a safety backup of whatever was previously stored
    try {
      var prev = root.FS.readFile(SAVE_PATH);
      if (prev && prev.length >= 32) {
        root.FS.writeFile(BACKUP_PATH, prev);
      }
    } catch (e) {}

    root.FS.writeFile(SAVE_PATH, bytes);
    await flushFsToIdb();
    return summary;
  }

  async function restoreBackupSave() {
    if (!fsReady()) throw new Error("Browser filesystem is not ready yet");
    var bak = root.FS.readFile(BACKUP_PATH);
    if (!bak || bak.length < 32) throw new Error("No backup found");
    root.FS.writeFile(SAVE_PATH, bak);
    await flushFsToIdb();
    var summary = root.Hell2kSaveParser.summarizeSave(bak, Date.now());
    summary.sha256 = await root.Hell2kSaveParser.sha256Hex(bak);
    return summary;
  }

  // ---- Relay WebSocket session controller ----

  function MemoryCardSession(callbacks) {
    this.cb = callbacks || {};
    this.ws = null;
    this.role = null;
    this.link = null;
    this.code = null;
    this.mode = null; // 'host-code' | 'join-code' | 'paired'
    this.pairedPeer = null;
    this.ecdh = null;
    this.myNonce = null;
    this.peerNonce = null;
    this.peerDevice = null;
    this.pendingMaterial = null;
    this.aesKey = null;
    this.localApproved = false;
    this.localRemember = true;
    this.peerApproved = false;
    this.peerRemember = false;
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
      try {
        this.ws.close(1000, "user_closed");
      } catch (e) {}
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
    if (!this.aesKey) throw new Error("Encrypted channel not ready");
    var env = await encryptEnvelope(this.aesKey, obj);
    this.sendPeer(env);
  };

  MemoryCardSession.prototype.startCreateCode = async function (relayUrl) {
    this.mode = "host-code";
    this.emit("status", "Creating Memory Card room...");
    var res = await fetch(relayUrl + "/rooms", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ kind: "memory-card" }),
    });
    var data = await res.json();
    if (!res.ok || data.refused) {
      throw new Error(data.refused ? "Server busy/limit: " + data.refused : "Failed to create room (" + res.status + ")");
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
    if (clean.length !== 6) throw new Error("Enter a 6-character code (e.g. K7M-4QP)");
    this.mode = "join-code";
    this.code = clean;
    this.role = "guest";
    this.ecdh = await generateEcdhPair();
    this.myNonce = u8ToB64(randomBytes(16));
    this.emit("status", "Connecting to room " + formatShortCode(clean) + "...");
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
      throw new Error(data.refused ? "Server limit: " + data.refused : "Rendezvous failed (" + res.status + ")");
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
            ? "Waiting for " + self.pairedPeer.name + " to open Memory Card..."
            : "Waiting for other device to enter code " + formatShortCode(code) + "...",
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
      if (!self.closed) {
        self.emit("closed", ev.reason || "disconnected");
      }
    };

    ws.onerror = function () {
      if (!self.closed) {
        self.emit("error", "WebSocket connection failed (check relay server URL)");
      }
    };
  };

  MemoryCardSession.prototype.onFrame = async function (raw) {
    var f = JSON.parse(raw);
    if (f.r === "closed") {
      this.closed = true;
      var msgMap = {
        not_found: "Room not found or expired",
        full: "Room already has 2 devices connected",
        host_left: "Other device closed Memory Card",
        idle: "Room timed out due to inactivity",
        expired: "Room expired (5 min limit)",
        limit: "Transfer or rate limit reached",
        version: "Client/server protocol version mismatch",
      };
      this.emit("closed", msgMap[f.reason] || f.reason);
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

    if (f.r === "m") {
      await this.onPeerMessage(f.m);
    }
  };

  MemoryCardSession.prototype.beginHandshake = function () {
    if (this.mode === "paired") {
      this.emit("status", "Authenticating paired device...");
      this.sendPeer({ t: "pair_resume", nonce: this.myNonce, device: getDeviceName() });
    } else {
      this.emit("status", "Performing E2EE key exchange...");
      this.sendPeer({
        t: "pair_hello",
        pub: this.ecdh.pubB64,
        nonce: this.myNonce,
        device: getDeviceName(),
      });
    }
  };

  MemoryCardSession.prototype.onPeerMessage = async function (m) {
    if (!m || typeof m !== "object") return;

    // 1. Short-code ECDH pairing handshake
    if (m.t === "pair_hello" && this.mode !== "paired" && this.ecdh) {
      this.peerDevice = String(m.device || "Other device").slice(0, 32);
      this.peerNonce = String(m.nonce || "");
      this.pendingMaterial = await derivePairingMaterial(
        this.ecdh.privateKey,
        String(m.pub || ""),
        this.myNonce,
        this.peerNonce,
      );
      this.emit("verify", {
        peerDevice: this.peerDevice,
        sasCode: this.pendingMaterial.sasCode,
      });
      return;
    }

    // 2. Paired device symmetric auto-reconnect handshake
    if (m.t === "pair_resume" && this.mode === "paired" && this.pairedPeer) {
      this.peerDevice = String(m.device || this.pairedPeer.name).slice(0, 32);
      this.peerNonce = String(m.nonce || "");
      this.aesKey = await deriveSessionKeyFromStored(
        this.pairedPeer.keyB64,
        this.myNonce,
        this.peerNonce,
      );
      await this.sendEncrypted({ kind: "auth_ok", device: getDeviceName() });
      return;
    }

    // 3. Approval confirmation (encrypted with derived key to authenticate the SAS check!)
    if (m.t === "enc") {
      var key = this.aesKey || (this.pendingMaterial && this.pendingMaterial.aesKey);
      if (!key) throw new Error("Received encrypted message before key exchange");
      var plain = await decryptEnvelope(key, m);

      if (plain.kind === "pair_ack") {
        if (!this.pendingMaterial || plain.sas !== this.pendingMaterial.sasCode) {
          throw new Error("Verification code mismatch");
        }
        this.peerApproved = true;
        this.peerRemember = !!plain.remember;
        await this.maybeFinalizePairing();
        return;
      }

      if (plain.kind === "pair_reject") {
        this.emit("closed", "Connection rejected by other device");
        this.close();
        return;
      }

      if (plain.kind === "auth_ok" && this.mode === "paired") {
        if (!this.secureReady) {
          this.secureReady = true;
          this.emit("connected", { peerDevice: this.peerDevice, paired: true });
          await this.sendLocalMeta();
        }
        return;
      }

      if (!this.secureReady) return;
      await this.onSecureMessage(plain);
    }
  };

  MemoryCardSession.prototype.approvePairing = async function (remember) {
    if (!this.pendingMaterial) return;
    this.localApproved = true;
    this.localRemember = !!remember;
    this.aesKey = this.pendingMaterial.aesKey;
    await this.sendEncrypted({
      kind: "pair_ack",
      sas: this.pendingMaterial.sasCode,
      remember: this.localRemember,
    });
    this.emit("status", "Waiting for other device to confirm code " + this.pendingMaterial.sasCode + "...");
    await this.maybeFinalizePairing();
  };

  MemoryCardSession.prototype.rejectPairing = async function () {
    if (this.pendingMaterial) {
      try {
        var env = await encryptEnvelope(this.pendingMaterial.aesKey, { kind: "pair_reject" });
        this.sendPeer(env);
      } catch (e) {}
    }
    this.close();
    this.emit("closed", "Pairing cancelled");
  };

  MemoryCardSession.prototype.maybeFinalizePairing = async function () {
    if (!this.localApproved || !this.peerApproved || this.secureReady) return;
    this.secureReady = true;
    var paired = false;
    if (this.localRemember && this.peerRemember && this.pendingMaterial) {
      upsertPairedPeer({
        pairId: this.pendingMaterial.pairId,
        name: this.peerDevice || "Paired device",
        keyB64: this.pendingMaterial.rawAesB64,
        pairedAt: new Date().toISOString(),
      });
      paired = true;
    }
    this.emit("connected", { peerDevice: this.peerDevice, paired: paired });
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
    if (!local) throw new Error("No local BH2000.BIN save to send");
    this.emit("status", "Preparing encrypted save...");
    var peerGzip = !this.remoteMeta || this.remoteMeta.supportsGzip !== false;
    var packed = peerGzip ? await compressSave(local.bytes) : { encoding: "raw", data: local.bytes };
    var dataB64 = u8ToB64(packed.data);
    // If single frame stays well under the 160 KB relay cap, send in one shot; otherwise chunk cleanly.
    var CHUNK_CHARS = 90000;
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
    this.emit("status", "Sent encrypted save (" + Math.round(packed.data.length / 1024) + " KB) — waiting for confirmation...");
  };

  MemoryCardSession.prototype.requestSaveFromPeer = async function () {
    this.emit("status", "Requesting save from " + (this.peerDevice || "other device") + "...");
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
      if (!this._chunks || msg.index === 0) {
        this._chunks = new Array(msg.total);
      }
      this._chunks[msg.index] = msg.dataB64;
      var complete = true;
      for (var i = 0; i < msg.total; i++) {
        if (typeof this._chunks[i] !== "string") {
          complete = false;
          break;
        }
      }
      if (complete) {
        var joined = this._chunks.join("");
        this._chunks = null;
        await this.handleIncomingPackedSave(joined, msg.encoding, msg.sha256);
      }
      return;
    }

    if (msg.kind === "save_ack") {
      if (this.role === "host") {
        this.sendRelay({ r: "note", kind: "mc_transfer" });
      }
      this.emit("transferComplete", { direction: "sent", sha256: msg.sha256 });
      await this.sendLocalMeta();
    }
  };

  MemoryCardSession.prototype.handleIncomingPackedSave = async function (dataB64, encoding, expectedSha) {
    this.emit("status", "Receiving and verifying save...");
    var packed = b64ToU8(dataB64);
    var raw = await decompressSave(packed, encoding);
    var actualSha = await root.Hell2kSaveParser.sha256Hex(raw);
    if (expectedSha && actualSha !== expectedSha) {
      throw new Error("Save integrity check failed (SHA-256 mismatch)");
    }
    var summary = await writeLocalSave(raw);
    await this.sendEncrypted({ kind: "save_ack", ok: true, sha256: summary.sha256 });
    if (this.role === "host") {
      this.sendRelay({ r: "note", kind: "mc_transfer" });
    }
    this.emit("transferComplete", { direction: "received", summary: summary });
    await this.sendLocalMeta();
  };

  // ---- UI Controller ----

  function formatDate(summary) {
    if (!summary) return "—";
    if (summary.updatedAt) {
      try {
        return new Date(summary.updatedAt).toLocaleString(undefined, {
          dateStyle: "medium",
          timeStyle: "short",
        });
      } catch (e) {}
    }
    return summary.latestGameDate || "Unknown date";
  }

  function formatPlayTime(val) {
    var n = Number(val) || 0;
    if (!n) return "—";
    // play_time is stored in seconds or frames depending on build; show human readable if > 60
    var mins = Math.floor(n / 60);
    var hrs = Math.floor(mins / 60);
    if (hrs > 0) return hrs + "h " + (mins % 60) + "m";
    return mins + "m";
  }

  function esc(s) {
    return String(s == null ? "" : s).replace(/[&<>"]/g, function (c) {
      return { "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" }[c];
    });
  }

  function renderSaveCard(title, subtitle, summary) {
    if (!summary) {
      return (
        '<div class="mc-card mc-empty">' +
        '<div class="mc-card-head"><b>' + esc(title) + "</b><span>" + esc(subtitle) + "</span></div>" +
        '<div class="mc-none">No save data on this device</div>' +
        "</div>"
      );
    }
    return (
      '<div class="mc-card">' +
      '<div class="mc-card-head"><b>' + esc(title) + "</b><span>" + esc(subtitle) + "</span></div>" +
      '<div class="mc-player">' + esc(summary.playerName) + "</div>" +
      '<div class="mc-date">Saved: ' + esc(formatDate(summary)) +
      (summary.latestGameDate ? " · In-game " + esc(summary.latestGameDate) : "") +
      "</div>" +
      '<div class="mc-stats">' +
      '<div><span>Money</span><b>\u00A5 ' + (summary.money || 0).toLocaleString("en") + "</b></div>" +
      '<div><span>Jobs</span><b>' + summary.jobsUnlocked + " / " + (summary.jobsTotal || 40) + "</b></div>" +
      '<div><span>Trinkets</span><b>' + summary.trinketsOwnedUnique + " / " + (summary.trinketsTotal || 255) + "</b></div>" +
      '<div><span>Tools</span><b>' + summary.toolsUnlocked + " / " + (summary.toolsTotal || 10) + "</b></div>" +
      "</div>" +
      '<div class="mc-hash">SHA-256: ' + esc((summary.sha256 || "").slice(0, 12)) + " · " + formatPlayTime(summary.playTime) + "</div>" +
      "</div>"
    );
  }

  function initMemoryCardUi() {
    var modal = document.getElementById("mc-modal");
    if (!modal) return;

    var openBtn = document.getElementById("memory-card-btn");
    var closeBtn = document.getElementById("mc-close");
    var healthBadge = document.getElementById("mc-health");
    var healthRetryBtn = document.getElementById("mc-health-retry");
    var localSlot = document.getElementById("mc-local-card");
    var remoteSlot = document.getElementById("mc-remote-card");
    var statusEl = document.getElementById("mc-status");
    var codeBox = document.getElementById("mc-code-box");
    var verifyBox = document.getElementById("mc-verify-box");
    var syncActions = document.getElementById("mc-sync-actions");
    var peersBox = document.getElementById("mc-peers");
    var backupBar = document.getElementById("mc-backup-bar");
    var createBtn = document.getElementById("mc-create-btn");
    var joinForm = document.getElementById("mc-join-form");
    var joinInput = document.getElementById("mc-join-input");
    var joinSubmitBtn = joinForm ? joinForm.querySelector('button[type="submit"]') : null;
    var disconnectBtn = document.getElementById("mc-disconnect-btn");
    var sendBtn = document.getElementById("mc-send-btn");
    var recvBtn = document.getElementById("mc-recv-btn");
    var relayInput = document.getElementById("mc-relay-input");
    var deviceInput = document.getElementById("mc-device-input");
    var settingsSaveBtn = document.getElementById("mc-settings-save");

    var session = null;
    var localData = null;
    var remoteMeta = null;
    var relayOnline = false;

    function setStatus(text, tone) {
      statusEl.textContent = text || "";
      statusEl.className = "mc-status" + (tone ? " " + tone : "");
    }

    function applyOnlineState() {
      createBtn.disabled = !relayOnline;
      joinInput.disabled = !relayOnline;
      if (joinSubmitBtn) joinSubmitBtn.disabled = !relayOnline;
      peersBox.querySelectorAll("[data-connect-pair]").forEach(function (btn) {
        btn.disabled = !relayOnline;
      });
    }

    async function refreshHealth() {
      relayOnline = false;
      applyOnlineState();
      if (healthBadge) {
        healthBadge.textContent = "\u25CB Checking\u2026";
        healthBadge.className = "mc-health";
      }
      var res = await checkRelayHealth(getRelayUrl());
      relayOnline = !!res.online;
      if (healthBadge) {
        if (relayOnline) {
          healthBadge.textContent = "\u25CF Sync Online (" + res.latencyMs + " ms)";
          healthBadge.className = "mc-health ok";
        } else {
          healthBadge.textContent = "\u25CF Sync Offline";
          healthBadge.className = "mc-health err";
        }
      }
      applyOnlineState();
      if (!relayOnline && !session) {
        setStatus("Sync relay is offline (" + (res.error || "unreachable") + "). Worker sync actions are disabled.", "err");
      } else if (relayOnline && !session) {
        setStatus("Ready — saves transfer peer-to-peer with E2EE (nothing stored on server).", "ok");
      }
    }

    async function refreshLocal() {
      await syncFsFromIdb();
      localData = await readLocalSave();
      localSlot.innerHTML = renderSaveCard(
        "This Device",
        getDeviceName(),
        localData ? localData.summary : null,
      );
      var bak = await readBackupInfo();
      if (bak) {
        backupBar.hidden = false;
        backupBar.innerHTML =
          '<span>Safety backup available: <b>' + esc(bak.summary.playerName) +
          "</b> (\u00A5" + (bak.summary.money || 0).toLocaleString("en") +
          ", " + bak.summary.jobsUnlocked + " jobs)</span> " +
          '<button id="mc-restore-bak" type="button">Restore backup</button>';
        var btn = document.getElementById("mc-restore-bak");
        if (btn) {
          btn.addEventListener("click", async function () {
            if (!window.confirm("Restore previous local save backup?")) return;
            try {
              await restoreBackupSave();
              await refreshLocal();
              if (session && session.secureReady) await session.sendLocalMeta();
              setStatus("Previous backup restored!", "ok");
            } catch (e) {
              setStatus("Backup restore failed: " + e.message, "err");
            }
          });
        }
      } else {
        backupBar.hidden = true;
      }
      updateSyncButtons();
    }

    function updateSyncButtons() {
      var connected = !!(session && session.secureReady && remoteMeta);
      syncActions.hidden = !connected;
      disconnectBtn.hidden = !session;
      if (!connected) return;

      var localSum = localData ? localData.summary : null;
      var remoteSum = remoteMeta.hasSave ? remoteMeta.summary : null;
      var same = !!(localSum && remoteSum && localSum.sha256 && localSum.sha256 === remoteSum.sha256);

      sendBtn.disabled = !localSum || same;
      recvBtn.disabled = !remoteSum || same;
      if (same) {
        setStatus("Both Memory Cards are already identical (in sync).", "ok");
      }
    }

    function renderPeers() {
      var peers = loadPairedPeers();
      if (!peers.length) {
        peersBox.innerHTML = '<div class="mc-muted">No paired devices yet. Pair once with a 6-character code to reconnect with 1 tap later.</div>';
        return;
      }
      peersBox.innerHTML = peers
        .map(function (p) {
          return (
            '<div class="mc-peer-row">' +
            '<span><b>' + esc(p.name) + '</b> <small class="mc-muted">paired</small></span>' +
            '<span class="mc-peer-btns">' +
            '<button type="button" data-connect-pair="' + esc(p.pairId) + '">Connect</button>' +
            '<button type="button" data-forget-pair="' + esc(p.pairId) + '" title="Forget paired device">×</button>' +
            "</span></div>"
          );
        })
        .join("");
      peersBox.querySelectorAll("[data-connect-pair]").forEach(function (btn) {
        btn.addEventListener("click", function () {
          var id = btn.getAttribute("data-connect-pair");
          var peer = loadPairedPeers().find(function (p) {
            return p.pairId === id;
          });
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

    function resetSessionUi() {
      if (session) {
        session.close();
        session = null;
      }
      remoteMeta = null;
      codeBox.hidden = true;
      verifyBox.hidden = true;
      syncActions.hidden = true;
      disconnectBtn.hidden = true;
      remoteSlot.innerHTML =
        '<div class="mc-card mc-empty"><div class="mc-card-head"><b>Remote Device</b><span>Not connected</span></div>' +
        '<div class="mc-none">Create a code, enter a code, or tap a paired device to compare saves side-by-side.</div></div>';
    }

    function startSession(mode, arg) {
      if (!relayOnline) {
        setStatus("Sync relay is offline — click Retry to check connection.", "err");
        return;
      }
      resetSessionUi();
      var relay = getRelayUrl();
      session = new MemoryCardSession({
        status: function (msg) {
          setStatus(msg);
        },
        code: function (formatted) {
          codeBox.hidden = false;
          codeBox.innerHTML =
            '<div class="mc-code-label">Enter this code on your other device:</div>' +
            '<div class="mc-code-val">' + esc(formatted) + "</div>" +
            '<div class="mc-muted">Expires in 5 minutes · Zero server storage · End-to-end encrypted</div>';
        },
        verify: function (info) {
          codeBox.hidden = true;
          verifyBox.hidden = false;
          verifyBox.innerHTML =
            '<div class="mc-verify-title">Confirm connection with <b>' + esc(info.peerDevice) + "</b></div>" +
            '<div class="mc-sas">' + esc(info.sasCode) + "</div>" +
            '<div class="mc-muted">Check that this 4-digit code matches on both screens.</div>' +
            '<div class="mc-verify-actions">' +
            '<button id="mc-accept-pair" type="button" class="primary">Accept &amp; Pair</button>' +
            '<button id="mc-accept-once" type="button">One-time only</button>' +
            '<button id="mc-reject" type="button">Reject</button>' +
            "</div>";
          document.getElementById("mc-accept-pair").addEventListener("click", function () {
            verifyBox.hidden = true;
            session.approvePairing(true);
          });
          document.getElementById("mc-accept-once").addEventListener("click", function () {
            verifyBox.hidden = true;
            session.approvePairing(false);
          });
          document.getElementById("mc-reject").addEventListener("click", function () {
            verifyBox.hidden = true;
            session.rejectPairing();
          });
        },
        connected: function (info) {
          codeBox.hidden = true;
          verifyBox.hidden = true;
          renderPeers();
          setStatus(
            "Encrypted E2EE link open with " + info.peerDevice + (info.paired ? " (paired!)" : ""),
            "ok",
          );
        },
        remoteMeta: function (meta) {
          remoteMeta = meta;
          remoteSlot.innerHTML = renderSaveCard(
            "Remote Device",
            meta.device || "Peer",
            meta.hasSave ? meta.summary : null,
          );
          updateSyncButtons();
        },
        transferComplete: async function (info) {
          await refreshLocal();
          if (info.direction === "received") {
            setStatus(
              "Save received and written to Memory Card! Reload or load from the game title screen to play it.",
              "ok",
            );
          } else {
            setStatus("Save sent and verified by remote device!", "ok");
          }
        },
        peerGone: function () {
          remoteMeta = null;
          remoteSlot.innerHTML =
            '<div class="mc-card mc-empty"><div class="mc-card-head"><b>Remote Device</b><span>Disconnected</span></div>' +
            '<div class="mc-none">The other device closed Memory Card.</div></div>';
          updateSyncButtons();
          setStatus("Other device disconnected.");
        },
        closed: function (reason) {
          session = null;
          codeBox.hidden = true;
          verifyBox.hidden = true;
          syncActions.hidden = true;
          disconnectBtn.hidden = true;
          setStatus("Session ended: " + reason);
        },
        error: function (msg) {
          setStatus("Error: " + msg, "err");
        },
      });
      disconnectBtn.hidden = false;

      var promise =
        mode === "create"
          ? session.startCreateCode(relay)
          : mode === "join"
            ? session.startJoinCode(relay, arg)
            : session.startPairedReconnect(relay, arg);

      promise.catch(function (err) {
        setStatus("Error: " + (err.message || err), "err");
        resetSessionUi();
      });
    }

    function openModal() {
      modal.hidden = false;
      root.hell2kMemoryCardOpen = true;
      relayInput.value = getRelayUrl();
      deviceInput.value = getDeviceName();
      renderPeers();
      refreshLocal();
      refreshHealth();
    }

    function closeModal() {
      resetSessionUi();
      modal.hidden = true;
      root.hell2kMemoryCardOpen = false;
    }

    if (openBtn) openBtn.addEventListener("click", openModal);
    if (closeBtn) closeBtn.addEventListener("click", closeModal);
    if (healthRetryBtn) healthRetryBtn.addEventListener("click", function () { refreshHealth(); });
    modal.addEventListener("click", function (e) {
      if (e.target === modal) closeModal();
    });

    createBtn.addEventListener("click", function () {
      startSession("create");
    });

    joinForm.addEventListener("submit", function (e) {
      e.preventDefault();
      var code = joinInput.value.trim();
      if (!code) return;
      startSession("join", code);
    });

    disconnectBtn.addEventListener("click", function () {
      resetSessionUi();
      setStatus("Disconnected.");
    });

    sendBtn.addEventListener("click", async function () {
      if (!session || !localData) return;
      if (remoteMeta && remoteMeta.hasSave) {
        var r = remoteMeta.summary;
        var ok = window.confirm(
          "Overwrite remote save (" +
            r.playerName +
            ", \u00A5" +
            (r.money || 0).toLocaleString("en") +
            ", " +
            r.jobsUnlocked +
            " jobs, " +
            r.trinketsOwnedUnique +
            " trinkets) with your local save?",
        );
        if (!ok) return;
      }
      try {
        await session.sendSaveToPeer();
      } catch (e) {
        setStatus("Send failed: " + e.message, "err");
      }
    });

    recvBtn.addEventListener("click", async function () {
      if (!session || !remoteMeta || !remoteMeta.hasSave) return;
      if (localData) {
        var l = localData.summary;
        var ok = window.confirm(
          "Overwrite YOUR local save (" +
            l.playerName +
            ", \u00A5" +
            (l.money || 0).toLocaleString("en") +
            ", " +
            l.jobsUnlocked +
            " jobs, " +
            l.trinketsOwnedUnique +
            " trinkets)? A local safety backup will be kept.",
        );
        if (!ok) return;
      }
      try {
        await session.requestSaveFromPeer();
      } catch (e) {
        setStatus("Receive failed: " + e.message, "err");
      }
    });

    settingsSaveBtn.addEventListener("click", function () {
      setRelayUrl(relayInput.value);
      setDeviceName(deviceInput.value);
      refreshLocal();
      refreshHealth();
    });

    // Expose opener so ISO picker (mobile first screen!) can also open Memory Card immediately.
    root.hell2kOpenMemoryCard = openModal;
  }

  root.Hell2kMemoryCard = {
    MemoryCardSession: MemoryCardSession,
    checkRelayHealth: checkRelayHealth,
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
    if (document.readyState === "loading") {
      document.addEventListener("DOMContentLoaded", initMemoryCardUi);
    } else {
      initMemoryCardUi();
    }
  }
  if (typeof module !== "undefined" && module.exports) {
    module.exports = root.Hell2kMemoryCard;
  }
})(typeof globalThis !== "undefined" ? globalThis : window);
