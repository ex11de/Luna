// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client.launcher;

/** The colors of one theme (ARGB ints, no Android classes: the contrast is checked on a plain JVM). */
public final class Palette {
    public final boolean dark;
    public final int bg;
    public final int surface;
    public final int border;
    public final int text;
    public final int dim;
    public final int accent;
    public final int onAccent;
    public final int good;
    public final int bad;

    private Palette(boolean dark, int bg, int surface, int border, int text, int dim, int accent, int onAccent, int good, int bad) {
        this.dark = dark;
        this.bg = bg;
        this.surface = surface;
        this.border = border;
        this.text = text;
        this.dim = dim;
        this.accent = accent;
        this.onAccent = onAccent;
        this.good = good;
        this.bad = bad;
    }

    /** Black, minimal: white is the only accent. */
    public static Palette dark() {
        return new Palette(true, 0xFF000000, 0xFF0D0D0D, 0xFF2A2A2A, 0xFFF5F5F5, 0xFF8C8C8C, 0xFFFFFFFF, 0xFF000000, 0xFF4ADE80, 0xFFFF6B6B);
    }

    public static Palette light() {
        return new Palette(false, 0xFFFFFFFF, 0xFFF6F6F6, 0xFFE0E0E0, 0xFF0A0A0A, 0xFF6E6E6E, 0xFF000000, 0xFFFFFFFF, 0xFF15803D, 0xFFC62828);
    }

    /** {@code themePref}: "dark" (default), "light" or "system". */
    public static Palette forMode(String themePref, boolean systemIsDark) {
        if ("light".equals(themePref)) return light();
        if ("system".equals(themePref)) return systemIsDark ? dark() : light();
        return dark();
    }

    /** WCAG contrast ratio of two opaque colors (1..21). */
    public static double contrast(int a, int b) {
        double la = luminance(a);
        double lb = luminance(b);
        double hi = Math.max(la, lb);
        double lo = Math.min(la, lb);
        return (hi + 0.05) / (lo + 0.05);
    }

    private static double luminance(int argb) {
        return 0.2126 * channel((argb >> 16) & 0xFF) + 0.7152 * channel((argb >> 8) & 0xFF) + 0.0722 * channel(argb & 0xFF);
    }

    private static double channel(int c) {
        double v = c / 255.0;
        return v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4);
    }
}
