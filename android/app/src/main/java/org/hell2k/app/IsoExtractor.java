// SPDX-License-Identifier: MIT
// Clean-room ISO9660 reader/extractor for PSP UMD .iso images on Android.
package org.hell2k.app;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

public final class IsoExtractor {
    private static final int SECTOR_SIZE = 2048;

    public interface ProgressListener {
        void onProgress(int filesDone, int totalFiles, long bytesDone, long totalBytes, String currentFile);
    }

    private static final class IsoEntry {
        final String path;
        final long lba;
        final long size;
        final boolean isDir;

        IsoEntry(String path, long lba, long size, boolean isDir) {
            this.path = path;
            this.lba = lba;
            this.size = size;
            this.isDir = isDir;
        }
    }

    private IsoExtractor() {}

    private static void readFully(FileChannel ch, long offset, byte[] buf, int len) throws IOException {
        ByteBuffer bb = ByteBuffer.wrap(buf, 0, len);
        long pos = offset;
        while (bb.hasRemaining()) {
            int n = ch.read(bb, pos);
            if (n < 0) {
                throw new IOException("Unexpected EOF at offset " + pos);
            }
            pos += n;
        }
    }

    private static long u32le(byte[] b, int off) {
        return ByteBuffer.wrap(b, off, 4).order(ByteOrder.LITTLE_ENDIAN).getInt() & 0xFFFFFFFFL;
    }

    private static void walkDir(FileChannel ch, long lba, long size, String prefix, List<IsoEntry> out) throws IOException {
        if (size <= 0 || size > 16L * 1024L * 1024L) {
            throw new IOException("Invalid ISO directory size: " + size);
        }
        byte[] data = new byte[(int) size];
        readFully(ch, lba * SECTOR_SIZE, data, data.length);

        int pos = 0;
        while (pos < data.length) {
            int recLen = data[pos] & 0xFF;
            if (recLen == 0) {
                int nextSector = ((pos / SECTOR_SIZE) + 1) * SECTOR_SIZE;
                if (nextSector >= data.length) break;
                pos = nextSector;
                continue;
            }
            if (pos + recLen > data.length || recLen < 33) break;

            long entryLba = u32le(data, pos + 2);
            long entrySize = u32le(data, pos + 10);
            int flags = data[pos + 25] & 0xFF;
            int nameLen = data[pos + 32] & 0xFF;
            if (pos + 33 + nameLen > data.length) break;

            if (nameLen == 1 && (data[pos + 33] == 0x00 || data[pos + 33] == 0x01)) {
                pos += recLen;
                continue;
            }

            String rawName = new String(data, pos + 33, nameLen, StandardCharsets.ISO_8859_1);
            int semi = rawName.indexOf(';');
            if (semi >= 0) rawName = rawName.substring(0, semi);
            if (rawName.endsWith(".")) rawName = rawName.substring(0, rawName.length() - 1);

            boolean isDir = (flags & 0x02) != 0;
            String fullPath = prefix.isEmpty() ? rawName : (prefix + "/" + rawName);
            out.add(new IsoEntry(fullPath, entryLba, entrySize, isDir));
            if (isDir) {
                walkDir(ch, entryLba, entrySize, fullPath, out);
            }
            pos += recLen;
        }
    }

    public static void extract(FileChannel ch, File destDir, ProgressListener listener) throws IOException {
        // Locate Primary Volume Descriptor starting at sector 16.
        byte[] sector = new byte[SECTOR_SIZE];
        long rootLba = -1;
        long rootSize = -1;
        for (int s = 16; s < 32; s++) {
            readFully(ch, (long) s * SECTOR_SIZE, sector, SECTOR_SIZE);
            int type = sector[0] & 0xFF;
            if (sector[1] == 'C' && sector[2] == 'D' && sector[3] == '0' && sector[4] == '0' && sector[5] == '1') {
                if (type == 1) {
                    rootLba = u32le(sector, 156 + 2);
                    rootSize = u32le(sector, 156 + 10);
                    break;
                }
                if (type == 255) break;
            }
        }
        if (rootLba < 0 || rootSize <= 0) {
            throw new IOException("Not a valid ISO9660 image (missing CD001 Primary Volume Descriptor).");
        }

        List<IsoEntry> entries = new ArrayList<>();
        walkDir(ch, rootLba, rootSize, "", entries);

        boolean hasBootBin = false;
        int totalFiles = 0;
        long totalBytes = 0;
        for (IsoEntry e : entries) {
            if (!e.isDir) {
                totalFiles++;
                totalBytes += e.size;
                if (e.path.equalsIgnoreCase("PSP_GAME/SYSDIR/BOOT.BIN")) {
                    hasBootBin = true;
                }
            }
        }
        if (!hasBootBin) {
            throw new IOException("Missing PSP_GAME/SYSDIR/BOOT.BIN — this does not look like a PSP game ISO.");
        }

        byte[] copyBuf = new byte[256 * 1024];
        int filesDone = 0;
        long bytesDone = 0;

        for (IsoEntry e : entries) {
            File target = new File(destDir, e.path);
            String canonDest = destDir.getCanonicalPath();
            String canonTarget = target.getCanonicalPath();
            if (!canonTarget.startsWith(canonDest + File.separator)) {
                throw new IOException("Refusing unsafe ISO path: " + e.path);
            }
            if (e.isDir) {
                if (!target.isDirectory() && !target.mkdirs()) {
                    throw new IOException("Cannot create directory: " + target.getPath());
                }
                continue;
            }
            File parent = target.getParentFile();
            if (parent != null && !parent.isDirectory() && !parent.mkdirs()) {
                throw new IOException("Cannot create directory: " + parent.getPath());
            }

            try (FileOutputStream fos = new FileOutputStream(target)) {
                long remaining = e.size;
                long offset = e.lba * SECTOR_SIZE;
                while (remaining > 0) {
                    int chunk = (int) Math.min(remaining, copyBuf.length);
                    readFully(ch, offset, copyBuf, chunk);
                    fos.write(copyBuf, 0, chunk);
                    offset += chunk;
                    remaining -= chunk;
                    bytesDone += chunk;
                }
            }
            filesDone++;
            if (listener != null) {
                listener.onProgress(filesDone, totalFiles, bytesDone, totalBytes, e.path);
            }
        }
    }
}
