// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client.launcher;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.CompoundButton;
import android.widget.LinearLayout;
import android.widget.SeekBar;
import android.widget.Switch;
import android.widget.TextView;

import java.util.function.IntConsumer;

/** The few widgets of the minimal design, drawn from one {@link Palette}. Used by the launcher and the in-game menu. */
public final class Widgets {
    private final Context context;
    public final Palette palette;
    private final float density;

    public Widgets(Context context, Palette palette) {
        this.context = context;
        this.palette = palette;
        this.density = context.getResources().getDisplayMetrics().density;
    }

    public int dp(int value) {
        return Math.round(value * density);
    }

    public TextView text(String s, int sp, int color, boolean bold) {
        TextView t = new TextView(context);
        t.setText(s);
        t.setTextSize(sp);
        t.setTextColor(color);
        if (bold) t.setTypeface(Typeface.DEFAULT_BOLD);
        return t;
    }

    public LinearLayout card() {
        LinearLayout c = new LinearLayout(context);
        c.setOrientation(LinearLayout.VERTICAL);
        c.setPadding(dp(16), dp(16), dp(16), dp(16));
        c.setBackground(rounded(palette.surface, palette.border, 16));
        return c;
    }

    /** White (on black) or black (on white) filled button. */
    public Button primary(String label) {
        return button(label, palette.accent, palette.onAccent, palette.accent);
    }

    public Button outline(String label) {
        return button(label, 0x00000000, palette.text, palette.border);
    }

    private Button button(String label, int fill, int textColor, int stroke) {
        Button b = new Button(context);
        b.setText(label);
        b.setAllCaps(false);
        b.setTextSize(15);
        b.setTextColor(textColor);
        b.setStateListAnimator(null);
        b.setBackground(rounded(fill, stroke, 12));
        b.setPadding(dp(16), dp(13), dp(16), dp(13));
        return b;
    }

    public GradientDrawable rounded(int fill, int stroke, int radiusDp) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(fill);
        d.setCornerRadius(dp(radiusDp));
        d.setStroke(Math.max(1, dp(1)), stroke);
        return d;
    }

    public View divider() {
        View v = new View(context);
        v.setBackgroundColor(palette.border);
        v.setLayoutParams(new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, Math.max(1, dp(1))));
        return v;
    }

    /** A row of choices: the selected one is filled. {@code onPick} gets the index of the tapped choice. */
    public LinearLayout segmented(String[] labels, int selected, IntConsumer onPick) {
        LinearLayout row = new LinearLayout(context);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setBackground(rounded(0x00000000, palette.border, 12));
        row.setPadding(dp(3), dp(3), dp(3), dp(3));
        final TextView[] chips = new TextView[labels.length];
        for (int i = 0; i < labels.length; ++i) {
            final int index = i;
            TextView chip = text(labels[i], 14, palette.dim, true);
            chip.setGravity(Gravity.CENTER);
            chip.setPadding(dp(4), dp(10), dp(4), dp(10));
            chip.setMaxLines(1);
            chip.setOnClickListener(v -> {
                style(chips, index);
                onPick.accept(index);
            });
            chips[i] = chip;
            row.addView(chip, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        }
        style(chips, selected);
        return row;
    }

    private void style(TextView[] chips, int selected) {
        for (int i = 0; i < chips.length; ++i) {
            boolean on = i == selected;
            chips[i].setTextColor(on ? palette.onAccent : palette.dim);
            chips[i].setBackground(on ? rounded(palette.accent, palette.accent, 9) : null);
        }
    }

    /** Title with a short explanation on the left, a switch on the right. */
    public LinearLayout switchRow(String title, String description, boolean checked, CompoundButton.OnCheckedChangeListener listener) {
        LinearLayout row = new LinearLayout(context);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout left = new LinearLayout(context);
        left.setOrientation(LinearLayout.VERTICAL);
        left.addView(text(title, 15, palette.text, true));
        if (description != null) {
            TextView d = text(description, 13, palette.dim, false);
            d.setPadding(0, dp(3), dp(8), 0);
            left.addView(d);
        }
        row.addView(left, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        Switch sw = new Switch(context);
        sw.setChecked(checked);
        int[][] states = {{android.R.attr.state_checked}, {}};
        sw.setThumbTintList(new ColorStateList(states, new int[]{palette.accent, palette.dim}));
        sw.setTrackTintList(new ColorStateList(states, new int[]{palette.dim, palette.border}));
        sw.setOnCheckedChangeListener(listener);
        row.addView(sw);
        return row;
    }

    public SeekBar slider(int max, int value, SeekBar.OnSeekBarChangeListener listener) {
        SeekBar bar = new SeekBar(context);
        bar.setMax(max);
        bar.setProgress(value);
        bar.setProgressTintList(ColorStateList.valueOf(palette.accent));
        bar.setThumbTintList(ColorStateList.valueOf(palette.accent));
        bar.setProgressBackgroundTintList(ColorStateList.valueOf(palette.border));
        bar.setOnSeekBarChangeListener(listener);
        return bar;
    }

    public LinearLayout.LayoutParams spaced(int topDp) {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.topMargin = dp(topDp);
        return lp;
    }
}
