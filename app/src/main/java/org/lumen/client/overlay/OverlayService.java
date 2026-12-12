// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client.overlay;

import android.app.ActivityManager;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.graphics.Color;
import android.graphics.PixelFormat;
import android.graphics.drawable.GradientDrawable;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.SystemClock;
import android.provider.Settings;
import android.text.format.DateFormat;
import android.util.DisplayMetrics;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;
import android.widget.Toast;

import org.lumen.client.launcher.I18n;
import org.lumen.client.launcher.LauncherActivity;
import org.lumen.client.launcher.Palette;
import org.lumen.client.launcher.Prefs;
import org.lumen.client.launcher.Stats;
import org.lumen.client.launcher.Widgets;

import java.util.Date;

/**
 * Lumen's menu over the running game. Three small system windows, nothing inside Minecraft:
 * a screen dimmer (touches pass through it), the floating "L" button, and the menu panel.
 * Needs the "Display over other apps" permission. The launcher stops this service when the player
 * comes back to Lumen, and starts it again when the game is launched from Lumen.
 */
public final class OverlayService extends Service {
    private static final int[] BUTTON_DP = {44, 52, 64};

    private WindowManager wm;
    private Handler handler;
    private Prefs prefs;
    private I18n t;
    private Widgets w;
    private Palette palette;
    private long startedAt;
    private long nextBreakAt;

    private View dimView;
    private WindowManager.LayoutParams dimLp;
    private TextView buttonView;
    private WindowManager.LayoutParams buttonLp;
    private View panelView;
    private WindowManager.LayoutParams panelLp;
    private boolean panelShown;
    private TextView valSession;
    private TextView valClock;
    private TextView valBattery;
    private TextView valMemory;
    private TextView dimLabel;

    private final Runnable tick = new Runnable() {
        @Override
        public void run() {
            onTick();
        }
    };

    /** Starts a fresh session (the play-time counter begins at zero). */
    public static void restart(Context context) {
        context.stopService(new Intent(context, OverlayService.class));
        context.startService(new Intent(context, OverlayService.class));
    }

    public static void stop(Context context) {
        context.stopService(new Intent(context, OverlayService.class));
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public void onCreate() {
        super.onCreate();
        wm = (WindowManager) getSystemService(WINDOW_SERVICE);
        handler = new Handler(Looper.getMainLooper());
        prefs = new Prefs(this);
        t = prefs.i18n();
        palette = Palette.forMode(prefs.theme(), (getResources().getConfiguration().uiMode & android.content.res.Configuration.UI_MODE_NIGHT_MASK)
                == android.content.res.Configuration.UI_MODE_NIGHT_YES);
        w = new Widgets(this, palette);
        startedAt = SystemClock.elapsedRealtime();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        if (!Settings.canDrawOverlays(this)) {
            Toast.makeText(this, t.t("ov.noperm"), Toast.LENGTH_LONG).show();
            stopSelf();
            return START_NOT_STICKY;
        }
        if (buttonView == null) {
            try {
                showWindows();
            } catch (RuntimeException e) {
                removeWindows();
                Toast.makeText(this, t.t("overlay.fail", String.valueOf(e.getMessage())), Toast.LENGTH_LONG).show();
                stopSelf();
                return START_NOT_STICKY;
            }
        }
        return START_STICKY;
    }

    @Override
    public void onDestroy() {
        removeWindows();
        handler.removeCallbacksAndMessages(null);  // after the windows: hidePanel() may post a tick
        super.onDestroy();
    }

    @Override
    public void onConfigurationChanged(android.content.res.Configuration newConfig) {
        super.onConfigurationChanged(newConfig);  // the game turns the screen: keep the button and the panel on it
        if (buttonView != null) {
            clampButton();
            wm.updateViewLayout(buttonView, buttonLp);
        }
        if (panelShown) layoutPanel();
    }

    // ================================================================================ windows

    private int overlayType() {
        return WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY;
    }

    private void showWindows() {
        // The dimmer first, so that the button and the panel are drawn above it.
        dimView = new View(this);
        dimView.setBackgroundColor(Color.BLACK);
        dimLp = new WindowManager.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT, overlayType(),
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE
                        | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS,
                PixelFormat.TRANSLUCENT);
        if (Build.VERSION.SDK_INT >= 28) dimLp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        dimLp.alpha = prefs.dim() / 100f;
        wm.addView(dimView, dimLp);

        final int size = w.dp(BUTTON_DP[prefs.buttonSize()]);
        buttonView = new TextView(this);
        buttonView.setText("L");
        buttonView.setGravity(Gravity.CENTER);
        buttonView.setTextSize(18);
        buttonView.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
        buttonView.setTextColor(palette.onAccent);
        GradientDrawable circle = new GradientDrawable();
        circle.setShape(GradientDrawable.OVAL);
        circle.setColor(palette.accent);
        circle.setStroke(Math.max(1, w.dp(1)), palette.border);
        buttonView.setBackground(circle);
        buttonView.setAlpha(0.92f);
        buttonLp = new WindowManager.LayoutParams(size, size, overlayType(),
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS,
                PixelFormat.TRANSLUCENT);
        buttonLp.gravity = Gravity.TOP | Gravity.START;
        DisplayMetrics dm = getResources().getDisplayMetrics();
        buttonLp.x = prefs.buttonX() >= 0 ? prefs.buttonX() : w.dp(12);
        buttonLp.y = prefs.buttonY() >= 0 ? prefs.buttonY() : dm.heightPixels / 3;
        clampButton();
        buttonView.setOnTouchListener(new DragListener());
        wm.addView(buttonView, buttonLp);

        long breakMs = prefs.breakMinutes() * 60_000L;
        nextBreakAt = breakMs > 0 ? breakMs : Long.MAX_VALUE;
        handler.postDelayed(tick, 15_000);
    }

