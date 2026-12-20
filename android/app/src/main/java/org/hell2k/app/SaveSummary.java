// SPDX-License-Identifier: MIT
// Clean-room BH2000.BIN savegame summary reader for Android launcher recap & Memory Card Sync.
package org.hell2k.app;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.text.NumberFormat;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;
import java.util.Locale;
import java.util.TimeZone;

public final class SaveSummary {
    public static final class SaveDelta {
        public int money;
        public int jobs;
        public int tools;
        public int trinkets;
        public boolean identical;
        public boolean isPureUpgrade;
        public final List<String> regressions = new ArrayList<>();
    }

    public String playerName = "";
    public int money = 0;
    public int playTime = 0;
    public int jobsUnlocked = 0;
    public int jobsTotal = 0;
    public int toolsUnlocked = 0;
    public int toolsTotal = 0;
    public int trinketsOwned = 0;
    public int trinketsOwnedTotal = 0;
    public int trinketsTotal = 0;
    public int titlesUnlocked = 0;
    public int titlesTotal = 0;
    public String updatedAt = "";
    public String latestGameDate = "";
    public int size = 0;
    public String sha256 = "";

    /** Formats in-game money stored in cents: 147 -> "$1.47", 14 -> "$0.14", 0 -> "$0.00". */
    public static String formatMoney(long cents) {
        String sign = cents < 0 ? "-" : "";
        long abs = Math.abs(cents);
        long dollars = abs / 100L;
        long rem = abs % 100L;
        String dStr = NumberFormat.getIntegerInstance(Locale.US).format(dollars);
        return String.format(Locale.US, "%s$%s.%02d", sign, dStr, rem);
    }

    public static String formatMoneyDelta(long diffCents) {
        if (diffCents == 0L) return "";
        return (diffCents > 0L ? "+" : "") + formatMoney(diffCents);
    }

    public static SaveDelta computeDelta(SaveSummary local, SaveSummary remote) {
        SaveDelta d = new SaveDelta();
        if (remote == null) return d;
        if (local == null) {
            d.money = remote.money;
            d.jobs = remote.jobsUnlocked;
            d.tools = remote.toolsUnlocked;
            d.trinkets = remote.trinketsOwned;
            d.isPureUpgrade = true;
            return d;
        }
        d.identical = local.sha256 != null && !local.sha256.isEmpty() && local.sha256.equals(remote.sha256);
        d.money = remote.money - local.money;
        d.jobs = remote.jobsUnlocked - local.jobsUnlocked;
        d.tools = remote.toolsUnlocked - local.toolsUnlocked;
        d.trinkets = remote.trinketsOwned - local.trinketsOwned;
        if (d.money < 0) d.regressions.add(formatMoneyDelta(d.money));
        if (d.jobs < 0) d.regressions.add(d.jobs + " jobs");
        if (d.trinkets < 0) d.regressions.add(d.trinkets + " trinkets");
        if (d.tools < 0) d.regressions.add(d.tools + " tools");
        boolean hasGain = d.money > 0 || d.jobs > 0 || d.trinkets > 0 || d.tools > 0;
        d.isPureUpgrade = d.regressions.isEmpty() && hasGain;
        return d;
    }

