// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client.launcher;

import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.os.Build;

/** The installed Minecraft, as far as the launcher needs it: version and where it came from. */
public final class GameInfo {
    public final String versionName;
    public final long versionCode;
    /** Package name of the installer (com.android.vending for Google Play); null when unknown. */
    public final String installer;

    private GameInfo(String versionName, long versionCode, String installer) {
        this.versionName = versionName;
        this.versionCode = versionCode;
        this.installer = installer;
    }

    /** Null when Minecraft is not installed (or hidden from us: see {@code <queries>} in the manifest). */
    @SuppressWarnings("deprecation")
    public static GameInfo find(PackageManager pm) {
        try {
            PackageInfo info = pm.getPackageInfo(GameVersion.PACKAGE, 0);
            long code = Build.VERSION.SDK_INT >= 28 ? info.getLongVersionCode() : info.versionCode;
            String installer = null;
            try {
                if (Build.VERSION.SDK_INT >= 30) {
                    installer = pm.getInstallSourceInfo(GameVersion.PACKAGE).getInstallingPackageName();
                } else {
                    installer = pm.getInstallerPackageName(GameVersion.PACKAGE);
                }
            } catch (Exception ignored) {
                // the source is only shown, never needed
            }
            return new GameInfo(info.versionName == null ? "" : info.versionName, code, installer);
        } catch (PackageManager.NameNotFoundException e) {
            return null;
        }
    }

    public GameVersion.Status status() {
        return GameVersion.check(true, versionName);
    }
}
