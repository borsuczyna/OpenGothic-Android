package org.opengothic.app;

import android.content.Context;
import android.content.SharedPreferences;

import java.io.File;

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
     * copy of an installation may have DATA or _WORK.
     */
    static boolean isInstallation(File dir) {
        if (dir == null)
            return false;
        // the exact names first, as before: a folder that was taken till now is taken also when it cannot be listed
        if (new File(dir, "Data").isDirectory() && new File(dir, "_work").isDirectory() && new File(dir, "System").isDirectory())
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
            work |= n.equalsIgnoreCase("_work");
            system |= n.equalsIgnoreCase("System");
        }
        return data && work && system;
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
        return linked != null ? linked : new File(external, folder);
    }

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
        return linked != null ? linked.getAbsolutePath() : folder;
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
