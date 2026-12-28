package org.opengothic.app;

import android.content.Context;
import android.content.SharedPreferences;

import java.io.File;
import java.io.IOException;

/**
 * Where the files of a game are: the folder that the launcher keeps for it in the files of the application (downloads and the
 * import of a ZIP go there), or a folder of the phone that the player pointed to and that is played from as it is, without a copy.
 */
final class GameRoots {
    private GameRoots() {
    }

    /** The folder of the player is kept under the name of the folder of the game ("path_Gothic2"). */
    private static final String PREFIX = "path_";

    /**
     * Data, _work and System in any case, like the engine finds them (FileUtil::caseInsensitiveSegment) and like the import of a
     * ZIP takes them: the storage of a phone ignores the case, but Android on a PC (LineageOS, a disk of Linux) does not, and a
     * copy of an installation may have DATA or _WORK. The Chronicles of Myrtana 2.0 have no _work folder: its volumes tell the game.
     */
    static boolean isInstallation(File dir) {
        if (dir == null)
            return false;
        // the exact names first, as before: a folder that was taken till now is taken also when it cannot be listed
        if (new File(dir, "Data").isDirectory() && new File(dir, "System").isDirectory()
                && (new File(dir, "_work").isDirectory() || isArcholos2(new File(dir, "Data"))))
            return true;
        String[] names = dir.list();
        if (names == null)
            return false;
        boolean data = false, work = false, system = false;
        for (String n : names) {
            if (!n.equalsIgnoreCase("Data") && !n.equalsIgnoreCase("_work") && !n.equalsIgnoreCase("System"))
                continue;
            if (!new File(dir, n).isDirectory())
                continue;
            data |= n.equalsIgnoreCase("Data");
            work |= n.equalsIgnoreCase("Data") && isArcholos2(new File(dir, n));
            work |= n.equalsIgnoreCase("_work");
            system |= n.equalsIgnoreCase("System");
        }
        return data && work && system;
    }

    /** The volumes of The Chronicles of Myrtana: Archolos 2.0, which has no _work folder (CommandLine::isArcholos2 of the engine). */
    static boolean isArcholos2(File data) {
        return hasVolume(data, "KM_Patches.mod");
    }

    /** The free addon Hardcore of The Chronicles of Myrtana 2.0 (CommandLine::isHardcore of the engine). */
    static boolean hasHardcore(File root) {
        File data = child(root, "Data");
        return isArcholos2(data) && hasVolume(data, "KM_Patches_Hardcore.mod");
    }

    /** With the addon the game is always Hardcore, "0" in this file of its folder starts the usual game. */
    static void writeHardcore(File root, boolean on) throws IOException {
        try (java.io.OutputStream out = new java.io.FileOutputStream(new File(root, "opengothic-hardcore.txt"))) {
            out.write(on ? '1' : '0');
        }
    }

    private static boolean hasVolume(File data, String name) {
        if (new File(data, name).isFile())
            return true;
        String[] names = data.list();
        if (names != null) {
            for (String n : names) {
                if (n.equalsIgnoreCase(name))
                    return true;
            }
        }
        return false;
    }

    /** The subfolder of this name in any case (System or SYSTEM), or the name as it is when there is none. */
    static File child(File dir, String name) {
        String[] names = dir.list();
        if (names != null) {
            for (String n : names) {
                if (n.equalsIgnoreCase(name))
                    return new File(dir, n);
            }
        }
        return new File(dir, name);
    }

    /** Is the folder an installation of the game of this folder name: Gothic 3 is a copy of the PC (Data/_compiledMesh.pak), the others Gothic I/II. */
    static boolean isInstallation(File dir, String folder) {
        return Gothic3Engine.FOLDER.equals(folder) ? Gothic3Engine.isInstallation(dir) : isInstallation(dir);
    }

