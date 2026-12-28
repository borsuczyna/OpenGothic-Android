package org.opengothic.app;

import android.content.Context;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.TreeMap;
import java.util.zip.ZipFile;

/**
 * Gothic II New Balance, played with the engine of its author (nb/, NbGameActivity). The folder of the game is a copy of the
 * installation of the PC with the volumes of the mod (Data/AB_*.vdf). The mod needs System/GothicII.ini, which names them:
 * without it the engine loads the scripts of Night of the Raven. The launcher writes it, so nothing has to be copied by hand.
 */
final class NbEngine {
    private NbEngine() {
    }

    static final String INI = "GothicII.ini";
    private static final String LIBRARY = "lib/arm64-v8a/libGothic2NotrNB.so";

    /** The engine of New Balance is in this APK (a build without the submodule nb/ has no such library). */
    static boolean packaged(Context c) {
        try (ZipFile apk = new ZipFile(c.getApplicationInfo().sourceDir)) {
            return apk.getEntry(LIBRARY) != null;
        } catch (IOException e) {
            return false;
        }
    }

    /** Are the scripts of New Balance in this folder. */
    static boolean hasMod(File root) {
        return volumes(root).containsKey("AB_SCRIPTS.VDF");
    }

    /** The volumes of the mod in Data (and its subfolders), by the name in upper case. */
    private static TreeMap<String, String> volumes(File root) {
        TreeMap<String, String> found = new TreeMap<>();
        File data = new File(root, "Data");
        collect(data, 0, found);
        return found;
    }

    private static void collect(File dir, int depth, TreeMap<String, String> found) {
        File[] files = dir.listFiles();
        if (files == null)
            return;
        for (File f : files) {
            String up = f.getName().toUpperCase(Locale.ROOT);
            if (f.isDirectory() && depth < 2)
                collect(f, depth + 1, found);
            else if (f.isFile() && up.startsWith("AB_") && up.endsWith(".VDF"))
                found.put(up, f.getName());
        }
    }

    /**
     * Makes the folder ready for the engine of New Balance: System/GothicII.ini of the mod, with the volumes that are in Data (the
     * language of the installation decides between AB_Scripts_PL.vdf and others). An ini that is not the one of the mod is kept as
     * GothicII.ini.bak. Returns null when the game can start, otherwise what the player has to do.
     */
    static String prepare(Context c, File root) {
        TreeMap<String, String> found = volumes(root);
        if (!hasMod(root)) {
            return Texts.t("This folder has no files of New Balance (Data/AB_Scripts.vdf). Choose the folder of Gothic II with New Balance "
                            + "copied from the PC.",
                    "W tym folderze nie ma plików New Balance (Data/AB_Scripts.vdf). Wskaż folder Gothic II z New Balance skopiowany z komputera.");
        }
        File system = new File(root, "System");
        File ini = existing(system, INI);
        try {
            String template = new String(readAll(c.getAssets().open("nb/" + INI)), StandardCharsets.UTF_8);
            String wanted = withVolumes(template, new ArrayList<>(found.values()));
            if (ini != null) {
                String now = new String(readAll(new java.io.FileInputStream(ini)), StandardCharsets.ISO_8859_1);
                if (now.equals(wanted))
                    return null;
                // the ini of the mod written by an older launcher or by the player is replaced; another one is kept
                if (!now.contains("New Balance")) {
                    File bak = new File(system, INI + ".bak");
                    if (!bak.exists() && !ini.renameTo(bak))
                        throw new IOException("rename " + ini);
                }
            }
            if (!system.isDirectory() && !system.mkdirs())
                throw new IOException("mkdir " + system);
            try (OutputStream out = new FileOutputStream(ini != null && ini.exists() ? ini : new File(system, INI))) {
                out.write(wanted.getBytes(StandardCharsets.ISO_8859_1));
            }
            return null;
        } catch (IOException e) {
            return Texts.t("Could not write System/GothicII.ini of New Balance: ", "Nie można zapisać System/GothicII.ini New Balance: ")
                    + e.getMessage();
        }
    }

    /** The ini of the mod with the list of the volumes that the installation has: the order of the template, then the others. */
    static String withVolumes(String template, List<String> names) {
        String nl = template.contains("\r\n") ? "\r\n" : "\n";
        StringBuilder out = new StringBuilder();
        for (String line : template.split("\r?\n", -1)) {
            if (line.regionMatches(true, 0, "VDF=", 0, 4)) {
                List<String> order = new ArrayList<>();
                for (String t : line.substring(4).trim().split("\\s+")) {
                    for (String n : names) {
                        if (n.equalsIgnoreCase(t) && !order.contains(n))
                            order.add(n);
                    }
                }
                for (String n : names) {
                    if (!order.contains(n))
                        order.add(n);
                }
                line = "VDF=" + String.join(" ", order);
            }
            out.append(line).append(nl);
        }
        // split keeps an empty piece after the last line break
        out.setLength(out.length() - nl.length());
        return out.toString();
    }

    /** A file of the folder whatever the case of its name (a copy from the PC: GOTHICII.INI). */
    private static File existing(File dir, String name) {
        File[] files = dir.listFiles();
        if (files != null) {
            for (File f : files) {
                if (f.isFile() && f.getName().equalsIgnoreCase(name))
                    return f;
            }
        }
        return null;
    }

    private static byte[] readAll(InputStream in) throws IOException {
        try (InputStream is = in) {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            int n;
            while ((n = is.read(buf)) > 0)
                out.write(buf, 0, n);
            return out.toByteArray();
        }
    }
}
