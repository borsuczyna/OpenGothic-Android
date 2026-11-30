package org.opengothic.app;

import java.util.Locale;

/** The texts of the launcher: Polish when the phone speaks Polish, English otherwise. */
final class Texts {
    private Texts() {
    }

    static boolean polish() {
        return "pl".equals(Locale.getDefault().getLanguage());
    }

    static String t(String en, String pl) {
        return polish() ? pl : en;
    }

    /** The language of the game that fits the language of the phone: the name that Steam gives it. */
    /**
     * The language of a game that the engine keeps when the folder has the volumes of several (CoM: KM_ScriptsPL.mod and
     * KM_ScriptsRU.mod after a download of Steam): the name of Steam ("polish") in opengothic-language.txt of the folder.
     */
    static void writeGameLanguage(java.io.File gameFolder, String language, boolean replace) {
        java.io.File f = new java.io.File(gameFolder, "opengothic-language.txt");
        if (!replace && f.exists())
            return;
        try (java.io.OutputStream out = new java.io.FileOutputStream(f)) {
            out.write((language + "\n").getBytes(java.nio.charset.StandardCharsets.UTF_8));
        } catch (java.io.IOException ignored) {
            // the engine takes Polish, then English
        }
    }

    static String steamLanguage() {
        switch (Locale.getDefault().getLanguage()) {
            case "pl": return "polish";
            case "de": return "german";
            case "ru": return "russian";
            case "fr": return "french";
            case "es": return "spanish";
            case "it": return "italian";
            case "cs": return "czech";
            default: return "english";
        }
    }
}
