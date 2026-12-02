package org.opengothic.app;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.charset.Charset;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

/**
 * The parts of Union and Ninja that a mod brings, which OpenGothic does not run (yet): the plugins of Windows (.dll in
 * System/Autorun inside a volume: Data/Plugins/zMarkItems.vdf), the scripts of zParserExtender (System/Autorun/*.d), the patches of
 * the engine (.patch) and the script patches of Ninja (Ninja/NAME). The volumes are read only in their catalog, which is not packed
 * even in the packed volumes of Union. The engine logs the same list when it starts (common/resources.cpp).
 */
final class UnionScan {
    final List<String> plugins = new ArrayList<>();
    final List<String> scripts = new ArrayList<>();
    final List<String> patches = new ArrayList<>();
    final List<String> ninja = new ArrayList<>();
    private final Set<String> seen = new HashSet<>();

    private static final Charset ANSI = Charset.forName("windows-1252");

    boolean empty() {
        return plugins.isEmpty() && scripts.isEmpty() && patches.isEmpty() && ninja.isEmpty();
    }

    /** The volumes of Data/ (also Data/Plugins, Data/ModVDF) and the files of System/ of a mod: the paths of its list of files. */
    static UnionScan of(File dir, List<String> files) {
        UnionScan u = new UnionScan();
        for (String f : files) {
            String low = f.toLowerCase(Locale.ROOT);
            String name = f.substring(f.lastIndexOf('/') + 1);
            if (low.startsWith("data/") && (low.endsWith(".vdf") || low.endsWith(".mod"))) {
                try {
                    u.volume(new File(dir, f), name);
                } catch (IOException | RuntimeException ignored) {
                    // a volume that cannot be read is told by the engine
                }
            } else if (low.startsWith("system/autorun/")) {
                u.add("AUTORUN/" + f.substring(15), "System/Autorun");
            } else if (low.startsWith("system/") && low.indexOf('/', 7) < 0 && low.endsWith(".patch")) {
                u.add("SYSTEM/" + name, "System");
            }
        }
        return u;
    }

    private void add(String path, String where) {
        String up = path.toUpperCase(Locale.ROOT);
        if (!seen.add(up))
            return;
        if (up.startsWith("NINJA/")) {
            ninja.add(up.substring(6) + " (" + where + ")");
            return;
        }
        int slash = up.lastIndexOf('/');
        int dot = up.lastIndexOf('.');
        String ext = dot > slash ? up.substring(dot) : "";
        String base = up.substring(slash + 1, dot > slash ? dot : up.length());
        if (ext.equals(".DLL")) {
            // the libraries that the plugins load (bass of zBassMusic, UnionAPI) are not plugins of their own
            if (!base.startsWith("BASS") && !base.equals("UNIONAPI"))
                plugins.add(base + " (" + where + ")");
        } else if (ext.equals(".D") && up.startsWith("AUTORUN/")) {
            scripts.add(up.substring(8) + " (" + where + ")");
        } else if (ext.equals(".PATCH")) {
            patches.add(base + " (" + where + ")");
        }
    }

    /** The catalog of a volume: the files under System/Autorun and the folders under Ninja. */
    private void volume(File file, String name) throws IOException {
        try (RandomAccessFile f = new RandomAccessFile(file, "r")) {
            byte[] head = new byte[296];
            f.readFully(head);
            if (!new String(head, 256, 12, ANSI).equals("PSVDSC_V2.00"))
                return;
            long count = u32(head, 272);
            long catalog = u32(head, 288);
            if (catalog == 0)
                catalog = 296;
            if (count <= 0 || count > 1_000_000 || catalog + count * 80 > f.length())
                return;
            byte[] cat = new byte[(int) (count * 80)];
            f.seek(catalog);
            f.readFully(cat);
            walk(cat, (int) count, 0, "", name, 0);
        }
    }

    private void walk(byte[] cat, int count, int first, String prefix, String where, int depth) {
        if (depth > 32)
            return;
        for (int i = first; i < count; ++i) {
            int at = i * 80;
            String entry = new String(cat, at, 64, ANSI).trim();
            long offset = u32(cat, at + 64);
            long type = u32(cat, at + 72);
            String path = prefix + entry;
            if ((type & 0x80000000L) != 0) {
                String up = path.toUpperCase(Locale.ROOT);
                if (up.startsWith("NINJA/") && up.indexOf('/', 6) < 0)
                    add(up, where);
                else if (offset > i && offset < count && (up.equals("SYSTEM") || up.startsWith("SYSTEM/AUTORUN") || up.equals("NINJA")))
                    walk(cat, count, (int) offset, path + "/", where, depth + 1);
            } else if (path.toUpperCase(Locale.ROOT).startsWith("SYSTEM/AUTORUN/")) {
                add("AUTORUN/" + path.substring(15), where);
            }
            if ((type & 0x40000000L) != 0)
                break;
        }
    }

    private static long u32(byte[] b, int at) {
        return (b[at] & 0xffL) | (b[at + 1] & 0xffL) << 8 | (b[at + 2] & 0xffL) << 16 | (b[at + 3] & 0xffL) << 24;
    }

    /** The report lines; nothing when the mod has no such parts. */
    void report(List<String> r) {
        line(r, "UNION: plugins of Windows (OpenGothic does not run them)", plugins);
        line(r, "UNION: scripts of zParserExtender (System/Autorun), not run yet", scripts);
        line(r, "UNION: patches of the engine (.patch), not applied", patches);
        line(r, "NINJA: script patches, not run", ninja);
        if (!plugins.isEmpty() || !scripts.isEmpty())
            r.add("TODO: the support of Union (docs: the plan), these parts of the mod are missing while it is played");
    }

    private static void line(List<String> r, String what, List<String> list) {
        if (list.isEmpty())
            return;
        StringBuilder b = new StringBuilder();
        for (int i = 0; i < list.size() && i < 40; ++i)
            b.append(i == 0 ? "" : ", ").append(list.get(i));
        if (list.size() > 40)
            b.append(", ...");
        r.add(what + " (" + list.size() + "): " + b);
    }
}
