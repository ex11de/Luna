// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client.launcher;

import java.util.Locale;

/** Formatting of the numbers the in-game menu shows (pure Java: checked on a plain JVM). */
public final class Stats {
    private Stats() {}

    /** 3725000 ms -> "1:02:05"; under an hour -> "02:05". */
    public static String duration(long ms) {
        long s = Math.max(0, ms) / 1000;
        long h = s / 3600;
        long m = (s / 60) % 60;
        long sec = s % 60;
        if (h > 0) return String.format(Locale.ROOT, "%d:%02d:%02d", h, m, sec);
        return String.format(Locale.ROOT, "%02d:%02d", m, sec);
    }

    /** Battery temperature as Android reports it (tenths of a degree): 345 -> "34.5 °C" (decimal comma for ru). */
    public static String temperature(int tenths, Locale locale) {
        return String.format(locale, "%.1f °C", tenths / 10.0);
    }

    /** Bytes -> gigabytes with one decimal: "2.1". */
    public static String gigabytes(long bytes, Locale locale) {
        return String.format(locale, "%.1f", bytes / (1024.0 * 1024.0 * 1024.0));
    }

    /** Battery percent from the sticky battery intent, or -1 when the numbers are missing. */
    public static int percent(int level, int scale) {
        if (level < 0 || scale <= 0) return -1;
        return Math.max(0, Math.min(100, Math.round(level * 100f / scale)));
    }
}
