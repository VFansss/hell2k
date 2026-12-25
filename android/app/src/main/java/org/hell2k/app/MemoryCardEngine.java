// SPDX-License-Identifier: MIT
// Cross-platform E2EE Memory Card Sync engine for Android.
// 100% wire-compatible with web/scripts/memory_card.js and Windows C++ memory_card_sync.cpp.
package org.hell2k.app;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Build;
import android.util.Base64;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.math.BigInteger;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.security.AlgorithmParameters;
import java.security.KeyFactory;
import java.security.KeyPair;
import java.security.KeyPairGenerator;
import java.security.MessageDigest;
import java.security.PrivateKey;
import java.security.PublicKey;
import java.security.SecureRandom;
import java.security.interfaces.ECPublicKey;
import java.security.spec.ECGenParameterSpec;
import java.security.spec.ECParameterSpec;
import java.security.spec.ECPoint;
import java.security.spec.ECPublicKeySpec;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Date;
import java.util.List;
import java.util.Locale;
import java.util.TimeZone;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicLong;
import java.util.zip.GZIPInputStream;
import java.util.zip.GZIPOutputStream;

import javax.crypto.Cipher;
import javax.crypto.KeyAgreement;
import javax.crypto.Mac;
import javax.crypto.spec.GCMParameterSpec;
import javax.crypto.spec.SecretKeySpec;

public final class MemoryCardEngine {
    public static final String DEFAULT_RELAY_URL = "https://relay-save-now.sss-net.workers.dev/v1/games/hell2k";
    private static final String PREF_RELAY_URL = "mc_relay_url";
    private static final String PREF_DEVICE_NAME = "mc_device_name";
    private static final String PREF_PEERS_JSON = "mc_paired_peers_v1";

    public static final class PairedPeer {
        public String pairId;
        public String name;
        public String keyB64;
        public String pairedAt;
    }

    public static final class HealthResult {
        public boolean online;
        public int latencyMs;
        public String error;
    }

    public interface Callback {
        void onStatus(String message, boolean isOk, boolean isError);
        void onError(String message);
        void onCode(String formattedCode);
        void onVerifySas(String peerDevice, String sasCode);
        void onConnected(String peerDevice, boolean newlyPaired);
        void onRemoteMeta(String peerDevice, SaveSummary summary);
        void onTransferComplete(boolean received);
        void onDisconnected(String reason);
    }

    private final Context ctx;
    private final File saveFile;
    private final File backupFile;
    private final Callback cb;
    private final ExecutorService bg = Executors.newCachedThreadPool();
    private final SecureRandom rng = new SecureRandom();
    private final AtomicLong sessionGen = new AtomicLong(0);

    private volatile WssClient ws;
    private String role;
    private String link;
    private String mode; // host-code | join-code | paired
    private KeyPair ecdhPair;
    private String myNonce;
    private String peerDevice;
    private byte[] aesKey;
    private byte[] pendingRawKey;
    private String pendingPairId;
    private String pendingSas;
    private PairedPeer activePairedPeer;
    private boolean localApproved;
    private boolean localRemember;
    private boolean peerApproved;
    private boolean peerRemember;
    private boolean secureReady;
    private boolean remoteSupportsGzip = true;
    private String[] chunkBuf;

    public MemoryCardEngine(Context ctx, File ms0Dir, Callback cb) {
        this.ctx = ctx.getApplicationContext();
        File slot = new File(ms0Dir, "PSP/SAVEDATA/ULUS10172DATA00");
        this.saveFile = new File(slot, "BH2000.BIN");
        this.backupFile = new File(slot, "BH2000.BIN.bak");
        this.cb = cb;
    }

    public void shutdown() {
        disconnect();
        bg.shutdownNow();
    }

    public String getRelayUrl() {
        SharedPreferences p = ctx.getSharedPreferences(LauncherActivity.PREFS_NAME, Context.MODE_PRIVATE);
        String u = p.getString(PREF_RELAY_URL, DEFAULT_RELAY_URL);
        if (u == null || !u.startsWith("http")) u = DEFAULT_RELAY_URL;
        return u.replaceAll("/+$", "");
    }

    public void setRelayUrl(String url) {
        String clean = url == null ? "" : url.trim().replaceAll("/+$", "");
        SharedPreferences p = ctx.getSharedPreferences(LauncherActivity.PREFS_NAME, Context.MODE_PRIVATE);
        if (clean.startsWith("http://") || clean.startsWith("https://")) {
            p.edit().putString(PREF_RELAY_URL, clean).apply();
        } else {
            p.edit().remove(PREF_RELAY_URL).apply();
        }
    }

