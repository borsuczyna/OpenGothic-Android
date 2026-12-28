package org.opengothic.app;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.nio.charset.CharacterCodingException;
import java.nio.charset.Charset;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

/**
 * The mods in the folder of a game, as GothicStarter of the original finds them: every mod has an ini in System that says its title,
 * its volumes (Data/ModVDF/X.mod) and its world. The player chooses one on the tile of the launcher, the engine gets the name of the
 * ini in game.txt (GameRoots.writeGameTxt) and does the rest, like -game: on a computer.
 * No class of Android is used here: android/tests/GameModsTest.java runs on a computer.
 */
final class GameMods {
    private GameMods() {
    }

    static final class Mod {
        /** The name of the file in System, as it is on the disk. */
        String ini = "";
        String title = "";
        String version = "";
        /** The volumes that the ini names and Data does not have: the mod is not complete. */
        final List<String> missing = new ArrayList<>();
        /** New Balance: it is played with the engine of its author, not with ours (LauncherActivity.playNewBalance). */
        boolean newBalance;
    }

    /** An ini of a mod has a few hundred bytes, Gothic.ini about 40 KB. */
    private static final int MAX_INI = 256 * 1024;
    private static final int MAX_DEPTH = 4;

    /** The settings of the game and of its tools, and the game without a mod (GothicGame.ini): never a mod. Like detectModIni of the engine. */
    private static boolean ofTheGame(String low) {
        return low.equals("gothic.ini") || low.equals("gothicgame.ini") || low.equals("systempack.ini") || low.equals("gothicstarter.ini")
                || low.startsWith("g2_classic");   // Gothic II without the addon: the launcher has a choice of its own for it
    }

    /**
     * All the mods of the installation, in the order of their titles.
     * @param own    the ini that the tile starts by itself (TheChroniclesOfMyrtana.ini): it is not a mod to choose
     * @param polish the phone speaks Polish: the old inis have no mark of their code page
     */
    static List<Mod> find(File root, String own, boolean polish) {
        List<Mod> ret = new ArrayList<>();
        File[] files = child(root, "System").listFiles();
        if (files == null)
            return ret;
        Set<String> volumes = null;
        for (File f : files) {
            String low = f.getName().toLowerCase(Locale.ROOT);
            if (!low.endsWith(".ini") || ofTheGame(low) || low.equalsIgnoreCase(own) || !f.isFile())
                continue;
            Map<String, String> ini = read(f, polish);
            // the ini of a plugin of Union has none of them
            if (!ini.containsKey("files.vdf") && !ini.containsKey("files.game") && !ini.containsKey("settings.world")
                    && !ini.containsKey("info.title"))
                continue;
            Mod m = new Mod();
            m.ini = f.getName();
            m.title = value(ini, "info.title");
            m.version = value(ini, "info.version");
            if (m.title.isEmpty())
                m.title = m.ini.substring(0, m.ini.length() - 4);
            if (volumes == null) {
                volumes = new HashSet<>();
                volumes(child(root, "Data"), 0, volumes);
            }
            for (String v : value(ini, "files.vdf").split("\\s+")) {
                String name = v.substring(Math.max(v.lastIndexOf('/'), v.lastIndexOf('\\')) + 1);
                if (!name.isEmpty() && !volumes.contains(name.toLowerCase(Locale.ROOT)))
                    m.missing.add(name);
            }
            m.newBalance = m.title.toLowerCase(Locale.ROOT).contains("new balance")
                    || value(ini, "files.vdf").toLowerCase(Locale.ROOT).contains("ab_scripts.vdf");
            if (m.newBalance) {
                // its engine writes an ini of its own with the volumes that are there (NbEngine.prepare): one is enough in the list
                m.missing.clear();
                Mod have = null;
                for (Mod o : ret) {
                    if (o.newBalance)
                        have = o;
                }
                if (have != null && !low.equals("gothicii.ini"))
                    continue;
                ret.remove(have);
            }
            ret.add(m);
        }
        Collections.sort(ret, (a, b) -> {
            int c = a.title.compareToIgnoreCase(b.title);
            return c != 0 ? c : a.ini.compareToIgnoreCase(b.ini);
        });
        return ret;
    }

