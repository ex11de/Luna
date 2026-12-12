// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client.launcher;

import android.content.Context;
import android.os.Build;
import android.os.StatFs;

import org.lumen.client.Native;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Enumeration;
import java.util.List;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/**
 * Prepares the patched copy of the installed game: every APK part is patched (the base gets the
 * loader, the part with the native libraries gets liblumen.so) and signed with our key. Runs for
 * a minute or two on a phone: call {@link #run} from a worker thread.
 */
public final class PatchJob {
    public interface Log {
        void line(String text);
    }

    public static final class Result {
        public final boolean ok;
        public final String error;
        public final List<File> files;

        Result(boolean ok, String error, List<File> files) {
            this.ok = ok;
            this.error = error;
            this.files = files;
        }
    }

    public static final String LIB_ENTRY = "lib/arm64-v8a/liblumen.so";
    private static final String LOADER_ASSET = "lumen/loader.dex";
    private static final long SAFETY_BYTES = 64L << 20;

    private final Context context;
    private final GameInfo game;
    private final KeystoreSigner signer;
    private final Log log;

    public PatchJob(Context context, GameInfo game, KeystoreSigner signer, Log log) {
        this.context = context.getApplicationContext();
        this.game = game;
        this.signer = signer;
        this.log = log;
    }

    /** Folder for the patched files: big, so app-specific external storage when there is one. */
    public File outputDir() {
        File dir = context.getExternalFilesDir("patched");
        if (dir == null) dir = new File(context.getCacheDir(), "patched");
        return dir;
    }

    public Result run() {
        try {
            if (!Arrays.asList(Build.SUPPORTED_ABIS).contains("arm64-v8a")) return fail("Нужен 64-битный телефон (arm64-v8a).");
            byte[] loader = readAsset(LOADER_ASSET);
            byte[] lib = readOwnLibrary();
            if (lib == null) return fail("В приложении нет liblumen.so для arm64-v8a: сборка неполная.");
            byte[] cert = signer.certificate();
            byte[] pub = signer.publicKey();

            List<File> apks = game.allApks();
            File dir = outputDir();
            if (!dir.isDirectory() && !dir.mkdirs()) return fail("Не удалось создать папку " + dir);
            deleteContents(dir);

            long largest = 0;
            for (File f : apks) largest = Math.max(largest, f.length());
            long need = game.totalBytes() + largest + SAFETY_BYTES;
            long free = new StatFs(dir.getPath()).getAvailableBytes();
            log.line("Свободно " + mb(free) + " МБ, нужно около " + mb(need) + " МБ.");
            if (free < need) return fail("Не хватает места: освободите ещё " + mb(need - free) + " МБ.");

            boolean libPlaced = false;
            List<File> outputs = new ArrayList<>();
            for (File apk : apks) {
                boolean isBase = apk.equals(game.base);
                boolean hasArm64 = hasEntryWithPrefix(apk, "lib/arm64-v8a/");
                boolean addLib = hasArm64 && !libPlaced;
                File out = new File(dir, apk.getName());
                log.line("Обрабатываю " + apk.getName() + " (" + mb(apk.length()) + " МБ)"
                        + (isBase ? ", манифест и загрузчик" : "") + (addLib ? ", библиотека Lumen" : "") + "…");
                long t0 = System.currentTimeMillis();
                String error = Native.patchApk(apk.getPath(), out.getPath(), isBase, isBase ? loader : null,
                        addLib ? LIB_ENTRY : null, addLib ? lib : null, cert, pub, signer);
                if (error != null) {
                    deleteContents(dir);
                    return fail(apk.getName() + ": " + error);
                }
                if (addLib) libPlaced = true;
                outputs.add(out);
                log.line("  готово за " + (System.currentTimeMillis() - t0) / 1000 + " с");
            }
            if (!libPlaced) {
                deleteContents(dir);
                return fail("В Minecraft нет библиотек arm64-v8a: поддерживается только 64-битная сборка.");
            }
            return new Result(true, null, outputs);
        } catch (Exception e) {
            return fail("Сбой: " + e);
        }
    }

    private static Result fail(String message) {
        return new Result(false, message, new ArrayList<File>());
    }

    private byte[] readAsset(String name) throws IOException {
        try (InputStream in = context.getAssets().open(name)) {
            return readAll(in);
        }
    }

    /** liblumen.so is taken from this app's own APK: it is there whether or not libraries are unpacked to disk. */
    private byte[] readOwnLibrary() throws IOException {
        try (ZipFile zip = new ZipFile(context.getApplicationInfo().sourceDir)) {
            ZipEntry entry = zip.getEntry(LIB_ENTRY);
            if (entry != null) {
                try (InputStream in = zip.getInputStream(entry)) {
                    return readAll(in);
                }
            }
        }
        for (String dir : new String[]{context.getApplicationInfo().nativeLibraryDir}) {
            File f = new File(dir, "liblumen.so");
            if (f.isFile()) {
                try (InputStream in = new java.io.FileInputStream(f)) {
                    return readAll(in);
                }
            }
        }
        return null;
    }

    private static boolean hasEntryWithPrefix(File apk, String prefix) throws IOException {
        try (ZipFile zip = new ZipFile(apk)) {
            Enumeration<? extends ZipEntry> entries = zip.entries();
            while (entries.hasMoreElements()) {
                if (entries.nextElement().getName().startsWith(prefix)) return true;
            }
        }
        return false;
    }

    private static byte[] readAll(InputStream in) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] buf = new byte[1 << 16];
        for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
        return out.toByteArray();
    }

    public static void deleteContents(File dir) {
        File[] files = dir.listFiles();
        if (files == null) return;
        for (File f : files) if (!f.delete()) f.deleteOnExit();
    }

    private static long mb(long bytes) {
        return bytes / (1024 * 1024);
    }
}
