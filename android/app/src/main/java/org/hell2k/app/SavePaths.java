// SPDX-License-Identifier: AGPL-3.0-only
package org.hell2k.app;

import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;

/**
 * Turns the document IDs that other apps send into files, and refuses everything outside the Memory Card.
 * No Android classes here: tests/test_android_saves.py runs this file on a plain JDK.
 */
final class SavePaths {
    static final String ROOT_ID = "ms0";

    private SavePaths() {}

    /** "ms0" is the Memory Card itself, "ms0/PSP/SAVEDATA" a folder inside it. */
    static File resolve(File root, String id) throws FileNotFoundException {
        if (id == null || !(id.equals(ROOT_ID) || id.startsWith(ROOT_ID + "/"))) {
            throw new FileNotFoundException("Unknown document: " + id);
        }
        File file = new File(root, id.substring(ROOT_ID.length()));
        idOf(root, file);
        return file;
    }

    /** Fails when the file, once "..", links and the like are followed, is not in the Memory Card. */
    static String idOf(File root, File file) throws FileNotFoundException {
        try {
            String top = root.getCanonicalPath();
            String path = file.getCanonicalPath();
            if (path.equals(top)) return ROOT_ID;
            if (path.startsWith(top + File.separator)) {
                return ROOT_ID + path.substring(top.length()).replace(File.separatorChar, '/');
            }
        } catch (IOException ignored) {
            // Reported below: a path that cannot be followed is not ours.
        }
        throw new FileNotFoundException("Outside the Memory Card: " + file.getName());
    }

    /** A free name in the folder: "SAVE.BIN", then "SAVE (1).BIN". Never replaces a file. */
    static File newChild(File folder, String name) throws FileNotFoundException {
        if (name == null || name.isEmpty() || name.equals(".") || name.equals("..")
                || name.indexOf('/') >= 0 || name.indexOf('\\') >= 0 || name.indexOf('\0') >= 0) {
            throw new FileNotFoundException("Invalid name");
        }
        int dot = name.lastIndexOf('.');
        String stem = dot > 0 ? name.substring(0, dot) : name;
        String extension = dot > 0 ? name.substring(dot) : "";
        File file = new File(folder, name);
        for (int i = 1; file.exists(); i++) {
            file = new File(folder, stem + " (" + i + ")" + extension);
        }
        return file;
    }
}