    /** The mod with this ini, null when it is not there any more. */
    static Mod byIni(List<Mod> mods, String ini) {
        for (Mod m : mods) {
            if (m.ini.equalsIgnoreCase(ini))
                return m;
        }
        return null;
    }

    /** What the player reads in the list: the title and the version; the file too, a mod can have an ini for each language. */
    static String label(Mod m) {
        String t = title(m);
        String file = m.ini.substring(0, m.ini.length() - 4);
        return t.equalsIgnoreCase(file) ? t : t + "  (" + m.ini + ")";
    }

    static String title(Mod m) {
        return m.version.isEmpty() || m.title.contains(m.version) ? m.title : m.title + " " + m.version;
    }

    private static String value(Map<String, String> ini, String key) {
        String v = ini.get(key);
        return v == null ? "" : v;
    }

    private static void volumes(File dir, int depth, Set<String> out) {
        File[] files = depth > MAX_DEPTH ? null : dir.listFiles();
        if (files == null)
            return;
        for (File f : files) {
            String low = f.getName().toLowerCase(Locale.ROOT);
            if (low.endsWith(".mod") || low.endsWith(".vdf")) {
                if (f.length() > 0)
                    out.add(low);
            } else if (f.isDirectory()) {
                volumes(f, depth + 1, out);
            }
        }
    }

    /** "section.key" in lower case and the value. The first one wins, as in the engine. */
    static Map<String, String> read(File file, boolean polish) {
        Map<String, String> ret = new HashMap<>();
        byte[] data;
        try (InputStream in = new FileInputStream(file)) {
            data = new byte[(int) Math.min(MAX_INI, file.length())];
            int at = 0, n;
            while (at < data.length && (n = in.read(data, at, data.length - at)) > 0)
                at += n;
            if (at < data.length)
                data = java.util.Arrays.copyOf(data, at);
        } catch (IOException | RuntimeException e) {
            return ret;
        }
        String section = "";
        for (String raw : decode(data, polish).split("[\r\n]+")) {
            String line = raw.trim();
            if (line.isEmpty() || line.charAt(0) == ';')
                continue;
            if (line.charAt(0) == '[') {
                int end = line.indexOf(']');
                section = line.substring(1, end < 0 ? line.length() : end).trim().toLowerCase(Locale.ROOT);
                continue;
            }
            int eq = line.indexOf('=');
            if (eq <= 0)
                continue;
            String key = section + "." + line.substring(0, eq).trim().toLowerCase(Locale.ROOT);
            String val = line.substring(eq + 1);
            int comment = val.indexOf(';');
            if (comment >= 0)
                val = val.substring(0, comment);
            if (!ret.containsKey(key))
                ret.put(key, val.trim());
        }
        return ret;
    }

    /** UTF-8 when it is one, otherwise a code page of Windows: Cyrillic when the words are written with the upper bytes, or the one of the phone. */
    static String decode(byte[] data, boolean polish) {
        int from = data.length >= 3 && (data[0] & 0xff) == 0xef && (data[1] & 0xff) == 0xbb && (data[2] & 0xff) == 0xbf ? 3 : 0;
        try {
            return StandardCharsets.UTF_8.newDecoder().decode(ByteBuffer.wrap(data, from, data.length - from)).toString();
        } catch (CharacterCodingException ignored) {
            // an old ini
        }
        int runs = 0, upper = 0;   // letters of the upper half, and those that have another one before them
        for (int i = from; i < data.length; ++i) {
            if ((data[i] & 0xff) < 0xc0)
                continue;
            ++upper;
            if (i > from && (data[i - 1] & 0xff) >= 0xc0)
                ++runs;
        }
        String page = runs * 2 > upper ? "windows-1251" : polish ? "windows-1250" : "windows-1252";
        try {
            return new String(data, from, data.length - from, Charset.forName(page));
        } catch (RuntimeException e) {
            return new String(data, from, data.length - from, StandardCharsets.ISO_8859_1);
        }
    }

    /** The subfolder of this name in any case, like GameRoots.child. */
    private static File child(File dir, String name) {
        String[] names = dir.list();
        if (names != null) {
            for (String n : names) {
                if (n.equalsIgnoreCase(name))
                    return new File(dir, n);
            }
        }
        return new File(dir, name);
    }
}
