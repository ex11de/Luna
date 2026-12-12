// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client.launcher;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.Enumeration;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.zip.ZipEntry;
import java.util.zip.ZipException;
import java.util.zip.ZipFile;
import java.util.zip.ZipOutputStream;

/**
 * The folder where Lumen keeps the packs the user handed over ("Open with Lumen", "Choose file").
 * Every file here is a valid Minecraft package: a zip with manifest.json at the root (.mcpack) or an
 * add-on bundle (.mcaddon). A zip whose only content is one folder with the pack in it is repacked
 * with the folder removed, because the game looks for manifest.json at the root.
 *
 * <p>Only java.io / java.util.zip here: the rules are tested on a plain JVM (tools/launcher_host_test).
 */
public final class PackInbox {
    public static final long DEFAULT_MAX_BYTES = 512L * 1024 * 1024;
    private static final long MAX_UNPACKED_BYTES = 2048L * 1024 * 1024;  // guard for repacking
    private static final String EXT_PACK = ".mcpack";
    private static final String EXT_ADDON = ".mcaddon";

    public static final class Pack {
        public final String fileName;
        public final long bytes;
        public final long modified;

        Pack(String fileName, long bytes, long modified) {
            this.fileName = fileName;
            this.bytes = bytes;
            this.modified = modified;
        }

        /** Name without the extension, for the list. */
        public String title() {
            int dot = fileName.lastIndexOf('.');
            return dot > 0 ? fileName.substring(0, dot) : fileName;
        }
    }

    public static final class Added {
        public final Pack pack;         // null on failure
        public final String errorKey;   // null on success: an I18n key ("err.*") for the user
        public final Object[] errorArgs;
        public final boolean repacked;

        Added(Pack pack, String errorKey, Object[] errorArgs, boolean repacked) {
            this.pack = pack;
            this.errorKey = errorKey;
            this.errorArgs = errorArgs;
            this.repacked = repacked;
        }

        public boolean ok() {
            return pack != null;
        }

        /** The failure text in the user's language ("" on success). */
        public String error(I18n t) {
            return errorKey == null ? "" : t.t(errorKey, errorArgs);
        }
    }

    private final File dir;
    private final long maxBytes;

    public PackInbox(File dir) {
        this(dir, DEFAULT_MAX_BYTES);
    }

    public PackInbox(File dir, long maxBytes) {
        this.dir = dir;
        this.maxBytes = maxBytes;
    }

    public File directory() {
        return dir;
    }

    // ------------------------------------------------------------------------------- adding

    /** Copies, checks and stores one file. Never throws: problems come back as {@link Added#errorKey}. */
    public Added add(InputStream in, String displayName) {
        if (!dir.isDirectory() && !dir.mkdirs()) return fail("err.mkdir");
        final String ext = extensionOf(displayName);
        final boolean addon = ext.equals("mcaddon");
        File incoming = null;
        File repacked = null;
        try {
            incoming = File.createTempFile(".incoming-", ".tmp", dir);
            try {
                copyLimited(in, incoming, maxBytes);
            } catch (TooBig e) {
                return fail("err.toobig", maxBytes / (1024 * 1024));
            }

            final Scan scan;
            try (ZipFile zip = new ZipFile(incoming)) {
                scan = scan(zip);
            } catch (ZipException e) {
                return fail("err.notzip");
            }

            File source = incoming;
            boolean didRepack = false;
            if (addon) {
                if (!scan.rootManifest && scan.nestedManifests.isEmpty() && !scan.nestedPacks) {
                    return fail("err.addon.empty");
                }
            } else if (!scan.rootManifest) {
                if (scan.nestedManifests.size() == 1 && scan.nestedManifests.get(0).indexOf('/') == scan.nestedManifests.get(0).lastIndexOf('/')) {
                    // "Folder/manifest.json": the pack sits one folder down. Strip the folder.
                    String prefix = scan.nestedManifests.get(0);
                    prefix = prefix.substring(0, prefix.length() - "manifest.json".length());
                    repacked = File.createTempFile(".repack-", ".tmp", dir);
                    try (ZipFile zip = new ZipFile(incoming)) {
                        repack(zip, prefix, repacked);
                    } catch (TooBig e) {
                        return fail("err.unpacked");
                    }
                    source = repacked;
                    didRepack = true;
                } else if (scan.nestedManifests.size() > 1) {
                    return fail("err.multi");
                } else if (scan.nestedPacks) {
                    return fail("err.innerpacks");
                } else {
                    return fail("err.nomanifest");
                }
            }

            final String finalName = uniqueName(baseName(displayName), addon ? EXT_ADDON : EXT_PACK);
            final File target = new File(dir, finalName);
            if (!source.renameTo(target)) return fail("err.save");
            if (source == incoming) incoming = null;
            else repacked = null;
            return new Added(new Pack(finalName, target.length(), target.lastModified()), null, new Object[0], didRepack);
        } catch (IOException e) {
            return fail("err.read", String.valueOf(e.getMessage()));
        } finally {
            if (incoming != null) //noinspection ResultOfMethodCallIgnored
                incoming.delete();
            if (repacked != null) //noinspection ResultOfMethodCallIgnored
                repacked.delete();
        }
    }

    private static Added fail(String key, Object... args) {
        return new Added(null, key, args, false);
    }

    private static final class TooBig extends IOException {
        private static final long serialVersionUID = 1L;

        TooBig() {
            super("too big");
        }
    }

    private static void copyLimited(InputStream in, File out, long limit) throws IOException {
        byte[] buf = new byte[64 * 1024];
        long total = 0;
        try (OutputStream o = new FileOutputStream(out)) {
            int n;
            while ((n = in.read(buf)) > 0) {
                total += n;
                if (total > limit) throw new TooBig();
                o.write(buf, 0, n);
            }
        }
    }