    public String getDeviceName() {
        SharedPreferences p = ctx.getSharedPreferences(LauncherActivity.PREFS_NAME, Context.MODE_PRIVATE);
        String n = p.getString(PREF_DEVICE_NAME, "");
        if (n != null && !n.trim().isEmpty()) return n.trim();
        String model = Build.MODEL != null && !Build.MODEL.isEmpty() ? Build.MODEL : "Android";
        return model.length() > 24 ? model.substring(0, 24) : model;
    }

    public void setDeviceName(String name) {
        String clean = name == null ? "" : name.trim();
        if (clean.length() > 24) clean = clean.substring(0, 24);
        SharedPreferences p = ctx.getSharedPreferences(LauncherActivity.PREFS_NAME, Context.MODE_PRIVATE);
        p.edit().putString(PREF_DEVICE_NAME, clean).apply();
    }

    public List<PairedPeer> loadPeers() {
        List<PairedPeer> out = new ArrayList<>();
        try {
            SharedPreferences p = ctx.getSharedPreferences(LauncherActivity.PREFS_NAME, Context.MODE_PRIVATE);
            JSONArray arr = new JSONArray(p.getString(PREF_PEERS_JSON, "[]"));
            for (int i = 0; i < arr.length(); i++) {
                JSONObject o = arr.getJSONObject(i);
                PairedPeer peer = new PairedPeer();
                peer.pairId = o.optString("pairId", "");
                peer.name = o.optString("name", "Paired Device");
                peer.keyB64 = o.optString("keyB64", "");
                peer.pairedAt = o.optString("pairedAt", "");
                if (peer.pairId.length() == 32 && !peer.keyB64.isEmpty()) out.add(peer);
            }
        } catch (Exception ignored) {
        }
        return out;
    }

    private void savePeers(List<PairedPeer> peers) {
        try {
            JSONArray arr = new JSONArray();
            for (int i = 0; i < Math.min(peers.size(), 12); i++) {
                PairedPeer p = peers.get(i);
                JSONObject o = new JSONObject();
                o.put("pairId", p.pairId);
                o.put("name", p.name);
                o.put("keyB64", p.keyB64);
                o.put("pairedAt", p.pairedAt);
                arr.put(o);
            }
            ctx.getSharedPreferences(LauncherActivity.PREFS_NAME, Context.MODE_PRIVATE)
                    .edit().putString(PREF_PEERS_JSON, arr.toString()).apply();
        } catch (Exception ignored) {
        }
    }

    public void forgetPeer(String pairId) {
        List<PairedPeer> list = loadPeers();
        list.removeIf(p -> p.pairId.equals(pairId));
        savePeers(list);
    }

    public SaveSummary readLocalSummary() {
        return SaveSummary.loadFile(saveFile);
    }

    public SaveSummary readBackupSummary() {
        return SaveSummary.loadFile(backupFile);
    }

    public boolean restoreBackup() {
        try {
            if (!backupFile.isFile()) return false;
            byte[] data = readFileBytes(backupFile);
            if (SaveSummary.parse(data, 0) == null) return false;
            writeFileBytes(saveFile, data);
            return true;
        } catch (Exception e) {
            return false;
        }
    }

    public void checkHealth(java.util.function.Consumer<HealthResult> onResult) {
        bg.execute(() -> {
            HealthResult res = new HealthResult();
            long t0 = System.currentTimeMillis();
            HttpURLConnection conn = null;
            try {
                conn = (HttpURLConnection) new URL(getRelayUrl() + "/health").openConnection();
                conn.setRequestMethod("GET");
                conn.setConnectTimeout(4000);
                conn.setReadTimeout(4000);
                conn.setUseCaches(false);
                int code = conn.getResponseCode();
                if (code == 200) {
                    String body = readStream(conn.getInputStream());
                    JSONObject obj = new JSONObject(body);
                    if (obj.optBoolean("ok", false)) {
                        res.online = true;
                        res.latencyMs = (int) Math.max(1, System.currentTimeMillis() - t0);
                    } else {
                        res.error = "Invalid health payload";
                    }
                } else {
                    res.error = "HTTP " + code;
                }
            } catch (Exception e) {
                res.error = e.getMessage() != null ? e.getMessage() : "Unreachable";
            } finally {
                if (conn != null) conn.disconnect();
            }
            onResult.accept(res);
        });
    }

