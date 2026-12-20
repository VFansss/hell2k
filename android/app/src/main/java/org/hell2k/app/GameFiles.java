// SPDX-License-Identifier: AGPL-3.0-only
package org.hell2k.app;

import android.content.Context;
import android.content.res.AssetManager;
import android.net.Uri;
import android.os.ParcelFileDescriptor;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

public final class GameFiles {
    private static final String DISC_DIR = "disc";
    private static final String MS0_DIR = "ms0";
    private static final String MS0_DEBUG_DIR = "ms0_debug";
    private static final String BUNDLED_DISC_ASSET_ROOT = "bundled_disc";
    private static final String SOURCE_NAME_FILE = ".source_name";

    private GameFiles() {}

    public static File discDir(Context ctx) {
        return new File(ctx.getFilesDir(), DISC_DIR);
    }

    public static File ms0Dir(Context ctx) {
        return ms0Dir(ctx, false);
    }

    /**
     * Returns the Memory Stick root directory. Debug Mode uses a completely separate directory
     * (`ms0_debug`) so normal saves are never overwritten or synced with debug saves.
     */
    public static File ms0Dir(Context ctx, boolean debugMode) {
        File dir = new File(ctx.getFilesDir(), debugMode ? MS0_DEBUG_DIR : MS0_DIR);
        if (!dir.isDirectory()) {
            //noinspection ResultOfMethodCallIgnored
            dir.mkdirs();
        }
        return dir;
    }

    public static boolean hasBundledDisc(Context ctx) {
        if (!BuildConfig.HAS_BUNDLED_DISC) return false;
        try (InputStream ignored = ctx.getAssets().open(BUNDLED_DISC_ASSET_ROOT + "/PSP_GAME/SYSDIR/BOOT.BIN")) {
            return true;
        } catch (IOException e) {
            return false;
        }
    }

    public static void importBundledDisc(Context ctx, IsoExtractor.ProgressListener listener) throws IOException {
        AssetManager am = ctx.getAssets();
        List<String> relPaths = new ArrayList<>();
        collectAssetFiles(am, BUNDLED_DISC_ASSET_ROOT, "", relPaths);
        if (relPaths.isEmpty()) {
            throw new IOException("No bundled disc assets found in APK");
        }

        File staging = new File(ctx.getFilesDir(), DISC_DIR + "_staging");
        deleteRecursive(staging);
        if (!staging.mkdirs()) {
            throw new IOException("Cannot create staging directory");
        }

        byte[] buf = new byte[65536];
        int total = relPaths.size();
        int done = 0;
        long bytesDone = 0L;
        try {
            for (String rel : relPaths) {
                File out = new File(staging, rel);
                File parent = out.getParentFile();
                if (parent != null && !parent.isDirectory()) {
                    //noinspection ResultOfMethodCallIgnored
                    parent.mkdirs();
                }
                try (InputStream is = am.open(BUNDLED_DISC_ASSET_ROOT + "/" + rel);
                     FileOutputStream fos = new FileOutputStream(out)) {
                    int n;
                    while ((n = is.read(buf)) > 0) {
                        fos.write(buf, 0, n);
                        bytesDone += n;
                    }
                }
                done++;
                if (listener != null) {
                    listener.onProgress(done, total, done, total, rel);
                }
            }
        } catch (IOException | RuntimeException e) {
            deleteRecursive(staging);
            throw e;
        }

        File stagedBoot = new File(staging, "PSP_GAME/SYSDIR/BOOT.BIN");
        byte[] magic = new byte[4];
        try (FileInputStream fis = new FileInputStream(stagedBoot)) {
            if (fis.read(magic) != 4 || magic[0] != 0x7F || magic[1] != 'E' || magic[2] != 'L' || magic[3] != 'F') {
                deleteRecursive(staging);
                throw new IOException("Bundled BOOT.BIN is not an unencrypted ELF.");
            }
        }

        try (FileOutputStream fos = new FileOutputStream(new File(staging, SOURCE_NAME_FILE))) {
            fos.write("Work Time Fun (bundled private build)".getBytes(StandardCharsets.UTF_8));
        }

        File target = discDir(ctx);
        deleteRecursive(target);
        if (!staging.renameTo(target)) {
            deleteRecursive(staging);
            throw new IOException("Failed to finalize bundled disc directory");
        }
        ms0Dir(ctx, false);
    }