    // ---------------------------------------------------------------------------- inspection

    private static final class Scan {
        boolean rootManifest;
        boolean nestedPacks;
        final List<String> nestedManifests = new ArrayList<>();  // "Folder/manifest.json", any depth
    }

    private static Scan scan(ZipFile zip) {
        Scan s = new Scan();
        Enumeration<? extends ZipEntry> all = zip.entries();
        while (all.hasMoreElements()) {
            ZipEntry e = all.nextElement();
            if (e.isDirectory()) continue;
            String n = e.getName().replace('\\', '/');
            if (n.startsWith("__MACOSX/") || n.startsWith("/") || n.contains("../")) continue;
            if (n.equals("manifest.json")) s.rootManifest = true;
            else if (n.endsWith("/manifest.json")) s.nestedManifests.add(n);
            if (n.toLowerCase(Locale.ROOT).endsWith(EXT_PACK)) s.nestedPacks = true;
        }
        return s;
    }

    /** Copies every file under {@code prefix} (like "MyPack/") to {@code out} without the prefix. */
    private static void repack(ZipFile zip, String prefix, File out) throws IOException {
        long unpacked = 0;
        Set<String> seen = new HashSet<>();
        byte[] buf = new byte[64 * 1024];
        try (ZipOutputStream zo = new ZipOutputStream(new FileOutputStream(out))) {
            Enumeration<? extends ZipEntry> all = zip.entries();
            while (all.hasMoreElements()) {
                ZipEntry e = all.nextElement();
                if (e.isDirectory()) continue;
                String n = e.getName().replace('\\', '/');
                if (!n.startsWith(prefix) || n.contains("../")) continue;
                String rest = n.substring(prefix.length());
                if (rest.isEmpty() || rest.startsWith("/") || !seen.add(rest)) continue;
                zo.putNextEntry(new ZipEntry(rest));
                try (InputStream is = zip.getInputStream(e)) {
                    int r;
                    while ((r = is.read(buf)) > 0) {
                        unpacked += r;
                        if (unpacked > MAX_UNPACKED_BYTES) throw new TooBig();
                        zo.write(buf, 0, r);
                    }
                }
                zo.closeEntry();
            }
        }
    }

    // ---------------------------------------------------------------------------------- names

    /** Lower-case extension without the dot, "" when there is none. */
    static String extensionOf(String displayName) {
        String n = lastSegment(displayName);
        int dot = n.lastIndexOf('.');
        if (dot <= 0 || dot == n.length() - 1) return "";
        return n.substring(dot + 1).toLowerCase(Locale.ROOT);
    }

    private static String lastSegment(String name) {
        if (name == null) return "";
        int cut = Math.max(name.lastIndexOf('/'), name.lastIndexOf('\\'));
        return cut >= 0 ? name.substring(cut + 1) : name;
    }

    /** A safe file name stem: letters (any language), digits, space and - _ . ( ); at most 60 characters. */
    static String baseName(String displayName) {
        String n = lastSegment(displayName);
        int dot = n.lastIndexOf('.');
        if (dot > 0) n = n.substring(0, dot);
        StringBuilder sb = new StringBuilder();
        int count = 0;
        for (int i = 0; i < n.length() && count < 60; ) {
            int cp = n.codePointAt(i);
            i += Character.charCount(cp);
            if (Character.isLetterOrDigit(cp) || cp == ' ' || cp == '-' || cp == '_' || cp == '.' || cp == '(' || cp == ')') {
                sb.appendCodePoint(cp);
            } else {
                sb.append('_');
            }
            ++count;
        }
        String s = sb.toString().trim();
        while (s.startsWith(".")) s = s.substring(1).trim();
        while (s.endsWith(".")) s = s.substring(0, s.length() - 1).trim();
        return s.isEmpty() ? "pack" : s;
    }

    private String uniqueName(String base, String ext) {
        String name = base + ext;
        for (int i = 2; new File(dir, name).exists(); ++i) name = base + " (" + i + ")" + ext;
        return name;
    }

    // ---------------------------------------------------------------------------------- query

    /** Newest first. */
    public List<Pack> list() {
        List<Pack> out = new ArrayList<>();
        File[] files = dir.listFiles();
        if (files == null) return out;
        for (File f : files) {
            String n = f.getName();
            String low = n.toLowerCase(Locale.ROOT);
            if (n.startsWith(".") || !f.isFile() || !(low.endsWith(EXT_PACK) || low.endsWith(EXT_ADDON))) continue;
            out.add(new Pack(n, f.length(), f.lastModified()));
        }
        Collections.sort(out, new Comparator<Pack>() {
            @Override
            public int compare(Pack a, Pack b) {
                int c = Long.compare(b.modified, a.modified);
                return c != 0 ? c : a.fileName.compareTo(b.fileName);
            }
        });
        return out;
    }

    /** The file of a stored pack, or null when the name is not a plain name of a file in this folder. */
    public File file(String name) {
        if (name == null || name.isEmpty() || name.indexOf('/') >= 0 || name.indexOf('\\') >= 0 || name.startsWith(".")) return null;
        String low = name.toLowerCase(Locale.ROOT);
        if (!low.endsWith(EXT_PACK) && !low.endsWith(EXT_ADDON)) return null;
        File f = new File(dir, name);
        try {
            if (!f.getCanonicalFile().getParentFile().equals(dir.getCanonicalFile())) return null;
        } catch (IOException e) {
            return null;
        }
        return f.isFile() ? f : null;
    }

    public boolean delete(String name) {
        File f = file(name);
        return f != null && f.delete();
    }
}
