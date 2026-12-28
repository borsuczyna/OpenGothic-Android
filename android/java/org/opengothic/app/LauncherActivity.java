package org.opengothic.app;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.res.ColorStateList;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.ColorMatrix;
import android.graphics.ColorMatrixColorFilter;
import android.graphics.Outline;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewOutlineProvider;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.PopupMenu;
import android.widget.ProgressBar;
import android.widget.TextView;
import android.widget.Toast;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/**
 * The library: the games that can be played here, each with its own place on the phone. A game is downloaded from Steam
 * (the account of the player) or imported from a ZIP of an installation, and then it is played with one touch.
 */
public final class LauncherActivity extends Activity {
    private static final int REQUEST_IMPORT = 1;
    private static final int REQUEST_LOGIN = 3;
    private static final int REQUEST_EXPORT_SAVES = 4;
    private static final int REQUEST_IMPORT_SAVES = 5;
    private static final int REQUEST_STORAGE = 6;
    private static final int REQUEST_ORIGINAL_SAVE = 7;
    private static final int REQUEST_GPU_DRIVER = 8;
    private static final String[] SAVE_GAMES = {
            "Gothic 1", "Gothic 2", "Gothic 2 Noc Kruka", "Gothic 2 Kroniki Myrtany"
    };
    private static final String[] SAVE_GAME_IDS = {"gothic1", "gothic2", "gothic2_notr", "myrtana"};
    private static final int MAX_ENTRIES = 200000;
    private static final long MAX_SIZE = 20L * 1024 * 1024 * 1024;

    private static final int GOLD = 0xffe3cf9f;
    private static final int CREAM = 0xfff1e7cd;
    private static final int GREY = 0xff9fb2c0;

    /** The games that can be installed next to each other. The folder of Gothic II is the one that older versions had. */
    private static final class GameDef {
        final String folder;
        final String title;
        final String subtitle;
        final int appId;
        final String cover;
        final String ini;   // the ini of the mod in System, "-" for a game with no mod

        GameDef(String folder, String title, String subtitle, int appId, String cover, String ini) {
            this.folder = folder;
            this.title = title;
            this.subtitle = subtitle;
            this.appId = appId;
            this.cover = cover;
            this.ini = ini;
        }
    }

    // app ids of Steam: Gothic 1 Classic, Gothic II: Gold Edition (with Night of the Raven), The Chronicles of Myrtana: Archolos
    private static final GameDef[] GAMES = {
        new GameDef("Gothic1", "Gothic", "", 65540, "covers/gothic1.webp", "-"),
        new GameDef("Gothic2", "Gothic II", "Noc Kruka", 39510, "covers/gothic2.webp", "-"),
        new GameDef("Myrtana", "The Chronicles of Myrtana", "Archolos", 1467450, "covers/myrtana.webp", "TheChroniclesOfMyrtana.ini"),
        // Gothic II with the mod New Balance in a folder of its own, played with the engine of the mod (NbGameActivity); no download from Steam
        new GameDef("NewBalance", "Gothic II", "New Balance", 0, "covers/newbalance.webp", NbEngine.INI),
        // Gothic 3 (the port of matixds99/Gothic-3-Android, the submodule g3/) is played from a folder of the PC copy on the phone: no
        // download from Steam, no ZIP, no ini
        new GameDef(Gothic3Engine.FOLDER, "Gothic 3", "", 0, "covers/gothic3.webp", "-"),
    };
    private static final int NB = 3;
    private static final int G3 = 4;

    /** The names that Steam gives the languages of a game and what the player reads. */
    private static final String[][] LANGUAGES = {
        {"polish", "Polski"}, {"english", "English"}, {"german", "Deutsch"}, {"russian", "Русский"},
        {"french", "Français"}, {"spanish", "Español"}, {"italian", "Italiano"}, {"czech", "Čeština"},
    };

    private static final class Card {
        FrameLayout root;
        ImageView cover;
        TextView title;
        TextView subtitle;
        TextView chip;
        TextView error;
        TextView detail;
        ProgressBar bar;
        Button primary;
        TextView menu;
    }

    private static final String PREF_HIDDEN_TILES = "hiddenTiles";

    private final Card[] cards = new Card[GAMES.length];
    private LinearLayout cardsRow;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private SharedPreferences prefs;
    private SteamStore store;
    private SteamStore.Session session;
    private Set<Integer> owned;           // null: not known
    private TextView updateButton;
    private boolean updateAvailable;
    private UpdateCheck.Release updateRelease;

    private File external;
    private int lastPlayed = 1;
    private boolean askedAboutExit;
    private volatile int importing = -1;  // the game that is imported or removed now
    private volatile String importText = "";
    private int importTarget = -1;
    private int originalSaveGame = 1;    // the game that the chosen save of the original goes to (Gothic II or New Balance)
    private int folderTarget = -1;        // the game that waits for the access to the files of the phone to choose a folder for it
    private int saveImportMode = SaveImport.OVERWRITE;
    private String saveGameId = "gothic2_notr";
    private boolean ownedAsked;
    private boolean loginShown;

    @Override
    public void onCreate(Bundle state) {
        super.onCreate(state);
        external = getExternalFilesDir(null);
        if (external == null) {
            finish();
            return;
        }
        prefs = getSharedPreferences(SteamBridge.PREFS, MODE_PRIVATE);
        store = new SteamStore(this);
        lastPlayed = Math.max(0, Math.min(GAMES.length - 1, prefs.getInt("game", 1)));
        SystemUi.hideBars(this);
        setContentView(buildUi());
        reloadSession();
        refresh();
        checkUpdate();
        WorkDir.prepare(this);
        ui.postDelayed(this::tick, 600);
    }

