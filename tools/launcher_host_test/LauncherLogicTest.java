// SPDX-License-Identifier: AGPL-3.0-only
// Plain-JVM checks of the launcher rules: which Minecraft is accepted and how packs are received.
// Run: scripts/run-launcher-check.sh
package org.lumen.client.launcher;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.InputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Enumeration;
import java.util.List;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;
import java.util.zip.ZipOutputStream;

public final class LauncherLogicTest {
    private static int checks;
    private static int failed;

    private static void check(boolean ok, String what) {
        ++checks;
        if (!ok) ++failed;
        System.out.println((ok ? "ok    " : "FAIL  ") + what);
    }

    private static byte[] zip(String... namesAndText) throws IOException {
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        try (ZipOutputStream z = new ZipOutputStream(bytes)) {
            for (String n : namesAndText) {
                z.putNextEntry(new ZipEntry(n));
                if (!n.endsWith("/")) z.write(("{\"file\":\"" + n + "\"}").getBytes(StandardCharsets.UTF_8));
                z.closeEntry();
            }
        }
        return bytes.toByteArray();
    }

    private static PackInbox.Added add(PackInbox inbox, byte[] data, String name) throws IOException {
        try (InputStream in = new java.io.ByteArrayInputStream(data)) {
            return inbox.add(in, name);
        }
    }

    private static List<String> entries(File f) throws IOException {
        List<String> names = new ArrayList<>();
        try (ZipFile z = new ZipFile(f)) {
            Enumeration<? extends ZipEntry> e = z.entries();
            while (e.hasMoreElements()) names.add(e.nextElement().getName());
        }
        return names;
    }

    private static int hidden(File dir) {
        int n = 0;
        File[] all = dir.listFiles();
        if (all != null) for (File f : all) if (f.getName().startsWith(".")) ++n;
        return n;
    }

    public static void main(String[] args) throws Exception {
        versionRules();
        packRules();
        i18nRules();
        paletteRules();
        statsRules();
        System.out.println(checks + " checks, " + failed + " failed");
        System.exit(failed == 0 ? 0 : 1);
    }

    private static void versionRules() {
        check(GameVersion.check(false, null) == GameVersion.Status.NOT_INSTALLED, "not installed -> NOT_INSTALLED");
        check(GameVersion.check(true, "1.26.60.4") == GameVersion.Status.OK, "1.26.60.4 -> OK");
        check(GameVersion.check(true, "26.60.4") == GameVersion.Status.OK, "26.60.4 (Play spelling) -> OK");
        check(GameVersion.check(true, " 1.26.60.4 ") == GameVersion.Status.OK, "spaces around the version are ignored");
        String[] wrong = {"1.26.60.3", "1.26.60.40", "1.26.60.5", "1.26.50.0", "1.21.0.3", "1.26.60", "26.60", "", "1.26.60.4-beta", "01.26.60.4"};
        for (String w : wrong) check(GameVersion.check(true, w) == GameVersion.Status.WRONG_VERSION, "'" + w + "' is refused");
        check(GameVersion.check(true, null) == GameVersion.Status.WRONG_VERSION, "null version is refused");
        I18n ru = new I18n("ru");
        I18n en = new I18n("en");
        for (GameVersion.Status st : GameVersion.Status.values()) {
            for (I18n lang : new I18n[]{ru, en}) {
                check(!lang.t(GameVersion.headKey(st), "1.2").equals(GameVersion.headKey(st))
                        && !lang.t(GameVersion.detailKey(st), GameVersion.detailArgs(st, "1.21.0.3")).equals(GameVersion.detailKey(st)),
                        "status " + st + " has head and detail texts in " + lang.language());
            }
        }
        String refusal = ru.t(GameVersion.detailKey(GameVersion.Status.WRONG_VERSION), GameVersion.detailArgs(GameVersion.Status.WRONG_VERSION, "1.21.0.3"));
        check(refusal.contains("1.21.0.3") && refusal.contains("1.26.60.4"), "the refusal names the found and the needed version: " + refusal);
        check(ru.t(GameVersion.headKey(GameVersion.Status.OK), "1.26.60.4").contains("1.26.60.4"), "headline shows the version");
        check("Google Play".equals(GameVersion.installerLabel("com.android.vending")), "Google Play installer is named");
        check(GameVersion.installerLabel(null) == null && GameVersion.installerLabel("") == null, "unknown installer gives null");
        check("com.example.store".equals(GameVersion.installerLabel("com.example.store")), "another installer is shown by its package name");
    }

