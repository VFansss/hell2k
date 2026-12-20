// SPDX-License-Identifier: MIT
// Clean-room BH2000.BIN savegame summary reader for the Android launcher recap card.
package org.hell2k.app;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;

public final class SaveSummary {
    public String playerName = "";
    public int money = 0;
    public int jobsUnlocked = 0;
    public int jobsTotal = 0;
    public int toolsUnlocked = 0;
    public int toolsTotal = 0;
    public int trinketsOwned = 0;
    public int trinketsTotal = 0;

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

    public static SaveSummary load(File ms0Dir) {
        File save = new File(ms0Dir, "PSP/SAVEDATA/ULUS10172DATA00/BH2000.BIN");
        if (!save.isFile() || save.length() < 64 || save.length() > 1024 * 1024) return null;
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
        if (u32(d, 0) != 100L) return null;
        int numSec = (int) u32(d, 8);
        if (numSec <= 0 || numSec > 32) return null;

        SaveSummary out = new SaveSummary();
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
                    int cName = -1, cMoney = -1, cGetYear = -1, cNumber = -1;
                    for (int c = 0; c < ncols; c++) {
                        String cn = cstr(d, body + 20 + c * 16 + 4, 12);
                        if ("name".equals(cn)) cName = c;
                        else if ("money".equals(cn)) cMoney = c;
                        else if ("getyear".equals(cn)) cGetYear = c;
                        else if ("number".equals(cn)) cNumber = c;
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
                            } else if ("beit_db".equals(secName) || "dougu_db".equals(secName) || "hazure_db".equals(secName)) {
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
                                        if (cGetYear >= 0 && u32(d, rb + cGetYear * 4) != 0L) out.jobsUnlocked++;
                                    } else if ("dougu_db".equals(secName)) {
                                        out.toolsTotal++;
                                        if (cGetYear >= 0 && u32(d, rb + cGetYear * 4) != 0L) out.toolsUnlocked++;
                                    } else {
                                        out.trinketsTotal++;
                                        if (cNumber >= 0 && u32(d, rb + cNumber * 4) > 0L) out.trinketsOwned++;
                                    }
                                }
                            }
                        }
                    }
                }
            }
            pos = (body + sz1 + 15) & ~15;
        }
        return out;
    }
}