    public void startCreateCode() {
        disconnect();
        final long myGen = sessionGen.incrementAndGet();
        mode = "host-code";
        resetSessionFlags();
        cb.onStatus("Creating 6-character code...", false, false);
        bg.execute(() -> {
            try {
                JSONObject resp = httpPostJson(getRelayUrl() + "/rooms", "{\"kind\":\"memory-card\"}");
                if (sessionGen.get() != myGen) return;
                if (resp.has("refused")) throw new Exception("Server limit: " + resp.optString("refused"));
                String code = resp.getString("code");
                String hostKey = resp.getString("hostKey");
                ecdhPair = generateEcdhP256();
                myNonce = randomB64(16);
                role = "host";
                if (sessionGen.get() != myGen) return;
                cb.onCode(formatShortCode(code));
                openSocket(code, hostKey, myGen);
            } catch (Exception e) {
                if (sessionGen.get() != myGen) return;
                String msg = e.getMessage() != null ? e.getMessage() : "Could not create room";
                cb.onError(msg);
                cb.onDisconnected("failed");
            }
        });
    }

    public void startJoinCode(String rawCode) {
        String clean = rawCode == null ? "" : rawCode.toUpperCase(Locale.US).replaceAll("[^A-Z0-9]", "");
        if (clean.length() != 6) {
            cb.onError("Enter a 6-character code (e.g. K7M-4QP)");
            return;
        }
        disconnect();
        final long myGen = sessionGen.incrementAndGet();
        mode = "join-code";
        resetSessionFlags();
        cb.onStatus("Joining room " + formatShortCode(clean) + "...", false, false);
        bg.execute(() -> {
            try {
                ecdhPair = generateEcdhP256();
                myNonce = randomB64(16);
                role = "guest";
                if (sessionGen.get() != myGen) return;
                openSocket(clean, null, myGen);
            } catch (Exception e) {
                if (sessionGen.get() != myGen) return;
                String msg = e.getMessage() != null ? e.getMessage() : "Failed to join room";
                cb.onError(msg);
                cb.onDisconnected("failed");
            }
        });
    }

    public void startPairedConnect(PairedPeer peer) {
        disconnect();
        final long myGen = sessionGen.incrementAndGet();
        mode = "paired";
        activePairedPeer = peer;
        resetSessionFlags();
        cb.onStatus("Waiting for " + peer.name + "...", false, false);
        bg.execute(() -> {
            try {
                JSONObject body = new JSONObject();
                body.put("kind", "memory-card");
                body.put("pairId", peer.pairId);
                JSONObject resp = httpPostJson(getRelayUrl() + "/rooms", body.toString());
                if (sessionGen.get() != myGen) return;
                if (resp.has("refused")) throw new Exception("Server limit: " + resp.optString("refused"));
                String code = resp.getString("code");
                role = resp.optString("role", "guest");
                String hostKey = resp.optString("hostKey", "");
                myNonce = randomB64(16);
                if (sessionGen.get() != myGen) return;
                openSocket(code, hostKey.isEmpty() ? null : hostKey, myGen);
            } catch (Exception e) {
                if (sessionGen.get() != myGen) return;
                String msg = e.getMessage() != null ? e.getMessage() : "Rendezvous failed";
                cb.onError(msg);
                cb.onDisconnected("failed");
            }
        });
    }

    public void approvePairing(boolean remember) {
        bg.execute(() -> {
            try {
                localApproved = true;
                localRemember = remember;
                aesKey = pendingRawKey;
                JSONObject msg = new JSONObject();
                msg.put("kind", "pair_ack");
                msg.put("sas", pendingSas);
                msg.put("remember", remember);
                sendEncrypted(msg);
                cb.onStatus("Waiting for other device to confirm " + pendingSas + "...", false, false);
                maybeFinalizePairing();
            } catch (Exception e) {
                cb.onError("Approval failed: " + e.getMessage());
            }
        });
    }

    public void rejectPairing() {
        bg.execute(() -> {
            try {
                if (pendingRawKey != null) {
                    aesKey = pendingRawKey;
                    JSONObject msg = new JSONObject();
                    msg.put("kind", "pair_reject");
                    sendEncrypted(msg);
                }
            } catch (Exception ignored) {
            }
            disconnect();
            cb.onDisconnected("Pairing rejected");
        });
    }