    private static void packRules() throws Exception {
        Path root = Files.createTempDirectory("lumen-packs");
        File dir = new File(root.toFile(), "packs");
        PackInbox inbox = new PackInbox(dir, 100_000);

        // a plain pack with Cyrillic in its name
        byte[] plain = zip("manifest.json", "pack_icon.png", "textures/blocks/a.png");
        PackInbox.Added a = add(inbox, plain, "Мой пак.zip");
        check(a.ok() && a.pack.fileName.equals("Мой пак.mcpack") && !a.repacked, "zip with manifest at the root -> 'Мой пак.mcpack', stored as is");
        check(a.ok() && java.util.Arrays.equals(Files.readAllBytes(new File(dir, a.pack.fileName).toPath()), plain), "the stored bytes equal the input");
        PackInbox.Added dup = add(inbox, plain, "Мой пак.zip");
        check(dup.ok() && dup.pack.fileName.equals("Мой пак (2).mcpack"), "the same name again -> 'Мой пак (2).mcpack'");

        // pack one folder down
        byte[] nested = zip("MyPack/", "MyPack/manifest.json", "MyPack/pack_icon.png", "MyPack/textures/a.png", "__MACOSX/MyPack/._manifest.json");
        PackInbox.Added n = add(inbox, nested, "MyPack.zip");
        List<String> ne = n.ok() ? entries(new File(dir, n.pack.fileName)) : new ArrayList<String>();
        check(n.ok() && n.repacked && ne.contains("manifest.json") && ne.contains("textures/a.png") && ne.size() == 3,
                "pack inside one folder is repacked to the root (entries: " + ne + ")");

        // add-on bundle with two packs is kept
        byte[] addon = zip("RP/manifest.json", "BP/manifest.json", "RP/a.png");
        PackInbox.Added ad = add(inbox, addon, "Set.mcaddon");
        check(ad.ok() && ad.pack.fileName.equals("Set.mcaddon") && !ad.repacked, ".mcaddon with two packs is accepted as is");

        // refusals
        PackInbox.Added two = add(inbox, addon, "Set.zip");
        check(!two.ok() && "err.multi".equals(two.errorKey), "two packs in a .zip are refused with advice: " + two.errorKey);
        PackInbox.Added none = add(inbox, zip("readme.txt", "a/b.png"), "x.mcpack");
        check(!none.ok() && "err.nomanifest".equals(none.errorKey), "no manifest.json is refused: " + none.errorKey);
        PackInbox.Added notZip = add(inbox, "это не архив, просто текст".getBytes(StandardCharsets.UTF_8), "text.mcpack");
        check(!notZip.ok() && "err.notzip".equals(notZip.errorKey), "a text file is refused: " + notZip.errorKey);
        PackInbox.Added inner = add(inbox, zip("one.mcpack", "two.mcpack"), "bundle.zip");
        check(!inner.ok() && "err.innerpacks".equals(inner.errorKey), "a zip of .mcpack files is refused with advice: " + inner.errorKey);
        byte[] big = new byte[150_000];
        new java.util.Random(7).nextBytes(big);
        PackInbox.Added tooBig = add(inbox, big, "big.mcpack");
        check(!tooBig.ok() && "err.toobig".equals(tooBig.errorKey), "a file over the limit is refused: " + tooBig.errorKey);
        check(hidden(dir) == 0, "no temporary files are left after refusals");

        // names
        PackInbox.Added evil = add(inbox, plain, "../../evil.mcpack");
        check(evil.ok() && evil.pack.fileName.equals("evil.mcpack"), "'../../evil.mcpack' is stored as 'evil.mcpack' in the packs folder");
        check(!new File(root.toFile(), "evil.mcpack").exists(), "nothing was written outside the folder");
        PackInbox.Added back = add(inbox, plain, "a\\b\\c.mcpack");
        check(back.ok() && back.pack.fileName.equals("c.mcpack"), "backslash path -> 'c.mcpack'");
        PackInbox.Added empty = add(inbox, plain, "");
        check(empty.ok() && empty.pack.fileName.equals("pack.mcpack"), "empty name -> 'pack.mcpack'");
        PackInbox.Added weird = add(inbox, plain, "a:b*c?.zip");
        check(weird.ok() && weird.pack.fileName.equals("a_b_c_.mcpack"), "forbidden characters become '_' (" + weird.pack.fileName + ")");
        StringBuilder longName = new StringBuilder();
        for (int i = 0; i < 200; ++i) longName.append('x');
        PackInbox.Added lng = add(inbox, plain, longName + ".mcpack");
        check(lng.ok() && lng.pack.fileName.length() <= 60 + ".mcpack".length(), "a long name is cut to 60 characters");
        PackInbox.Added dot = add(inbox, plain, ".hidden.mcpack");
        check(dot.ok() && !dot.pack.fileName.startsWith("."), "a leading dot is dropped (hidden files are never listed)");
        PackInbox.Added content = add(inbox, plain, "msf:1234");
        check(content.ok() && content.pack.fileName.equals("msf_1234.mcpack"), "a name without extension (Downloads provider) -> .mcpack (" + content.pack.fileName + ")");

        // access by name
        check(inbox.file("Мой пак.mcpack") != null, "file(): a stored pack is found");
        check(inbox.file("../x.mcpack") == null && inbox.file("a/b.mcpack") == null && inbox.file("a\\b.mcpack") == null, "file(): path tricks are refused");
        check(inbox.file(".incoming-1.mcpack") == null && inbox.file("notes.txt") == null && inbox.file("") == null && inbox.file(null) == null, "file(): hidden, wrong extension, empty and null are refused");
        check(inbox.file("missing.mcpack") == null, "file(): a missing file gives null");
        File outside = new File(root.toFile(), "secret.mcpack");
        Files.write(outside.toPath(), plain);
        Files.createSymbolicLink(new File(dir, "link.mcpack").toPath(), outside.toPath());
        check(inbox.file("link.mcpack") == null, "file(): a link pointing out of the folder is refused");
        Files.delete(new File(dir, "link.mcpack").toPath());

        // list and delete
        List<PackInbox.Pack> all = inbox.list();
        boolean sorted = true;
        for (int i = 1; i < all.size(); ++i) if (all.get(i - 1).modified < all.get(i).modified) sorted = false;
        check(!all.isEmpty() && sorted, "list(): newest first (" + all.size() + " packs)");
        check(all.stream().noneMatch(p -> p.fileName.startsWith(".")), "list(): no hidden files");
        check(inbox.delete("Мой пак.mcpack") && inbox.file("Мой пак.mcpack") == null, "delete(): removes the pack");
        check(!inbox.delete("../secret.mcpack") && outside.exists(), "delete(): cannot reach a file outside the folder");
        check(new PackInbox(new File(root.toFile(), "none")).list().isEmpty(), "list(): a missing folder is an empty list");

        deleteTree(root.toFile());
    }