    /**
     * The saves, the settings and the logs of the game go to Documents/OpenGothic, which a file manager shows, when the application
     * may write there (WorkDir). Android asks for the access to all the files for it: the player is asked once, and can allow it later
     * with "Use a folder on the phone" too.
     */
    private void askWorkDir() {
        if (WorkDir.canUsePublic(this) || prefs.getBoolean("workDirAsked", false))
            return;
        prefs.edit().putBoolean("workDirAsked", true).apply();
        new AlertDialog.Builder(this)
                .setTitle(Texts.t("Saves and logs", "Zapisy i logi"))
                .setMessage(Texts.t("The saves, the settings and the logs of the game can be kept in the folder Documents/OpenGothic, where any "
                                + "file manager finds them (now they are in the files of the application, which can be seen only with root). "
                                + "Android needs the access to all the files for it. Allow it on the next screen and come back here.",
                        "Zapisy, ustawienia i logi gry mogą być w folderze Documents/OpenGothic, gdzie znajdzie je każdy menedżer plików "
                                + "(teraz są w plikach aplikacji, widocznych tylko z rootem). Android wymaga do tego dostępu do wszystkich plików. "
                                + "Zezwól na następnym ekranie i wróć tutaj."))
                .setPositiveButton(Texts.t("Allow", "Zezwól"), (d, w) -> {
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R)
                        openAllFilesSettings();
                    else
                        requestPermissions(new String[] {android.Manifest.permission.READ_EXTERNAL_STORAGE,
                                android.Manifest.permission.WRITE_EXTERNAL_STORAGE}, REQUEST_STORAGE);
                })
                .setNegativeButton(Texts.t("Not now", "Nie teraz"), null)
                .show();
    }

    /** Asks GitHub once at the start, a failure (no connection) only means that nothing is shown. */
    private void checkUpdate() {
        final String mine = version();
        new Thread(() -> {
            try {
                final UpdateCheck.Release release = UpdateCheck.release();
                final boolean newer = UpdateCheck.newer(release.version, mine);
                runOnUiThread(() -> {
                    updateAvailable = newer;
                    updateRelease   = release;
                    if (updateButton != null)
                        updateButton.setVisibility(newer ? View.VISIBLE : View.GONE);
                    // offered by itself once for every version: the chip stays for the player who said "later"
                    if (newer && !isFinishing() && !release.version.equals(prefs.getString("updateAsked", ""))) {
                        prefs.edit().putString("updateAsked", release.version).apply();
                        showUpdate();
                    }
                });
            } catch (IOException ignored) {
                // no connection or no answer: no label
            }
        }, "update-check").start();
    }

    /**
     * The newer version: the player is asked, then the link of the APK of the release is opened in the browser, which downloads it and
     * installs it. The launcher itself neither downloads nor installs packages: Google Play Protect blocks an application that does
     * ("harmful application", 2026-11-28 and again 2026-12-20).
     */
    private void showUpdate() {
        final UpdateCheck.Release release = updateRelease;
        if (release == null)
            return;
        final boolean hasApk = !release.apkUrl.isEmpty();
        String size = release.apkSize > 0 ? " (" + (release.apkSize + 1048575) / 1048576 + " MB)" : "";
        AlertDialog.Builder b = new AlertDialog.Builder(this)
                .setTitle(Texts.t("Update available", "Dostępna aktualizacja") + " " + release.version)
                .setMessage(Texts.t("Your version: ", "Twoja wersja: ") + version() + "\n\n"
                        + (hasApk
                        ? Texts.t("The browser downloads the new version" + size + ". When it is done, open the file from the notification "
                                        + "of the browser (or from Downloads) and confirm the installation. Your games and saves stay.",
                                "Przeglądarka pobierze nową wersję" + size + ". Gdy skończy, otwórz plik z powiadomienia przeglądarki "
                                        + "(albo z Pobranych) i potwierdź instalację. Gry i zapisy zostają.")
                        : Texts.t("The release has no APK. Open its page?", "Wydanie nie ma pliku APK. Otworzyć jego stronę?")))
                .setNegativeButton(Texts.t("Later", "Później"), null);
        if (hasApk) {
            b.setPositiveButton(Texts.t("Download", "Pobierz"), (d, w) -> openUrl(release.apkUrl));
            b.setNeutralButton(Texts.t("Release page", "Strona wydania"), (d, w) -> openReleasePage());
        } else {
            b.setPositiveButton(Texts.t("Release page", "Strona wydania"), (d, w) -> openReleasePage());
        }
        b.show();
    }

    private void openReleasePage() {
        openUrl(UpdateCheck.PAGE);
    }

    private void openUrl(String url) {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
        } catch (RuntimeException e) {
            // no browser
            Toast.makeText(this, url, Toast.LENGTH_LONG).show();
        }
    }

    private String version() {
        try {
            String name = getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
            return name != null ? name : "";
        } catch (android.content.pm.PackageManager.NameNotFoundException e) {
            return "";
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        NbInstallUi.onResume(this);   // New Balance installer
        gpuDriverCrashed();
        if (external == null)
            return;
        reloadSession();
        refresh();
        // the access to all the files may have been allowed just now: the files of the game go to Documents/OpenGothic
        WorkDir.prepare(this);
        // the player came back from the settings where the access to all the files was allowed: the choice of the folder goes on
        if (folderTarget >= 0 && hasStorageAccess()) {
            int game = folderTarget;
            folderTarget = -1;
            showFolderPicker(game);
        }
        // the game is over: the files of a mod from Spine leave the folder of the game
        if (!SpineActivity.gameRunning(this)) {
            SpineActivation.restore(new File(external, "spine"));
            SefarisReport.afterRun(this);   // the engine log of a Sefaris mod that was played goes to the report of that mod
        }
        checkGameExit();
    }

    /**
     * The game that ends a few seconds after it has started did not want to: the end of its log is shown, so that the reason
     * is known (and can be sent to somebody) without a computer.
     */
    private void checkGameExit() {
        long started = prefs.getLong("started", 0);
        if (started == 0 || askedAboutExit)
            return;
        prefs.edit().remove("started").apply();
        boolean quick = System.currentTimeMillis() - started < 25000;
        if (!quick && !Logs.crashedSince(this, started))
            return;
        askedAboutExit = true;
        String tail = Logs.tail(new java.io.File(WorkDir.current(this), "crash.log"), 1500);
        if (tail.isEmpty())
            tail = Logs.tail(new java.io.File(WorkDir.current(this), "log.txt"), 1500);
        // the engine did not find the game in its folder: the reason in words of the player, before the log
        String reason = "";
        if (Logs.tail(new java.io.File(WorkDir.current(this), "log.txt"), 4000).contains("Invalid gothic path"))
            reason = Texts.t("The game was not found in its folder (the Data folder with the .vdf archives is missing). Check that the folder of the game is the one that holds Data, _work and System directly (an archive is sometimes unpacked one folder deeper), or choose the folder again in the menu of the tile.\n\n",
                    "Gra nie znalazła swoich plików w folderze (brakuje folderu Data z archiwami .vdf). Sprawdź, czy folder gry to ten, w którym bezpośrednio są Data, _work i System (archiwum bywa rozpakowane o jeden folder głębiej), albo wskaż folder ponownie w menu kafelka.\n\n");
        new AlertDialog.Builder(this)
                .setTitle(Texts.t("The game has closed", "Gra się zamknęła"))
                .setMessage(reason + Texts.t("The game ended a moment after the start. If it was not meant to, send the log.\n\n",
                        "Gra zakończyła się chwilę po starcie. Jeśli to nie było zamierzone, wyślij log.\n\n") + tail)
                .setPositiveButton(Texts.t("Share the log", "Udostępnij log"), (d, w) -> {
                    askedAboutExit = false;
                    Logs.share(this);
                })
                .setNegativeButton(Texts.t("Close", "Zamknij"), (d, w) -> askedAboutExit = false)
                .setOnCancelListener(d -> askedAboutExit = false)
                .show();
    }

    @Override
    protected void onDestroy() {
        ui.removeCallbacksAndMessages(null);
        super.onDestroy();
    }

    // ---- the account

    private void reloadSession() {
        session = SteamBridge.available() ? store.load() : null;
        if (session == null) {
            owned = null;
            ownedAsked = false;
            boolean skipped = prefs.getBoolean(SteamBridge.SKIPPED, false);
            if (SteamBridge.available() && !skipped && !loginShown) {
                // nobody is signed in: the login is the first thing that is seen
                loginShown = true;
                startActivityForResult(SteamBridge.loginIntent(this), REQUEST_LOGIN);
            }
            return;
        }
        if (owned == null)
            owned = store.loadOwned();
        if (!ownedAsked) {
            ownedAsked = true;
            askOwned(session);
        }
    }

    /** The games of the account change when the player buys one: asked again at every start. */
    private void askOwned(final SteamStore.Session s) {
        new Thread(() -> {
            Set<Integer> have = null;
            boolean again = false;
            try {
                Set<Integer> ids = new HashSet<>();
                for (GameDef g : GAMES)
                    ids.add(g.appId);
                have = SteamBridge.owned(s, ids);
            } catch (SteamBridge.Denied e) {
                again = e.signIn;
            }
            final Set<Integer> result = have;
            final boolean gone = again;
            runOnUiThread(() -> {
                if (isFinishing())
                    return;
                if (gone) {
                    store.clear();
                    session = null;
                    owned = null;
                    ownedAsked = false;
                    loginShown = false;
                    reloadSession();
                } else if (result != null) {
                    owned = result;
                    store.saveOwned(result);
                }
                refresh();
            });
        }, "steam-owned").start();
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == REQUEST_LOGIN) {
            loginShown = false;
            if (result != RESULT_OK && !prefs.getBoolean(SteamBridge.SKIPPED, false)) {
                finish();
                return;
            }
            ownedAsked = false;
            reloadSession();
            refresh();
            return;
        }
        if (request == REQUEST_ORIGINAL_SAVE) {
            if (result != RESULT_OK || data == null || data.getData() == null)
                return;
            runOriginalSaveImport(data.getData());
            return;
        }
        if (request == REQUEST_GPU_DRIVER) {
            if (result == RESULT_OK && data != null && data.getData() != null)
                installGpuDriver(data.getData());
            return;
        }
        if (request == REQUEST_IMPORT_SAVES || request == REQUEST_EXPORT_SAVES) {
            if (result != RESULT_OK || data == null || data.getData() == null)
                return;
            runSaveTransfer(request == REQUEST_EXPORT_SAVES, data.getData());
            return;
        }
        if (request != REQUEST_IMPORT || result != RESULT_OK || data == null || data.getData() == null || importTarget < 0)
            return;

        final Uri uri = data.getData();
        final int game = importTarget;
        importing = game;
        importText = Texts.t("Importing...", "Importowanie...");
        refresh();
        new Thread(() -> importArchive(uri, game), "game-import").start();
    }

    // ---- the screen

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    /** The one menu of the header: the mods (Spine, Sefaris, the installed ones), the saves, the tiles, the folders, Steam, the licenses. */
    private void showMainMenu(View anchor) {
        PopupMenu menu = new PopupMenu(this, anchor);
        android.view.Menu m = menu.getMenu();
        m.add(0, 1, 0, Texts.t("Mods: Spine", "Mody: Spine"));
        m.add(0, 2, 1, Texts.t("Mods: Sefaris", "Mody: Sefaris"));
        m.add(0, 3, 2, Texts.t("Installed mods", "Zainstalowane mody"));
        m.add(0, 4, 3, Texts.t("Saves", "Zapisy"));
        m.add(0, 5, 4, Texts.t("Location of saves and logs", "Lokalizacja zapisów i logów"));
        m.add(0, 6, 5, Texts.t("Tiles", "Kafelki"));
        if (session != null)
            m.add(0, 7, 6, "Steam: " + (session.account.isEmpty() ? "Steam" : session.account));
        else if (SteamBridge.available())
            m.add(0, 7, 6, Texts.t("Sign in to Steam", "Zaloguj do Steam"));
        m.add(0, 8, 7, Texts.t("GPU driver", "Sterownik GPU"));
        m.add(0, 9, 8, Texts.t("About, privacy, licenses", "O aplikacji, prywatność, licencje"));
        menu.setOnMenuItemClickListener(item -> {
            switch (item.getItemId()) {
                case 1: startActivity(new Intent(this, SpineActivity.class)); break;
                case 2: startActivity(new Intent(this, SefarisActivity.class)); break;
                case 3: startActivity(new Intent(this, ModsActivity.class)); break;
                case 4: showSavePanel(); break;
                case 5: showLocations(); break;
                case 6: showTilesDialog(); break;
                case 7: accountMenu(); break;
                case 8: showGpuDriver(); break;
                case 9: startActivity(new Intent(this, AboutActivity.class)); break;
                default: return false;
            }
            return true;
        });
        menu.show();
    }

    // ---- custom GPU driver (GpuDriver): Turnip on Adreno, PanVK on Mali

    private void showGpuDriver() {
        final String title = Texts.t("GPU driver", "Sterownik GPU");
        if (!GpuDriver.supported()) {
            new AlertDialog.Builder(this)
                    .setTitle(title)
                    .setMessage(Texts.t("Custom drivers work only on 64-bit phones with Adreno (Turnip) or Mali (PanVK) graphics and Android 9 or newer. "
                                    + "This phone uses its own driver.",
                            "Własne sterowniki działają tylko na 64-bitowych telefonach z grafiką Adreno (Turnip) lub Mali (PanVK) i Androidem 9 lub nowszym. "
                                    + "Ten telefon używa swojego sterownika."))
                    .setPositiveButton("OK", null)
                    .show();
            return;
        }
        final List<GpuDriver.Driver> list = GpuDriver.list(this);
        final GpuDriver.Driver sel = GpuDriver.selected(this);
        final String[] names = new String[list.size() + 1];
        names[0] = Texts.t("Driver of the phone (default)", "Sterownik telefonu (domyślny)");
        int checked = 0;
        for (int i = 0; i < list.size(); ++i) {
            names[i + 1] = list.get(i).title();
            if (sel != null && sel.id.equals(list.get(i).id))
                checked = i + 1;
        }
        final int[] choice = {checked};

        StringBuilder info = new StringBuilder();
        String[] last = GpuDriver.lastStatus(this);
        if (last != null) {
            info.append(Texts.t("Last game: ", "Ostatnia gra: "));
            if ("custom".equals(last[0]))
                info.append(Texts.t("custom driver", "własny sterownik"));
            else if ("fallback".equals(last[0]))
                info.append(Texts.t("the custom driver did not load, the phone's one was used", "własny sterownik się nie załadował, użyty sterownik telefonu"));
            else
                info.append(Texts.t("driver of the phone", "sterownik telefonu"));
            if (!last[1].isEmpty())
                info.append("\n").append(last[1]);
            info.append("\n\n");
        }
        if (GpuDriver.adreno())
            info.append(Texts.t("A driver is a .zip package with meta.json, like the ones of the emulators (Turnip for Adreno, e.g. K11MCH1/AdrenoToolsDrivers on GitHub). ",
                    "Sterownik to paczka .zip z meta.json, taka jak dla emulatorów (Turnip dla Adreno, np. K11MCH1/AdrenoToolsDrivers na GitHubie). "));
        else
            info.append(Texts.t("A driver is a .zip package with meta.json, like the ones of the emulators: PanVK for Mali, in a build for the kernel driver of the phone (kbase) "
                            + "and for the model of its GPU. These drivers are experimental: the game may not start, or run worse than with the phone's driver. ",
                    "Sterownik to paczka .zip z meta.json, taka jak dla emulatorów: PanVK dla Mali, w wersji na sterownik jądra telefonu (kbase) "
                            + "i dla jego modelu GPU. To sterowniki eksperymentalne: gra może nie ruszyć albo działać gorzej niż na sterowniku telefonu. "));
        info.append(Texts.t("It works from the next start of the game, for OpenGothic, New Balance and Gothic 3. If the game crashes with it, the launcher goes back to the phone's driver.",
                "Działa od następnego uruchomienia gry, w OpenGothic, New Balance i Gothic 3. Gdy gra się z nim wywali, launcher wróci do sterownika telefonu."));

        // all in one scrolled view: the launcher is in landscape, the drivers, the text and the games do not fit in a title
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(dp(24), dp(4), dp(24), dp(4));
        TextView i = new TextView(this);
        i.setText(info);
        i.setTextSize(13);
        body.addView(i);

        android.widget.RadioGroup radios = new android.widget.RadioGroup(this);
        radios.setPadding(0, dp(6), 0, 0);
        for (int k = 0; k < names.length; ++k) {
            android.widget.RadioButton r = new android.widget.RadioButton(this);
            r.setId(View.generateViewId());
            r.setText(names[k]);
            radios.addView(r);
            final int index = k;
            r.setOnCheckedChangeListener((v, on) -> {
                if (on)
                    choice[0] = index;
            });
            if (k == checked)
                r.setChecked(true);
        }
        body.addView(radios);

        // one driver is not as good in every engine (Gothic 3 may crawl where Gothic II runs well): the player chooses the games
        TextView use = new TextView(this);
        use.setText(Texts.t("Use the custom driver in:", "Używaj własnego sterownika w:"));
        use.setTextSize(13);
        use.setTypeface(Typeface.DEFAULT_BOLD);
        use.setPadding(0, dp(10), 0, 0);
        body.addView(use);
        final String[] engines = GpuDriver.ENGINES;
        final String[] engineNames = {"OpenGothic (Gothic, Gothic II, " + Texts.t("mods", "mody") + ")", "Gothic II New Balance", "Gothic 3"};
        for (int k = 0; k < engines.length; ++k) {
            final String engine = engines[k];
            android.widget.CheckBox box = new android.widget.CheckBox(this);
            box.setText(engineNames[k]);
            box.setChecked(GpuDriver.usedBy(this, engine));
            box.setOnCheckedChangeListener((v, on) -> GpuDriver.setUsedBy(this, engine, on));
            body.addView(box);
        }
        android.widget.ScrollView scroll = new android.widget.ScrollView(this);
        scroll.addView(body);

        AlertDialog.Builder b = new AlertDialog.Builder(this)
                .setTitle(title)
                .setView(scroll)
                .setPositiveButton("OK", (d, w) -> {
                    GpuDriver.select(this, choice[0] == 0 ? null : list.get(choice[0] - 1));
                    Toast.makeText(this, Texts.t("From the next start of the game.", "Od następnego uruchomienia gry."), Toast.LENGTH_SHORT).show();
                })
                .setNeutralButton(Texts.t("Add (.zip)", "Dodaj (.zip)"), (d, w) -> {
                    Intent open = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                    open.addCategory(Intent.CATEGORY_OPENABLE);
                    open.setType("*/*");
                    try {
                        startActivityForResult(open, REQUEST_GPU_DRIVER);
                    } catch (RuntimeException e) {
                        Toast.makeText(this, String.valueOf(e.getMessage()), Toast.LENGTH_LONG).show();
                    }
                });
        if (!list.isEmpty())
            b.setNegativeButton(Texts.t("Remove", "Usuń"), (d, w) -> {
                if (choice[0] == 0) {
                    Toast.makeText(this, Texts.t("Choose the driver to remove first.", "Najpierw zaznacz sterownik do usunięcia."), Toast.LENGTH_LONG).show();
                    return;
                }
                final GpuDriver.Driver drv = list.get(choice[0] - 1);
                new AlertDialog.Builder(this)
                        .setMessage(Texts.t("Remove the driver " + drv.title() + "?", "Usunąć sterownik " + drv.title() + "?"))
                        .setPositiveButton(Texts.t("Remove", "Usuń"), (d2, w2) -> {
                            GpuDriver.remove(this, drv);
                            showGpuDriver();
                        })
                        .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                        .show();
            });
        b.show();
    }

    private void installGpuDriver(Uri uri) {
        Toast.makeText(this, Texts.t("Installing the driver...", "Instalowanie sterownika..."), Toast.LENGTH_SHORT).show();
        new Thread(() -> {
            try {
                final GpuDriver.Driver d = GpuDriver.install(this, uri);
                GpuDriver.select(this, d);
                runOnUiThread(() -> {
                    if (isFinishing())
                        return;
                    Toast.makeText(this, Texts.t("Driver " + d.title() + " installed and chosen.", "Sterownik " + d.title() + " zainstalowany i wybrany."),
                            Toast.LENGTH_LONG).show();
                    showGpuDriver();
                });
            } catch (IOException | RuntimeException e) {
                final String why = e.getMessage() != null ? e.getMessage() : e.getClass().getSimpleName();
                runOnUiThread(() -> {
                    if (isFinishing())
                        return;
                    new AlertDialog.Builder(this)
                            .setTitle(Texts.t("The driver is not installed", "Sterownik nie został zainstalowany"))
                            .setMessage(why)
                            .setPositiveButton("OK", null)
                            .show();
                });
            }
        }, "gpu-driver").start();
    }

    /** The last game with a custom driver crashed before it ran for a while: the phone's driver is back, the player is told. */
    private void gpuDriverCrashed() {
        final GpuDriver.Driver d = GpuDriver.crashed(this);
        if (d == null || isFinishing())
            return;
        new AlertDialog.Builder(this)
                .setTitle(Texts.t("GPU driver", "Sterownik GPU"))
                .setMessage(Texts.t("The game closed soon after its start with the driver " + d.title() + ". The launcher uses the driver of the phone again; "
                                + "you can choose the custom one again in the menu, GPU driver.",
                        "Gra zamknęła się zaraz po starcie ze sterownikiem " + d.title() + ". Launcher wrócił do sterownika telefonu; "
                                + "własny możesz wybrać ponownie w menu, Sterownik GPU."))
                .setPositiveButton("OK", null)
                .show();
    }

    /** The tiles on the screen: the player chooses which games are shown; the choice is kept between starts. */
    private void showTilesDialog() {
        final int[] games = new int[GAMES.length];
        int count = 0;
        for (int i = 0; i < GAMES.length; ++i)
            if (cardAvailable(i))
                games[count++] = i;
        final String[] names = new String[count];
        final boolean[] checked = new boolean[count];
        final Set<String> hidden = hiddenTiles();
        for (int k = 0; k < count; ++k) {
            GameDef g = GAMES[games[k]];
            names[k] = g.subtitle.isEmpty() ? g.title : g.title + " \u2014 " + g.subtitle;
            checked[k] = !hidden.contains(g.folder);
        }
        new AlertDialog.Builder(this)
                .setTitle(Texts.t("Tiles on the screen", "Kafelki na ekranie"))
                .setMultiChoiceItems(names, checked, (d, which, on) -> checked[which] = on)
                .setPositiveButton("OK", (d, w) -> {
                    final Set<String> hide = new HashSet<>();
                    boolean any = false;
                    for (int k = 0; k < checked.length; ++k) {
                        if (checked[k])
                            any = true;
                        else
                            hide.add(GAMES[games[k]].folder);
                    }
                    if (!any) {
                        Toast.makeText(this, Texts.t("At least one tile must stay on the screen.",
                                "Przynajmniej jeden kafelek musi zostać na ekranie."), Toast.LENGTH_LONG).show();
                        return;
                    }
                    prefs.edit().putStringSet(PREF_HIDDEN_TILES, hide).apply();
                    layoutCards();
                    refresh();
                })
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                .show();
    }

    private View buildUi() {
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(dp(20), dp(14), dp(20), dp(20));
        page.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR,
                new int[] {0xff050b12, 0xff0e2130, 0xff060c13}));

        // the header: the name, and the account and the mods on the right
        LinearLayout header = new LinearLayout(this);
        header.setGravity(Gravity.CENTER_VERTICAL);
        page.addView(header, new LinearLayout.LayoutParams(-1, -2));

        LinearLayout names = new LinearLayout(this);
        names.setOrientation(LinearLayout.VERTICAL);
        header.addView(names, new LinearLayout.LayoutParams(-2, -2));
        TextView title = text("OpenGothic", 28, CREAM);
        title.setTypeface(Typeface.create("serif", Typeface.NORMAL));
        names.addView(title);
        names.addView(text(Texts.t("Your library", "Twoja biblioteka"), 13, GREY));

        // the game of the author: a small banner between the name and the buttons
        LinearLayout.LayoutParams promoParams = new LinearLayout.LayoutParams(0, dp(76), 1.f);
        promoParams.setMargins(dp(16), 0, dp(6), 0);
        header.addView(buildPromo(), promoParams);

        // a newer version of the application is published: the page of it opens
        updateButton = chip(Texts.t("Update available", "Dostępna aktualizacja"));
        updateButton.setTextColor(GOLD);
        updateButton.setBackground(round(0x33c9a24a, 0xff8a7640, dp(1), dp(20)));
        updateButton.setVisibility(View.GONE);
        updateButton.setOnClickListener(v -> showUpdate());
        header.addView(updateButton);

        // the mods, the saves, the tiles, the folders and the account behind one button: the banner of the game keeps the room
        TextView menu = chip("\u2630");
        menu.setTextSize(18);
        menu.setPadding(dp(14), dp(4), dp(14), dp(4));
        menu.setContentDescription(Texts.t("Menu", "Menu"));
        menu.setOnClickListener(this::showMainMenu);
        LinearLayout.LayoutParams menuParams = new LinearLayout.LayoutParams(-2, -2);
        menuParams.setMargins(dp(6), 0, 0, 0);
        header.addView(menu, menuParams);

        // the games
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams rp = new LinearLayout.LayoutParams(-1, 0, 1.f);
        rp.setMargins(0, dp(14), 0, 0);
        page.addView(row, rp);
        cardsRow = row;
        layoutCards();
        return page;
    }

    /** The game has its card in this build (New Balance and Gothic 3 need their engine in the APK). */
    private boolean cardAvailable(int game) {
        return !(game == NB && !NbEngine.packaged(this)) && !(game == G3 && !Gothic3Engine.packaged(this));
    }

    private Set<String> hiddenTiles() {
        Set<String> saved = prefs.getStringSet(PREF_HIDDEN_TILES, null);
        return saved != null ? new HashSet<>(saved) : new HashSet<>();
    }

    /** The cards of the games on the screen: a tile hidden in the Tiles dialog has no card. */
    private void layoutCards() {
        if (cardsRow == null)
            return;
        cardsRow.removeAllViews();
        for (int i = 0; i < cards.length; ++i)
            cards[i] = null;
        boolean[] shown = new boolean[GAMES.length];
        int count = 0;
        int first = -1;
        int last = -1;
        Set<String> hidden = hiddenTiles();
        for (int i = 0; i < GAMES.length; ++i) {
            shown[i] = cardAvailable(i) && !hidden.contains(GAMES[i].folder);
            if (shown[i]) {
                if (first < 0)
                    first = i;
                last = i;
                ++count;
            }
        }
        if (count == 0) {
            TextView hint = text(Texts.t("All tiles are hidden. Choose Tiles in the menu \u2630 to show them again.",
                    "Wszystkie kafelki są ukryte. Wybierz Kafelki w menu \u2630, aby je pokazać."), 16, GREY);
            hint.setGravity(Gravity.CENTER);
            cardsRow.addView(hint, new LinearLayout.LayoutParams(-1, -1));
            return;
        }
        for (int i = 0; i < GAMES.length; ++i) {
            if (!shown[i])
                continue;
            Card c = buildCard(i);
            cards[i] = c;
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, -1, 1.f);
            lp.setMargins(i == first ? 0 : dp(8), 0, i == last ? 0 : dp(8), 0);
            cardsRow.addView(c.root, lp);
        }
    }

    /** Summer Hideout: the picture, the logo, two lines about the game and the way to its Discord. */
    private View buildPromo() {
        final int radius = dp(16);
        FrameLayout box = new FrameLayout(this);
        box.setClipToOutline(true);
        box.setOutlineProvider(new ViewOutlineProvider() {
            @Override
            public void getOutline(View view, Outline outline) {
                outline.setRoundRect(0, 0, view.getWidth(), view.getHeight(), radius);
            }
        });
        box.setBackgroundColor(0xff0b1823);
        box.setOnClickListener(v -> openDiscord());

        ImageView bg = new ImageView(this);
        bg.setScaleType(ImageView.ScaleType.FIT_XY);
        Bitmap picture = loadCover("promo/summerhideout-bg.webp");
        if (picture != null)
            bg.setImageBitmap(picture);
        box.addView(bg, new FrameLayout.LayoutParams(-1, -1));

        // the picture is darker where the text is
        View shade = new View(this);
        shade.setBackground(new GradientDrawable(GradientDrawable.Orientation.LEFT_RIGHT,
                new int[] {0x4d050b12, 0xcc050b12, 0xf2050b12}));
        box.addView(shade, new FrameLayout.LayoutParams(-1, -1));

        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(dp(8), dp(4), dp(6), dp(4));
        box.addView(row, new FrameLayout.LayoutParams(-1, -1));

        ImageView logo = new ImageView(this);
        logo.setScaleType(ImageView.ScaleType.FIT_CENTER);
        Bitmap mark = loadCover("promo/summerhideout-logo.webp");
        if (mark != null)
            logo.setImageBitmap(mark);
        row.addView(logo, new LinearLayout.LayoutParams(dp(44), -1));
        // a banner that is too narrow for its text gives the room of the logo to it
        box.addOnLayoutChangeListener((v, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom) ->
                logo.setVisibility(right - left < dp(300) ? View.GONE : View.VISIBLE));

        LinearLayout texts = new LinearLayout(this);
        texts.setOrientation(LinearLayout.VERTICAL);
        texts.setGravity(Gravity.CENTER_VERTICAL);
        // the height is fixed: the description takes what is left under the name, and the text shrinks to fit
        LinearLayout.LayoutParams tp = new LinearLayout.LayoutParams(0, -1, 1.f);
        tp.setMargins(dp(8), 0, dp(6), 0);
        row.addView(texts, tp);

        LinearLayout titleRow = new LinearLayout(this);
        titleRow.setGravity(Gravity.BOTTOM);
        TextView name = text("Summer Hideout", 14, CREAM);
        name.setTypeface(Typeface.create("serif", Typeface.NORMAL));
        name.setSingleLine(true);
        name.setShadowLayer(dp(2), 0, dp(1), 0xff000000);
        titleRow.addView(name);
        TextView author = text(Texts.t("From the developer", "Od twórcy"), 10, GREY);
        author.setPadding(dp(8), 0, 0, dp(2));
        author.setSingleLine(true);
        titleRow.addView(author);
        texts.addView(titleRow);

        TextView about = text(Texts.t(
                "Live the summer of 2005 in a Polish village, rebuild a car and uncover the dark secrets of Racibórz-Zdrój.",
                "Przeżyj lato 2005 na polskiej wsi, odbuduj samochód i odkryj mroczne tajemnice Racibórz-Zdroju."), 10, 0xffd3dde3);
        about.setMaxLines(3);
        about.setEllipsize(android.text.TextUtils.TruncateAt.END);
        about.setTextColor(0xffeaf1f4);
        about.setShadowLayer(dp(2), 0, dp(1), 0xff000000);
        if (android.os.Build.VERSION.SDK_INT >= 26)
            about.setAutoSizeTextTypeUniformWithConfiguration(8, 11, 1, android.util.TypedValue.COMPLEX_UNIT_SP);
        texts.addView(about, new LinearLayout.LayoutParams(-1, 0, 1.f));

        TextView discord = text("Discord \u203a", 11, GOLD);
        discord.setGravity(Gravity.CENTER);
        discord.setSingleLine(true);
        discord.setPadding(dp(8), dp(5), dp(8), dp(5));
        discord.setBackground(round(0x33c9a24a, GOLD, dp(1), dp(18)));
        discord.setOnClickListener(v -> openDiscord());
        row.addView(discord);

        GradientDrawable border = new GradientDrawable();
        border.setColor(0);
        border.setCornerRadius(radius);
        border.setStroke(dp(1), 0xff2c4658);
        box.setForeground(border);
        return box;
    }

    private void openDiscord() {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse("https://discord.gg/summer-hideout")));
        } catch (android.content.ActivityNotFoundException ignored) {
            // no browser on the phone
        }
    }

    private Card buildCard(final int index) {
        final Card c = new Card();
        final int radius = dp(22);

        c.root = new FrameLayout(this);
        c.root.setClipToOutline(true);
        c.root.setOutlineProvider(new ViewOutlineProvider() {
            @Override
            public void getOutline(View view, Outline outline) {
                outline.setRoundRect(0, 0, view.getWidth(), view.getHeight(), radius);
            }
        });
        c.root.setBackgroundColor(0xff0b1823);

        c.cover = new ImageView(this);
        c.cover.setScaleType(ImageView.ScaleType.CENTER_CROP);
        Bitmap cover = loadCover(GAMES[index].cover);
        if (cover != null)
            c.cover.setImageBitmap(cover);
        c.root.addView(c.cover, new FrameLayout.LayoutParams(-1, -1));

        // the lower part is darker, the texts are on it
        View shade = new View(this);
        shade.setBackground(new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
                new int[] {0x00050b12, 0x00050b12, 0xf0050b12}));
        c.root.addView(shade, new FrameLayout.LayoutParams(-1, -1));

        LinearLayout info = new LinearLayout(this);
        info.setOrientation(LinearLayout.VERTICAL);
        // the texts begin higher when there are more of them: a shade of their own goes with them, else a title was on the bright middle
        // of the picture
        info.setPadding(dp(14), dp(34), dp(14), dp(14));
        info.setBackground(new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
                new int[] {0x00050b12, 0x8c050b12, 0xa0050b12, 0xb4050b12}));
        c.root.addView(info, new FrameLayout.LayoutParams(-1, -2, Gravity.BOTTOM));

        c.title = text(GAMES[index].title, 24, CREAM);
        c.title.setTypeface(Typeface.create("serif", Typeface.NORMAL));
        c.title.setMaxLines(2);
        c.title.setShadowLayer(dp(4), 0, dp(1), 0xff000000);
        info.addView(c.title);
        c.subtitle = text(GAMES[index].subtitle, 14, 0xffc9d5de);
        c.subtitle.setShadowLayer(dp(3), 0, dp(1), 0xff000000);
        c.subtitle.setVisibility(GAMES[index].subtitle.isEmpty() ? View.GONE : View.VISIBLE);
        info.addView(c.subtitle);

        c.chip = text("", 12, GREY);
        c.chip.setPadding(dp(10), dp(3), dp(10), dp(3));
        LinearLayout.LayoutParams chipParams = new LinearLayout.LayoutParams(-2, -2);
        chipParams.setMargins(0, dp(6), 0, dp(6));
        info.addView(c.chip, chipParams);

        c.detail = text("", 12, 0xffc9d5de);
        c.detail.setShadowLayer(dp(3), 0, dp(1), 0xff000000);
        c.detail.setVisibility(View.GONE);
        info.addView(c.detail);

        c.error = text("", 12, 0xffe29a8c);
        c.error.setMaxLines(3);
        c.error.setShadowLayer(dp(3), 0, dp(1), 0xff000000);
        info.addView(c.error);

        c.bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        c.bar.setMax(1000);
        c.bar.setProgressTintList(ColorStateList.valueOf(GOLD));
        c.bar.setVisibility(View.GONE);
        LinearLayout.LayoutParams barParams = new LinearLayout.LayoutParams(-1, dp(6));
        barParams.setMargins(0, 0, 0, dp(8));
        info.addView(c.bar, barParams);

        c.primary = new Button(this);
        c.primary.setAllCaps(false);
        c.primary.setTextSize(16);
        c.primary.setOnClickListener(v -> onPrimary(index));
        info.addView(c.primary, new LinearLayout.LayoutParams(-1, dp(46)));

        // the menu of the game: the files of it
        c.menu = text("⋮", 22, 0xffe0e7e9);
        c.menu.setGravity(Gravity.CENTER);
        c.menu.setBackground(round(0x66050b12, 0, 0, dp(18)));
        c.menu.setOnClickListener(v -> cardMenu(index, v));
        FrameLayout.LayoutParams mp = new FrameLayout.LayoutParams(dp(36), dp(36), Gravity.TOP | Gravity.END);
        mp.setMargins(0, dp(10), dp(10), 0);
        c.root.addView(c.menu, mp);
        return c;
    }

    private Bitmap loadCover(String asset) {
        try (InputStream in = getAssets().open(asset)) {
            return BitmapFactory.decodeStream(in);
        } catch (IOException e) {
            return null;
        }
    }

    private TextView text(String s, int size, int color) {
        TextView v = new TextView(this);
        v.setText(s);
        v.setTextSize(size);
        v.setTextColor(color);
        return v;
    }

    private TextView chip(String s) {
        // small padding: the header is shared with the banner of the game, which needs the room for its text
        TextView v = text(s, 13, 0xffe0e7e9);
        v.setGravity(Gravity.CENTER);
        v.setSingleLine(true);
        v.setPadding(dp(10), dp(7), dp(10), dp(7));
        v.setBackground(round(0x33172530, 0xff33495a, dp(1), dp(20)));
        return v;
    }

    private GradientDrawable round(int fill, int stroke, int strokeWidth, int radius) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(fill);
        d.setCornerRadius(radius);
        if (strokeWidth > 0)
            d.setStroke(strokeWidth, stroke);
        return d;
    }

    // ---- the state of the games

    /** The folder in the files of the application: the downloads and the import of a ZIP go there, nothing else is ever deleted. */
    private File defaultRoot(int game) {
        return new File(external, GAMES[game].folder);
    }

    /** The folder that the game is played from: the one that the player has chosen, or the default one. */
    private File rootOf(int game) {
        return GameRoots.of(this, external, GAMES[game].folder);
    }

    private boolean isLinked(int game) {
        return GameRoots.linked(this, GAMES[game].folder) != null;
    }

    private static boolean isInstallation(File dir) {
        return GameRoots.isInstallation(dir);
    }

    /** Is the folder an installation of this game (Gothic 3 has its own check: Data/_compiledMesh.pak). */
    private static boolean isInstallation(int game, File dir) {
        return GameRoots.isInstallation(dir, GAMES[game].folder);
    }

    private boolean canDownload(int game) {
        return session != null && owned != null && owned.contains(GAMES[game].appId) && SteamBridge.available();
    }

    private void tick() {
        if (isFinishing())
            return;
        if (Downloads.state != null || importing >= 0)
            refresh();
        ui.postDelayed(this::tick, 600);
    }

    private void refresh() {
        if (external == null || cardsRow == null)
            return;
        Downloads.State dl = Downloads.state;
        Downloads.State busy = Downloads.running();
        boolean working = busy != null || importing >= 0;

        for (int i = 0; i < GAMES.length; ++i) {
            Card c = cards[i];
            if (c == null)
                continue;
            GameDef g = GAMES[i];
            boolean installed = isInstallation(i, rootOf(i));
            boolean downloading = busy != null && g.appId != 0 && busy.appId == g.appId;
            boolean importingThis = importing == i;

            c.error.setText("");
            c.detail.setVisibility(View.GONE);
            c.bar.setVisibility(View.GONE);
            c.menu.setVisibility((installed || canDownload(i)) && !working ? View.VISIBLE : View.GONE);

            // not installed: the picture is dimmed
            if (installed) {
                c.cover.clearColorFilter();
                c.cover.setImageAlpha(255);
            } else {
                ColorMatrix gray = new ColorMatrix();
                gray.setSaturation(0.35f);
                c.cover.setColorFilter(new ColorMatrixColorFilter(gray));
                c.cover.setImageAlpha(190);
            }

            // the border of the game that was played last
            boolean marked = i == lastPlayed && installed;
            GradientDrawable border = new GradientDrawable();
            border.setColor(0);
            border.setCornerRadius(dp(22));
            border.setStroke(dp(marked ? 2 : 1), marked ? GOLD : 0xff23394a);
            c.root.setForeground(border);

            if (downloading) {
                int pct = Math.round(busy.percent * 100);
                setChip(c, Texts.t("Downloading", "Pobieranie") + " " + pct + "%", 0x33c9a24a, 0xffe7c873);
                c.bar.setVisibility(View.VISIBLE);
                c.bar.setProgress(Math.round(busy.percent * 1000));
                c.detail.setText(Downloads.describe(busy));
                c.detail.setVisibility(View.VISIBLE);
                setPrimary(c, Texts.t("Stop", "Zatrzymaj"), false, true);
            } else if (importingThis) {
                setChip(c, importText, 0x33c9a24a, 0xffe7c873);
                setPrimary(c, "...", false, false);
            } else if (installed) {
                setChip(c, "✓  " + Texts.t("Installed", "Zainstalowane") + (isLinked(i) ? Texts.t(" (your folder)", " (twój folder)") : versionChip(i)),
                        0x331f7a4a, 0xff7fe0a0);
                // the mod that was played last: it is the first choice of the next start
                String mod = hasMods(i) && GameRoots.child(GameRoots.child(rootOf(i), "System"), prefs.getString(PREF_MOD + g.folder, "-")).isFile()
                        ? prefs.getString(PREF_MOD_TITLE + g.folder, "") : "";
                if (!mod.isEmpty()) {
                    c.detail.setText(Texts.t("Mod: ", "Modyfikacja: ") + mod);
                    c.detail.setVisibility(View.VISIBLE);
                }
                setPrimary(c, "▶  " + Texts.t("Play", "Graj"), true, !working);
                if (dl != null && g.appId != 0 && dl.appId == g.appId && dl.error != null)
                    c.error.setText(dl.error);   // another version or an addon
            } else if (i == G3) {
                // only a folder of the phone: the game has no download here and is too big for a ZIP
                setChip(c, Texts.t("No folder chosen", "Nie wskazano folderu"), 0x33415563, 0xff9fb2c0);
                setPrimary(c, Texts.t("Choose folder", "Wskaż folder"), false, !working);
            } else {
                setChip(c, Texts.t("Not installed", "Niezainstalowane"), 0x33415563, 0xff9fb2c0);
                if (dl != null && dl.appId == g.appId && dl.error != null)
                    c.error.setText(dl.error);
                if (canDownload(i))
                    setPrimary(c, Texts.t("Download", "Pobierz"), false, !working);
                else
                    setPrimary(c, Texts.t("Import", "Importuj"), false, !working);
            }
        }
    }

    /** The version, when it is not the usual one or when there are more of them on the phone. */
    private String versionChip(int game) {
        if (GAMES[game].appId == 0)
            return "";
        String branch = GameRoots.branchOf(rootOf(game), GAMES[game].folder);
        if (branch.equals(SteamApp.PUBLIC) && GameRoots.versions(external, GAMES[game].folder).size() < 2)
            return "";
        return " · " + versionName(branch);
    }

    private void setChip(Card c, String text, int fill, int color) {
        c.chip.setText(text);
        c.chip.setTextColor(color);
        c.chip.setBackground(round(fill, 0, 0, dp(14)));
    }

    private void setPrimary(Card c, String text, boolean gold, boolean enabled) {
        c.primary.setText(text);
        c.primary.setEnabled(enabled);
        c.primary.setTextColor(new ColorStateList(
                new int[][] {new int[] {-android.R.attr.state_enabled}, new int[] {}},
                new int[] {0xff62727b, gold ? 0xff171c20 : 0xffe9eef0}));
        GradientDrawable shape = round(gold ? GOLD : 0x66172530, gold ? 0xffefe0b8 : 0xff425761, dp(1), dp(12));
        c.primary.setBackground(new RippleDrawable(ColorStateList.valueOf(0x557f9caa), shape, null));
    }

    // ---- what the player does

    private void onPrimary(int game) {
        Downloads.State busy = Downloads.running();
        if (busy != null && GAMES[game].appId != 0 && busy.appId == GAMES[game].appId) {
            startService(SteamBridge.stopIntent(this));
            return;
        }
        if (isInstallation(game, rootOf(game))) {
            chooseVersionToPlay(game);
            return;
        }
        if (canDownload(game))
            askVersions(game);
        else if (game == G3)
            pickFolder(game);
        else
            chooseSource(game);
    }

    private void playInstalled(int game) {
        if (GameRoots.hasHardcore(rootOf(game)))
            chooseHardcoreToPlay(game);
        else
            choosePlay(game);
    }

    // ---- the versions and the addons of Steam (the "betas" and the DLC of the properties of a game there)

    /** The name of a version for the player: the usual one has none of its own. */
    private static String versionName(String branch) {
        return branch.equals(SteamApp.PUBLIC) ? Texts.t("The current version", "Aktualna wersja") : branch;
    }

    private File versionOf(int game, String branch) {
        for (File f : GameRoots.versions(external, GAMES[game].folder)) {
            if (GameRoots.branchOf(f, GAMES[game].folder).equals(branch))
                return f;
        }
        return null;
    }

    /** With more than one version on the phone the player chooses at the start. */
    private void chooseVersionToPlay(final int game) {
        final List<File> have = isLinked(game) ? new ArrayList<File>() : GameRoots.versions(external, GAMES[game].folder);
        if (have.size() < 2) {
            playInstalled(game);
            return;
        }
        final String[] names = new String[have.size()];
        int selected = 0;
        for (int i = 0; i < names.length; ++i) {
            names[i] = versionName(GameRoots.branchOf(have.get(i), GAMES[game].folder));
            if (have.get(i).equals(rootOf(game)))
                selected = i;
        }
        final int[] chosen = {selected};
        new AlertDialog.Builder(this)
                .setTitle(Texts.t("Which version?", "Która wersja?"))
                .setSingleChoiceItems(names, selected, (d, which) -> chosen[0] = which)
                .setPositiveButton(Texts.t("Play", "Graj"), (d, w) -> {
                    GameRoots.activate(this, GAMES[game].folder, have.get(chosen[0]));
                    refresh();
                    playInstalled(game);
                })
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                .show();
    }

    /** Asks Steam for the versions and the addons of the game, then the player chooses. */
    private void askVersions(final int game) {
        final SteamStore.Session s = session;
        if (s == null)
            return;
        final boolean[] stopped = {false};
        final AlertDialog wait = new AlertDialog.Builder(this)
                .setTitle(GAMES[game].title)
                .setMessage(Texts.t("Asking Steam for the versions and the addons...", "Pytam Steam o wersje i dodatki..."))
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), (d, w) -> stopped[0] = true)
                .setOnCancelListener(d -> stopped[0] = true)
                .show();
        new Thread(() -> {
            SteamApp got = null;
            String problem = null;
            try {
                got = SteamBridge.app(s, GAMES[game].appId);
            } catch (SteamBridge.Denied e) {
                problem = e.getMessage();
            }
            final SteamApp app = got;
            final String error = problem;
            runOnUiThread(() -> {
                if (isFinishing() || isDestroyed() || stopped[0])
                    return;
                wait.dismiss();
                if (app != null && !app.versions().isEmpty()) {
                    chooseVersion(game, app);
                } else if (isInstallation(game, rootOf(game))) {
                    new AlertDialog.Builder(this).setTitle("Steam")
                            .setMessage(error != null ? error : Texts.t("Steam has no other versions of this game.", "Steam nie ma innych wersji tej gry."))
                            .setPositiveButton("OK", null).show();
                } else {
                    // no list: the usual version, as before
                    chooseEdition(game, null, SteamApp.PUBLIC);
                }
            });
        }, "steam-versions").start();
    }

    private void chooseVersion(final int game, final SteamApp app) {
        final List<SteamApp.Branch> list = app.versions();
        if (list.size() == 1 && versionOf(game, list.get(0).name) == null) {
            chooseEdition(game, app, list.get(0).name);
            return;
        }
        final File root = rootOf(game);
        final String[] names = new String[list.size()];
        int selected = 0;
        for (int i = 0; i < names.length; ++i) {
            SteamApp.Branch b = list.get(i);
            File at = versionOf(game, b.name);
            StringBuilder t = new StringBuilder(versionName(b.name));
            if (at != null)
                t.append(Texts.t("  (installed)", "  (zainstalowana)"));
            if (b.time > 0)
                t.append("\n").append(android.text.format.DateFormat.getMediumDateFormat(this).format(new java.util.Date(b.time * 1000)));
            if (!b.description.isEmpty())
                t.append(b.time > 0 ? "  \u00b7  " : "\n").append(b.description);
            names[i] = t.toString();
            if (root.equals(at))
                selected = i;
        }
        final int[] chosen = {selected};
        new AlertDialog.Builder(this)
                .setTitle(Texts.t("Version of the game", "Wersja gry"))
                .setSingleChoiceItems(names, selected, (d, which) -> chosen[0] = which)
                .setPositiveButton(Texts.t("Next", "Dalej"), (d, w) -> versionChosen(game, app, list.get(chosen[0]).name))
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                .show();
    }

    private void versionChosen(int game, SteamApp app, String branch) {
        File at = versionOf(game, branch);
        if (at == null) {
            chooseEdition(game, app, branch);
            return;
        }
        // it is on the phone: it becomes the one that is played, and the addons that are not there can be added
        GameRoots.activate(this, GAMES[game].folder, at);
        refresh();
        String language = GameRoots.steamValue(at, "language");
        if (language == null)
            language = Texts.steamLanguage();
        Set<Integer> have = GameRoots.addonsOf(at);
        List<SteamApp.Dlc> missing = new ArrayList<>();
        for (SteamApp.Dlc d : app.addons(branch, language)) {
            if (!have.contains(d.appId))
                missing.add(d);
        }
        if (missing.isEmpty())
            Toast.makeText(this, Texts.t("This version will be played: ", "Uruchamiana będzie wersja: ") + versionName(branch), Toast.LENGTH_LONG).show();
        else
            chooseAddons(game, app, branch, language, true, missing, at);
    }

    /** installed: the version that the addons are for, null for a download of the whole game. */
    private void chooseAddons(final int game, final SteamApp app, final String branch, final String language, final boolean classic,
                              final List<SteamApp.Dlc> list, final File installed) {
        final String[] names = new String[list.size()];
        final boolean[] checked = new boolean[names.length];
        for (int i = 0; i < names.length; ++i) {
            SteamApp.Dlc d = list.get(i);
            long size = SteamApp.size(app.selectDlc(branch, language, java.util.Collections.singleton(d.appId)), branch);
            names[i] = d.name + "\n" + (d.owned ? size < 1024 * 1024 ? Texts.t("less than 1 MB", "mniej niż 1 MB") : Downloads.size(size)
                    : Texts.t("not on your account: add it in Steam first", "nie ma go na twoim koncie: najpierw dodaj go w Steam"));
            checked[i] = d.owned && size < 100L * 1024 * 1024;
        }
        SteamApp.Dlc shop = null;
        for (SteamApp.Dlc d : list) {
            if (!d.owned && shop == null)
                shop = d;
        }
        AlertDialog.Builder dialog = new AlertDialog.Builder(this);
        if (shop != null) {
            // the free ones are added to the account there with one button
            final String page = "https://store.steampowered.com/app/" + shop.appId;
            dialog.setNeutralButton(Texts.t("Open the shop", "Otwórz sklep"), (d, w) -> {
                try {
                    startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(page)));
                } catch (android.content.ActivityNotFoundException e) {
                    Toast.makeText(this, page, Toast.LENGTH_LONG).show();
                }
            });
        }
        dialog.setTitle(Texts.t("Addons (DLC)", "Dodatki (DLC)"))
                .setMultiChoiceItems(names, checked, (d, which, on) -> {
                    if (on && !list.get(which).owned) {
                        checked[which] = false;
                        ((AlertDialog) d).getListView().setItemChecked(which, false);
                        Toast.makeText(this, Texts.t("Add this addon to your account in the shop of Steam first.",
                                "Najpierw dodaj ten dodatek do swojego konta w sklepie Steam."), Toast.LENGTH_LONG).show();
                    } else {
                        checked[which] = on;
                    }
                })
                .setPositiveButton(Texts.t("Download", "Pobierz"), (d, w) -> {
                    Set<Integer> dlc = new java.util.TreeSet<>();
                    for (int i = 0; i < checked.length; ++i) {
                        if (checked[i])
                            dlc.add(list.get(i).appId);
                    }
                    if (installed == null || !dlc.isEmpty())
                        startDownload(game, language, classic, app, branch, dlc, installed);
                })
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                .show();
    }

    /** The app of Steam of Gothic II brings Night of the Raven and the mod Classic, Gothic II without the addon. The player keeps one or both. */
    private void chooseEdition(final int game, final SteamApp app, final String branch) {
        if (GAMES[game].appId != 39510) {
            chooseLanguage(game, true, app, branch);
            return;
        }
        // 0: with the addon only, 1: the original (without the addon), 2: both, the choice is made when the game starts
        final String[] names = {
                Texts.t("Gothic II + Night of the Raven (with the addon)", "Gothic II + Noc Kruka (z dodatkiem)"),
                Texts.t("Gothic II (the original, without the addon)", "Gothic II (oryginał, bez dodatku)"),
                Texts.t("Both versions (choose when the game starts)", "Obie wersje (wybór przy uruchomieniu)"),
        };
        final int[] chosen = {2};
        new AlertDialog.Builder(this)
                .setTitle(Texts.t("Version of Gothic II", "Wersja Gothic II"))
                .setSingleChoiceItems(names, 2, (d, which) -> chosen[0] = which)
                .setPositiveButton(Texts.t("Next", "Dalej"), (d, w) -> {
                    prefs.edit().putInt("g2edition", chosen[0]).apply();
                    chooseLanguage(game, chosen[0] != 0, app, branch);
                })
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                .show();
    }

    /** The ini of the mod Classic of Gothic II (Steam: System/g2_classic.ini), null when the installation has no such version. */
    private static String classicIni(File root) {
        File[] files = GameRoots.child(root, "System").listFiles();
        if (files == null)
            return null;
        String found = null;
        for (File f : files) {
            String n = f.getName().toLowerCase(java.util.Locale.ROOT);
            if (f.isFile() && n.startsWith("g2_classic") && n.endsWith(".ini") && (found == null || n.equals("g2_classic.ini")))
                found = f.getName();
        }
        return found;
    }

    /** The mods of the ini files are for the games of our engine: New Balance has its own ini and engine, Gothic 3 none. */
    private boolean hasMods(int game) {
        // the Chronicles 2.0 with the addon ask for the usual game or Hardcore instead, their volumes are for no other mod
        return game != NB && game != G3 && !GameRoots.hasHardcore(rootOf(game));
    }

    /** The ini of the mod that the tile was played with last, by the folder of the game ("mod_Gothic2"), and its title for the tile. */
    private static final String PREF_MOD = "mod_";
    private static final String PREF_MOD_TITLE = "modTitle_";

    private String gameName(int game) {
        return GAMES[game].title + (GAMES[game].subtitle.isEmpty() ? "" : ": " + GAMES[game].subtitle);
    }

    private List<GameMods.Mod> modsOf(int game) {
        if (!hasMods(game))
            return new ArrayList<GameMods.Mod>();
        // a mod from Spine or Sefaris lies in the folder of the game while it is played: it is not one that the player has copied there
        List<GameMods.Mod> mods = GameMods.find(rootOf(game), GAMES[game].ini, Texts.polish());
        for (java.util.Iterator<GameMods.Mod> i = mods.iterator(); i.hasNext(); ) {
            if (SpineActivation.placed(new File(external, "spine"), i.next().ini))
                i.remove();
        }
        return mods;
    }

    /**
     * What the tile starts: the game, Gothic II also without the addon (the mod Classic of Steam), or a mod that has an ini in System
     * (GameMods): the field "Mod" opens the list of them. The last choice is the first one. With nothing to choose from the game starts
     * at once.
     */
    private void choosePlay(final int game) {
        final List<GameMods.Mod> mods = modsOf(game);
        final boolean g2 = GAMES[game].appId == 39510;
        final String classic = g2 ? classicIni(rootOf(game)) : null;
        // what the player took when he downloaded the game: 0 addon, 1 original, 2 both. A folder without Classic has the choice too
        // (it was downloaded before, or it is the player's own): the dialog tells how to get the original
        final boolean versions = g2 && (classic != null || prefs.getInt("g2edition", -1) != 0);
        if (!versions && mods.isEmpty()) {
            startChosen(game, null);
            return;
        }

        final List<String> names = new ArrayList<>();
        names.add(g2 ? Texts.t("Gothic II + Night of the Raven (with the addon)", "Gothic II + Noc Kruka (z dodatkiem)")
                : gameName(game) + Texts.t(" (no mod)", " (bez modyfikacji)"));
        if (versions)
            names.add(Texts.t("Gothic II (the original, without the addon)", "Gothic II (oryginał, bez dodatku)")
                    + (classic == null ? "  —  " + Texts.t("not downloaded", "niepobrana") : ""));
        final int field = names.size();
        final GameMods.Mod before = GameMods.byIni(mods, prefs.getString(PREF_MOD + GAMES[game].folder, ""));
        names.add(Texts.t("Mod: ", "Modyfikacja: ") + (before != null ? GameMods.title(before) + "  ›"
                : mods.isEmpty() ? Texts.t("none found", "nie znaleziono")
                : Texts.t("choose from the list", "wybierz z listy") + " (" + mods.size() + ")  ›"));

        final int[] chosen = {before != null ? field : versions && prefs.getInt("g2played", 0) == 1 ? 1 : 0};
        new AlertDialog.Builder(this)
                .setTitle(Texts.t("Which version?", "Którą wersję uruchomić?"))
                .setSingleChoiceItems(names.toArray(new String[0]), chosen[0], (d, which) -> {
                    chosen[0] = which;
                    if (which == field) {
                        d.dismiss();
                        chooseMod(game, mods, true);
                    }
                })
                .setPositiveButton("▶  " + Texts.t("Play", "Graj"), (d, w) -> {
                    if (chosen[0] == field) {   // the mod of the last time, the list was not opened
                        playMod(game, before);
                        return;
                    }
                    if (chosen[0] == 1 && classic == null) {
                        new AlertDialog.Builder(this)
                                .setMessage(Texts.t("The original Gothic II (without the addon) is not in the folder of the game: the Steam download of this "
                                        + "installation did not bring it. Remove the game and download it again, choosing \"Gothic II (the original)\" "
                                        + "or \"Both versions\". If it is still missing, the app of Steam does not have it for your account.",
                                        "Oryginalnego Gothica II (bez dodatku) nie ma w folderze gry: pobranie tej instalacji ze Steama go nie przyniosło. "
                                        + "Usuń grę i pobierz ją jeszcze raz, wybierając „Gothic II (oryginał)” albo „Obie wersje”. Jeśli nadal go brakuje, "
                                        + "to aplikacja Steam na twoim koncie go nie ma."))
                                .setPositiveButton("OK", null).show();
                        return;
                    }
                    if (g2)
                        prefs.edit().putInt("g2played", chosen[0]).apply();
                    if (chosen[0] == 1) {
                        forgetMod(game);
                        play(game, classic);
                    } else {
                        startChosen(game, null);
                    }
                })
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                .show();
    }

    /** The Chronicles of Myrtana 2.0 with the addon Hardcore: the usual game or Hardcore, each has its own saves. The last choice is the first one. */
    private void chooseHardcoreToPlay(final int game) {
        final String[] names = {
                Texts.t("The usual game", "Zwykła gra"),
                Texts.t("Hardcore (the addon)", "Hardcore (dodatek)"),
        };
        final int[] chosen = {prefs.getInt("comHardcore", 0) == 1 ? 1 : 0};
        new AlertDialog.Builder(this)
                .setTitle(Texts.t("Which version? Each has its own saves.", "Którą wersję uruchomić? Każda ma osobne zapisy."))
                .setSingleChoiceItems(names, chosen[0], (d, which) -> chosen[0] = which)
                .setPositiveButton("▶  " + Texts.t("Play", "Graj"), (d, w) -> {
                    try {
                        GameRoots.writeHardcore(rootOf(game), chosen[0] == 1);
                    } catch (IOException e) {
                        new AlertDialog.Builder(this)
                                .setMessage(Texts.t("The choice cannot be written to the folder of the game: ", "Nie da się zapisać wyboru w folderze gry: ") + e.getMessage())
                                .setPositiveButton("OK", null).show();
                        return;
                    }
                    prefs.edit().putInt("comHardcore", chosen[0]).apply();
                    play(game, GAMES[game].ini);
                })
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                .show();
    }

    /**
     * The list of the mods of the game.
     * @param back opened from the field of the dialog of the start: "Back" returns there
     */
    private void chooseMod(final int game, final List<GameMods.Mod> mods, final boolean back) {
        if (mods.isEmpty()) {
            modHelp(game, back ? () -> choosePlay(game) : null);
            return;
        }
        String[] names = new String[mods.size()];
        for (int i = 0; i < names.length; ++i) {
            GameMods.Mod m = mods.get(i);
            names[i] = GameMods.label(m) + (m.missing.isEmpty() ? "" : "  —  " + Texts.t("files are missing", "brakuje plików"));
        }
        GameMods.Mod before = GameMods.byIni(mods, prefs.getString(PREF_MOD + GAMES[game].folder, ""));
        final int[] chosen = {before != null ? mods.indexOf(before) : 0};
        AlertDialog.Builder b = new AlertDialog.Builder(this)
                .setTitle(Texts.t("Choose a mod", "Wybierz modyfikację") + " (" + mods.size() + ")")
                .setSingleChoiceItems(names, chosen[0], (d, which) -> chosen[0] = which)
                .setPositiveButton("▶  " + Texts.t("Play", "Graj"), (d, w) -> playMod(game, mods.get(chosen[0])))
                .setNeutralButton(Texts.t("How to add a mod", "Jak dodać mod"), (d, w) -> modHelp(game, () -> chooseMod(game, mods, back)));
        if (back)
            b.setNegativeButton(Texts.t("Back", "Wstecz"), (d, w) -> choosePlay(game));
        else
            b.setNegativeButton(Texts.t("Cancel", "Anuluj"), null);
        b.show();
    }

    /** Where the files of a mod go. {@code then}: what is shown after it, or null. */
    private void modHelp(int game, final Runnable then) {
        String system = GameRoots.child(rootOf(game), "System").getAbsolutePath();
        String data = GameRoots.child(rootOf(game), "Data").getAbsolutePath();
        new AlertDialog.Builder(this)
                .setTitle(modsOf(game).isEmpty() ? Texts.t("No mods found", "Nie znaleziono modyfikacji")
                        : Texts.t("How to add a mod", "Jak dodać modyfikację"))
                .setMessage(Texts.t("Copy the files of an installed mod from the PC:\n\n• the .ini file to\n" + system
                                + "\n\n• the .mod files to\n" + data + "/ModVDF\n\nThe mod is then in the list of this tile. "
                                + "Each mod has saves of its own.",
                        "Skopiuj z komputera pliki zainstalowanej modyfikacji:\n\n• plik .ini do\n" + system
                                + "\n\n• pliki .mod do\n" + data + "/ModVDF\n\nModyfikacja pojawi się wtedy na liście tego kafelka. "
                                + "Każda ma osobne zapisy gry."))
                .setPositiveButton("OK", (d, w) -> {
                    if (then != null)
                        then.run();
                }).show();
    }

    private void playMod(final int game, final GameMods.Mod mod) {
        if (mod.missing.isEmpty()) {
            startChosen(game, mod);
            return;
        }
        new AlertDialog.Builder(this)
                .setTitle(GameMods.title(mod))
                .setMessage(Texts.t("The mod may not work: its .ini file names files that are not in the Data folder of the game:\n\n",
                        "Modyfikacja może nie działać: jej plik .ini wymienia pliki, których nie ma w folderze Data gry:\n\n")
                        + android.text.TextUtils.join("\n", mod.missing))
                .setPositiveButton(Texts.t("Play anyway", "Uruchom mimo to"), (d, w) -> startChosen(game, mod))
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                .show();
    }

    private void forgetMod(int game) {
        prefs.edit().remove(PREF_MOD + GAMES[game].folder).remove(PREF_MOD_TITLE + GAMES[game].folder).apply();
    }

    /** Remembers the mod (null: the game of the tile) and starts it. */
    private void startChosen(int game, GameMods.Mod mod) {
        String folder = GAMES[game].folder;
        if (mod == null)
            forgetMod(game);
        else
            prefs.edit().putString(PREF_MOD + folder, mod.ini).putString(PREF_MOD_TITLE + folder, GameMods.title(mod)).apply();
        if (mod != null && mod.newBalance)
            playNewBalance(game);
        else
            play(game, mod == null ? GAMES[game].ini : mod.ini);
    }

    /**
     * New Balance in the folder of Gothic II: our engine does not run its plugin, the one of the tile New Balance does. The tile takes
     * this folder when it has no New Balance yet, so its saves, its log and their export are in one place.
     */
    private void playNewBalance(int game) {
        if (!NbEngine.packaged(this)) {
            new AlertDialog.Builder(this).setTitle(GAMES[NB].title + " " + GAMES[NB].subtitle)
                    .setMessage(Texts.t("This build of the application has no engine of New Balance.", "Ta wersja aplikacji nie ma silnika New Balance."))
                    .setPositiveButton("OK", null).show();
            return;
        }
        File root = rootOf(game);
        if (!(isInstallation(NB, rootOf(NB)) && NbEngine.hasMod(rootOf(NB))) && NbEngine.hasMod(root)) {
            GameRoots.link(this, GAMES[NB].folder, root);
            refresh();
        }
        play(NB, GAMES[NB].ini);
    }

    /** Gothic 3: the port gets the folder of the game in g3path.txt and runs in its own process (Gothic3GameActivity). */
    private void playGothic3() {
        String problem = Gothic3Engine.prepare(external, rootOf(G3));
        if (problem == null && !hasStorageAccess()) {
            // the folder is on the shared storage, which the port reads itself: Android has to allow it
            problem = Texts.t("Gothic 3 reads its files from a folder of the phone, which needs the access to all the files. Allow it in the settings and come back here.",
                    "Gothic 3 czyta pliki z folderu w telefonie, do czego potrzebny jest dostęp do wszystkich plików. Zezwól na niego w ustawieniach i wróć tutaj.");
            new AlertDialog.Builder(this).setTitle(GAMES[G3].title).setMessage(problem)
                    .setPositiveButton("OK", (d, w) -> {
                        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R)
                            openAllFilesSettings();
                        else
                            requestPermissions(new String[] {android.Manifest.permission.READ_EXTERNAL_STORAGE,
                                    android.Manifest.permission.WRITE_EXTERNAL_STORAGE}, REQUEST_STORAGE);
                    })
                    .setNegativeButton(Texts.t("Cancel", "Anuluj"), null).show();
            return;
        }
        if (problem != null) {
            new AlertDialog.Builder(this).setTitle(GAMES[G3].title).setMessage(problem).setPositiveButton("OK", null).show();
            return;
        }
        lastPlayed = G3;
        // no "started" mark: the launcher would show the log of OpenGothic when the game ends early, the log of Gothic 3 is its own
        prefs.edit().putInt("game", G3).apply();
        startActivity(new Intent(this, Gothic3GameActivity.class));
    }

    private void play(int game, String ini) {
        if (game == G3) {
            playGothic3();
            return;
        }
        if (game == NB) {
            // System/GothicII.ini of the mod is written here: the player does not copy it
            String problem = NbEngine.prepare(this, rootOf(game));
            if (problem != null) {
                new AlertDialog.Builder(this).setTitle(GAMES[game].title + " " + GAMES[game].subtitle)
                        .setMessage(problem).setPositiveButton("OK", null).show();
                return;
            }
        }
        lastPlayed = game;
        // a mod from Spine that is still in the folder of the game would be loaded with the game
        SpineActivation.restore(new File(external, "spine"));
        prefs.edit().putInt("game", game).putLong("started", System.currentTimeMillis()).apply();
        // an installation from before the choice was written down: the language of the phone (CoM started in Russian with the volumes
        // of two languages, Polish was chosen)
        if (game != NB)
            Texts.writeGameLanguage(GameRoots.downloaded(this, external, GAMES[game].folder), Texts.steamLanguage(), false);
        // the engine reads which of the installations it is and which mod (the ini of it): it has no command line.
        // The engine of New Balance takes only a full path, and works in the folder of the game (its saves and logs are there).
        String path = game == NB ? rootOf(game).getAbsolutePath() : GameRoots.gameTxt(this, GAMES[game].folder);
        try {
            GameRoots.writeGameTxt(external, path, ini, game == NB ? rootOf(game) : WorkDir.forGame(this, GAMES[game].folder, rootOf(game)));
        } catch (IOException ignored) {
            // the engine takes Gothic II then
        }
        startActivity(new Intent(this, game == NB ? NbGameActivity.class : GameActivity.class));
    }

    private void chooseLanguage(final int game, final boolean classic, final SteamApp app, final String branch) {
        String phone = Texts.steamLanguage();
        // only the languages that the version has: the Chronicles 2.0 have fewer of them than 1.x, and without its files there are no scripts
        Set<String> have = app != null ? app.languages(branch) : new HashSet<String>();
        final List<String[]> list = new ArrayList<>();
        for (String[] l : LANGUAGES) {
            if (have.isEmpty() || have.contains(l[0]))
                list.add(l);
        }
        if (list.isEmpty())
            list.addAll(java.util.Arrays.asList(LANGUAGES));
        int selected = 0;
        final String[] names = new String[list.size()];
        for (int i = 0; i < names.length; ++i) {
            names[i] = list.get(i)[1];
            if (list.get(i)[0].equals("english"))
                selected = i;
        }
        for (int i = 0; i < names.length; ++i) {
            if (list.get(i)[0].equals(phone))
                selected = i;
        }
        final int[] chosen = {selected};
        new AlertDialog.Builder(this)
                .setTitle(Texts.t("Language of the game", "Język gry"))
                .setSingleChoiceItems(names, selected, (d, which) -> chosen[0] = which)
                .setPositiveButton(Texts.t("Next", "Dalej"), (d, w) -> {
                    String language = list.get(chosen[0])[0];
                    List<SteamApp.Dlc> addons = app != null ? app.addons(branch, language) : new ArrayList<SteamApp.Dlc>();
                    if (addons.isEmpty())
                        startDownload(game, language, classic, app, branch, new HashSet<Integer>(), null);
                    else
                        chooseAddons(game, app, branch, language, classic, addons, null);
                })
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                .show();
    }

    private void startDownload(int game, String language, boolean classic, SteamApp app, String branch, Set<Integer> dlc, File installed) {
        String base = GAMES[game].folder;
        String folder = installed != null ? installed.getName() : GameRoots.placeFor(external, base, branch).getName();
        List<SteamApp.Depot> depots = app == null ? new ArrayList<SteamApp.Depot>()
                : installed != null ? app.selectDlc(branch, language, dlc) : app.select(branch, language, dlc);
        // the whole size is known when Steam has told it, a part of it is there already when the download goes on
        long need = installed != null ? 0 : 1500L * 1024 * 1024;
        if (app != null && !new File(external, folder + ".download").exists())
            need = Math.max(need, SteamApp.size(depots, branch) + 300L * 1024 * 1024);
        if (external.getUsableSpace() < need) {
            new AlertDialog.Builder(this)
                    .setMessage(Texts.t("There is not enough free space on the phone. Needed: ", "Brakuje wolnego miejsca w telefonie. Potrzeba: ")
                            + Downloads.size(need))
                    .setPositiveButton("OK", null).show();
            return;
        }
        if (Build.VERSION.SDK_INT >= 33)
            requestPermissions(new String[] {"android.permission.POST_NOTIFICATIONS"}, 1);
        Downloads.state = null;
        Intent download = SteamBridge.downloadIntent(this, GAMES[game].appId, base, folder, GAMES[game].title,
                language, classic, branch, ids(depots), toArray(dlc), installed != null);
        // startForegroundService exists since Android 8, the minimum of the app is lower
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O)
            startForegroundService(download);
        else
            startService(download);
        refresh();
    }

    private static int[] ids(List<SteamApp.Depot> depots) {
        int[] ret = new int[depots.size()];
        for (int i = 0; i < ret.length; ++i)
            ret[i] = depots.get(i).id;
        return ret;
    }

    private static int[] toArray(Set<Integer> set) {
        int[] ret = new int[set.size()];
        int i = 0;
        for (int v : set)
            ret[i++] = v;
        return ret;
    }

    /** Writes the saves to a ZIP or reads them from one on a thread, the result is shown in a dialog. */
    private void runSaveTransfer(final boolean exporting, final Uri uri) {
        final int mode = saveImportMode;
        final String gameId = saveGameId;
        new Thread(() -> {
            String failure = null;
            int count = 0;
            try {
                count = exporting ? SaveExport.write(this, uri, gameId) : SaveImport.read(this, uri, mode, gameId);
                if (count == 0)
                    failure = exporting
                            ? Texts.t("No save files were found.", "Nie znaleziono plików zapisów.")
                            : Texts.t("No save files were found in this archive.",
                                    "W archiwum nie znaleziono zapisów gry.");
            } catch (IOException e) {
                failure = e.getMessage() != null ? e.getMessage() : e.getClass().getSimpleName();
            }
            final int done = count;
            final String error = failure;
            runOnUiThread(() -> new AlertDialog.Builder(this)
                    .setTitle(exporting
                            ? Texts.t("Save export", "Eksport zapisów")
                            : Texts.t("Save import", "Import zapisów"))
                    .setMessage(error != null ? error : exporting
                            ? Texts.t("Exported " + done + " save files.", "Wyeksportowano " + done + " plików zapisów.")
                            : Texts.t("Imported " + done + " save files.",
                                    "Zaimportowano " + done + " plików zapisów."))
                    .setPositiveButton("OK", null)
                    .show());
        }, exporting ? "save-export" : "save-import").start();
    }

    /** A single panel for importing and exporting game saves. */
    /** The place of the saves and the logs of each game: the private folder of the application or the folder of the game. */
    private void showLocations() {
        final int[] games = {0, 1, 2};
        final String[] names = new String[games.length];
        for (int i = 0; i < games.length; ++i) {
            GameDef g = GAMES[games[i]];
            String title = g.subtitle.isEmpty() ? g.title : g.title + " " + g.subtitle;
            names[i] = title + "\n   " + locationName(WorkDir.mode(this, g.folder));
        }
        new AlertDialog.Builder(this)
                .setTitle(Texts.t("Saves and logs", "Zapisy i logi"))
                .setItems(names, (d, which) -> chooseLocation(games[which]))
                .setNegativeButton(Texts.t("Close", "Zamknij"), null)
                .show();
    }

    private String locationName(String mode) {
        return WorkDir.GAME.equals(mode) ? Texts.t("Game folder", "Folder z grą") : Texts.t("Internal storage", "Pamięć wewnętrzna");
    }

    private void chooseLocation(final int game) {
        final GameDef g = GAMES[game];
        final String[] modes = {WorkDir.INTERNAL, WorkDir.GAME};
        final String[] names = {locationName(modes[0]), locationName(modes[1])};
        int sel = WorkDir.GAME.equals(WorkDir.mode(this, g.folder)) ? 1 : 0;
        new AlertDialog.Builder(this)
                .setTitle(g.subtitle.isEmpty() ? g.title : g.title + " " + g.subtitle)
                .setSingleChoiceItems(names, sel, (d, which) -> {
                    WorkDir.setMode(this, g.folder, modes[which]);
                    d.dismiss();
                    Toast.makeText(this, Texts.t("Saves and logs: ", "Zapisy i logi: ") + names[which] + ". "
                            + Texts.t("The saves are copied there at the next start of the game.",
                                      "Zapisy zostaną tam skopiowane przy następnym uruchomieniu gry."), Toast.LENGTH_LONG).show();
                    showLocations();
                })
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                .show();
    }

    private void showSavePanel() {
        new AlertDialog.Builder(this)
                .setTitle(Texts.t("Save management", "Zarządzanie zapisami"))
                .setItems(new CharSequence[] {
                        Texts.t("Export saves to ZIP", "Eksportuj zapisy do ZIP"),
                        Texts.t("Import saves", "Importuj zapisy")
                }, (dialog, which) -> {
                    if (which == 0)
                        exportSaves();
                    else
                        importSaves();
                })
                .setNegativeButton(Texts.t("Close", "Zamknij"), null)
                .show();
    }

    /** Export one game's save namespace into a ZIP with an embedded game identifier. */
    private void exportSaves() {
        final String[] games = SAVE_GAMES;
        final String[] ids = SAVE_GAME_IDS;
        new AlertDialog.Builder(this)
                .setTitle(Texts.t("Choose game to export", "Wybierz grę do eksportu"))
                .setItems(games, (dialog, which) -> {
                    saveGameId = ids[which];
                    Intent create = new Intent(Intent.ACTION_CREATE_DOCUMENT);
                    create.addCategory(Intent.CATEGORY_OPENABLE);
                    create.setType("application/zip");
                    create.putExtra(Intent.EXTRA_TITLE, "OpenGothic-" + ids[which] + "-Saves.zip");
                    startActivityForResult(create, REQUEST_EXPORT_SAVES);
                })
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                .show();
    }

    /** Select a game namespace, then retain the original overwrite/separate-slot choice. */
    private void importSaves() {
        final String[] games = SAVE_GAMES;
        final String[] ids = SAVE_GAME_IDS;
        new AlertDialog.Builder(this)
                .setTitle(Texts.t("Choose game in archive", "Wybierz grę z archiwum"))
                .setItems(games, (dialog, game) -> {
                    saveGameId = ids[game];
                    // saves of the original game are only read for Gothic II, they are imported on their own
                    if ("gothic2".equals(ids[game]) || "gothic2_notr".equals(ids[game]))
                        chooseSaveSource();
                    else
                        chooseImportMode();
                })
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                .show();
    }

    /** OpenGothic saves come from a ZIP, the original ones from a save folder of the original game. */
    private void chooseSaveSource() {
        new AlertDialog.Builder(this)
                .setTitle(Texts.t("Choose source of saves", "Wybór źródła zapisów"))
                .setItems(new CharSequence[] {
                        "OpenGothic",
                        Texts.t("Original game", "Oryginał")
                }, (dialog, which) -> {
                    if (which == 0) {
                        chooseImportMode();
                        return;
                    }
                    new AlertDialog.Builder(this)
                            .setTitle(Texts.t("Original save", "Zapis z oryginału"))
                            .setMessage(Texts.t(
                                    "Choose one save folder of the original Gothic II, like Saves/savegame1. "
                                            + "It is imported at the next New game and saved as a new slot.",
                                    "Wybierz jeden folder zapisu z oryginalnego Gothica II, np. Saves/savegame1. "
                                            + "Zostanie wczytany przy następnej Nowej grze i zapisany jako nowy slot."))
                            .setPositiveButton(Texts.t("Choose folder", "Wybierz folder"), (d, w) -> {
                                originalSaveGame = 1;
                                Intent open = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
                                startActivityForResult(open, REQUEST_ORIGINAL_SAVE);
                            })
                            .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                            .show();
                })
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                .show();
    }

    /** The import of a ZIP made by the export: overwrite the saves or add them as separate slots. */
    private void chooseImportMode() {
        final String[] modes = {
                Texts.t("Overwrite saves with matching names", "Nadpisz zapisy o tych samych nazwach"),
                Texts.t("Add all saves as separate slots", "Dodaj wszystkie zapisy jako osobne sloty")
        };
        new AlertDialog.Builder(this)
                .setTitle(Texts.t("Import saves", "Import zapisów"))
                .setItems(modes, (d, which) -> {
                    saveImportMode = which == 0 ? SaveImport.OVERWRITE : SaveImport.ADD_SEPARATELY;
                    Intent open = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                    open.addCategory(Intent.CATEGORY_OPENABLE);
                    open.setType("application/zip");
                    startActivityForResult(open, REQUEST_IMPORT_SAVES);
                })
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                .show();
    }

    /** Copies the chosen original save folder into the Gothic II installation on a thread. */
    private void runOriginalSaveImport(final Uri tree) {
        final File root = rootOf(originalSaveGame);
        new Thread(() -> {
            String failure = null;
            try {
                OriginalSaveImport.copy(this, tree, root);
            } catch (IOException | RuntimeException e) {
                failure = e.getMessage() != null ? e.getMessage() : e.getClass().getSimpleName();
            }
            final String error = failure;
            runOnUiThread(() -> new AlertDialog.Builder(this)
                    .setTitle(Texts.t("Original save", "Zapis z oryginału"))
                    .setMessage(error != null ? error : Texts.t(
                            "The save is ready. Start Gothic II and choose New game: the original save is loaded and "
                                    + "saved as a new slot on the list of the saves.",
                            "Zapis jest gotowy. Uruchom Gothic II i wybierz Nową grę: zapis z oryginału zostanie "
                                    + "wczytany i zapisany jako nowy slot na liście zapisów."))
                    .setPositiveButton("OK", null)
                    .show());
        }, "original-save-import").start();
    }

    private void cardMenu(final int game, View anchor) {
        PopupMenu menu = new PopupMenu(this, anchor);
        if (isLinked(game)) {
            // the folder is the player's own: it is only forgotten, never deleted
            menu.getMenu().add(0, 4, 0, Texts.t("Stop using this folder", "Przestań używać tego folderu"));
            if (game == G3)
                menu.getMenu().add(0, 5, 1, Texts.t("Choose another folder", "Wskaż inny folder"));
        } else if (isInstallation(game, rootOf(game))) {
            menu.getMenu().add(0, 1, 0, Texts.t("Remove files", "Usuń pliki"));
        } else if (game == G3) {
            menu.getMenu().add(0, 5, 0, Texts.t("Use a folder on the phone", "Użyj folderu z telefonu"));
        } else {
            menu.getMenu().add(0, 2, 0, Texts.t("Import from ZIP", "Importuj z ZIP"));
            menu.getMenu().add(0, 5, 1, Texts.t("Use a folder on the phone", "Użyj folderu z telefonu"));
        }
        if (canDownload(game) && !isLinked(game) && GAMES[game].appId != 0)
            menu.getMenu().add(0, 8, 0, Texts.t("Version and addons (Steam)", "Wersja i dodatki (Steam)"));
        if (hasMods(game) && isInstallation(game, rootOf(game)))
            menu.getMenu().add(0, 7, 0, Texts.t("Choose a mod", "Wybierz modyfikację"));
        if (game == NB && isInstallation(game, rootOf(game)))
            menu.getMenu().add(0, 6, 1, Texts.t("Import a save from the PC", "Importuj zapis z PC"));
        // Gothic 3 has a log of its own (next to its Data folder), the other games share the one of OpenGothic
        if (game == G3 ? Gothic3Engine.hasLog(rootOf(game)) : Logs.hasLog(this))
            menu.getMenu().add(0, 3, 2, Texts.t("Share the log of the game", "Udostępnij log gry"));
        NbInstallUi.addMenu(menu.getMenu(), game == NB);   // New Balance installer
        menu.setOnMenuItemClickListener(item -> {
            if (NbInstallUi.onMenu(this, item))   // New Balance installer
                return true;
            switch (item.getItemId()) {
                case 1:
                    askRemove(game);
                    break;
                case 3:
                    if (game == G3)
                        Gothic3Engine.shareLog(this, rootOf(game));
                    else
                        Logs.share(this);
                    break;
                case 4:
                    GameRoots.unlink(this, GAMES[game].folder);
                    forgetMod(game);
                    refresh();
                    Toast.makeText(this, Texts.t("The folder is not used any more. Its files were not changed.",
                            "Folder nie jest już używany. Jego pliki nie zostały zmienione."), Toast.LENGTH_LONG).show();
                    break;
                case 5:
                    pickFolder(game);
                    break;
                case 7:
                    chooseMod(game, modsOf(game), false);
                    break;
                case 8:
                    askVersions(game);
                    break;
                case 6:
                    // the engine of New Balance reads Saves/import at the next New game, like ours
                    new AlertDialog.Builder(this)
                            .setTitle(Texts.t("Save from the PC", "Zapis z PC"))
                            .setMessage(Texts.t("Choose one save folder of New Balance from the PC, like Saves/savegame1. It is loaded at the "
                                            + "next New game (experimental: not everything of the mod may work in it).",
                                    "Wybierz jeden folder zapisu New Balance z komputera, np. Saves/savegame1. Zostanie wczytany przy "
                                            + "następnej Nowej grze (eksperymentalne: nie wszystko z moda może w nim działać)."))
                            .setPositiveButton(Texts.t("Choose folder", "Wybierz folder"), (d, w) -> {
                                originalSaveGame = NB;
                                startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), REQUEST_ORIGINAL_SAVE);
                            })
                            .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                            .show();
                    break;
                default:
                    pickArchive(game);
                    break;
            }
            return true;
        });
        menu.show();
    }

    private void accountMenu() {
        if (session == null) {
            if (SteamBridge.available()) {
                loginShown = true;
                startActivityForResult(SteamBridge.loginIntent(this), REQUEST_LOGIN);
            }
            return;
        }
        new AlertDialog.Builder(this)
                .setTitle(session.account)
                .setPositiveButton(Texts.t("Sign out", "Wyloguj"), (d, w) -> {
                    store.clear();
                    prefs.edit().putBoolean(SteamBridge.SKIPPED, false).apply();
                    session = null;
                    owned = null;
                    ownedAsked = false;
                    loginShown = false;
                    reloadSession();
                    refresh();
                })
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                .show();
    }

    private void askRemove(final int game) {
        if (importing >= 0 || Downloads.running() != null)
            return;
        new AlertDialog.Builder(this)
                .setTitle(GAMES[game].title + versionChip(game))
                .setMessage(Texts.t("The files of the game will be deleted from this phone. The saves are kept.",
                        "Pliki gry zostaną usunięte z telefonu. Zapisy zostaną."))
                .setPositiveButton(Texts.t("Remove", "Usuń"), (d, w) -> removeFiles(game, null))
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                .show();
    }

    private void removeFiles(final int game, final Runnable then) {
        if (importing >= 0 || Downloads.running() != null)
            return;
        importing = game;
        importText = Texts.t("Removing...", "Usuwanie...");
        refresh();
        new Thread(() -> {
            // the version that is played; another one that is on the phone takes its place
            remove(GameRoots.downloaded(this, external, GAMES[game].folder));
            runOnUiThread(() -> {
                importing = -1;
                forgetMod(game);
                refresh();
                if (then != null)
                    then.run();
            });
        }, "game-remove").start();
    }

    // ---- a folder of the phone, used as it is

    private void chooseSource(final int game) {
        new AlertDialog.Builder(this)
                .setTitle(GAMES[game].title)
                .setItems(new CharSequence[] {
                        Texts.t("A folder on the phone (used as it is)", "Folder w telefonie (używany bez kopiowania)"),
                        Texts.t("A ZIP of the installation (copied)", "ZIP z instalacją (kopiowany)")
                }, (d, which) -> {
                    if (which == 0)
                        pickFolder(game);
                    else
                        pickArchive(game);
                })
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                .show();
    }

    /** A folder outside of the files of the application can be read only with the access to all the files. */
    private boolean hasStorageAccess() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R)
            return Environment.isExternalStorageManager();
        return checkSelfPermission(android.Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }

    private void pickFolder(final int game) {
        if (hasStorageAccess()) {
            showFolderPicker(game);
            return;
        }
        folderTarget = game;
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) {
            requestPermissions(new String[] {android.Manifest.permission.READ_EXTERNAL_STORAGE,
                    android.Manifest.permission.WRITE_EXTERNAL_STORAGE}, REQUEST_STORAGE);
            return;
        }
        new AlertDialog.Builder(this)
                .setMessage(Texts.t("To play from a folder of the phone, Android needs your permission to access all the files. Allow it on the next screen and come back here.",
                        "Aby grać z folderu w telefonie, Android wymaga zgody na dostęp do wszystkich plików. Zezwól na następnym ekranie i wróć tutaj."))
                .setPositiveButton("OK", (d, w) -> openAllFilesSettings())
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), (d, w) -> folderTarget = -1)
                .setOnCancelListener(d -> folderTarget = -1)
                .show();
    }

    @android.annotation.TargetApi(Build.VERSION_CODES.R)
    private void openAllFilesSettings() {
        try {
            startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:" + getPackageName())));
        } catch (android.content.ActivityNotFoundException e) {
            startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
        }
    }

    @Override
    public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(request, permissions, results);
        if (request == REQUEST_STORAGE)
            WorkDir.prepare(this);   // Android 10 and older: the saves and the logs go to Documents/OpenGothic now
        if (request != REQUEST_STORAGE || folderTarget < 0)
            return;
        int game = folderTarget;
        folderTarget = -1;
        if (hasStorageAccess())
            showFolderPicker(game);
        else
            Toast.makeText(this, Texts.t("Without the access to the files a folder cannot be used.",
                    "Bez dostępu do plików nie można użyć folderu."), Toast.LENGTH_LONG).show();
    }

    /** The folders of the phone one below another; a folder that holds the game (Data, _work, System) can be taken. */
    private void showFolderPicker(final int game) {
        final File[] current = {Environment.getExternalStorageDirectory()};
        final File[] parent = {null};
        final List<File> entries = new ArrayList<>();

        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setPadding(dp(20), dp(8), dp(20), 0);
        final TextView path = new TextView(this);
        path.setTextSize(13);
        path.setPadding(0, 0, 0, dp(8));
        layout.addView(path);
        final ListView list = new ListView(this);
        layout.addView(list, new LinearLayout.LayoutParams(-1, dp(200)));

        final ArrayAdapter<File> adapter = new ArrayAdapter<File>(this, android.R.layout.simple_list_item_1, entries) {
            @Override
            public View getView(int position, View convert, ViewGroup group) {
                TextView view = (TextView) super.getView(position, convert, group);
                File f = getItem(position);
                if (f != null)
                    view.setText(f == parent[0] ? ".." : (isInstallation(game, f) ? "✓  " : "") + f.getName());
                return view;
            }
        };
        list.setAdapter(adapter);

        final Runnable show = () -> {
            File dir = current[0];
            path.setText(dir.getAbsolutePath() + (isInstallation(game, dir) ? "   ✓" : ""));
            entries.clear();
            parent[0] = dir.getParentFile();
            if (parent[0] != null)
                entries.add(parent[0]);
            File[] children = dir.listFiles();
            if (children != null) {
                Arrays.sort(children, (a, b) -> a.getName().compareToIgnoreCase(b.getName()));
                for (File f : children) {
                    if (f.isDirectory() && !f.isHidden())
                        entries.add(f);
                }
            }
            adapter.notifyDataSetChanged();
            list.setSelection(0);
        };
        list.setOnItemClickListener((p, v, position, id) -> {
            current[0] = entries.get(position);
            show.run();
        });

        final AlertDialog dialog = new AlertDialog.Builder(this)
                .setTitle(GAMES[game].title + " - " + Texts.t("choose the folder of the game", "wskaż folder z grą"))
                .setView(layout)
                .setPositiveButton(Texts.t("Use this folder", "Użyj tego folderu"), null)
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                .create();
        dialog.show();
        // the dialog stays open when the folder is not the game
        dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
            if (!isInstallation(game, current[0])) {
                if (game == G3)
                    Toast.makeText(this, Texts.t("This is not a folder of Gothic 3: Data/_compiledMesh.pak is missing.",
                            "To nie jest folder Gothic 3: brakuje Data/_compiledMesh.pak."), Toast.LENGTH_LONG).show();
                else
                    Toast.makeText(this, Texts.t("This is not an installation of the game: the Data, _work and System folders are missing.",
                            "To nie jest instalacja gry: brakuje folderów Data, _work i System."), Toast.LENGTH_LONG).show();
                return;
            }
            GameRoots.link(this, GAMES[game].folder, current[0]);
            forgetMod(game);   // another folder has other mods
            dialog.dismiss();
            refresh();
        });
        show.run();
    }

    // ---- the import of a ZIP

    private void pickArchive(final int game) {
        new AlertDialog.Builder(this)
                .setTitle(GAMES[game].title)
                .setMessage(Texts.t("Choose a ZIP of your own installation of the game. It has to contain the Data, _work and System folders.",
                        "Wskaż ZIP z własną instalacją gry. Musi zawierać foldery Data, _work i System."))
                .setPositiveButton(Texts.t("Choose", "Wybierz"), (d, w) -> {
                    importTarget = game;
                    Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                    pick.setType("*/*");
                    pick.addCategory(Intent.CATEGORY_OPENABLE);
                    startActivityForResult(pick, REQUEST_IMPORT);
                })
                .setNegativeButton(Texts.t("Cancel", "Anuluj"), null)
                .show();
    }

    /** Unpacks next to the final folder, which is created only after the whole archive is valid. */
    private void importArchive(Uri uri, int game) {
        File root = defaultRoot(game);
        File staging = new File(root.getParentFile(), "import-staging");
        String failure = null;
        try {
            remove(staging);
            if (!staging.mkdirs())
                throw new IOException("Cannot create import directory");
            unzip(uri, staging);

            File source = findInstallation(staging);
            if (source == null)
                throw new IOException(Texts.t("Missing Data, _work or System. ZIP the complete game installation.",
                        "Brakuje Data, _work lub System. Spakuj całą instalację gry."));
            if (root.exists())
                throw new IOException("The folder of the game already exists; refusing to overwrite it");
            if (!source.renameTo(root))
                throw new IOException("Cannot finalize import");
            remove(staging);
        } catch (Exception error) {
            remove(staging);
            failure = error.getMessage();
        }
        final String shown = failure;
        runOnUiThread(() -> {
            importing = -1;
            refresh();
            if (shown != null)
                new AlertDialog.Builder(this).setMessage(shown).setPositiveButton("OK", null).show();
        });
    }

    private void unzip(Uri uri, File staging) throws IOException {
        String prefix = staging.getCanonicalPath() + File.separator;
        try (InputStream stream = getContentResolver().openInputStream(uri)) {
            if (stream == null)
                throw new IOException("Cannot open ZIP");
            try (ZipInputStream zip = new ZipInputStream(new BufferedInputStream(stream))) {
                byte[] buffer = new byte[131072];
                long total = 0;
                int count = 0;
                ZipEntry entry;
                while ((entry = zip.getNextEntry()) != null) {
                    if (++count > MAX_ENTRIES)
                        throw new IOException("Too many ZIP entries");
                    File out = new File(staging, entry.getName().replace('\\', '/'));
                    if (!out.getCanonicalPath().startsWith(prefix))
                        throw new IOException("Unsafe ZIP path");

                    if (entry.isDirectory() || entry.getName().endsWith("\\")) {
                        makeDirs(out);
                        continue;
                    }
                    makeDirs(out.getParentFile());
                    try (OutputStream output = new BufferedOutputStream(new FileOutputStream(out))) {
                        int n;
                        while ((n = zip.read(buffer)) != -1) {
                            total += n;
                            if (total > MAX_SIZE)
                                throw new IOException("ZIP exceeds 20 GiB import limit");
                            output.write(buffer, 0, n);
                        }
                    }
                    if (count % 25 == 0)
                        importText = Texts.t("Importing", "Importowanie") + " " + total / (1024 * 1024) + " MB";
                }
            }
        }
    }

    private static File findInstallation(File staging) throws IOException {
        ArrayDeque<File> pending = new ArrayDeque<>();
        pending.add(staging);
        File found = null;
        String[] names = {"Data", "_work", "System"};
        while (!pending.isEmpty()) {
            File dir = pending.removeLast();
            File[] children = dir.listFiles(File::isDirectory);
            if (children == null)
                throw new IOException("Cannot read imported folder: " + dir.getName());
            File[] matches = new File[names.length];
            boolean ambiguous = false;
            for (File child : children) {
                for (int i = 0; i < names.length; ++i) {
                    if (child.getName().equalsIgnoreCase(names[i])) {
                        ambiguous |= matches[i] != null;
                        matches[i] = child;
                    }
                }
            }
            // The Chronicles of Myrtana 2.0 have no _work folder
            boolean noWork = matches[1] == null && matches[0] != null && GameRoots.isArcholos2(matches[0]);
            if (matches[0] == null || (matches[1] == null && !noWork) || matches[2] == null) {
                for (File child : children)
                    if (!child.getName().equals("__MACOSX"))
                        pending.add(child);
                continue;
            }
            if (found != null || ambiguous)
                throw new IOException("ZIP contains ambiguous game folders");
            for (int i = 0; i < names.length; ++i) {
                if (matches[i] == null)
                    continue;
                File target = new File(dir, names[i]);
                if (!target.isDirectory() && !matches[i].renameTo(target))
                    throw new IOException("Cannot prepare imported folder: " + names[i]);
            }
            found = dir;
        }
        return found;
    }

    private static void makeDirs(File dir) throws IOException {
        if (!dir.isDirectory() && !dir.mkdirs())
            throw new IOException("Cannot create folder");
    }

    private static void remove(File f) {
        File[] children = f.listFiles();
        if (children != null) {
            for (File c : children)
                remove(c);
        }
        if (f.exists())
            f.delete();
    }
}
