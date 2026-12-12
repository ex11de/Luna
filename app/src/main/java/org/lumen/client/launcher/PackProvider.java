// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client.launcher;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;

import java.io.File;
import java.io.FileNotFoundException;
import java.util.List;

/**
 * Hands one stored pack to Minecraft for reading. Nothing is exported: Minecraft gets a temporary
 * read permission for the exact URI that Lumen puts into the intent (FLAG_GRANT_READ_URI_PERMISSION).
 * The URI path ends with the file name (content://org.lumen.client.packs/p/Name.mcpack), because the
 * game's intent filters can match on the extension.
 */
public final class PackProvider extends ContentProvider {
    public static final String AUTHORITY = "org.lumen.client.packs";

    public static Uri uriFor(String fileName) {
        return new Uri.Builder().scheme("content").authority(AUTHORITY).appendPath("p").appendPath(fileName).build();
    }

    public static PackInbox inbox(android.content.Context context) {
        return new PackInbox(new File(context.getFilesDir(), "packs"));
    }

    private File resolve(Uri uri) {
        if (getContext() == null) return null;
        List<String> segments = uri.getPathSegments();
        if (segments.size() != 2 || !segments.get(0).equals("p")) return null;
        return inbox(getContext()).file(segments.get(1));
    }

    @Override
    public boolean onCreate() {
        return true;
    }

    @Override
    public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        if (!"r".equals(mode)) throw new FileNotFoundException("read only");
        File f = resolve(uri);
        if (f == null) throw new FileNotFoundException(String.valueOf(uri));
        return ParcelFileDescriptor.open(f, ParcelFileDescriptor.MODE_READ_ONLY);
    }

    @Override
    public Cursor query(Uri uri, String[] projection, String selection, String[] selectionArgs, String sortOrder) {
        File f = resolve(uri);
        if (f == null) return null;
        String[] cols = projection != null ? projection : new String[]{OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE};
        MatrixCursor cursor = new MatrixCursor(cols, 1);
        Object[] row = new Object[cols.length];
        for (int i = 0; i < cols.length; ++i) {
            if (OpenableColumns.DISPLAY_NAME.equals(cols[i])) row[i] = f.getName();
            else if (OpenableColumns.SIZE.equals(cols[i])) row[i] = f.length();
        }
        cursor.addRow(row);
        return cursor;
    }

    @Override
    public String getType(Uri uri) {
        return "application/octet-stream";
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