    private static void deleteTree(File f) {
        File[] kids = f.listFiles();
        if (kids != null) for (File k : kids) deleteTree(k);
        //noinspection ResultOfMethodCallIgnored
        f.delete();
    }

    private static void i18nRules() {
        java.util.regex.Pattern placeholder = java.util.regex.Pattern.compile("%(\\d+\\$)?[sd]|%%");
        int keys = 0;
        for (java.util.Map.Entry<String, String[]> e : I18n.table().entrySet()) {
            ++keys;
            String ru = e.getValue()[0];
            String en = e.getValue()[1];
            check(ru != null && !ru.isEmpty() && en != null && !en.isEmpty(), "key " + e.getKey() + " has both languages");
            check(placeholders(placeholder, ru).equals(placeholders(placeholder, en)), "key " + e.getKey() + ": the same placeholders in ru and en");
        }
        System.out.println("(" + keys + " texts)");
        I18n ru = new I18n("ru");
        I18n en = new I18n("en");
        check("Игра".equals(ru.t("tab.game")) && "Game".equals(en.t("tab.game")), "tab.game in both languages");
        check("Minecraft 1.26.60.4 готова".equals(ru.t("game.ok.head", "1.26.60.4")), "placeholders are filled");
        check("Screen dimming in game: 35%".equals(en.t("set.dim", 35)), "'%%' becomes '%' (set.dim)");
        check("30 мин".equals(ru.t("break.min", 30)) && "30 min".equals(en.t("break.min", 30)), "numbers in texts");
        check("no.such.key".equals(ru.t("no.such.key")), "an unknown key returns the key");
        check(I18n.forPref("auto", "ru").language().equals("ru") && I18n.forPref("auto", "de").language().equals("en"), "auto: Russian system -> ru, anything else -> en");
        check(I18n.forPref("en", "ru").language().equals("en") && I18n.forPref("ru", "en").language().equals("ru"), "an explicit choice wins over the system language");
        check(I18n.forPref("klingon", "ru").language().equals("ru"), "a broken stored value falls back to auto");
        // every key used by the code must exist: collect "t.t(\"key\"" and "\"key\"" literals from the sources
        java.util.Set<String> used = new java.util.TreeSet<>();
        java.util.regex.Pattern use = java.util.regex.Pattern.compile("\"((?:app|tab|common|game|installer|debug|perm|overlay|packs|chooser|err|set|lang|theme|size|break|about|ov)\\.[a-z.]+)\"");
        for (String file : new String[]{"app/src/main/java/org/lumen/client/launcher/LauncherActivity.java", "app/src/main/java/org/lumen/client/overlay/OverlayService.java",
                "app/src/main/java/org/lumen/client/launcher/PackInbox.java", "app/src/main/java/org/lumen/client/launcher/GameVersion.java"}) {
            try {
                String src = new String(Files.readAllBytes(new File(file).toPath()), StandardCharsets.UTF_8);
                java.util.regex.Matcher m = use.matcher(src);
                while (m.find()) used.add(m.group(1));
            } catch (IOException ex) {
                check(false, "cannot read " + file);
            }
        }
        boolean allKnown = true;
        for (String k : used) {
            if (!I18n.table().containsKey(k)) {
                allKnown = false;
                System.out.println("      missing text key: " + k);
            }
        }
        check(allKnown && used.size() > 40, "every text key used in the code exists (" + used.size() + " used)");
    }

