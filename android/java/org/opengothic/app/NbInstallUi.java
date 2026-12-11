package org.opengothic.app;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.view.Menu;
import android.view.MenuItem;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ArrayAdapter;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.ProgressBar;
import android.widget.RadioButton;
import android.widget.RadioGroup;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;

/**
 * The screens of the unpacking of the New Balance installer in the launcher. Self-contained, the launcher
 * only calls three hooks:
 * <pre>
 *   NbInstallUi.addMenu(popup.getMenu(), isNewBalanceCard);   // in the menu of a card
 *   if (NbInstallUi.onMenu(activity, item)) return true;      // in its click listener
 *   NbInstallUi.onResume(activity);                           // in onResume()
 * </pre>
 */
final class NbInstallUi {
    static final int MENU_ID = 0x4e42;   // "NB"
    private static final int REQUEST_STORAGE = 0x4e42;
    private static final String PREFS = "nb_installer";

    private static AlertDialog progress;

    private NbInstallUi() {
    }

    static void addMenu(Menu menu, boolean show) {
        if (show)
            menu.add(0, MENU_ID, 1, NbInstaller.t("Unpack the installer (.exe)", "Wypakuj z instalatora (.exe)"));
    }

    static boolean onMenu(Activity a, MenuItem item) {
        if (item.getItemId() != MENU_ID)
            return false;
        pickExe(a);
        return true;
    }

    /** Shows how an unpacking ended (once), or its progress when it goes on. */
    static void onResume(Activity a) {
        NbInstallService.State s = NbInstallService.state;
        if (s == null)
            return;
        if (s.running()) {
            if (progress == null || !progress.isShowing())
                showProgress(a);
            return;
        }
        report(a);
    }

    // ---- choice of the exe ------------------------------------------------------------

    @SuppressLint("NewApi")
    private static void pickExe(Activity a) {
        if (NbInstallService.running() != null) {
            showProgress(a);
            return;
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            if (!Environment.isExternalStorageManager()) {
                Toast.makeText(a, NbInstaller.t("Allow the access to all files, then choose the option again.",
                        "Zezwól na dostęp do wszystkich plików, potem wybierz opcję jeszcze raz."), Toast.LENGTH_LONG).show();
                a.startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
                return;
            }
        } else if (Build.VERSION.SDK_INT >= 23
                && a.checkSelfPermission(android.Manifest.permission.WRITE_EXTERNAL_STORAGE) != PackageManager.PERMISSION_GRANTED) {
            Toast.makeText(a, NbInstaller.t("Allow the access to the storage, then choose the option again.",
                    "Zezwól na dostęp do pamięci, potem wybierz opcję jeszcze raz."), Toast.LENGTH_LONG).show();
            a.requestPermissions(new String[] {android.Manifest.permission.READ_EXTERNAL_STORAGE,
                    android.Manifest.permission.WRITE_EXTERNAL_STORAGE}, REQUEST_STORAGE);
            return;
        }
        showExePicker(a);
    }

    private static int dp(Context c, int v) {
        return Math.round(v * c.getResources().getDisplayMetrics().density);
    }

    /** A list of the folders and the .exe files: a tap on an exe goes on with it. */
    private static void showExePicker(final Activity a) {
        final SharedPreferences prefs = a.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        File start = Environment.getExternalStorageDirectory();
        String last = prefs.getString("exe_dir", null);
        if (last != null && new File(last).isDirectory())
            start = new File(last);
        final File[] currentDir = {start};

        LinearLayout layout = new LinearLayout(a);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setPadding(dp(a, 12), dp(a, 12), dp(a, 12), dp(a, 12));
        final TextView pathView = new TextView(a);
        pathView.setTextSize(13);
        pathView.setPadding(0, 0, 0, dp(a, 6));
        layout.addView(pathView);
        final ListView listView = new ListView(a);
        layout.addView(listView, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(a, 280)));

        final AlertDialog dialog = new AlertDialog.Builder(a)
                .setTitle(NbInstaller.t("New Balance - choose NewBalanceMod.exe", "New Balance - wybierz NewBalanceMod.exe"))
                .setView(layout)
                .setNegativeButton(NbInstaller.t("Cancel", "Anuluj"), null)
                .create();

