// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client.launcher;

import android.content.Context;
import android.content.SharedPreferences;

import java.util.Locale;

/** The launcher's settings. Every getter returns a valid value, whatever is stored. */
public final class Prefs {
    public static final int[] BREAK_MINUTES = {0, 30, 60, 90};
    public static final int MAX_DIM = 60;  // percent: Android 12+ lets touches through an overlay only up to 80% opacity

    private static final String FILE = "lumen_launcher";
    private final SharedPreferences sp;

    public Prefs(Context context) {
        sp = context.getApplicationContext().getSharedPreferences(FILE, Context.MODE_PRIVATE);
    }

    public SharedPreferences raw() {
        return sp;
    }

    // language: "auto" | "ru" | "en"
    public String language() {
        String v = sp.getString("lang", I18n.AUTO);
        return I18n.RU.equals(v) || I18n.EN.equals(v) ? v : I18n.AUTO;
    }

    public void setLanguage(String v) {
        sp.edit().putString("lang", v).apply();
    }

    public I18n i18n() {
        return I18n.forPref(language(), Locale.getDefault().getLanguage());
    }

    // theme: "dark" (default) | "light" | "system"
    public String theme() {
        String v = sp.getString("theme", "dark");
        return "light".equals(v) || "system".equals(v) ? v : "dark";
    }

    public void setTheme(String v) {
        sp.edit().putString("theme", v).apply();
    }

    public boolean overlay() {
        return sp.getBoolean("overlay", true);
    }

    public void setOverlay(boolean on) {
        sp.edit().putBoolean("overlay", on).apply();
    }

    /** 0 small, 1 medium (default), 2 large. */
    public int buttonSize() {
        return Math.max(0, Math.min(2, sp.getInt("size", 1)));
    }

    public void setButtonSize(int v) {
        sp.edit().putInt("size", v).apply();
    }

    public int dim() {
        return Math.max(0, Math.min(MAX_DIM, sp.getInt("dim", 0)));
    }

    public void setDim(int percent) {
        sp.edit().putInt("dim", percent).apply();
    }

    /** One of {@link #BREAK_MINUTES}; 0 = off. */
    public int breakMinutes() {
        int v = sp.getInt("break", 0);
        for (int m : BREAK_MINUTES) if (m == v) return v;
        return 0;
    }

    public void setBreakMinutes(int v) {
        sp.edit().putInt("break", v).apply();
    }

    /** Position of the floating button in pixels, or -1 when it was never moved. */
    public int buttonX() {
        return sp.getInt("ov_x", -1);
    }

    public int buttonY() {
        return sp.getInt("ov_y", -1);
    }

    public void setButtonPosition(int x, int y) {
        sp.edit().putInt("ov_x", x).putInt("ov_y", y).apply();
    }
}
