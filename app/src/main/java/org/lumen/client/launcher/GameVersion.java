// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client.launcher;

/**
 * Which Minecraft the launcher agrees to start. No Android classes here, so the rule is tested on a
 * plain JVM (tools/launcher_host_test).
 */
public final class GameVersion {
    public static final String PACKAGE = "com.mojang.minecraftpe";
    /** The one supported version (as Google Play shows it: 26.60.4; the manifest says 1.26.60.4). */
    public static final String SUPPORTED = "1.26.60.4";

    public enum Status { NOT_INSTALLED, WRONG_VERSION, OK }

    private GameVersion() {}

    public static boolean isSupported(String versionName) {
        if (versionName == null) return false;
        String v = versionName.trim();
        return v.equals(SUPPORTED) || v.equals("26.60.4");
    }

    public static Status check(boolean installed, String versionName) {
        if (!installed) return Status.NOT_INSTALLED;
        return isSupported(versionName) ? Status.OK : Status.WRONG_VERSION;
    }

    /** I18n key of the headline of the status card (OK takes the found version as its argument). */
    public static String headKey(Status status) {
        switch (status) {
            case OK:
                return "game.ok.head";
            case WRONG_VERSION:
                return "game.wrong.head";
            default:
                return "game.missing.head";
        }
    }

    /** I18n key of the explanation under the headline (WRONG_VERSION takes found and needed version). */
    public static String detailKey(Status status) {
        switch (status) {
            case OK:
                return "game.ok.detail";
            case WRONG_VERSION:
                return "game.wrong.detail";
            default:
                return "game.missing.detail";
        }
    }

    /** The arguments {@link #detailKey} expects. */
    public static Object[] detailArgs(Status status, String found) {
        switch (status) {
            case OK:
                return new Object[0];
            case WRONG_VERSION:
                return new Object[]{found == null || found.isEmpty() ? "?" : found, SUPPORTED};
            default:
                return new Object[]{SUPPORTED};
        }
    }

    /** A readable name of the installer package, or null when unknown (the caller says "unknown" in its language). */
    public static String installerLabel(String installerPackage) {
        if (installerPackage == null || installerPackage.isEmpty()) return null;
        if (installerPackage.equals("com.android.vending")) return "Google Play";
        return installerPackage;
    }
}