        final Runnable[] load = new Runnable[1];
        load[0] = () -> {
            pathView.setText("📂 " + currentDir[0].getAbsolutePath());
            File[] files = currentDir[0].listFiles();
            List<File> items = new ArrayList<>();
            if (currentDir[0].getParentFile() != null)
                items.add(new File(currentDir[0], ".."));
            if (files != null) {
                Arrays.sort(files);
                for (File f : files)
                    if (f.isDirectory() && !f.isHidden())
                        items.add(f);
                for (File f : files)
                    if (f.isFile() && f.getName().toLowerCase(Locale.ROOT).endsWith(".exe"))
                        items.add(f);
            }
            listView.setAdapter(new ArrayAdapter<File>(a, android.R.layout.simple_list_item_1, items) {
                @Override
                public View getView(int position, View convertView, ViewGroup parent) {
                    TextView view = (TextView) super.getView(position, convertView, parent);
                    File f = getItem(position);
                    if (f != null && f.getName().equals(".."))
                        view.setText(NbInstaller.t("⬆️ [Up]", "⬆️ [W górę]"));
                    else if (f != null && f.isDirectory())
                        view.setText("📁 " + f.getName());
                    else if (f != null)
                        view.setText("⚙️ " + f.getName() + "   (" + NbInstaller.human(f.length()) + ")");
                    return view;
                }
            });
        };

