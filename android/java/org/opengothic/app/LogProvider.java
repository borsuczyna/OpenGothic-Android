package org.opengothic.app;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;

import java.io.File;
import java.io.FileNotFoundException;

/**
 * Gives the ZIP of the logs (Logs.share) to the application that the player sends it with (mail, a messenger), read only.
 * It serves the files of the folder "logs" of the cache of the application by their name and nothing else; the receiver
 * gets the right to read the one file of the intent (FLAG_GRANT_READ_URI_PERMISSION). It is not exported.
 */
public final class LogProvider extends ContentProvider {
    static final String AUTHORITY = "org.opengothic.mobile.logs";

    static Uri uriOf(File file) {
        return Uri.parse("content://" + AUTHORITY + "/" + Uri.encode(file.getName()));
    }

    static File folder(android.content.Context c) {
        return new File(c.getCacheDir(), "logs");
    }

    private File fileOf(Uri uri) throws FileNotFoundException {
        String name = uri.getLastPathSegment();
        // a name of the folder only: no path, no way out of it
        if (getContext() == null || name == null || name.isEmpty() || name.contains("/") || name.contains("\\") || name.startsWith("."))
            throw new FileNotFoundException(String.valueOf(uri));
        File f = new File(folder(getContext()), name);
        if (!f.isFile())
            throw new FileNotFoundException(String.valueOf(uri));
        return f;
    }

    @Override
    public boolean onCreate() {
        return true;
    }

    @Override
    public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        if (!"r".equals(mode))
            throw new FileNotFoundException("read only");
        return ParcelFileDescriptor.open(fileOf(uri), ParcelFileDescriptor.MODE_READ_ONLY);
    }

    @Override
    public String getType(Uri uri) {
        String name = uri.getLastPathSegment();
        return name != null && name.endsWith(".zip") ? "application/zip" : "text/plain";
    }

    // the name and the size of the file: the mail and the messengers ask for them before they attach it
    @Override
    public Cursor query(Uri uri, String[] projection, String selection, String[] selectionArgs, String sortOrder) {
        File f;
        try {
            f = fileOf(uri);
        } catch (FileNotFoundException e) {
            return null;
        }
        String[] cols = projection != null ? projection : new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE};
        MatrixCursor c = new MatrixCursor(cols, 1);
        Object[] row = new Object[cols.length];
        for (int i = 0; i < cols.length; ++i) {
            if (OpenableColumns.DISPLAY_NAME.equals(cols[i]))
                row[i] = f.getName();
            else if (OpenableColumns.SIZE.equals(cols[i]))
                row[i] = f.length();
        }
        c.addRow(row);
        return c;
    }

    @Override
    public Uri insert(Uri uri, ContentValues values) {
        throw new UnsupportedOperationException("read only");
    }

    @Override
    public int delete(Uri uri, String selection, String[] selectionArgs) {
        throw new UnsupportedOperationException("read only");
    }

    @Override
    public int update(Uri uri, ContentValues values, String selection, String[] selectionArgs) {
        throw new UnsupportedOperationException("read only");
    }
}