    private static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences(SteamBridge.PREFS, Context.MODE_PRIVATE);
    }

    /** The folder that the player has chosen while it is still an installation, otherwise null (it was moved or deleted). */
    static File linked(Context c, String folder) {
        String saved = prefs(c).getString(PREFIX + folder, null);
        if (saved == null || saved.isEmpty())
            return null;
        File dir = new File(saved);
        return isInstallation(dir, folder) ? dir : null;
    }

    /** The folder that the game is played from: the chosen one, or the one of the launcher. */
    static File of(Context c, File external, String folder) {
        File linked = linked(c, folder);
        return linked != null ? linked : downloaded(c, external, folder);
    }

    // ---- the versions of Steam: the first one is in the folder of the game ("Myrtana"), another one next to it ("Myrtana@v1.2.11")

    private static final String ACTIVE = "version_";
    /** What was downloaded: the version, the language and the addons, a line each (SteamDownloadService). */
    static final String STEAM_TXT = "opengothic-steam.txt";

    /** The folder of the launcher with the version that the player has chosen, any installed one when it is gone. */
    static File downloaded(Context c, File external, String folder) {
        File base = new File(external, folder);
        String name = prefs(c).getString(ACTIVE + folder, null);
        if (name != null) {
            File dir = new File(external, name);
            if (isInstallation(dir, folder))
                return dir;
        }
        if (isInstallation(base, folder))
            return base;
        for (File f : versions(external, folder))
            return f;
        return base;
    }

    static void activate(Context c, String folder, File dir) {
        prefs(c).edit().putString(ACTIVE + folder, dir.getName()).apply();
    }

    /** All the installed versions of a game in the files of the application. */
    static java.util.List<File> versions(File external, String folder) {
        java.util.List<File> ret = new java.util.ArrayList<>();
        File base = new File(external, folder);
        if (isInstallation(base, folder))
            ret.add(base);
        String[] names = external.list();
        if (names != null) {
            java.util.Arrays.sort(names);
            for (String n : names) {
                if (n.startsWith(folder + "@") && !n.endsWith(".download") && isInstallation(new File(external, n), folder))
                    ret.add(new File(external, n));
            }
        }
        return ret;
    }

    /** The place for a version that is not there yet. */
    static File placeFor(File external, String folder, String branch) {
        File base = new File(external, folder);
        return isInstallation(base, folder) ? new File(external, folder + "@" + branch.replaceAll("[^A-Za-z0-9._-]", "_")) : base;
    }

    /** The version of Steam in the folder. A download from before it was written down: the Chronicles 1.x have a volume less. */
    static String branchOf(File dir, String folder) {
        String s = steamValue(dir, "branch");
        if (s != null)
            return s;
        return folder.equals("Myrtana") && !isArcholos2(child(dir, "Data")) ? "v1.2.11" : SteamApp.PUBLIC;
    }

    /** A value of opengothic-steam.txt ("branch", "language", "dlc"), null when there is none. */
    static String steamValue(File dir, String key) {
        File f = new File(dir, STEAM_TXT);
        if (!f.isFile())
            return null;
        try (java.io.BufferedReader in = new java.io.BufferedReader(new java.io.InputStreamReader(
                new java.io.FileInputStream(f), java.nio.charset.StandardCharsets.UTF_8))) {
            for (String line; (line = in.readLine()) != null; ) {
                if (line.startsWith(key + "="))
                    return line.substring(key.length() + 1).trim();
            }
        } catch (IOException ignored) {
        }
        return null;
    }

    static void writeSteam(File dir, String branch, String language, java.util.Set<Integer> dlc) throws IOException {
        StringBuilder ids = new StringBuilder();
        for (int id : dlc)
            ids.append(ids.length() > 0 ? "," : "").append(id);
        try (java.io.OutputStream out = new java.io.FileOutputStream(new File(dir, STEAM_TXT))) {
            out.write(("branch=" + branch + "\nlanguage=" + language + "\ndlc=" + ids + "\n").getBytes(java.nio.charset.StandardCharsets.UTF_8));
        }
    }

    /** The addons that were downloaded to the folder. */
    static java.util.Set<Integer> addonsOf(File dir) {
        java.util.Set<Integer> ret = new java.util.TreeSet<>();
        String s = steamValue(dir, "dlc");
        if (s != null) {
            for (String part : s.split(",")) {
                try {
                    ret.add(Integer.parseInt(part.trim()));
                } catch (NumberFormatException ignored) {
                }
            }
        }
        if (hasHardcore(dir))
            ret.add(HARDCORE_APP);
        return ret;
    }

    /** The app of Steam of the addon Hardcore of the Chronicles. */
    static final int HARDCORE_APP = 2079620;

    static void link(Context c, String folder, File dir) {
        prefs(c).edit().putString(PREFIX + folder, dir.getAbsolutePath()).apply();
    }

    static void unlink(Context c, String folder) {
        prefs(c).edit().remove(PREFIX + folder).apply();
    }

    /**
     * The first line of game.txt, which the engine reads: the name of the folder in the files of the application, or the full
     * path (it starts with a slash) of a folder that the player has chosen.
     */
    static String gameTxt(Context c, String folder) {
        File linked = linked(c, folder);
        if (linked != null)
            return linked.getAbsolutePath();
        File external = c.getExternalFilesDir(null);
        if (external == null)
            return folder;
        // the engine takes only letters and digits for a name ("Myrtana@v1.2.11" would be "Myrtana"), a full path as it is
        File dir = downloaded(c, external, folder);
        return dir.getName().equals(folder) ? folder : dir.getAbsolutePath();
    }

    /**
     * game.txt, what the engine reads at its start (it has no command line): the folder of the game (gameTxt), the ini of the mod
     * ("-" none) and the folder that it works in, for the saves, the settings and the logs (WorkDir).
     */
    static void writeGameTxt(File external, String game, String ini, File work) throws java.io.IOException {
        try (java.io.OutputStream out = new java.io.FileOutputStream(new File(external, "game.txt"))) {
            out.write((game + "\n" + ini + "\n" + work.getAbsolutePath() + "\n").getBytes(java.nio.charset.StandardCharsets.UTF_8));
        }
    }
}
