// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client.launcher;

import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;

/**
 * Talks to the installed Minecraft through its normal doors only: its launcher icon and its own
 * "open a .mcpack" handling. The game is never modified.
 */
public final class MinecraftLauncher {
    private MinecraftLauncher() {}

    /** The intent of the game's launcher icon; null when the game is not installed. */
    public static Intent launchIntent(PackageManager pm) {
        return pm.getLaunchIntentForPackage(GameVersion.PACKAGE);
    }

    /**
     * An intent that asks Minecraft itself to import one stored pack (the same thing that happens when
     * the pack is opened from a file manager with "Open with Minecraft"). Returns null when the game
     * does not declare a screen that accepts it: that is checked, not assumed.
     */
    @SuppressWarnings("deprecation")
    public static Intent importIntent(Context context, String packFileName) {
        PackageManager pm = context.getPackageManager();
        Uri uri = PackProvider.uriFor(packFileName);
        String[] types = {"application/octet-stream", null};  // null: let the provider's getType() decide
        for (String type : types) {
            Intent intent = baseView(uri, type);
            intent.setPackage(GameVersion.PACKAGE);
            if (!pm.queryIntentActivities(intent, 0).isEmpty()) return intent;
        }
        return null;
    }

    /** Fallback for a game that does not resolve above: the system list of apps that open the file. */
    public static Intent chooserFor(String packFileName, String title) {
        Intent view = baseView(PackProvider.uriFor(packFileName), "application/octet-stream");
        return Intent.createChooser(view, title).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
    }

    private static Intent baseView(Uri uri, String type) {
        Intent intent = new Intent(Intent.ACTION_VIEW);
        if (type != null) intent.setDataAndType(uri, type);
        else intent.setData(uri);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_ACTIVITY_NEW_TASK);
        return intent;
    }
}