    public void sendSave() {
        bg.execute(() -> {
            try {
                if (!saveFile.isFile()) throw new Exception("No local BH2000.BIN save");
                byte[] raw = readFileBytes(saveFile);
                String sha = SaveSummary.sha256Hex(raw);
                cb.onStatus("Encrypting and sending save...", false, false);
                String encoding;
                byte[] payload;
                if (remoteSupportsGzip) {
                    byte[] gz = gzipCompress(raw);
                    if (gz.length < raw.length) {
                        encoding = "gzip";
                        payload = gz;
                    } else {
                        encoding = "raw";
                        payload = raw;
                    }
                } else {
                    encoding = "raw";
                    payload = raw;
                }
                String b64 = Base64.encodeToString(payload, Base64.NO_WRAP);
                int chunkChars = 44000;
                if (b64.length() <= chunkChars) {
                    JSONObject msg = new JSONObject();
                    msg.put("kind", "save_data");
                    msg.put("encoding", encoding);
                    msg.put("sha256", sha);
                    msg.put("size", raw.length);
                    msg.put("dataB64", b64);
                    sendEncrypted(msg);
                } else {
                    int total = (b64.length() + chunkChars - 1) / chunkChars;
                    for (int i = 0; i < total; i++) {
                        int end = Math.min(b64.length(), (i + 1) * chunkChars);
                        JSONObject msg = new JSONObject();
                        msg.put("kind", "save_chunk");
                        msg.put("index", i);
                        msg.put("total", total);
                        msg.put("encoding", encoding);
                        msg.put("sha256", sha);
                        msg.put("dataB64", b64.substring(i * chunkChars, end));
                        sendEncrypted(msg);
                    }
                }
                cb.onStatus("Sent encrypted save (" + Math.max(1, payload.length / 1024) + " KB)...", false, false);
            } catch (Exception e) {
                cb.onError("Send failed: " + e.getMessage());
            }
        });
    }

    public void requestSave() {
        bg.execute(() -> {
            try {
                cb.onStatus("Requesting save from " + (peerDevice != null ? peerDevice : "peer") + "...", false, false);
                JSONObject msg = new JSONObject();
                msg.put("kind", "request_save");
                sendEncrypted(msg);
            } catch (Exception e) {
                cb.onError("Request failed: " + e.getMessage());
            }
        });
    }

    public void disconnect() {
        sessionGen.incrementAndGet();
        WssClient cur = ws;
        ws = null;
        if (cur != null) cur.close();
        secureReady = false;
    }

    private void resetSessionFlags() {
        link = null;
        aesKey = null;
        pendingRawKey = null;
        pendingPairId = null;
        pendingSas = null;
        localApproved = false;
        peerApproved = false;
        secureReady = false;
        remoteSupportsGzip = true;
        chunkBuf = null;
    }

    private void openSocket(String code, String hostKey, long myGen) {
        if (sessionGen.get() != myGen) return;
        String wsBase = getRelayUrl().replaceFirst("^http", "ws");
        String url = wsBase + "/rooms/" + code + "?v=1" + (hostKey != null ? ("&key=" + hostKey) : "");
        final WssClient[] holder = new WssClient[1];
        WssClient client = new WssClient(url, new WssClient.Listener() {
            @Override
            public void onOpen() {
                if (sessionGen.get() != myGen || ws != holder[0]) return;
                if ("host".equals(role)) {
                    cb.onStatus("paired".equals(mode)
                            ? "Waiting for " + activePairedPeer.name + " to open Memory Card..."
                            : "Waiting for other device to enter code " + formatShortCode(code) + "...", false, false);
                }
            }

            @Override
            public void onMessage(String text) {
                if (sessionGen.get() != myGen || ws != holder[0]) return;
                try {
                    handleRelayFrame(new JSONObject(text));
                } catch (Exception e) {
                    if (sessionGen.get() != myGen) return;
                    cb.onError("Protocol error: " + e.getMessage());
                    disconnect();
                    cb.onDisconnected("error");
                }
            }

            @Override
            public void onClose(String reason) {
                if (sessionGen.get() != myGen || ws != holder[0]) return;
                ws = null;
                secureReady = false;
                if (reason != null && !reason.isEmpty() && !"closed".equals(reason) && !"host_left".equals(reason)) {
                    cb.onError("Session ended: " + reason);
                }
                cb.onDisconnected(reason);
            }

            @Override
            public void onError(String error) {
                if (sessionGen.get() != myGen || ws != holder[0]) return;
                ws = null;
                secureReady = false;
                cb.onError("Connection error: " + error);
                cb.onDisconnected(error);
            }
        });
        holder[0] = client;
        ws = client;
        client.connectAsync();
    }

    private void handleRelayFrame(JSONObject f) throws Exception {
        String r = f.optString("r", "");
        if ("closed".equals(r)) {
            String reason = f.optString("reason", "closed");
            disconnect();
            if (!"host_left".equals(reason) && !"closed".equals(reason)) {
                cb.onError("Session ended: " + reason);
            }
            cb.onDisconnected(reason);
            return;
        }
        if ("hello".equals(r)) {
            role = f.optString("role", "guest");
            if ("guest".equals(role)) {
                link = f.optString("link", null);
                beginHandshake();
            }
            return;
        }
        if ("join".equals(r)) {
            link = f.optString("link", null);
            beginHandshake();
            return;
        }
        if ("gone".equals(r)) {
            link = null;
            secureReady = false;
            cb.onStatus("Other device disconnected.", false, false);
            cb.onRemoteMeta("Disconnected", null);
            return;
        }
        if ("m".equals(r)) {
            JSONObject m = f.optJSONObject("m");
            if (m != null) handlePeerMessage(m);
        }
    }

