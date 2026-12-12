// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client.launcher;

import java.util.HashMap;
import java.util.Locale;
import java.util.Map;

/**
 * Every text the launcher and the in-game menu show, in Russian and English. No Android classes, so a
 * JVM test checks that each key has both languages and that the placeholders match.
 */
public final class I18n {
    public static final String AUTO = "auto";
    public static final String RU = "ru";
    public static final String EN = "en";

    private static final Map<String, String[]> TABLE = new HashMap<>();

    private final String lang;
    private final Locale locale;

    /** {@code resolved} must be "ru" or "en" (anything else is treated as English). */
    public I18n(String resolved) {
        this.lang = RU.equals(resolved) ? RU : EN;
        this.locale = Locale.forLanguageTag(lang);
    }

    /** {@code pref}: "auto", "ru" or "en"; {@code systemLanguage}: Locale.getDefault().getLanguage(). */
    public static I18n forPref(String pref, String systemLanguage) {
        if (RU.equals(pref) || EN.equals(pref)) return new I18n(pref);
        return new I18n(RU.equals(systemLanguage) ? RU : EN);
    }

    public String language() {
        return lang;
    }

    public Locale locale() {
        return locale;
    }

    /** The text for {@code key}; {@code args} fill the %s / %d placeholders. An unknown key returns the key. */
    public String t(String key, Object... args) {
        String[] row = TABLE.get(key);
        if (row == null) return key;
        String pattern = RU.equals(lang) ? row[0] : row[1];
        return args.length == 0 ? pattern : String.format(locale, pattern, args);
    }

    // ----------------------------------------------------------------- for the tests

    public static Map<String, String[]> table() {
        return TABLE;
    }

    private static void put(String key, String ru, String en) {
        if (TABLE.put(key, new String[]{ru, en}) != null) throw new IllegalStateException("duplicate key " + key);
    }