    private static java.util.List<String> placeholders(java.util.regex.Pattern p, String s) {
        java.util.List<String> out = new ArrayList<>();
        java.util.regex.Matcher m = p.matcher(s);
        while (m.find()) out.add(m.group());
        return out;
    }

    private static void paletteRules() {
        for (Palette pal : new Palette[]{Palette.dark(), Palette.light()}) {
            String n = pal.dark ? "dark" : "light";
            check(Palette.contrast(pal.text, pal.bg) >= 7, n + ": main text on the background is readable (AAA)");
            check(Palette.contrast(pal.dim, pal.bg) >= 4.5 && Palette.contrast(pal.dim, pal.surface) >= 4.5, n + ": dim text is readable on background and cards");
            check(Palette.contrast(pal.onAccent, pal.accent) >= 7, n + ": text on the accent button is readable");
            check(Palette.contrast(pal.good, pal.bg) >= 4.5 && Palette.contrast(pal.bad, pal.bg) >= 4.5, n + ": green and red status text are readable");
            check(Palette.contrast(pal.border, pal.bg) >= 1.1 && Palette.contrast(pal.border, pal.bg) < 3, n + ": borders are visible but quiet");
        }
        check(Palette.forMode("dark", false).dark && !Palette.forMode("light", true).dark, "forMode: explicit dark/light");
        check(Palette.forMode("system", true).dark && !Palette.forMode("system", false).dark, "forMode: system follows the phone");
        check(Palette.forMode("garbage", false).dark && Palette.forMode(null, false).dark, "forMode: a broken value means dark (the default)");
        check(Palette.dark().bg == 0xFF000000, "the dark theme is pure black");
        check(Palette.light().bg == 0xFFFFFFFF, "the light theme is pure white");
    }

    private static void statsRules() {
        check("00:00".equals(Stats.duration(0)) && "00:59".equals(Stats.duration(59_999)), "duration: seconds");
        check("02:05".equals(Stats.duration(125_000)) && "1:02:05".equals(Stats.duration(3_725_000)), "duration: minutes and hours");
        check("00:00".equals(Stats.duration(-5)), "duration: negative is zero");
        check("34,5 °C".equals(Stats.temperature(345, java.util.Locale.forLanguageTag("ru"))) && "34.5 °C".equals(Stats.temperature(345, java.util.Locale.ENGLISH)), "temperature: decimal comma in Russian");
        check("2,0".equals(Stats.gigabytes(2L * 1024 * 1024 * 1024, java.util.Locale.forLanguageTag("ru"))) && "7.6".equals(Stats.gigabytes(8_160_000_000L, java.util.Locale.ENGLISH)), "gigabytes: one decimal");
        check(Stats.percent(78, 100) == 78 && Stats.percent(1, 3) == 33 && Stats.percent(-1, 100) == -1 && Stats.percent(5, 0) == -1 && Stats.percent(150, 100) == 100, "battery percent");
    }
}
