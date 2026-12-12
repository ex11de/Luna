// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client.launcher;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.ApplicationInfo;
import android.content.res.Configuration;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.Insets;
import android.graphics.drawable.ColorDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;
import android.widget.Toast;

import org.lumen.client.overlay.OverlayService;

import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Set;

/**
 * The launcher. It does not touch Minecraft: it checks the installed version, starts the game through
 * its normal icon, takes resource packs ("Open with Lumen" / "Choose file") and hands them to the
 * game's own importer, and, if enabled, shows the Lumen menu over the running game (OverlayService).
 */
public final class LauncherActivity extends Activity {
    private static final int REQUEST_PICK = 10;
    private static final String EXTRA_HANDLED = "org.lumen.client.HANDLED";
    private static final String STATE_TAB = "tab";
    private static final String[] TAB_KEYS = {"tab.game", "tab.packs", "tab.settings"};
    private static final int TAB_GAME = 0;
    private static final int TAB_PACKS = 1;
    private static final int TAB_SETTINGS = 2;

    private Prefs prefs;
    private SharedPreferences sp;
    private I18n t;
    private Palette p;
    private Widgets w;
    private PackInbox inbox;
    private GameInfo game;
    private GameVersion.Status gameStatus = GameVersion.Status.NOT_INSTALLED;
    private boolean destroyed;
    private int tab;