    private void beginHandshake() throws Exception {
        if ("paired".equals(mode)) {
            cb.onStatus("Authenticating paired device...", false, false);
            JSONObject m = new JSONObject();
            m.put("t", "pair_resume");
            m.put("nonce", myNonce);
            m.put("device", getDeviceName());
            sendPeer(m);
        } else {
            cb.onStatus("Performing E2EE key exchange...", false, false);
            JSONObject m = new JSONObject();
            m.put("t", "pair_hello");
            m.put("pub", encodeSec1Uncompressed((ECPublicKey) ecdhPair.getPublic()));
            m.put("nonce", myNonce);
            m.put("device", getDeviceName());
            sendPeer(m);
        }
    }

    private void handlePeerMessage(JSONObject m) throws Exception {
        String t = m.optString("t", "");
        if ("pair_hello".equals(t) && !"paired".equals(mode)) {
            peerDevice = m.optString("device", "Other device");
            String peerNonce = m.optString("nonce", "");
            byte[] shared = deriveEcdhShared(ecdhPair.getPrivate(), m.optString("pub", ""));
            byte[] salt = nonceSalt(myNonce, peerNonce);
            pendingRawKey = hkdfSha256(shared, salt, "hell2k-mc-enc-v1", 32);
            byte[] pairIdBytes = hkdfSha256(shared, salt, "hell2k-mc-room-v1", 16);
            byte[] sasBytes = hkdfSha256(shared, salt, "hell2k-mc-sas-v1", 4);
            long sasVal = (((sasBytes[0] & 0xFFL) << 24) | ((sasBytes[1] & 0xFFL) << 16)
                    | ((sasBytes[2] & 0xFFL) << 8) | (sasBytes[3] & 0xFFL)) % 10000L;
            pendingPairId = toHex(pairIdBytes);
            pendingSas = String.format(Locale.US, "%04d", sasVal);
            cb.onVerifySas(peerDevice, pendingSas);
            return;
        }
        if ("pair_resume".equals(t) && "paired".equals(mode) && activePairedPeer != null) {
            peerDevice = m.optString("device", activePairedPeer.name);
            String peerNonce = m.optString("nonce", "");
            byte[] baseKey = Base64.decode(activePairedPeer.keyB64, Base64.DEFAULT);
            byte[] salt = nonceSalt(myNonce, peerNonce);
            aesKey = hkdfSha256(baseKey, salt, "hell2k-mc-session-v1", 32);
            JSONObject ok = new JSONObject();
            ok.put("kind", "auth_ok");
            ok.put("device", getDeviceName());
            sendEncrypted(ok);
            return;
        }
        if ("enc".equals(t)) {
            byte[] key = aesKey != null ? aesKey : pendingRawKey;
            if (key == null) throw new Exception("Encrypted frame before handshake");
            JSONObject plain = decryptEnvelope(key, m);
            String kind = plain.optString("kind", "");

            if ("pair_ack".equals(kind)) {
                if (!pendingSas.equals(plain.optString("sas", ""))) throw new Exception("SAS mismatch");
                peerApproved = true;
                peerRemember = plain.optBoolean("remember", false);
                maybeFinalizePairing();
                return;
            }
            if ("pair_reject".equals(kind)) {
                disconnect();
                cb.onDisconnected("Rejected by other device");
                return;
            }
            if ("auth_ok".equals(kind) && "paired".equals(mode)) {
                if (!secureReady) {
                    secureReady = true;
                    cb.onConnected(peerDevice, false);
                    sendLocalMeta();
                }
                return;
            }
            if (!secureReady) return;
            handleSecureMessage(plain);
        }
    }

    private void maybeFinalizePairing() throws Exception {
        if (!localApproved || !peerApproved || secureReady) return;
        secureReady = true;
        boolean rememberBoth = localRemember && peerRemember;
        if (rememberBoth) {
            List<PairedPeer> list = loadPeers();
            list.removeIf(p -> p.pairId.equals(pendingPairId));
            PairedPeer np = new PairedPeer();
            np.pairId = pendingPairId;
            np.name = peerDevice != null ? peerDevice : "Paired Device";
            np.keyB64 = Base64.encodeToString(pendingRawKey, Base64.NO_WRAP);
            SimpleDateFormat iso = new SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss'Z'", Locale.US);
            iso.setTimeZone(TimeZone.getTimeZone("UTC"));
            np.pairedAt = iso.format(new Date());
            list.add(0, np);
            savePeers(list);
        }
        cb.onConnected(peerDevice, rememberBoth);
        sendLocalMeta();
    }

