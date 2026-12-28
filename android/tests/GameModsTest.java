package org.opengothic.app;

import java.io.File;
import java.io.IOException;
import java.nio.charset.Charset;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.List;

/**
 * The search for the mods of an installation (GameMods), on a computer:
 *   javac -d <new folder> android/java/org/opengothic/app/GameMods.java android/tests/GameModsTest.java
 *   java -cp <new folder> org.opengothic.app.GameModsTest
 */
public final class GameModsTest {
    private static void check(boolean ok, String what) {
        if (!ok)
            throw new AssertionError(what);
    }

    private static void write(File f, String text, Charset cs) throws IOException {
        f.getParentFile().mkdirs();
        Files.write(f.toPath(), text.getBytes(cs));
    }

    public static void main(String[] args) throws IOException {
        Charset ascii = StandardCharsets.US_ASCII;
        File root = Files.createTempDirectory("gamemods").toFile();
        check(GameMods.find(root, "-", true).isEmpty(), "an empty folder");

        File sys = new File(root, "SYSTEM");
        write(new File(sys, "Gothic.ini"), "[GAME]\r\nx=1\r\n", ascii);
        write(new File(sys, "GothicGame.ini"), "[INFO]\r\nTitle=Gothic II\r\n[FILES]\r\nVDF=\r\nGame=Content\\Gothic\r\n", ascii);
        write(new File(sys, "SystemPack.ini"), "[PARAMETERS]\r\na=1\r\n", ascii);
        write(new File(sys, "g2_classic.ini"), "[INFO]\r\nTitle=Classic\r\n[FILES]\r\nVDF=g2_classic.mod\r\n", ascii);
        write(new File(sys, "zUtilities.ini"), "[HUD]\r\nShowExp=1\r\n", ascii);
        write(new File(sys, "readme.txt"), "[INFO]\r\nTitle=x\r\n", ascii);
        check(GameMods.find(root, "-", true).isEmpty(), "a game without mods");

        write(new File(root, "DATA/ModVDF/ODYSSEE.MOD"), "x", ascii);
        write(new File(root, "DATA/ModVDF/Sub/Extra.vdf"), "x", ascii);
        write(new File(root, "DATA/ModVDF/Empty.mod"), "", ascii);
        write(new File(sys, "Odyssee_PL.INI"), "[Info]\r\nTitle = Odyseja: W imieniu Króla żółć\r\nVersion=2.0 ; x\r\n[FILES]\r\nvdf=Odyssee.mod  extra.vdf\r\n",
                Charset.forName("windows-1250"));
        write(new File(sys, "Returning.ini"), "[INFO]\r\nTitle=Возвращение\r\nVersion=2\r\n[FILES]\r\nVDF=Empty.mod Data\\ModVDF\\Lost.mod\r\n",
                Charset.forName("windows-1251"));
        write(new File(sys, "Aaa.ini"), "\ufeff[INFO]\nTitle=Złote Wrota\n[SETTINGS]\nWorld=NewWorld\\NewWorld.zen\n", StandardCharsets.UTF_8);
        write(new File(sys, "NoTitle.ini"), "; a comment\n[SETTINGS]\nWorld=x.zen", ascii);
        write(new File(sys, "Same.ini"), "[INFO]\nTitle=Same 1.5\nVersion=1.5\n", ascii);
        write(new File(sys, "Broken.ini"), "[\n=\n[INFO\nTitle", ascii);
        write(new File(sys, "Zero.ini"), "", ascii);

        List<GameMods.Mod> mods = GameMods.find(root, "-", true);
        check(mods.size() == 5, "five mods, " + mods.size());
        GameMods.Mod o = GameMods.byIni(mods, "odyssee_pl.ini");
        check(o != null && o.ini.equals("Odyssee_PL.INI"), "the name as on the disk");
        check(GameMods.label(o).equals("Odyseja: W imieniu Króla żółć 2.0  (Odyssee_PL.INI)"), GameMods.label(o));
        check(o.missing.isEmpty(), "the volumes in any case and folder: " + o.missing);
        GameMods.Mod r = GameMods.byIni(mods, "Returning.ini");
        check(r.title.equals("Возвращение"), r.title);
        check(r.missing.toString().equals("[Empty.mod, Lost.mod]"), r.missing.toString());
        check(GameMods.byIni(mods, "Aaa.ini").title.equals("Złote Wrota"), "UTF-8 with a mark");
        check(GameMods.label(GameMods.byIni(mods, "NoTitle.ini")).equals("NoTitle"), "no title");
        check(GameMods.title(GameMods.byIni(mods, "Same.ini")).equals("Same 1.5"), "the version once");
        check(GameMods.byIni(mods, "gone.ini") == null, "a mod that is gone");
        check(mods.get(0).ini.equals("NoTitle.ini"), "the order of the titles: " + mods.get(0).ini);
        check(GameMods.byIni(GameMods.find(root, "AAA.INI", true), "Aaa.ini") == null, "the own ini of the tile");

        write(new File(sys, "GothicII.ini"), "[INFO]\r\nTitle=Gothic II: New Balance\r\nVersion=8.0\r\n[FILES]\r\nVDF=AB_Scripts.vdf\r\n", ascii);
        write(new File(sys, "NewBalance.ini"), "[INFO]\r\nTitle=Gothic II: New Balance\r\n[FILES]\r\nVDF=AB_Anims.vdf AB_Scripts.vdf\r\n", ascii);
        write(new File(sys, "aNb.ini"), "[INFO]\r\nTitle=x\r\n[FILES]\r\nVDF=ab_scripts.vdf\r\n", ascii);
        mods = GameMods.find(root, "-", true);
        check(mods.size() == 6, "New Balance once, " + mods.size());
        GameMods.Mod nb = GameMods.byIni(mods, "GothicII.ini");
        check(nb != null && nb.newBalance && nb.missing.isEmpty(), "New Balance has an engine of its own");
        check(!GameMods.byIni(mods, "Returning.ini").newBalance, "another mod has not");
        System.out.println("GameMods: ok");
    }
}
