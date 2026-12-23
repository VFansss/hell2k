// SPDX-License-Identifier: AGPL-3.0-only
package org.hell2k.app;

import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.CancellationSignal;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.provider.DocumentsContract.Root;
import android.provider.DocumentsProvider;
import android.webkit.MimeTypeMap;

import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.util.Locale;

/** Shows the Memory Card in Android's file picker, so that players can copy their saves. Game files stay hidden. */
public final class SaveDocumentsProvider extends DocumentsProvider {
    private static final String[] ROOT_COLUMNS = {
            Root.COLUMN_ROOT_ID, Root.COLUMN_DOCUMENT_ID, Root.COLUMN_TITLE, Root.COLUMN_SUMMARY,
            Root.COLUMN_ICON, Root.COLUMN_FLAGS};
    private static final String[] DOCUMENT_COLUMNS = {
            Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE,
            Document.COLUMN_SIZE, Document.COLUMN_LAST_MODIFIED, Document.COLUMN_FLAGS};

    @Override
    public boolean onCreate() {
        return true;
    }

    private Context context() {
        Context ctx = getContext();
        if (ctx == null) throw new IllegalStateException("Provider not attached");
        return ctx;
    }

    private File root() {
        return GameFiles.ms0Dir(context());
    }

    private File existing(String id) throws FileNotFoundException {
        File file = SavePaths.resolve(root(), id);
        if (!file.exists()) throw new FileNotFoundException("No longer there: " + id);
        return file;
    }

    /** The debug app is installed next to the public one: each needs its own address. */
    private String authority() {
        return context().getPackageName() + ".saves";
    }

    private Uri childrenUri(String folderId) {
        return DocumentsContract.buildChildDocumentsUri(authority(), folderId);
    }

    private void changedIn(File folder) throws FileNotFoundException {
        context().getContentResolver().notifyChange(childrenUri(SavePaths.idOf(root(), folder)), null);
    }

    @Override
    public Cursor queryRoots(String[] projection) {
        ApplicationInfo app = context().getApplicationInfo();
        boolean debug = (app.flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0;
        MatrixCursor cursor = new MatrixCursor(projection != null ? projection : ROOT_COLUMNS);
        cursor.newRow()
                .add(Root.COLUMN_ROOT_ID, SavePaths.ROOT_ID)
                .add(Root.COLUMN_DOCUMENT_ID, SavePaths.ROOT_ID)
                .add(Root.COLUMN_TITLE, app.loadLabel(context().getPackageManager()) + (debug ? " (debug)" : ""))
                .add(Root.COLUMN_SUMMARY, "Memory Card")
                .add(Root.COLUMN_ICON, R.mipmap.ic_launcher)
                .add(Root.COLUMN_FLAGS, Root.FLAG_LOCAL_ONLY | Root.FLAG_SUPPORTS_CREATE | Root.FLAG_SUPPORTS_IS_CHILD);
        return cursor;
    }

    @Override
    public Cursor queryDocument(String id, String[] projection) throws FileNotFoundException {
        MatrixCursor cursor = new MatrixCursor(projection != null ? projection : DOCUMENT_COLUMNS);
        addRow(cursor, existing(id));
        return cursor;
    }

    @Override
    public Cursor queryChildDocuments(String folderId, String[] projection, String sortOrder)
            throws FileNotFoundException {
        MatrixCursor cursor = new MatrixCursor(projection != null ? projection : DOCUMENT_COLUMNS);
        File[] files = existing(folderId).listFiles();
        if (files != null) {
            for (File file : files) addRow(cursor, file);
        }
        cursor.setNotificationUri(context().getContentResolver(), childrenUri(folderId));
        return cursor;
    }

    private void addRow(MatrixCursor cursor, File file) throws FileNotFoundException {
        String id = SavePaths.idOf(root(), file);
        boolean top = id.equals(SavePaths.ROOT_ID);
        int flags = file.isDirectory() ? Document.FLAG_DIR_SUPPORTS_CREATE : Document.FLAG_SUPPORTS_WRITE;
        if (!top) flags |= Document.FLAG_SUPPORTS_DELETE | Document.FLAG_SUPPORTS_RENAME;
        cursor.newRow()
                .add(Document.COLUMN_DOCUMENT_ID, id)
                .add(Document.COLUMN_DISPLAY_NAME, top ? "Memory Card" : file.getName())
                .add(Document.COLUMN_MIME_TYPE, mimeType(file))
                .add(Document.COLUMN_SIZE, file.isDirectory() ? null : file.length())
                .add(Document.COLUMN_LAST_MODIFIED, file.lastModified())
                .add(Document.COLUMN_FLAGS, flags);
    }

    private static String mimeType(File file) {
        if (file.isDirectory()) return Document.MIME_TYPE_DIR;
        String name = file.getName();
        String extension = name.substring(name.lastIndexOf('.') + 1).toLowerCase(Locale.ROOT);
        String type = MimeTypeMap.getSingleton().getMimeTypeFromExtension(extension);
        return type != null ? type : "application/octet-stream";
    }

    @Override
    public String getDocumentType(String id) throws FileNotFoundException {
        return mimeType(existing(id));
    }

    @Override
    public boolean isChildDocument(String parentId, String id) {
        try {
            String parent = SavePaths.idOf(root(), SavePaths.resolve(root(), parentId));
            return SavePaths.idOf(root(), SavePaths.resolve(root(), id)).startsWith(parent + "/");
        } catch (FileNotFoundException e) {
            return false;
        }
    }

    @Override
    public ParcelFileDescriptor openDocument(String id, String mode, CancellationSignal signal)
            throws FileNotFoundException {
        return ParcelFileDescriptor.open(existing(id), ParcelFileDescriptor.parseMode(mode));
    }

    @Override
    public String createDocument(String folderId, String mimeType, String name) throws FileNotFoundException {
        File folder = existing(folderId);
        File file = SavePaths.newChild(folder, name);
        try {
            boolean made = Document.MIME_TYPE_DIR.equals(mimeType) ? file.mkdir() : file.createNewFile();
            if (!made) throw new FileNotFoundException("Cannot create " + name);
        } catch (IOException e) {
            throw new FileNotFoundException("Cannot create " + name + ": " + e.getMessage());
        }
        changedIn(folder);
        return SavePaths.idOf(root(), file);
    }

    @Override
    public String renameDocument(String id, String name) throws FileNotFoundException {
        File file = notTheCardItself(id);
        if (file.getName().equals(name)) return id;
        File renamed = SavePaths.newChild(file.getParentFile(), name);
        if (!file.renameTo(renamed)) throw new FileNotFoundException("Cannot rename " + id);
        revokeDocumentPermission(id);
        changedIn(renamed.getParentFile());
        return SavePaths.idOf(root(), renamed);
    }

    @Override
    public void deleteDocument(String id) throws FileNotFoundException {
        File file = notTheCardItself(id);
        GameFiles.deleteRecursive(file);
        if (file.exists()) throw new FileNotFoundException("Cannot delete " + id);
        revokeDocumentPermission(id);
        changedIn(file.getParentFile());
    }

    private File notTheCardItself(String id) throws FileNotFoundException {
        File file = existing(id);
        if (SavePaths.idOf(root(), file).equals(SavePaths.ROOT_ID)) {
            throw new FileNotFoundException("The Memory Card itself cannot be changed");
        }
        return file;
    }
}