    private static void collectAssetFiles(AssetManager am, String assetPath, String relPrefix, List<String> out)
            throws IOException {
        String[] children = am.list(assetPath);
        if (children == null || children.length == 0) {
            if (!relPrefix.isEmpty()) {
                out.add(relPrefix);
            }
            return;
        }
        for (String name : children) {
            String childAsset = assetPath + "/" + name;
            String childRel = relPrefix.isEmpty() ? name : (relPrefix + "/" + name);
            String[] sub = am.list(childAsset);
            if (sub != null && sub.length > 0) {
                collectAssetFiles(am, childAsset, childRel, out);
            } else {
                out.add(childRel);
            }
        }
    }

    public static File bootBin(Context ctx) {
        return new File(discDir(ctx), "PSP_GAME/SYSDIR/BOOT.BIN");
    }

    public static boolean isReady(Context ctx) {
        File boot = bootBin(ctx);
        return boot.isFile() && boot.length() > 1024L;
    }

    public static String sourceName(Context ctx) {
        File f = new File(discDir(ctx), SOURCE_NAME_FILE);
        if (!f.isFile()) return null;
        try (FileInputStream fis = new FileInputStream(f)) {
            byte[] buf = new byte[(int) Math.min(f.length(), 512)];
            int n = fis.read(buf);
            if (n > 0) return new String(buf, 0, n, StandardCharsets.UTF_8).trim();
        } catch (IOException ignored) {
        }
        return null;
    }

    public static void importIso(Context ctx, Uri uri, String displayName, IsoExtractor.ProgressListener listener)
            throws IOException {
        File staging = new File(ctx.getFilesDir(), DISC_DIR + "_staging");
        deleteRecursive(staging);
        if (!staging.mkdirs()) {
            throw new IOException("Cannot create staging directory");
        }

        try (ParcelFileDescriptor pfd = ctx.getContentResolver().openFileDescriptor(uri, "r")) {
            if (pfd == null) {
                throw new IOException("Cannot open selected ISO file");
            }
            try (FileInputStream fis = new FileInputStream(pfd.getFileDescriptor())) {
                IsoExtractor.extract(fis.getChannel(), staging, listener);
            }
        } catch (IOException | RuntimeException e) {
            deleteRecursive(staging);
            throw e;
        }

        // Verify BOOT.BIN starts with ELF header (\x7fELF).
        File stagedBoot = new File(staging, "PSP_GAME/SYSDIR/BOOT.BIN");
        byte[] magic = new byte[4];
        try (FileInputStream fis = new FileInputStream(stagedBoot)) {
            if (fis.read(magic) != 4 || magic[0] != 0x7F || magic[1] != 'E' || magic[2] != 'L' || magic[3] != 'F') {
                deleteRecursive(staging);
                throw new IOException("BOOT.BIN is not an unencrypted ELF (USA UMD ISO required).");
            }
        }

        try (FileOutputStream fos = new FileOutputStream(new File(staging, SOURCE_NAME_FILE))) {
            String label = (displayName != null && !displayName.isEmpty()) ? displayName : "Work Time Fun.iso";
            fos.write(label.getBytes(StandardCharsets.UTF_8));
        }

        File target = discDir(ctx);
        deleteRecursive(target);
        if (!staging.renameTo(target)) {
            deleteRecursive(staging);
            throw new IOException("Failed to finalize extracted disc directory");
        }
        ms0Dir(ctx);
    }

    private static void deleteRecursive(File f) {
        if (f == null || !f.exists()) return;
        if (f.isDirectory()) {
            File[] children = f.listFiles();
            if (children != null) {
                for (File c : children) deleteRecursive(c);
            }
        }
        //noinspection ResultOfMethodCallIgnored
        f.delete();
    }
}