    public String displayTimestamp() {
        if (updatedAt != null && !updatedAt.isEmpty()) {
            try {
                SimpleDateFormat iso = new SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss'Z'", Locale.US);
                iso.setTimeZone(TimeZone.getTimeZone("UTC"));
                Date dt = iso.parse(updatedAt);
                if (dt != null) {
                    return new SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.US).format(dt);
                }
            } catch (Exception ignored) {
            }
            if (updatedAt.length() >= 16) {
                return updatedAt.substring(0, 16).replace('T', ' ');
            }
            return updatedAt;
        }
        return (latestGameDate != null && !latestGameDate.isEmpty()) ? latestGameDate : "Unknown";
    }

    private static long u32(byte[] d, int off) {
        return ByteBuffer.wrap(d, off, 4).order(ByteOrder.LITTLE_ENDIAN).getInt() & 0xFFFFFFFFL;
    }

    private static String cstr(byte[] d, int off, int maxLen) {
        int end = off;
        int limit = Math.min(d.length, off + maxLen);
        while (end < limit && d[end] != 0) end++;
        return new String(d, off, end - off, StandardCharsets.UTF_8);
    }

    private static boolean isRealName(String s) {
        return s != null && !s.trim().isEmpty() && !"\uFF22".equals(s);
    }

    private static String formatYyyymmdd(long v) {
        if (v < 19900101L || v > 20991231L) return "";
        int y = (int) (v / 10000L);
        int m = (int) ((v % 10000L) / 100L);
        int d = (int) (v % 100L);
        if (m < 1 || m > 12 || d < 1 || d > 31) return "";
        return String.format(Locale.US, "%04d-%02d-%02d", y, m, d);
    }

    public static String sha256Hex(byte[] data) {
        try {
            MessageDigest md = MessageDigest.getInstance("SHA-256");
            byte[] dig = md.digest(data);
            StringBuilder sb = new StringBuilder(dig.length * 2);
            for (byte b : dig) sb.append(String.format(Locale.US, "%02x", b & 0xFF));
            return sb.toString();
        } catch (Exception e) {
            return "";
        }
    }

    public static SaveSummary load(File ms0Dir) {
        return loadFile(new File(ms0Dir, "PSP/SAVEDATA/ULUS10172DATA00/BH2000.BIN"));
    }

    public static SaveSummary loadFile(File save) {
        if (save == null || !save.isFile() || save.length() < 64 || save.length() > 1024 * 1024) return null;
        byte[] d = new byte[(int) save.length()];
        try (FileInputStream fis = new FileInputStream(save)) {
            int off = 0;
            while (off < d.length) {
                int n = fis.read(d, off, d.length - off);
                if (n < 0) break;
                off += n;
            }
        } catch (IOException e) {
            return null;
        }
        return parse(d, save.lastModified());
    }

    public static SaveSummary parse(byte[] d, long mtimeMs) {
        if (d == null || d.length < 64 || u32(d, 0) != 100L) return null;
        int numSec = (int) u32(d, 8);
        if (numSec <= 0 || numSec > 32) return null;

        SaveSummary out = new SaveSummary();
        out.size = d.length;
        out.sha256 = sha256Hex(d);
        if (mtimeMs > 0) {
            SimpleDateFormat iso = new SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss'Z'", Locale.US);
            iso.setTimeZone(TimeZone.getTimeZone("UTC"));
            out.updatedAt = iso.format(new Date(mtimeMs));
        }

        long maxYmd = 0L;
        int pos = 16;
        for (int s = 0; s < numSec && pos + 32 <= d.length; s++) {
            String secName = cstr(d, pos, 16);
            int sz1 = (int) u32(d, pos + 16);
            int body = pos + 32;
            if (body + sz1 > d.length) break;

            if (sz1 >= 32 && d[body + 4] == '1' && d[body + 5] == '5' && d[body + 6] == '1' && d[body + 7] == 0) {
                long basePtr = u32(d, body);
                int ncols = (int) u32(d, body + 16);
                int strOff = 20 + ncols * 16;
                if (ncols > 0 && ncols < 128 && strOff + 4 <= sz1) {
                    int cName = -1, cMoney = -1, cPlay = -1, cGetYear = -1, cGetYear0 = -1, cGetYear1 = -1, cGetYear2 = -1, cNumber = -1, cHaving = -1;
                    for (int c = 0; c < ncols; c++) {
                        String cn = cstr(d, body + 20 + c * 16 + 4, 12);
                        if ("name".equals(cn)) cName = c;
                        else if ("money".equals(cn)) cMoney = c;
                        else if ("play_time".equals(cn)) cPlay = c;
                        else if ("getyear".equals(cn)) cGetYear = c;
                        else if ("getyear0".equals(cn)) cGetYear0 = c;
                        else if ("getyear1".equals(cn)) cGetYear1 = c;
                        else if ("getyear2".equals(cn)) cGetYear2 = c;
                        else if ("number".equals(cn)) cNumber = c;
                        else if ("f_having".equals(cn)) cHaving = c;
                    }
                    int strSz = (int) u32(d, body + strOff);
                    long strBase = basePtr + strOff + 4L;
                    int dataHdr = (strOff + 4 + strSz + 3) & ~3;
                    if (dataHdr + 20 <= sz1) {
                        int nrows = (int) u32(d, body + dataHdr + 16);
                        int rowsOff = dataHdr + 20;
                        int stride = ncols * 4;
                        if (rowsOff + nrows * stride <= sz1) {
                            if ("main_db".equals(secName) && nrows > 0) {
                                if (cName >= 0) {
                                    long ptr = u32(d, body + rowsOff + cName * 4);
                                    if (ptr >= strBase && (ptr - basePtr) < sz1) {
                                        out.playerName = cstr(d, body + (int) (ptr - basePtr), 64);
                                    }
                                }
                                if (cMoney >= 0) out.money = (int) u32(d, body + rowsOff + cMoney * 4);
                                if (cPlay >= 0) out.playTime = (int) u32(d, body + rowsOff + cPlay * 4);
                            } else if ("beit_db".equals(secName) || "dougu_db".equals(secName)
                                    || "hazure_db".equals(secName) || "shougou_db".equals(secName)) {
                                for (int r = 0; r < nrows; r++) {
                                    int rb = body + rowsOff + r * stride;
                                    String rn = "";
                                    if (cName >= 0) {
                                        long ptr = u32(d, rb + cName * 4);
                                        if (ptr >= strBase && (ptr - basePtr) < sz1) {
                                            rn = cstr(d, body + (int) (ptr - basePtr), 128);
                                        }
                                    }
                                    if (!isRealName(rn)) continue;
                                    if ("beit_db".equals(secName)) {
                                        out.jobsTotal++;
                                        long gy = cGetYear >= 0 ? u32(d, rb + cGetYear * 4) : 0L;
                                        if (gy != 0L) {
                                            out.jobsUnlocked++;
                                            if (gy > maxYmd && gy <= 20991231L) maxYmd = gy;
                                        }
                                    } else if ("dougu_db".equals(secName)) {
                                        out.toolsTotal++;
                                        long gy = cGetYear >= 0 ? u32(d, rb + cGetYear * 4) : 0L;
                                        if (gy != 0L) {
                                            out.toolsUnlocked++;
                                            if (gy > maxYmd && gy <= 20991231L) maxYmd = gy;
                                        }
                                    } else if ("hazure_db".equals(secName)) {
                                        out.trinketsTotal++;
                                        int n = cNumber >= 0 ? (int) u32(d, rb + cNumber * 4) : 0;
                                        long gy0 = cGetYear0 >= 0 ? u32(d, rb + cGetYear0 * 4) : 0L;
                                        long gy1 = cGetYear1 >= 0 ? u32(d, rb + cGetYear1 * 4) : 0L;
                                        long gy2 = cGetYear2 >= 0 ? u32(d, rb + cGetYear2 * 4) : 0L;
                                        int slots = (gy0 != 0L ? 1 : 0) + (gy1 != 0L ? 1 : 0) + (gy2 != 0L ? 1 : 0);
                                        int owned = Math.max(slots, n);
                                        if (owned > 0) {
                                            out.trinketsOwned++;
                                            out.trinketsOwnedTotal += owned;
                                        }
                                        if (gy0 > maxYmd && gy0 <= 20991231L) maxYmd = gy0;
                                        if (gy1 > maxYmd && gy1 <= 20991231L) maxYmd = gy1;
                                        if (gy2 > maxYmd && gy2 <= 20991231L) maxYmd = gy2;
                                    } else {
                                        out.titlesTotal++;
                                        if (cHaving >= 0 && u32(d, rb + cHaving * 4) != 0L) out.titlesUnlocked++;
                                    }
                                }
                            }
                        }
                    }
                }
            }
            pos = (body + sz1 + 15) & ~15;
        }
        out.latestGameDate = formatYyyymmdd(maxYmd);
        if (out.playerName == null || out.playerName.isEmpty()) out.playerName = "Wtf Jr.";
        return out;
    }
}