    private final TextView[] tabLabels = new TextView[3];
    private final View[] tabBars = new View[3];
    private final View[] pages = new View[3];
    private TextView gameHeadline;
    private TextView gameDetail;
    private TextView gameSource;
    private TextView overlayLine;
    private Button launchButton;
    private Button launchPlainButton;
    private LinearLayout packList;
    private TextView packsStatus;
    private LinearLayout overlayOptions;
    private LinearLayout permissionRow;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        prefs = new Prefs(this);
        p = Palette.forMode(prefs.theme(), systemIsDark());
        setTheme(p.dark ? android.R.style.Theme_Material_NoActionBar : android.R.style.Theme_Material_Light_NoActionBar);
        super.onCreate(savedInstanceState);
        sp = prefs.raw();
        t = prefs.i18n();
        w = new Widgets(this, p);
        inbox = PackProvider.inbox(this);
        tab = savedInstanceState != null ? savedInstanceState.getInt(STATE_TAB, TAB_GAME) : TAB_GAME;
        buildUi();
        showTab(tab);
        refreshAll();
        if (savedInstanceState == null) handleIncoming(getIntent());
    }

    @Override
    protected void onSaveInstanceState(Bundle outState) {
        super.onSaveInstanceState(outState);
        outState.putInt(STATE_TAB, tab);
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        handleIncoming(intent);
    }

    @Override
    protected void onResume() {
        super.onResume();
        OverlayService.stop(this);  // back in Lumen: the in-game session is over
        refreshAll();               // the game may have been updated, the permission granted
    }

    @Override
    protected void onDestroy() {
        destroyed = true;
        super.onDestroy();
    }

    private boolean systemIsDark() {
        return (getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES;
    }

    // ============================================================================== layout

    private void buildUi() {
        final int pad = w.dp(20);
        getWindow().setBackgroundDrawable(new ColorDrawable(p.bg));
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(p.bg);
        root.setPadding(pad, w.dp(24) + pad, pad, pad);
        root.setOnApplyWindowInsetsListener((v, insets) -> {
            int top;
            int bottom;
            if (Build.VERSION.SDK_INT >= 30) {
                Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                top = bars.top;
                bottom = bars.bottom;
            } else {
                top = insets.getSystemWindowInsetTop();
                bottom = insets.getSystemWindowInsetBottom();
            }
            v.setPadding(pad, top + w.dp(12), pad, bottom + w.dp(12));
            return insets;
        });
        systemBars();

        root.addView(w.text("Lumen", 32, p.text, true));
        TextView subtitle = w.text(t.t("app.subtitle"), 14, p.dim, false);
        subtitle.setPadding(0, w.dp(2), 0, w.dp(16));
        root.addView(subtitle);

        LinearLayout tabs = new LinearLayout(this);
        tabs.setOrientation(LinearLayout.HORIZONTAL);
        for (int i = 0; i < 3; ++i) {
            final int index = i;
            TextView label = w.text(t.t(TAB_KEYS[i]), 15, p.dim, true);
            label.setGravity(Gravity.CENTER);
            label.setPadding(0, w.dp(12), 0, w.dp(12));
            label.setSingleLine(true);
            label.setOnClickListener(v -> showTab(index));
            View bar = new View(this);
            LinearLayout column = new LinearLayout(this);
            column.setOrientation(LinearLayout.VERTICAL);
            column.addView(label, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
            column.addView(bar, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, w.dp(2)));
            tabs.addView(column, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            tabLabels[i] = label;
            tabBars[i] = bar;
        }
        root.addView(tabs);
        root.addView(w.divider());

        FrameLayout frame = new FrameLayout(this);
        pages[TAB_GAME] = buildGamePage();
        pages[TAB_PACKS] = buildPacksPage();
        pages[TAB_SETTINGS] = buildSettingsPage();
        for (View page : pages) {
            frame.addView(page, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        }
        root.addView(frame, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        setContentView(root);
    }

    @SuppressWarnings("deprecation")
    private void systemBars() {
        View decor = getWindow().getDecorView();
        int flags = decor.getSystemUiVisibility();
        int light = View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR;
        if (Build.VERSION.SDK_INT >= 26) light |= View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR;
        decor.setSystemUiVisibility(p.dark ? flags & ~light : flags | light);  // dark icons only on the white theme
        getWindow().setStatusBarColor(p.bg);
        getWindow().setNavigationBarColor(p.bg);
    }

    private void showTab(int index) {
        tab = index;
        for (int i = 0; i < 3; ++i) {
            pages[i].setVisibility(i == index ? View.VISIBLE : View.GONE);
            tabLabels[i].setTextColor(i == index ? p.text : p.dim);
            tabBars[i].setBackgroundColor(i == index ? p.accent : Color.TRANSPARENT);
        }
    }

    private ScrollView scrollPage(LinearLayout content) {
        ScrollView scroll = new ScrollView(this);
        content.setPadding(0, w.dp(16), 0, w.dp(16));
        scroll.addView(content);
        return scroll;
    }

    private LinearLayout column() {
        LinearLayout c = new LinearLayout(this);
        c.setOrientation(LinearLayout.VERTICAL);
        return c;
    }

    private TextView section(String title) {
        TextView s = w.text(title, 13, p.dim, true);
        s.setPadding(0, w.dp(24), 0, 0);
        return s;
    }

    // ============================================================================ game tab

    private View buildGamePage() {
        LinearLayout page = column();

        LinearLayout card = w.card();
        gameHeadline = w.text("", 20, p.text, true);
        gameDetail = w.text("", 15, p.dim, false);
        gameDetail.setPadding(0, w.dp(6), 0, 0);
        gameSource = w.text("", 13, p.dim, false);
        gameSource.setPadding(0, w.dp(10), 0, 0);
        card.addView(gameHeadline);
        card.addView(gameDetail);
        card.addView(gameSource);
        page.addView(card);

        launchButton = w.primary(t.t("game.launch"));
        launchButton.setOnClickListener(v -> onLaunch(true));
        page.addView(launchButton, w.spaced(16));

        launchPlainButton = w.outline(t.t("game.launch.plain"));
        launchPlainButton.setOnClickListener(v -> onLaunch(false));
        page.addView(launchPlainButton, w.spaced(8));

        overlayLine = w.text("", 14, p.dim, false);
        overlayLine.setPadding(0, w.dp(16), 0, 0);
        overlayLine.setOnClickListener(v -> showTab(TAB_SETTINGS));
        page.addView(overlayLine);

        TextView note = w.text(t.t("game.note"), 13, p.dim, false);
        note.setPadding(0, w.dp(12), 0, 0);
        page.addView(note);

        if (menuCheckAvailable()) {
            Button demo = w.outline(t.t("debug.menu"));
            demo.setOnClickListener(v -> startActivity(new Intent().setClassName(this, "org.lumen.client.demo.DemoActivity")));
            page.addView(demo, w.spaced(24));
        }
        return scrollPage(page);
    }

    private boolean menuCheckAvailable() {
        if ((getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) == 0) return false;
        try {
            Class.forName("org.lumen.client.demo.DemoActivity");
            return true;
        } catch (ClassNotFoundException e) {
            return false;
        }
    }

    private void refreshAll() {
        refreshGame();
        refreshPacks();
        refreshOverlayUi();
    }

    private void refreshGame() {
        game = GameInfo.find(getPackageManager());
        gameStatus = game == null ? GameVersion.Status.NOT_INSTALLED : game.status();
        String found = game == null ? "" : game.versionName;
        gameHeadline.setText(t.t(GameVersion.headKey(gameStatus), found));
        gameHeadline.setTextColor(gameStatus == GameVersion.Status.OK ? p.good : p.bad);
        gameDetail.setText(t.t(GameVersion.detailKey(gameStatus), GameVersion.detailArgs(gameStatus, found)));
        if (game != null) {
            String installer = GameVersion.installerLabel(game.installer);
            gameSource.setText(t.t("game.info", found.isEmpty() ? "?" : found, game.versionCode, installer == null ? t.t("installer.unknown") : installer));
            gameSource.setVisibility(View.VISIBLE);
        } else {
            gameSource.setVisibility(View.GONE);
        }
        updateLaunchButtons();
    }

    private void updateLaunchButtons() {
        boolean ok = gameStatus == GameVersion.Status.OK;
        int pending = pendingPacks().size();
        launchButton.setEnabled(ok);
        launchButton.setAlpha(ok ? 1f : 0.35f);
        launchButton.setText(pending > 0 ? t.t("game.launch.pending", pending) : t.t("game.launch"));
        launchPlainButton.setVisibility(ok && pending > 0 ? View.VISIBLE : View.GONE);
    }

    /** Re-checks the version right before acting: the game may have been replaced since the screen was drawn. */
    private boolean gameReady() {
        refreshGame();
        if (gameStatus == GameVersion.Status.OK) return true;
        String found = game == null ? "" : game.versionName;
        dialog()
                .setTitle(t.t(GameVersion.headKey(gameStatus), found))
                .setMessage(t.t(GameVersion.detailKey(gameStatus), GameVersion.detailArgs(gameStatus, found)))
                .setPositiveButton(t.t("common.ok"), null)
                .show();
        return false;
    }

    private AlertDialog.Builder dialog() {
        return new AlertDialog.Builder(this, p.dark ? android.R.style.Theme_Material_Dialog_Alert : android.R.style.Theme_Material_Light_Dialog_Alert);
    }

    private void onLaunch(boolean withPacks) {
        if (!gameReady()) return;
        final List<PackInbox.Pack> pending = withPacks ? pendingPacks() : new ArrayList<PackInbox.Pack>();
        if (!pending.isEmpty()) {
            withOverlay(() -> sendPack(pending.get(0)));
            return;
        }
        withOverlay(this::startMinecraft);
    }

    private void startMinecraft() {
        Intent intent = MinecraftLauncher.launchIntent(getPackageManager());
        if (intent == null) {
            toast(t.t("game.launch.none"));
            return;
        }
        try {
            startActivity(intent);
        } catch (ActivityNotFoundException | SecurityException e) {
            toast(t.t("game.launch.fail", String.valueOf(e.getMessage())));
        }
    }

    // ===================================================================== menu over the game

    /** Starts the in-game menu (when enabled and allowed), then runs {@code launch}. */
    private void withOverlay(Runnable launch) {
        if (!prefs.overlay()) {
            launch.run();
            return;
        }
        if (!Settings.canDrawOverlays(this)) {
            dialog()
                    .setTitle(t.t("perm.title"))
                    .setMessage(t.t("perm.msg"))
                    .setPositiveButton(t.t("perm.open"), (d, which) -> openOverlaySettings())
                    .setNegativeButton(t.t("perm.skip"), (d, which) -> launch.run())
                    .show();
            return;
        }
        try {
            OverlayService.restart(this);
        } catch (RuntimeException e) {
            toast(t.t("overlay.fail", String.valueOf(e.getMessage())));  // the game still starts
        }
        launch.run();
    }

    private void openOverlaySettings() {
        try {
            startActivity(new Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION, Uri.parse("package:" + getPackageName())));
        } catch (ActivityNotFoundException e) {
            toast(t.t("perm.fail"));
        }
    }

    private void refreshOverlayUi() {
        boolean on = prefs.overlay();
        boolean granted = Settings.canDrawOverlays(this);
        if (overlayLine != null) {
            overlayLine.setText(t.t(!on ? "game.overlay.off" : granted ? "game.overlay.on" : "game.overlay.perm"));
            overlayLine.setTextColor(!on ? p.dim : granted ? p.good : p.bad);
        }
        if (overlayOptions != null) overlayOptions.setVisibility(on ? View.VISIBLE : View.GONE);
        if (permissionRow != null) permissionRow.setVisibility(on && !granted ? View.VISIBLE : View.GONE);
    }

    // =========================================================================== settings tab

    private View buildSettingsPage() {
        LinearLayout page = column();

        final String[] languages = {I18n.AUTO, I18n.RU, I18n.EN};
        page.addView(section(t.t("set.language")));
        page.addView(w.segmented(new String[]{t.t("lang.auto"), t.t("lang.ru"), t.t("lang.en")}, indexOf(languages, prefs.language()), i -> {
            prefs.setLanguage(languages[i]);
            recreate();
        }), w.spaced(8));

        final String[] themes = {"dark", "light", "system"};
        page.addView(section(t.t("set.theme")));
        page.addView(w.segmented(new String[]{t.t("theme.dark"), t.t("theme.light"), t.t("theme.system")}, indexOf(themes, prefs.theme()), i -> {
            prefs.setTheme(themes[i]);
            recreate();
        }), w.spaced(8));

        page.addView(section(t.t("set.overlay.title")));
        LinearLayout card = w.card();
        card.addView(w.switchRow(t.t("set.overlay.switch"), t.t("set.overlay.desc"), prefs.overlay(), (button, on) -> {
            prefs.setOverlay(on);
            refreshOverlayUi();
        }));

        permissionRow = column();
        TextView need = w.text(t.t("set.overlay.perm"), 13, p.bad, false);
        need.setPadding(0, w.dp(12), 0, 0);
        permissionRow.addView(need);
        Button grant = w.outline(t.t("set.overlay.grant"));
        grant.setOnClickListener(v -> openOverlaySettings());
        permissionRow.addView(grant, w.spaced(8));
        card.addView(permissionRow);

        overlayOptions = column();
        overlayOptions.addView(w.divider(), w.spaced(16));
        overlayOptions.addView(w.text(t.t("set.size"), 14, p.text, true), w.spaced(14));
        overlayOptions.addView(w.segmented(new String[]{t.t("size.s"), t.t("size.m"), t.t("size.l")}, prefs.buttonSize(), i -> prefs.setButtonSize(i)), w.spaced(8));

        final TextView dimLabel = w.text(t.t("set.dim", prefs.dim()), 14, p.text, true);
        overlayOptions.addView(dimLabel, w.spaced(18));
        overlayOptions.addView(w.slider(Prefs.MAX_DIM, prefs.dim(), new SeekBar.OnSeekBarChangeListener() {
            @Override
            public void onProgressChanged(SeekBar bar, int progress, boolean fromUser) {
                dimLabel.setText(t.t("set.dim", progress));
                if (fromUser) prefs.setDim(progress);
            }

            @Override
            public void onStartTrackingTouch(SeekBar bar) {
            }

            @Override
            public void onStopTrackingTouch(SeekBar bar) {
            }
        }), w.spaced(4));

        overlayOptions.addView(w.text(t.t("set.break"), 14, p.text, true), w.spaced(18));
        String[] breakLabels = new String[Prefs.BREAK_MINUTES.length];
        for (int i = 0; i < breakLabels.length; ++i) {
            breakLabels[i] = Prefs.BREAK_MINUTES[i] == 0 ? t.t("break.off") : t.t("break.min", Prefs.BREAK_MINUTES[i]);
        }
        int breakIndex = 0;
        for (int i = 0; i < Prefs.BREAK_MINUTES.length; ++i) if (Prefs.BREAK_MINUTES[i] == prefs.breakMinutes()) breakIndex = i;
        overlayOptions.addView(w.segmented(breakLabels, breakIndex, i -> prefs.setBreakMinutes(Prefs.BREAK_MINUTES[i])), w.spaced(8));
        card.addView(overlayOptions);
        page.addView(card, w.spaced(8));

        page.addView(section(t.t("about.title")));
        TextView about = w.text(t.t("about.version", ownVersion()) + "\n" + t.t("about.note"), 13, p.dim, false);
        about.setPadding(0, w.dp(8), 0, 0);
        page.addView(about);
        return scrollPage(page);
    }

    private static int indexOf(String[] values, String value) {
        for (int i = 0; i < values.length; ++i) if (values[i].equals(value)) return i;
        return 0;
    }

    private String ownVersion() {
        try {
            String v = getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
            return v == null ? "?" : v;
        } catch (Exception e) {
            return "?";
        }
    }

    // ============================================================================= packs tab

    private View buildPacksPage() {
        LinearLayout page = column();

        LinearLayout help = w.card();
        help.addView(w.text(t.t("packs.help.title"), 16, p.text, true));
        TextView steps = w.text(t.t("packs.help.steps"), 14, p.dim, false);
        steps.setPadding(0, w.dp(6), 0, 0);
        help.addView(steps);
        page.addView(help);

        Button pick = w.outline(t.t("packs.pick"));
        pick.setOnClickListener(v -> pickFiles());
        page.addView(pick, w.spaced(12));

        packsStatus = w.text("", 13, p.dim, false);
        packsStatus.setPadding(0, w.dp(10), 0, 0);
        packsStatus.setTextIsSelectable(true);
        page.addView(packsStatus);

        packList = column();
        packList.setPadding(0, w.dp(12), 0, 0);
        page.addView(packList);
        return scrollPage(page);
    }

    private List<PackInbox.Pack> pendingPacks() {
        List<PackInbox.Pack> out = new ArrayList<>();
        for (PackInbox.Pack pack : inbox.list()) if (!isSent(pack)) out.add(pack);
        return out;
    }

    private boolean isSent(PackInbox.Pack pack) {
        return sp.getBoolean("sent:" + pack.fileName, false);
    }

    private void refreshPacks() {
        packList.removeAllViews();
        List<PackInbox.Pack> packs = inbox.list();
        if (packs.isEmpty()) {
            TextView empty = w.text(t.t("packs.none"), 14, p.dim, false);
            empty.setPadding(0, w.dp(8), 0, 0);
            packList.addView(empty);
        }
        for (PackInbox.Pack pack : packs) packList.addView(packRow(pack), w.spaced(10));
        updateLaunchButtons();
    }

    private View packRow(final PackInbox.Pack pack) {
        LinearLayout row = w.card();
        row.addView(w.text(pack.title(), 16, p.text, true));
        boolean sent = isSent(pack);
        TextView meta = w.text(formatSize(pack.bytes) + " · " + t.t(sent ? "packs.sent" : "packs.pending"), 13, sent ? p.dim : p.good, false);
        meta.setPadding(0, w.dp(4), 0, w.dp(10));
        row.addView(meta);

        LinearLayout buttons = new LinearLayout(this);
        buttons.setOrientation(LinearLayout.HORIZONTAL);
        Button install = w.primary(t.t(sent ? "packs.resend" : "packs.install"));
        install.setOnClickListener(v -> {
            if (gameReady()) withOverlay(() -> sendPack(pack));
        });
        Button remove = w.outline(t.t("packs.delete"));
        remove.setOnClickListener(v -> dialog()
                .setTitle(t.t("packs.delete.title", pack.title()))
                .setMessage(t.t("packs.delete.msg"))
                .setPositiveButton(t.t("packs.delete"), (d, which) -> {
                    inbox.delete(pack.fileName);
                    sp.edit().remove("sent:" + pack.fileName).apply();
                    refreshPacks();
                })
                .setNegativeButton(t.t("common.cancel"), null)
                .show());
        buttons.addView(install, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        LinearLayout.LayoutParams rm = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        rm.leftMargin = w.dp(8);
        buttons.addView(remove, rm);
        row.addView(buttons);
        return row;
    }

    /** Starts Minecraft with the pack: the game's own importer takes it from here. */
    private void sendPack(PackInbox.Pack pack) {
        Intent intent = MinecraftLauncher.importIntent(this, pack.fileName);
        try {
            if (intent != null) {
                startActivity(intent);
            } else {
                // The game does not declare a screen for this file: let the player choose where to open it.
                toast(t.t("packs.nochooser"));
                startActivity(MinecraftLauncher.chooserFor(pack.fileName, t.t("chooser.title")));
            }
            sp.edit().putBoolean("sent:" + pack.fileName, true).apply();
            refreshPacks();
        } catch (ActivityNotFoundException | SecurityException e) {
            showTab(TAB_PACKS);
            setStatus(t.t("packs.send.fail", String.valueOf(e.getMessage())), true);
        }
    }

    @SuppressWarnings("deprecation")
    private void pickFiles() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        try {
            startActivityForResult(intent, REQUEST_PICK);
        } catch (ActivityNotFoundException e) {
            toast(t.t("packs.picker.none"));
        }
    }

    @Override
    @SuppressWarnings("deprecation")
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_PICK || resultCode != RESULT_OK || data == null) return;
        importUris(urisOf(data));
    }

    // ============================================================================== incoming

    private void handleIncoming(Intent intent) {
        if (intent == null || intent.getBooleanExtra(EXTRA_HANDLED, false)) return;
        String action = intent.getAction();
        if (!Intent.ACTION_VIEW.equals(action) && !Intent.ACTION_SEND.equals(action) && !Intent.ACTION_SEND_MULTIPLE.equals(action)) return;
        intent.putExtra(EXTRA_HANDLED, true);  // a recreated activity must not import the same file again
        importUris(urisOf(intent));
    }

    @SuppressWarnings("deprecation")
    private static List<Uri> urisOf(Intent intent) {
        Set<Uri> uris = new LinkedHashSet<>();
        if (intent.getData() != null) uris.add(intent.getData());
        ClipData clip = intent.getClipData();
        if (clip != null) {
            for (int i = 0; i < clip.getItemCount(); ++i) {
                Uri u = clip.getItemAt(i).getUri();
                if (u != null) uris.add(u);
            }
        }
        Object stream = intent.getParcelableExtra(Intent.EXTRA_STREAM);
        if (stream instanceof Uri) uris.add((Uri) stream);
        ArrayList<Uri> many = intent.getParcelableArrayListExtra(Intent.EXTRA_STREAM);
        if (many != null) uris.addAll(many);
        return new ArrayList<>(uris);
    }

    private void importUris(final List<Uri> uris) {
        showTab(TAB_PACKS);
        if (uris.isEmpty()) {
            setStatus(t.t("packs.nofile"), true);
            return;
        }
        setStatus(t.t("packs.adding"), false);
        new Thread(() -> {
            final StringBuilder report = new StringBuilder();
            boolean anyFailed = false;
            for (Uri uri : uris) {
                String name = displayName(uri);
                String line;
                try (InputStream in = getContentResolver().openInputStream(uri)) {
                    if (in == null) throw new IOException("no access");
                    PackInbox.Added added = inbox.add(in, name);
                    if (added.ok()) {
                        line = t.t(added.repacked ? "packs.added.repacked" : "packs.added", added.pack.title());
                    } else {
                        line = t.t("packs.failed", name, added.error(t));
                        anyFailed = true;
                    }
                } catch (Exception e) {
                    line = t.t("packs.open.fail", name, String.valueOf(e.getMessage()));
                    anyFailed = true;
                }
                report.append(line).append('\n');
            }
            final boolean failed = anyFailed;
            runOnUiThread(() -> {
                if (destroyed) return;
                refreshPacks();
                setStatus(report.toString().trim(), failed);
            });
        }, "lumen-import").start();
    }

    private String displayName(Uri uri) {
        String name = null;
        if ("content".equals(uri.getScheme())) {
            try (Cursor c = getContentResolver().query(uri, new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) {
                if (c != null && c.moveToFirst()) name = c.getString(0);
            } catch (Exception ignored) {
                // some providers refuse the query: the last path segment is enough
            }
        }
        if (name == null || name.isEmpty()) name = uri.getLastPathSegment();
        return name == null ? "pack" : name;
    }

    // ===================================================================================== misc

    private void setStatus(String text, boolean error) {
        packsStatus.setText(text);
        packsStatus.setTextColor(error ? p.bad : p.dim);
    }

    private void toast(String text) {
        Toast.makeText(this, text, Toast.LENGTH_LONG).show();
    }

    private String formatSize(long bytes) {
        if (bytes < 1024 * 1024) return Math.max(1, bytes / 1024) + (I18n.RU.equals(t.language()) ? " КБ" : " KB");
        return String.format(t.locale(), I18n.RU.equals(t.language()) ? "%.1f МБ" : "%.1f MB", bytes / (1024.0 * 1024.0));
    }
}