    private void removeWindows() {
        hidePanel();
        removeQuietly(buttonView);
        removeQuietly(dimView);
        buttonView = null;
        dimView = null;
    }

    private void removeQuietly(View v) {
        if (v == null) return;
        try {
            wm.removeViewImmediate(v);
        } catch (RuntimeException ignored) {
            // already gone
        }
    }

    private void clampButton() {
        DisplayMetrics dm = getResources().getDisplayMetrics();
        buttonLp.x = Math.max(0, Math.min(buttonLp.x, dm.widthPixels - buttonLp.width));
        buttonLp.y = Math.max(0, Math.min(buttonLp.y, dm.heightPixels - buttonLp.height));
    }

    /** Drag the button anywhere; a tap without moving opens or closes the panel. */
    private final class DragListener implements View.OnTouchListener {
        private float downX;
        private float downY;
        private int startX;
        private int startY;
        private boolean dragging;

        @Override
        public boolean onTouch(View v, MotionEvent e) {
            switch (e.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    downX = e.getRawX();
                    downY = e.getRawY();
                    startX = buttonLp.x;
                    startY = buttonLp.y;
                    dragging = false;
                    return true;
                case MotionEvent.ACTION_MOVE: {
                    float dx = e.getRawX() - downX;
                    float dy = e.getRawY() - downY;
                    if (!dragging && Math.hypot(dx, dy) > ViewConfiguration.get(OverlayService.this).getScaledTouchSlop()) dragging = true;
                    if (dragging) {
                        buttonLp.x = startX + Math.round(dx);
                        buttonLp.y = startY + Math.round(dy);
                        clampButton();
                        wm.updateViewLayout(buttonView, buttonLp);
                    }
                    return true;
                }
                case MotionEvent.ACTION_UP:
                    if (dragging) prefs.setButtonPosition(buttonLp.x, buttonLp.y);
                    else togglePanel();
                    return true;
                case MotionEvent.ACTION_CANCEL:
                    if (dragging) prefs.setButtonPosition(buttonLp.x, buttonLp.y);
                    return true;
                default:
                    return false;
            }
        }
    }

    // =================================================================================== panel

    private void togglePanel() {
        if (panelShown) hidePanel();
        else showPanel();
    }

    private void showPanel() {
        panelView = buildPanel();
        panelLp = new WindowManager.LayoutParams(0, 0, overlayType(),
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE | WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL,
                PixelFormat.TRANSLUCENT);
        panelLp.gravity = Gravity.CENTER;
        sizePanel();
        wm.addView(panelView, panelLp);
        panelShown = true;
        refreshValues();
        handler.removeCallbacks(tick);
        handler.postDelayed(tick, 1000);
    }

    private void hidePanel() {
        if (panelView != null) removeQuietly(panelView);
        panelView = null;
        panelShown = false;
        if (handler != null && buttonView != null) {
            handler.removeCallbacks(tick);
            handler.postDelayed(tick, 15_000);
        }
    }

