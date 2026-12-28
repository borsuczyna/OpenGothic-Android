package org.opengothic.app;

import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.TreeSet;

/**
 * What Steam has of a game: its versions (the "betas" of the properties of a game in Steam), its languages and its addons (DLC).
 * Plain data without the libraries of Steam: SteamSession fills it, the launcher shows it.
 */
final class SteamApp {
    static final String PUBLIC = "public";

    static final class Branch {
        String name = "";
        String description = "";
        long time;            // seconds
    }

    static final class Dlc {
        int appId;
        String name = "";
        boolean owned;
    }

    /** A package of files. The size is known for each version that has it. */
    static final class Depot {
        int id;
        int dlc;              // 0: a part of the game itself
        String language = ""; // empty: for all of them
        final Map<String, Long> sizes = new HashMap<>();
    }

    final List<Branch> branches = new ArrayList<>();
    final List<Dlc> dlcs = new ArrayList<>();
    final List<Depot> depots = new ArrayList<>();

    /** The packages of a version in a language with these addons. What the version does not have is left out: Steam has the addon
     *  Hardcore of the Chronicles only in the new version, and the library would take it from there for the old one as well. */
    List<Depot> select(String branch, String language, Set<Integer> dlc) {
        List<Depot> ret = new ArrayList<>();
        for (Depot d : depots) {
            Long size = d.sizes.get(branch);
            if (size == null || size == 0)
                continue;
            if (d.dlc != 0 && !dlc.contains(d.dlc))
                continue;
            if (!d.language.isEmpty() && !d.language.equals(language))
                continue;
            ret.add(d);
        }
        return ret;
    }

    static long size(List<Depot> list, String branch) {
        long ret = 0;
        for (Depot d : list) {
            Long size = d.sizes.get(branch);
            ret += size != null && size > 0 ? size : 0;
        }
        return ret;
    }

    /** Only the packages of the addons. */
    List<Depot> selectDlc(String branch, String language, Set<Integer> dlc) {
        List<Depot> ret = new ArrayList<>();
        for (Depot d : select(branch, language, dlc)) {
            if (d.dlc != 0)
                ret.add(d);
        }
        return ret;
    }

    /** The languages that this version has files for, empty when the files of the game are the same for all. */
    Set<String> languages(String branch) {
        Set<String> ret = new TreeSet<>();
        for (Depot d : depots) {
            Long size = d.sizes.get(branch);
            if (d.dlc == 0 && !d.language.isEmpty() && size != null && size != 0)
                ret.add(d.language);
        }
        // Gothic 1: the files of the game speak English, the packages of the other languages go over them
        if (!ret.isEmpty() && !select(branch, "", Collections.<Integer>emptySet()).isEmpty())
            ret.add("english");
        return ret;
    }

    /** The versions that have something to download, the usual one first. */
    List<Branch> versions() {
        List<Branch> ret = new ArrayList<>();
        for (Branch b : branches) {
            // "Gothic Classic in Unreal" is another engine
            if (b.name.toLowerCase(Locale.ROOT).contains("unreal"))
                continue;
            if (select(b.name, "", Collections.<Integer>emptySet()).isEmpty() && languages(b.name).isEmpty())
                continue;
            if (b.name.equals(PUBLIC))
                ret.add(0, b);
            else
                ret.add(b);
        }
        return ret;
    }

    /** The addons with files in this version. */
    List<Dlc> addons(String branch, String language) {
        List<Dlc> ret = new ArrayList<>();
        for (Dlc d : dlcs) {
            // the voices of the Chronicles 1.x: a game in this language has them in its own package
            if ((d.appId == 1495950 && "polish".equals(language)) || (d.appId == 2887650 && "russian".equals(language)))
                continue;
            if (size(selectDlc(branch, language, Collections.singleton(d.appId)), branch) > 0)
                ret.add(d);
        }
        return ret;
    }

    /** "The Chronicles of Myrtana: Archolos - Hardcore Mode" of the game of this name is "Hardcore Mode". */
    static String shortName(String dlc, String game) {
        String s = dlc.trim();
        if (!game.isEmpty() && s.toLowerCase(Locale.ROOT).startsWith(game.toLowerCase(Locale.ROOT)))
            s = s.substring(game.length());
        int k = 0;
        while (k < s.length() && !Character.isLetterOrDigit(s.charAt(k)))
            ++k;
        return k < s.length() ? s.substring(k) : dlc;
    }
}