    static {
        // ---- tabs and header
        put("app.subtitle", "Запуск Minecraft и ресурс-паки", "Minecraft launcher and resource packs");
        put("tab.game", "Игра", "Game");
        put("tab.packs", "Ресурс-паки", "Packs");
        put("tab.settings", "Настройки", "Settings");
        put("common.ok", "Понятно", "Got it");
        put("common.cancel", "Отмена", "Cancel");

        // ---- game tab
        put("game.ok.head", "Minecraft %s готова", "Minecraft %s is ready");
        put("game.wrong.head", "Версия не подходит", "Unsupported version");
        put("game.missing.head", "Minecraft не найдена", "Minecraft not found");
        put("game.ok.detail", "Lumen запустит установленную игру как есть: без изменений, с её подписью и мирами.",
                "Lumen starts the installed game as it is: unchanged, with its own signature and worlds.");
        put("game.wrong.detail", "Установлена версия %s, а нужна %s. Другие версии Lumen не запускает.",
                "Version %s is installed, but %s is required. Lumen does not start other versions.");
        put("game.missing.detail", "Установите Minecraft %s из Google Play и вернитесь сюда.",
                "Install Minecraft %s from Google Play and come back.");
        put("game.info", "Версия %s · код %d\nУстановлена из: %s", "Version %s · code %d\nInstalled from: %s");
        put("installer.unknown", "неизвестно", "unknown");
        put("game.launch", "Запустить Minecraft", "Launch Minecraft");
        put("game.launch.pending", "Запустить и установить пак (в очереди: %d)", "Launch and install pack (queued: %d)");
        put("game.launch.plain", "Запустить без установки паков", "Launch without installing packs");
        put("game.note", "Lumen не меняет игру: Minecraft остаётся оригинальной, со своей подписью, миры не затрагиваются.",
                "Lumen does not modify the game: Minecraft stays original, with its own signature, and your worlds are untouched.");
        put("game.overlay.on", "Меню в игре: включено", "In-game menu: on");
        put("game.overlay.off", "Меню в игре: выключено", "In-game menu: off");
        put("game.overlay.perm", "Меню в игре: нужно разрешение", "In-game menu: permission needed");
        put("game.launch.none", "Не удалось найти Minecraft для запуска.", "Could not find Minecraft to launch.");
        put("game.launch.fail", "Minecraft не запустилась: %s", "Minecraft failed to start: %s");
        put("debug.menu", "Проверка меню (только отладка)", "Menu check (debug only)");

        // ---- overlay permission dialog
        put("perm.title", "Нужно разрешение", "Permission needed");
        put("perm.msg", "Чтобы меню Lumen появилось поверх Minecraft, включите для Lumen «Поверх других приложений».",
                "To show the Lumen menu over Minecraft, allow “Display over other apps” for Lumen.");
        put("perm.open", "Открыть настройки", "Open settings");
        put("perm.skip", "Запустить без меню", "Launch without the menu");
        put("perm.fail", "Не удалось открыть настройки разрешения.", "Could not open the permission settings.");
        put("overlay.fail", "Меню поверх игры не включилось: %s", "The in-game menu did not start: %s");

        // ---- packs tab
        put("packs.help.title", "Как добавить пак", "How to add a pack");
        put("packs.help.steps",
                "1. В «Файлах» или «Загрузках» нажмите на файл .mcpack.\n2. В окне «Открыть с помощью» выберите Lumen.\n3. Вернитесь в Lumen и нажмите «Запустить Minecraft»: пак установится в игру.",
                "1. In Files or Downloads, tap a .mcpack file.\n2. In the “Open with” window choose Lumen.\n3. Return to Lumen and tap “Launch Minecraft”: the pack gets installed in the game.");
        put("packs.pick", "Выбрать файл…", "Choose file…");
        put("packs.none", "Паков пока нет.", "No packs yet.");
        put("packs.pending", "ждёт установки", "waiting to install");
        put("packs.sent", "отправлен в Minecraft", "sent to Minecraft");
        put("packs.install", "Установить", "Install");
        put("packs.resend", "Отправить снова", "Send again");
        put("packs.delete", "Удалить", "Delete");
        put("packs.delete.title", "Удалить «%s»?", "Delete “%s”?");
        put("packs.delete.msg", "Файл удалится только из Lumen. Если пак уже установлен в Minecraft, он там останется.",
                "The file is removed from Lumen only. If the pack is already installed in Minecraft, it stays there.");
        put("packs.adding", "Добавляю…", "Adding…");
        put("packs.nofile", "Файл не получен.", "No file received.");
        put("packs.added", "✓ %s", "✓ %s");
        put("packs.added.repacked", "✓ %s (был внутри папки: переупакован)", "✓ %s (was inside a folder: repacked)");
        put("packs.failed", "✗ %s: %s", "✗ %s: %s");
        put("packs.open.fail", "✗ %s: не удалось открыть файл (%s)", "✗ %s: could not open the file (%s)");
        put("packs.nochooser", "Minecraft не сообщила, что принимает такие файлы. Выберите её в списке.",
                "Minecraft did not say it accepts such files. Pick it in the list.");
        put("packs.send.fail", "Не удалось передать пак в Minecraft: %s", "Could not hand the pack to Minecraft: %s");
        put("packs.picker.none", "На телефоне нет приложения для выбора файлов.", "No file picker app on this phone.");
        put("chooser.title", "Открыть пак в…", "Open the pack in…");
        put("err.mkdir", "Не удалось создать папку для паков.", "Could not create the folder for packs.");
        put("err.toobig", "Файл больше %d МБ: так много для пака не бывает.", "The file is over %d MB: a pack is never that big.");
        put("err.notzip", "Это не архив .mcpack / .zip: файл повреждён или это другой тип файла.",
                "This is not a .mcpack / .zip archive: the file is damaged or of another type.");
        put("err.addon.empty", "В .mcaddon не нашёл ни одного пака (manifest.json).", "No pack (manifest.json) found inside the .mcaddon.");
        put("err.unpacked", "Пак слишком большой после распаковки.", "The pack is too big once unpacked.");
        put("err.multi", "В архиве несколько паков. Сохраните файл с расширением .mcaddon или добавьте паки по одному.",
                "The archive holds several packs. Save it with the .mcaddon extension or add the packs one by one.");
        put("err.innerpacks", "Внутри архива лежат файлы .mcpack. Распакуйте архив и добавьте их по одному.",
                "The archive contains .mcpack files. Unzip it and add them one by one.");
        put("err.nomanifest", "В архиве нет manifest.json: это не пак Minecraft.", "There is no manifest.json in the archive: this is not a Minecraft pack.");
        put("err.save", "Не удалось сохранить файл.", "Could not save the file.");
        put("err.read", "Не удалось прочитать файл: %s", "Could not read the file: %s");

        // ---- settings tab
        put("set.language", "Язык", "Language");
        put("lang.auto", "Авто", "Auto");
        put("lang.ru", "Русский", "Русский");
        put("lang.en", "English", "English");
        put("set.theme", "Тема", "Theme");
        put("theme.dark", "Чёрная", "Black");
        put("theme.light", "Белая", "White");
        put("theme.system", "Как в системе", "System");
        put("set.overlay.title", "Меню в игре", "In-game menu");
        put("set.overlay.switch", "Кнопка Lumen поверх игры", "Lumen button over the game");
        put("set.overlay.desc",
                "Плавающая кнопка «L» поверх Minecraft: нажмите, чтобы открыть меню. Игра не меняется, поэтому меню видит только телефон: время игры, батарею, температуру, память.",
                "A floating “L” button over Minecraft: tap it to open the menu. The game is not modified, so the menu sees only the phone: play time, battery, temperature, memory.");
        put("set.overlay.perm", "Нужно разрешение «Поверх других приложений».", "The “Display over other apps” permission is needed.");
        put("set.overlay.grant", "Выдать разрешение", "Grant permission");
        put("set.size", "Размер кнопки", "Button size");
        put("size.s", "Малая", "Small");
        put("size.m", "Средняя", "Medium");
        put("size.l", "Большая", "Large");
        put("set.dim", "Затемнение экрана в игре: %d%%", "Screen dimming in game: %d%%");
        put("set.break", "Напоминание об отдыхе", "Break reminder");
        put("break.off", "Выкл", "Off");
        put("break.min", "%d мин", "%d min");
        put("about.title", "О Lumen", "About Lumen");
        put("about.version", "Версия Lumen %s", "Lumen version %s");
        put("about.note", "Меню в игре закрывается, когда вы возвращаетесь в Lumen.", "The in-game menu closes when you return to Lumen.");

        // ---- in-game menu (overlay)
        put("ov.session", "Игра идёт", "Play time");
        put("ov.clock", "Время", "Time");
        put("ov.battery", "Батарея", "Battery");
        put("ov.charging", "заряжается", "charging");
        put("ov.memory", "Память", "Memory");
        put("ov.memory.value", "свободно %s из %s ГБ", "%s of %s GB free");
        put("ov.dim", "Затемнение: %d%%", "Dimming: %d%%");
        put("ov.launcher", "В лаунчер", "Open launcher");
        put("ov.disable", "Выключить меню", "Turn menu off");
        put("ov.break", "Вы играете уже %d мин. Сделайте перерыв.", "You have been playing for %d min. Take a break.");
        put("ov.noperm", "Lumen: нет разрешения для меню поверх игры.", "Lumen: no permission for the in-game menu.");
    }
}