    /** The panel is 300 dp wide and as tall as its content, but never taller than 90% of the screen (landscape!). */
    private void sizePanel() {
        DisplayMetrics dm = getResources().getDisplayMetrics();
        int width = Math.min(w.dp(300), dm.widthPixels - w.dp(24));
        panelView.measure(View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY), View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED));
        panelLp.width = width;
        panelLp.height = Math.min(panelView.getMeasuredHeight(), Math.round(dm.heightPixels * 0.9f));
    }

    private void layoutPanel() {
        if (panelView == null) return;
        sizePanel();
        wm.updateViewLayout(panelView, panelLp);
    }

    private View buildPanel() {
        LinearLayout card = w.card();

        LinearLayout header = new LinearLayout(this);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        TextView title = w.text("Lumen", 20, palette.text, true);
        header.addView(title, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        TextView close = w.text("×", 26, palette.dim, false);
        close.setPadding(w.dp(12), 0, w.dp(4), 0);
        close.setOnClickListener(v -> hidePanel());
        header.addView(close);
        card.addView(header);

        valSession = value();
        valClock = value();
        valBattery = value();
        valMemory = value();
        card.addView(statRow(t.t("ov.session"), valSession), w.spaced(12));
        card.addView(statRow(t.t("ov.clock"), valClock), w.spaced(8));
        card.addView(statRow(t.t("ov.battery"), valBattery), w.spaced(8));
        card.addView(statRow(t.t("ov.memory"), valMemory), w.spaced(8));

        dimLabel = w.text(t.t("ov.dim", prefs.dim()), 13, palette.dim, false);
        card.addView(dimLabel, w.spaced(16));
        card.addView(w.slider(Prefs.MAX_DIM, prefs.dim(), new SeekBar.OnSeekBarChangeListener() {
            @Override
            public void onProgressChanged(SeekBar bar, int progress, boolean fromUser) {
                if (!fromUser) return;
                prefs.setDim(progress);
                dimLabel.setText(t.t("ov.dim", progress));
                dimLp.alpha = progress / 100f;
                wm.updateViewLayout(dimView, dimLp);
            }

            @Override
            public void onStartTrackingTouch(SeekBar bar) {
            }

            @Override
            public void onStopTrackingTouch(SeekBar bar) {
            }
        }), w.spaced(2));

        Button launcher = w.outline(t.t("ov.launcher"));
        launcher.setOnClickListener(v -> openLauncher());
        card.addView(launcher, w.spaced(14));
        Button off = w.outline(t.t("ov.disable"));
        off.setOnClickListener(v -> {
            prefs.setOverlay(false);
            stopSelf();
        });
        card.addView(off, w.spaced(8));

        ScrollView scroll = new ScrollView(this);
        scroll.addView(card);
        return scroll;
    }

    private TextView value() {
        TextView v = w.text("", 15, palette.text, true);
        v.setGravity(Gravity.END);
        return v;
    }

    private View statRow(String label, TextView value) {
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.addView(w.text(label, 14, palette.dim, false), new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        row.addView(value, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        return row;
    }

    private void openLauncher() {
        Intent intent = new Intent(this, LauncherActivity.class);
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP | Intent.FLAG_ACTIVITY_CLEAR_TOP);
        try {
            startActivity(intent);
        } catch (RuntimeException e) {
            Toast.makeText(this, String.valueOf(e.getMessage()), Toast.LENGTH_LONG).show();
        }
    }

    // ===================================================================================== data

    private void onTick() {
        long elapsed = SystemClock.elapsedRealtime() - startedAt;
        if (elapsed >= nextBreakAt) {
            Toast.makeText(this, t.t("ov.break", (int) (elapsed / 60_000L)), Toast.LENGTH_LONG).show();
            long step = prefs.breakMinutes() * 60_000L;
            nextBreakAt = step > 0 ? nextBreakAt + step : Long.MAX_VALUE;
        }
        if (panelShown) refreshValues();
        handler.postDelayed(tick, panelShown ? 1000 : 15_000);
    }

    private void refreshValues() {
        valSession.setText(Stats.duration(SystemClock.elapsedRealtime() - startedAt));
        valClock.setText(DateFormat.getTimeFormat(this).format(new Date()));

        Intent b = registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
        String battery = "?";
        if (b != null) {
            int percent = Stats.percent(b.getIntExtra(BatteryManager.EXTRA_LEVEL, -1), b.getIntExtra(BatteryManager.EXTRA_SCALE, -1));
            int temp = b.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, Integer.MIN_VALUE);
            int status = b.getIntExtra(BatteryManager.EXTRA_STATUS, -1);
            StringBuilder sb = new StringBuilder();
            if (percent >= 0) sb.append(percent).append('%');
            if (temp != Integer.MIN_VALUE) sb.append(sb.length() > 0 ? " · " : "").append(Stats.temperature(temp, t.locale()));
            if (status == BatteryManager.BATTERY_STATUS_CHARGING) sb.append(sb.length() > 0 ? " · " : "").append(t.t("ov.charging"));
            if (sb.length() > 0) battery = sb.toString();
        }
        valBattery.setText(battery);

        ActivityManager.MemoryInfo mi = new ActivityManager.MemoryInfo();
        ((ActivityManager) getSystemService(ACTIVITY_SERVICE)).getMemoryInfo(mi);
        valMemory.setText(t.t("ov.memory.value", Stats.gigabytes(mi.availMem, t.locale()), Stats.gigabytes(mi.totalMem, t.locale())));
    }
}