        listView.setOnItemClickListener((parent, view, position, id) -> {
            File selected = (File) listView.getItemAtPosition(position);
            if (selected == null)
                return;
            if (selected.getName().equals("..")) {
                File up = currentDir[0].getParentFile();
                if (up != null) {
                    currentDir[0] = up;
                    load[0].run();
                }
            } else if (selected.isDirectory()) {
                currentDir[0] = selected;
                load[0].run();
            } else {
                dialog.dismiss();
                prefs.edit().putString("exe_dir", currentDir[0].getAbsolutePath()).apply();
                confirm(a, selected);
            }
        });
        dialog.show();
        load[0].run();
    }

    /** Reads the installer, tells what goes where, lets the player choose the font. */
    private static void confirm(final Activity a, final File exe) {
        final NbInstaller inst;
        try {
            inst = NbInstaller.open(exe);
        } catch (IOException e) {
            new AlertDialog.Builder(a).setTitle("New Balance").setMessage(e.getMessage())
                    .setPositiveButton("OK", null).show();
            return;
        }
        String bad = inst.checkSlices();
        if (bad != null) {
            new AlertDialog.Builder(a).setTitle(inst.appName)
                    .setMessage(NbInstaller.t("The .bin files must lie next to the exe.\n\n", "Pliki .bin muszą leżeć obok pliku exe.\n\n") + bad)
                    .setPositiveButton("OK", null).show();
            return;
        }
        final String[] fonts = {NbInstaller.FONT_ORIGINAL, NbInstaller.FONT_LATIN, NbInstaller.FONT_CYRILLIC};
        String[] names = {
                NbInstaller.t("Original font of the mod", "Oryginalna czcionka moda"),
                NbInstaller.t("High resolution font (Latin)", "Czcionka wysokiej rozdzielczości (łacińska)"),
                NbInstaller.t("High resolution font (Cyrillic)", "Czcionka wysokiej rozdzielczości (cyrylica)"),
        };
        File out = NbInstallService.outputFolder(exe);
        long size = inst.size(inst.select(fonts[0]));

        LinearLayout layout = new LinearLayout(a);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setPadding(dp(a, 20), dp(a, 8), dp(a, 20), 0);
        TextView info = new TextView(a);
        info.setText(NbInstaller.t("The files the game needs (", "Pliki potrzebne do gry (") + NbInstaller.human(size)
                + NbInstaller.t(") go to the new folder:\n", ") trafią do nowego folderu:\n") + out.getAbsolutePath()
                + NbInstaller.t("\n\nIt takes a while; it goes on with the screen off.", "\n\nTo potrwa; działa też przy zgaszonym ekranie."));
        layout.addView(info);
        final RadioGroup group = new RadioGroup(a);
        group.setPadding(0, dp(a, 8), 0, 0);
        for (int i = 0; i < names.length; ++i) {
            RadioButton b = new RadioButton(a);
            b.setId(android.view.View.generateViewId());
            b.setText(names[i]);
            group.addView(b);
            if (i == 0) group.check(b.getId());
        }
        layout.addView(group);
        new AlertDialog.Builder(a)
                .setTitle(inst.appName)
                .setView(layout)
                .setPositiveButton(NbInstaller.t("Unpack", "Wypakuj"), (d, w) ->
                        start(a, exe, fonts[Math.max(0, Math.min(fonts.length - 1, group.indexOfChild(group.findViewById(group.getCheckedRadioButtonId()))))]))
                .setNegativeButton(NbInstaller.t("Cancel", "Anuluj"), null)
                .show();
    }

    @SuppressLint("NewApi")
    private static void start(Activity a, File exe, String font) {
        if (Build.VERSION.SDK_INT >= 33)
            a.requestPermissions(new String[] {"android.permission.POST_NOTIFICATIONS"}, REQUEST_STORAGE + 1);
        NbInstallService.state = null;
        Intent i = NbInstallService.intent(a, exe, font);
        if (Build.VERSION.SDK_INT >= 26)
            a.startForegroundService(i);
        else
            a.startService(i);
        showProgress(a);
    }

    // ---- progress and result -------------------------------------------------------------

    /** The progress; "Hide" closes the window, the unpacking goes on in the notification. */
    private static void showProgress(final Activity a) {
        if (progress != null && progress.isShowing())
            return;
        LinearLayout layout = new LinearLayout(a);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setPadding(dp(a, 20), dp(a, 12), dp(a, 20), dp(a, 4));
        final ProgressBar bar = new ProgressBar(a, null, android.R.attr.progressBarStyleHorizontal);
        bar.setMax(100);
        layout.addView(bar);
        final TextView text = new TextView(a);
        text.setPadding(0, dp(a, 8), 0, 0);
        layout.addView(text);
        final AlertDialog dialog = new AlertDialog.Builder(a)
                .setTitle(NbInstaller.t("Unpacking New Balance", "Wypakowywanie New Balance"))
                .setView(layout)
                .setPositiveButton(NbInstaller.t("Hide", "Ukryj"), null)
                .setNegativeButton(NbInstaller.t("Stop", "Zatrzymaj"), (d, w) ->
                        a.startService(new Intent(a, NbInstallService.class).setAction(NbInstallService.ACTION_STOP)))
                .create();
        progress = dialog;
        final Handler ui = new Handler(Looper.getMainLooper());
        final Runnable[] update = new Runnable[1];
        update[0] = () -> {
            if (!dialog.isShowing() || a.isFinishing())
                return;
            NbInstallService.State s = NbInstallService.state;
            if (s == null || !s.running()) {
                dialog.dismiss();
                report(a);
                return;
            }
            bar.setProgress(s.percent());
            text.setText(s.percent() + "%  ·  " + NbInstaller.human(s.done) + " / " + NbInstaller.human(s.total) + "\n" + s.file);
            ui.postDelayed(update[0], 500);
        };
        dialog.show();
        update[0].run();
    }

    private static void report(Activity a) {
        NbInstallService.State s = NbInstallService.state;
        if (s == null || s.running() || s.reported || a.isFinishing())
            return;
        s.reported = true;
        String message;
        if (s.error != null)
            message = NbInstaller.t("Unpacking failed:\n", "Wypakowywanie nie powiodło się:\n") + s.error;
        else if (s.cancelled)
            message = NbInstaller.t("Unpacking stopped. Start it again to continue where it stopped.",
                    "Wypakowywanie zatrzymane. Uruchom je ponownie, aby kontynuować od miejsca przerwania.");
        else
            message = NbInstaller.t("Done. The files of the mod are in:\n", "Gotowe. Pliki moda są w folderze:\n") + s.out.getAbsolutePath()
                    + NbInstaller.t("\n\nNew Balance also needs Gothic II: copy these files into the folder of Gothic II on the phone "
                                    + "(merge Data, System and _work) and choose that folder with \"Use a folder on the phone\".",
                            "\n\nNew Balance potrzebuje też Gothic II: skopiuj te pliki do folderu Gothic II w telefonie "
                                    + "(połącz Data, System i _work) i wybierz ten folder przez „Użyj folderu z telefonu”.");
        new AlertDialog.Builder(a).setTitle("New Balance").setMessage(message)
                .setPositiveButton("OK", null).show();
    }
}