    private void sendLocalMeta() throws Exception {
        SaveSummary local = readLocalSummary();
        JSONObject msg = new JSONObject();
        msg.put("kind", "meta");
        msg.put("device", getDeviceName());
        msg.put("hasSave", local != null);
        msg.put("supportsGzip", true);
        if (local != null) {
            JSONObject s = new JSONObject();
            s.put("playerName", local.playerName);
            s.put("money", local.money);
            s.put("playTime", local.playTime);
            s.put("jobsUnlocked", local.jobsUnlocked);
            s.put("jobsTotal", local.jobsTotal);
            s.put("toolsUnlocked", local.toolsUnlocked);
            s.put("toolsTotal", local.toolsTotal);
            s.put("trinketsOwnedUnique", local.trinketsOwned);
            s.put("trinketsOwnedTotal", local.trinketsOwnedTotal);
            s.put("trinketsTotal", local.trinketsTotal);
            s.put("titlesUnlocked", local.titlesUnlocked);
            s.put("titlesTotal", local.titlesTotal);
            s.put("updatedAt", local.updatedAt.isEmpty() ? JSONObject.NULL : local.updatedAt);
            s.put("latestGameDate", local.latestGameDate.isEmpty() ? JSONObject.NULL : local.latestGameDate);
            s.put("size", local.size);
            s.put("sha256", local.sha256);
            msg.put("summary", s);
        } else {
            msg.put("summary", JSONObject.NULL);
        }
        sendEncrypted(msg);
    }

    private void handleSecureMessage(JSONObject msg) throws Exception {
        String kind = msg.optString("kind", "");
        if ("meta".equals(kind)) {
            peerDevice = msg.optString("device", peerDevice != null ? peerDevice : "Peer");
            remoteSupportsGzip = msg.optBoolean("supportsGzip", true);
            SaveSummary rem = null;
            if (msg.optBoolean("hasSave", false)) {
                JSONObject s = msg.optJSONObject("summary");
                if (s != null) {
                    rem = new SaveSummary();
                    rem.playerName = s.optString("playerName", "Wtf Jr.");
                    rem.money = s.optInt("money", 0);
                    rem.playTime = s.optInt("playTime", 0);
                    rem.jobsUnlocked = s.optInt("jobsUnlocked", 0);
                    rem.jobsTotal = s.optInt("jobsTotal", 40);
                    rem.toolsUnlocked = s.optInt("toolsUnlocked", 0);
                    rem.toolsTotal = s.optInt("toolsTotal", 10);
                    rem.trinketsOwned = s.optInt("trinketsOwnedUnique", 0);
                    rem.trinketsOwnedTotal = s.optInt("trinketsOwnedTotal", 0);
                    rem.trinketsTotal = s.optInt("trinketsTotal", 255);
                    rem.updatedAt = s.isNull("updatedAt") ? "" : s.optString("updatedAt", "");
                    rem.latestGameDate = s.isNull("latestGameDate") ? "" : s.optString("latestGameDate", "");
                    rem.size = s.optInt("size", 0);
                    rem.sha256 = s.optString("sha256", "");
                }
            }
            cb.onRemoteMeta(peerDevice, rem);
            return;
        }
        if ("request_save".equals(kind)) {
            sendSave();
            return;
        }
        if ("save_data".equals(kind)) {
            receivePackedSave(msg.getString("dataB64"), msg.optString("encoding", "raw"), msg.optString("sha256", ""));
            return;
        }
        if ("save_chunk".equals(kind)) {
            int idx = msg.optInt("index", -1);
            int total = msg.optInt("total", 0);
            if (idx < 0 || total <= 0 || total > 32 || idx >= total) return;
            if (chunkBuf == null || idx == 0 || chunkBuf.length != total) chunkBuf = new String[total];
            chunkBuf[idx] = msg.getString("dataB64");
            for (String c : chunkBuf) if (c == null) return;
            StringBuilder sb = new StringBuilder();
            for (String c : chunkBuf) sb.append(c);
            chunkBuf = null;
            receivePackedSave(sb.toString(), msg.optString("encoding", "raw"), msg.optString("sha256", ""));
            return;
        }
        if ("save_ack".equals(kind)) {
            if ("host".equals(role)) sendRelay("{\"r\":\"note\",\"kind\":\"mc_transfer\"}");
            cb.onTransferComplete(false);
            sendLocalMeta();
        }
    }

