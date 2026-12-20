// SPDX-License-Identifier: MIT
// Self-contained RFC 6455 WebSocket client over SSLSocket/Socket for Android (zero external deps).
package org.hell2k.app;

import android.util.Base64;

import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.EOFException;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.net.URI;
import java.nio.charset.StandardCharsets;
import java.security.SecureRandom;

import javax.net.ssl.SNIHostName;
import javax.net.ssl.SSLParameters;
import javax.net.ssl.SSLSocket;
import javax.net.ssl.SSLSocketFactory;

public final class WssClient {
    public interface Listener {
        void onOpen();
        void onMessage(String text);
        void onClose(String reason);
        void onError(String error);
    }

    private final URI uri;
    private final Listener listener;
    private final SecureRandom rng = new SecureRandom();
    private final Object writeLock = new Object();
    private volatile boolean closed = false;
    private volatile Socket socket;
    private volatile OutputStream out;

    public WssClient(String url, Listener listener) {
        this.uri = URI.create(url);
        this.listener = listener;
    }

    public void connectAsync() {
        Thread t = new Thread(this::runLoop, "hell2k-wss");
        t.setDaemon(true);
        t.start();
    }

    private void runLoop() {
        try {
            boolean secure = "wss".equalsIgnoreCase(uri.getScheme()) || "https".equalsIgnoreCase(uri.getScheme());
            String host = uri.getHost();
            int port = uri.getPort();
            if (port < 0) port = secure ? 443 : 80;
            String path = uri.getRawPath();
            if (path == null || path.isEmpty()) path = "/";
            if (uri.getRawQuery() != null && !uri.getRawQuery().isEmpty()) {
                path += "?" + uri.getRawQuery();
            }

            if (secure) {
                SSLSocketFactory sf = (SSLSocketFactory) SSLSocketFactory.getDefault();
                SSLSocket ssl = (SSLSocket) sf.createSocket();
                socket = ssl;
                if (closed) {
                    closeQuiet();
                    return;
                }
                ssl.connect(new InetSocketAddress(host, port), 8000);
                SSLParameters params = ssl.getSSLParameters();
                params.setServerNames(java.util.Collections.singletonList(new SNIHostName(host)));
                ssl.setSSLParameters(params);
                ssl.startHandshake();
            } else {
                Socket plain = new Socket();
                socket = plain;
                if (closed) {
                    closeQuiet();
                    return;
                }
                plain.connect(new InetSocketAddress(host, port), 8000);
            }
            socket.setSoTimeout(0);
            InputStream in = new BufferedInputStream(socket.getInputStream(), 16384);
            out = socket.getOutputStream();

            byte[] nonce = new byte[16];
            rng.nextBytes(nonce);
            String wsKey = Base64.encodeToString(nonce, Base64.NO_WRAP);
            String hostHdr = ((secure && port == 443) || (!secure && port == 80)) ? host : (host + ":" + port);
            String req = "GET " + path + " HTTP/1.1\r\n"
                    + "Host: " + hostHdr + "\r\n"
                    + "Upgrade: websocket\r\n"
                    + "Connection: Upgrade\r\n"
                    + "Sec-WebSocket-Key: " + wsKey + "\r\n"
                    + "Sec-WebSocket-Version: 13\r\n"
                    + "User-Agent: hell2k-android/1.0\r\n\r\n";
            synchronized (writeLock) {
                out.write(req.getBytes(StandardCharsets.US_ASCII));
                out.flush();
            }

            // Read HTTP 101 status line & headers
            String statusLine = readLine(in);
            if (statusLine == null || !statusLine.contains(" 101 ")) {
                throw new IOException("WebSocket upgrade failed: " + statusLine);
            }
            while (true) {
                String line = readLine(in);
                if (line == null || line.isEmpty()) break;
            }

            listener.onOpen();

            // RFC 6455 frame reader
            ByteArrayOutputStream fragBuf = new ByteArrayOutputStream();
            while (!closed) {
                int b0 = in.read();
                if (b0 < 0) break;
                int b1 = in.read();
                if (b1 < 0) break;

                boolean fin = (b0 & 0x80) != 0;
                int opcode = b0 & 0x0F;
                boolean masked = (b1 & 0x80) != 0;
                long len = b1 & 0x7F;
                if (len == 126) {
                    len = ((readByte(in) & 0xFFL) << 8) | (readByte(in) & 0xFFL);
                } else if (len == 127) {
                    len = 0;
                    for (int i = 0; i < 8; i++) len = (len << 8) | (readByte(in) & 0xFFL);
                }
                if (len > 512 * 1024) throw new IOException("Frame too large");

                byte[] maskKey = null;
                if (masked) {
                    maskKey = new byte[4];
                    readFully(in, maskKey);
                }
                byte[] payload = new byte[(int) len];
                readFully(in, payload);
                if (maskKey != null) {
                    for (int i = 0; i < payload.length; i++) payload[i] ^= maskKey[i & 3];
                }

                if (opcode == 0x8) { // CLOSE
                    String reason = payload.length > 2
                            ? new String(payload, 2, payload.length - 2, StandardCharsets.UTF_8)
                            : "closed";
                    closeQuiet();
                    listener.onClose(reason);
                    return;
                } else if (opcode == 0x9) { // PING -> PONG
                    sendFrame(0xA, payload);
                } else if (opcode == 0x1 || opcode == 0x0) { // TEXT or continuation
                    fragBuf.write(payload);
                    if (fin) {
                        String text = new String(fragBuf.toByteArray(), StandardCharsets.UTF_8);
                        fragBuf.reset();
                        listener.onMessage(text);
                    }
                }
            }
            if (!closed) {
                closeQuiet();
                listener.onClose("disconnected");
            }
        } catch (Exception e) {
            if (!closed) {
                closeQuiet();
                listener.onError(e.getMessage() != null ? e.getMessage() : e.getClass().getSimpleName());
            }
        }
    }