    private void receivePackedSave(String dataB64, String encoding, String expectedSha) throws Exception {
        cb.onStatus("Verifying and writing save...", false, false);
        byte[] packed = Base64.decode(dataB64, Base64.DEFAULT);
        byte[] raw = "gzip".equals(encoding) ? gzipDecompress(packed) : packed;
        String actualSha = SaveSummary.sha256Hex(raw);
        if (!expectedSha.isEmpty() && !expectedSha.equals(actualSha)) {
            throw new Exception("Save SHA-256 mismatch");
        }
        if (SaveSummary.parse(raw, 0) == null) throw new Exception("Invalid BH2000.BIN file");
        File parent = saveFile.getParentFile();
        if (parent != null && !parent.exists()) parent.mkdirs();
        if (saveFile.isFile()) {
            writeFileBytes(backupFile, readFileBytes(saveFile));
        }
        writeFileBytes(saveFile, raw);
        JSONObject ack = new JSONObject();
        ack.put("kind", "save_ack");
        ack.put("ok", true);
        ack.put("sha256", actualSha);
        sendEncrypted(ack);
        if ("host".equals(role)) sendRelay("{\"r\":\"note\",\"kind\":\"mc_transfer\"}");
        cb.onTransferComplete(true);
        sendLocalMeta();
    }

    private void sendRelay(String json) {
        WssClient cur = ws;
        if (cur != null) cur.sendText(json);
    }

    private void sendPeer(JSONObject payload) throws Exception {
        JSONObject frame = new JSONObject();
        frame.put("r", "m");
        if ("host".equals(role)) {
            if (link == null) return;
            frame.put("link", link);
        }
        frame.put("m", payload);
        sendRelay(frame.toString());
    }

    private void sendEncrypted(JSONObject plain) throws Exception {
        if (aesKey == null) throw new Exception("No encryption key");
        byte[] iv = new byte[12];
        rng.nextBytes(iv);
        Cipher c = Cipher.getInstance("AES/GCM/NoPadding");
        c.init(Cipher.ENCRYPT_MODE, new SecretKeySpec(aesKey, "AES"), new GCMParameterSpec(128, iv));
        byte[] ct = c.doFinal(plain.toString().getBytes(StandardCharsets.UTF_8));
        JSONObject env = new JSONObject();
        env.put("t", "enc");
        env.put("iv", Base64.encodeToString(iv, Base64.NO_WRAP));
        env.put("ct", Base64.encodeToString(ct, Base64.NO_WRAP));
        sendPeer(env);
    }

    private static JSONObject decryptEnvelope(byte[] key, JSONObject env) throws Exception {
        byte[] iv = Base64.decode(env.getString("iv"), Base64.DEFAULT);
        byte[] ct = Base64.decode(env.getString("ct"), Base64.DEFAULT);
        Cipher c = Cipher.getInstance("AES/GCM/NoPadding");
        c.init(Cipher.DECRYPT_MODE, new SecretKeySpec(key, "AES"), new GCMParameterSpec(128, iv));
        byte[] pt = c.doFinal(ct);
        return new JSONObject(new String(pt, StandardCharsets.UTF_8));
    }

    // ---- Crypto & IO primitives ----

    private static KeyPair generateEcdhP256() throws Exception {
        KeyPairGenerator kpg = KeyPairGenerator.getInstance("EC");
        kpg.initialize(new ECGenParameterSpec("secp256r1"));
        return kpg.generateKeyPair();
    }

    private static byte[] toFixed32(BigInteger v) {
        byte[] src = v.toByteArray();
        byte[] out = new byte[32];
        if (src.length >= 32) {
            System.arraycopy(src, src.length - 32, out, 0, 32);
        } else {
            System.arraycopy(src, 0, out, 32 - src.length, src.length);
        }
        return out;
    }

    private static String encodeSec1Uncompressed(ECPublicKey pub) {
        byte[] out = new byte[65];
        out[0] = 0x04;
        System.arraycopy(toFixed32(pub.getW().getAffineX()), 0, out, 1, 32);
        System.arraycopy(toFixed32(pub.getW().getAffineY()), 0, out, 33, 32);
        return Base64.encodeToString(out, Base64.NO_WRAP);
    }

    private static byte[] deriveEcdhShared(PrivateKey priv, String peerPubB64) throws Exception {
        byte[] sec1 = Base64.decode(peerPubB64, Base64.DEFAULT);
        if (sec1.length != 65 || sec1[0] != 0x04) throw new Exception("Invalid P-256 public key");
        BigInteger x = new BigInteger(1, Arrays.copyOfRange(sec1, 1, 33));
        BigInteger y = new BigInteger(1, Arrays.copyOfRange(sec1, 33, 65));
        AlgorithmParameters params = AlgorithmParameters.getInstance("EC");
        params.init(new ECGenParameterSpec("secp256r1"));
        ECParameterSpec ecSpec = params.getParameterSpec(ECParameterSpec.class);
        PublicKey peerPub = KeyFactory.getInstance("EC").generatePublic(new ECPublicKeySpec(new ECPoint(x, y), ecSpec));
        KeyAgreement ka = KeyAgreement.getInstance("ECDH");
        ka.init(priv);
        ka.doPhase(peerPub, true);
        return ka.generateSecret();
    }