    public void sendText(String text) {
        if (closed) return;
        byte[] data = text.getBytes(StandardCharsets.UTF_8);
        try {
            sendFrame(0x1, data);
        } catch (IOException ignored) {
        }
    }

    private void sendFrame(int opcode, byte[] payload) throws IOException {
        synchronized (writeLock) {
            if (out == null || closed) return;
            ByteArrayOutputStream frame = new ByteArrayOutputStream(payload.length + 14);
            frame.write(0x80 | (opcode & 0x0F));
            int len = payload.length;
            if (len < 126) {
                frame.write(0x80 | len);
            } else if (len < 65536) {
                frame.write(0x80 | 126);
                frame.write((len >> 8) & 0xFF);
                frame.write(len & 0xFF);
            } else {
                frame.write(0x80 | 127);
                long len64 = len & 0xFFFFFFFFL;
                for (int i = 7; i >= 0; i--) frame.write((int) ((len64 >>> (i * 8)) & 0xFFL));
            }
            byte[] mask = new byte[4];
            rng.nextBytes(mask);
            frame.write(mask);
            byte[] masked = new byte[len];
            for (int i = 0; i < len; i++) masked[i] = (byte) (payload[i] ^ mask[i & 3]);
            frame.write(masked);
            out.write(frame.toByteArray());
            out.flush();
        }
    }

    /** Always safe to call from the Android Main UI Thread (never performs socket I/O synchronously). */
    public void close() {
        if (closed) return;
        closed = true;
        final Socket s = socket;
        final OutputStream o = out;
        Thread closer = new Thread(() -> {
            try {
                if (o != null) {
                    // Best-effort RFC 6455 masked CLOSE frame (1000 normal closure)
                    byte[] mask = new byte[4];
                    rng.nextBytes(mask);
                    byte[] frame = new byte[] {
                        (byte) 0x88, (byte) 0x82,
                        mask[0], mask[1], mask[2], mask[3],
                        (byte) (0x03 ^ mask[0]), (byte) (0xE8 ^ mask[1])
                    };
                    synchronized (writeLock) {
                        o.write(frame);
                        o.flush();
                    }
                }
            } catch (Throwable ignored) {
            }
            try {
                if (s != null) s.close();
            } catch (Throwable ignored) {
            }
        }, "hell2k-wss-close");
        closer.setDaemon(true);
        closer.start();
    }

    private void closeQuiet() {
        closed = true;
        try {
            Socket s = socket;
            if (s != null) s.close();
        } catch (Throwable ignored) {
        }
    }

    private static int readByte(InputStream in) throws IOException {
        int b = in.read();
        if (b < 0) throw new EOFException("Unexpected EOF");
        return b;
    }

    private static void readFully(InputStream in, byte[] dst) throws IOException {
        int off = 0;
        while (off < dst.length) {
            int n = in.read(dst, off, dst.length - off);
            if (n < 0) throw new EOFException("Unexpected EOF");
            off += n;
        }
    }

    private static String readLine(InputStream in) throws IOException {
        ByteArrayOutputStream bos = new ByteArrayOutputStream();
        int prev = -1;
        while (true) {
            int b = in.read();
            if (b < 0) return bos.size() == 0 ? null : bos.toString("ISO-8859-1");
            if (b == '\n') {
                byte[] arr = bos.toByteArray();
                int end = (prev == '\r' && arr.length > 0) ? arr.length - 1 : arr.length;
                return new String(arr, 0, end, StandardCharsets.ISO_8859_1);
            }
            bos.write(b);
            prev = b;
        }
    }
}