    private static byte[] nonceSalt(String a, String b) throws Exception {
        String[] pair = new String[] { a, b };
        Arrays.sort(pair);
        MessageDigest md = MessageDigest.getInstance("SHA-256");
        return md.digest((pair[0] + ":" + pair[1]).getBytes(StandardCharsets.UTF_8));
    }

    private static byte[] hmacSha256(byte[] key, byte[] msg) throws Exception {
        Mac mac = Mac.getInstance("HmacSHA256");
        mac.init(new SecretKeySpec(key, "HmacSHA256"));
        return mac.doFinal(msg);
    }

    private static byte[] hkdfSha256(byte[] ikm, byte[] salt, String info, int outLen) throws Exception {
        byte[] prk = hmacSha256(salt, ikm);
        ByteArrayOutputStream okm = new ByteArrayOutputStream(outLen);
        byte[] prev = new byte[0];
        byte[] infoBytes = info.getBytes(StandardCharsets.UTF_8);
        byte ctr = 1;
        while (okm.size() < outLen) {
            ByteArrayOutputStream in = new ByteArrayOutputStream(prev.length + infoBytes.length + 1);
            in.write(prev);
            in.write(infoBytes);
            in.write(ctr++);
            prev = hmacSha256(prk, in.toByteArray());
            int take = Math.min(prev.length, outLen - okm.size());
            okm.write(prev, 0, take);
        }
        return okm.toByteArray();
    }

    private static byte[] gzipCompress(byte[] raw) throws Exception {
        ByteArrayOutputStream bos = new ByteArrayOutputStream();
        try (GZIPOutputStream gz = new GZIPOutputStream(bos)) {
            gz.write(raw);
        }
        return bos.toByteArray();
    }

    private static byte[] gzipDecompress(byte[] gz) throws Exception {
        ByteArrayOutputStream bos = new ByteArrayOutputStream();
        try (GZIPInputStream gis = new GZIPInputStream(new ByteArrayInputStream(gz))) {
            byte[] buf = new byte[8192];
            int n;
            while ((n = gis.read(buf)) > 0) bos.write(buf, 0, n);
        }
        return bos.toByteArray();
    }

    private String randomB64(int n) {
        byte[] b = new byte[n];
        rng.nextBytes(b);
        return Base64.encodeToString(b, Base64.NO_WRAP);
    }

    private static String toHex(byte[] b) {
        StringBuilder sb = new StringBuilder(b.length * 2);
        for (byte x : b) sb.append(String.format(Locale.US, "%02x", x & 0xFF));
        return sb.toString();
    }

    public static String formatShortCode(String code) {
        String c = code == null ? "" : code.toUpperCase(Locale.US).replaceAll("[^A-Z0-9]", "");
        return c.length() == 6 ? (c.substring(0, 3) + "-" + c.substring(3)) : c;
    }

    private static JSONObject httpPostJson(String urlStr, String body) throws Exception {
        HttpURLConnection conn = (HttpURLConnection) new URL(urlStr).openConnection();
        try {
            conn.setRequestMethod("POST");
            conn.setConnectTimeout(5000);
            conn.setReadTimeout(5000);
            conn.setDoOutput(true);
            conn.setRequestProperty("Content-Type", "application/json");
            try (OutputStream os = conn.getOutputStream()) {
                os.write(body.getBytes(StandardCharsets.UTF_8));
            }
            int code = conn.getResponseCode();
            InputStream is = (code >= 200 && code < 300) ? conn.getInputStream() : conn.getErrorStream();
            String respText = is != null ? readStream(is) : "{}";
            if (code >= 200 && code < 300) return new JSONObject(respText);
            throw new Exception("HTTP " + code + ": " + respText);
        } finally {
            conn.disconnect();
        }
    }

    private static String readStream(InputStream is) throws Exception {
        ByteArrayOutputStream bos = new ByteArrayOutputStream();
        byte[] buf = new byte[4096];
        int n;
        while ((n = is.read(buf)) > 0) bos.write(buf, 0, n);
        return new String(bos.toByteArray(), StandardCharsets.UTF_8);
    }

    private static byte[] readFileBytes(File f) throws Exception {
        byte[] out = new byte[(int) f.length()];
        try (FileInputStream fis = new FileInputStream(f)) {
            int off = 0;
            while (off < out.length) {
                int n = fis.read(out, off, out.length - off);
                if (n < 0) break;
                off += n;
            }
        }
        return out;
    }

    private static void writeFileBytes(File f, byte[] data) throws Exception {
        File p = f.getParentFile();
        if (p != null && !p.exists()) p.mkdirs();
        try (FileOutputStream fos = new FileOutputStream(f)) {
            fos.write(data);
        }
    }
}
