package org.opengothic.app;

import android.app.Activity;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.os.Bundle;
import android.text.method.LinkMovementMethod;
import android.text.util.Linkify;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;

/**
 * What the application is and is not (unofficial, no files of the games), what it keeps and sends, and the licenses of everything
 * that is in the APK with their whole texts. The list is android/launcher-assets/licenses/index.json, the texts lie next to it;
 * a new library needs an entry there (tools/check_licenses.py says which ones are missing).
 */
public final class AboutActivity extends Activity {
    private static final String SECTION = "section";
    private static final int ABOUT = 0;
    private static final int PRIVACY = 1;
    private static final int LICENSES = 2;

    private static final String DIR = "licenses/";
    private static final int CREAM = 0xfff1e7cd;
    private static final int GREY = 0xff8fa5b0;
    private static final int LIGHT = 0xffc8d4da;

    private final Button[] tabs = new Button[3];
    private ScrollView scroll;
    private LinearLayout list;
    private int section = ABOUT;
    private boolean reading;     // the text of a license is shown, Back returns to the list
    private int listPosition;

    @Override
    public void onCreate(Bundle state) {
        super.onCreate(state);
        SystemUi.hideBars(this);
        setContentView(buildUi());
        show(state != null ? state.getInt(SECTION, ABOUT) : ABOUT);
    }

    @Override
    protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        state.putInt(SECTION, section);
    }

    @Override
    public void onBackPressed() {
        if (!reading) {
            super.onBackPressed();
            return;
        }
        final int position = listPosition;
        show(LICENSES);
        scroll.post(() -> scroll.scrollTo(0, position));
    }

    private View buildUi() {
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(dp(32), dp(20), dp(32), dp(20));
        page.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR,
                new int[] {0xff071019, 0xff142e3e, 0xff080d14}));

        LinearLayout bar = new LinearLayout(this);
        bar.setPadding(0, 0, 0, dp(12));
        String[] names = {Texts.t("About", "O aplikacji"), Texts.t("Privacy", "Prywatno\u015b\u0107"), Texts.t("Licenses", "Licencje")};
        for (int i = 0; i < tabs.length; ++i) {
            final int index = i;
            tabs[i] = new Button(this);
            tabs[i].setText(names[i]);
            tabs[i].setAllCaps(false);
            tabs[i].setTextSize(16);
            tabs[i].setOnClickListener(v -> show(index));
            bar.addView(tabs[i], tabParams());
        }
        Button back = new Button(this);
        back.setText(Texts.t("Back", "Wr\u00f3\u0107"));
        back.setAllCaps(false);
        back.setTextSize(16);
        back.setOnClickListener(v -> onBackPressed());
        paint(back, false);
        bar.addView(back, tabParams());
        page.addView(bar);

        scroll = new ScrollView(this);
        list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(list);
        page.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1.f));
        return page;
    }

    private void show(int which) {
        section = which;
        reading = false;
        for (int i = 0; i < tabs.length; ++i)
            paint(tabs[i], i == which);
        list.removeAllViews();
        scroll.scrollTo(0, 0);
        if (which == ABOUT)
            about();
        else if (which == PRIVACY)
            privacy();
        else
            licenses();
    }

    // ---- the application

    private void about() {
        part("OpenGothic " + version(), Texts.t(
                "A free application made by fans. It is unofficial: it is not connected with THQ Nordic, Piranha Bytes, the authors of "
                        + "The Chronicles of Myrtana, the authors of New Balance, Valve (Steam) or any other owner of the games and brands named "
                        + "in it, and none of them supports or has approved it. The names of the games only say whose files the application can "
                        + "open. The trademarks belong to their owners.",
                "Darmowa aplikacja stworzona przez fan\u00f3w. Jest nieoficjalna: nie jest powi\u0105zana z THQ Nordic, Piranha Bytes, autorami "
                        + "Kronik Myrtany, autorami New Balance, Valve (Steam) ani innymi w\u0142a\u015bcicielami wymienionych w niej gier i marek, "
                        + "a \u017caden z nich jej nie wspiera ani nie zatwierdzi\u0142. Nazwy gier m\u00f3wi\u0105 tylko, czyje pliki aplikacja potrafi "
                        + "otworzy\u0107. Znaki towarowe nale\u017c\u0105 do ich w\u0142a\u015bcicieli."));
        part(Texts.t("Your own copy of the game", "W\u0142asna kopia gry"), Texts.t(
                "You need your own, legal copy of every game. The application does not contain the files of the games or of the mods. It opens "
                        + "the files that you point to, or downloads the games of your own Steam account. Do not share the files of the games.",
                "Do ka\u017cdej gry potrzebna jest w\u0142asna, legalna kopia. Aplikacja nie zawiera plik\u00f3w gier ani mod\u00f3w. Otwiera pliki, "
                        + "kt\u00f3re wska\u017cesz, albo pobiera gry z twojego konta Steam. Nie udost\u0119pniaj plik\u00f3w gier innym."));
        part(Texts.t("Mods", "Mody"), Texts.t(
                "The mods belong to their authors. The files come from the servers of Spine (Clockwork Origins) and from the addresses that the "
                        + "catalog of Sefaris gives. The authors of this application do not host them.",
                "Mody nale\u017c\u0105 do ich autor\u00f3w. Pliki pochodz\u0105 z serwer\u00f3w Spine (Clockwork Origins) i spod adres\u00f3w, kt\u00f3re podaje "
                        + "katalog Sefaris. Tw\u00f3rcy tej aplikacji nie trzymaj\u0105 ich na w\u0142asnych serwerach."));
        part("Steam", Texts.t(
                "The sign-in and the downloads use JavaSteam, a library that Valve has neither made nor approved. They are optional: "
                        + "the games can be imported from a ZIP or played from a folder without an account.",
                "Logowanie i pobieranie u\u017cywaj\u0105 JavaSteam, biblioteki, kt\u00f3rej Valve nie stworzy\u0142o ani nie zatwierdzi\u0142o. S\u0105 "
                        + "opcjonalne: gry mo\u017cna zaimportowa\u0107 z pliku ZIP albo uruchomi\u0107 z folderu bez konta."));
        part(Texts.t("Source code and warranty", "Kod \u017ar\u00f3d\u0142owy i gwarancja"), Texts.t(
                "The source code is open (MIT license): https://github.com/borsuczyna/OpenGothic-Android\n"
                        + "The application is given as it is, without any warranty. The parts made by others have licenses of their own, see Licenses.",
                "Kod \u017ar\u00f3d\u0142owy jest otwarty (licencja MIT): https://github.com/borsuczyna/OpenGothic-Android\n"
                        + "Aplikacja jest udost\u0119pniana taka, jaka jest, bez \u017cadnej gwarancji. Cz\u0119\u015bci stworzone przez innych maj\u0105 w\u0142asne "
                        + "licencje, zobacz Licencje."));
    }

    // ---- the data

    private void privacy() {
        part(Texts.t("In short", "W skr\u00f3cie"), Texts.t(
                "The authors of the application have no server for it and get nothing from your phone: no statistics, no identifiers, no "
                        + "reports of errors sent on their own.",
                "Tw\u00f3rcy aplikacji nie maj\u0105 dla niej w\u0142asnego serwera i nic nie dostaj\u0105 z twojego telefonu: \u017cadnych statystyk, "
                        + "identyfikator\u00f3w ani samoczynnie wysy\u0142anych raport\u00f3w o b\u0142\u0119dach."));
        part(Texts.t("Kept on the phone", "Zapisywane na telefonie"), Texts.t(
                "\u2022 Steam, only after you sign in: the account name, the Steam ID, the list of the supported games on the account and the key of "
                        + "the session, encrypted with a key of the Android Keystore. The password is not kept. Signing out deletes all of it.\n"
                        + "\u2022 Logs and reports of mods: the model of the phone, the version of Android, the folder of the game, the times and what the "
                        + "engine did.\n"
                        + "\u2022 Saves and settings. Without access to all files they stay in the folder of the application, with it in "
                        + "Documents/OpenGothic; that folder is not removed with the application.",
                "\u2022 Steam, dopiero po zalogowaniu: nazwa konta, Steam ID, lista obs\u0142ugiwanych gier na koncie i klucz sesji zaszyfrowany kluczem "
                        + "z Android Keystore. Has\u0142o nie jest zapisywane. Wylogowanie usuwa to wszystko.\n"
                        + "\u2022 Logi i raporty mod\u00f3w: model telefonu, wersja Androida, folder gry, godziny i to, co robi\u0142 silnik.\n"
                        + "\u2022 Zapisy gier i ustawienia. Bez dost\u0119pu do wszystkich plik\u00f3w zostaj\u0105 w folderze aplikacji, a z nim "
                        + "w Documents/OpenGothic; ten folder nie znika razem z aplikacj\u0105."));
        part(Texts.t("Sent to others", "Wysy\u0142ane do innych"), Texts.t(
                "Every server that the application connects to sees your IP address.\n"
                        + "\u2022 GitHub: a question about a newer version, at every start of the launcher.\n"
                        + "\u2022 Steam (Valve): the account name, the password (encrypted), the Steam Guard code and the model of the phone when you sign "
                        + "in, later the questions about your games and the downloads.\n"
                        + "\u2022 Spine (Clockwork Origins): the language and the number of the mod, only when you use Spine. No account is used.\n"
                        + "\u2022 Sefaris and the places where the mods lie (for example Google Drive, MEGA, ModDB, MediaFire): only when you use Sefaris. "
                        + "Their pages can keep cookies in the browser of the application.\n"
                        + "\u2022 Co-op: the phones connect directly to the one that hosts the game, so the host and the guests can see each other's IP addresses.\n"
                        + "\u2022 The dialogue reader gives the lines of the dialogues to the speech engine that is set in Android.\n"
                        + "These services have privacy policies of their own.",
                "Ka\u017cdy serwer, z kt\u00f3rym \u0142\u0105czy si\u0119 aplikacja, widzi tw\u00f3j adres IP.\n"
                        + "\u2022 GitHub: pytanie o nowsz\u0105 wersj\u0119 przy ka\u017cdym uruchomieniu launchera.\n"
                        + "\u2022 Steam (Valve): przy logowaniu nazwa konta, has\u0142o (zaszyfrowane), kod Steam Guard i model telefonu, potem pytania "
                        + "o twoje gry i pobieranie.\n"
                        + "\u2022 Spine (Clockwork Origins): j\u0119zyk i numer moda, tylko gdy korzystasz ze Spine. Bez konta.\n"
                        + "\u2022 Sefaris i miejsca, w kt\u00f3rych le\u017c\u0105 mody (na przyk\u0142ad Google Drive, MEGA, ModDB, MediaFire): tylko gdy korzystasz "
                        + "z Sefaris. Ich strony mog\u0105 zapisywa\u0107 pliki cookie w przegl\u0105darce aplikacji.\n"
                        + "\u2022 Co-op: telefony \u0142\u0105cz\u0105 si\u0119 bezpo\u015brednio z tym, kt\u00f3ry prowadzi gr\u0119, wi\u0119c gospodarz i go\u015bcie mog\u0105 widzie\u0107 swoje adresy IP.\n"
                        + "\u2022 Lektor dialog\u00f3w przekazuje kwestie dialogowe syntezatorowi mowy ustawionemu w Androidzie.\n"
                        + "Te us\u0142ugi maj\u0105 w\u0142asne polityki prywatno\u015bci."));
        part(Texts.t("Logs that you share", "Logi, kt\u00f3re udost\u0119pniasz"), Texts.t(
                "A log leaves the phone only when you press Share and choose where it goes. A log put on Discord or GitHub can be read by "
                        + "others, so look through it first and remove what you do not want to show.",
                "Log opuszcza telefon tylko wtedy, gdy naci\u015bniesz Udost\u0119pnij i wybierzesz, dok\u0105d ma trafi\u0107. Log wys\u0142any na Discord "
                        + "albo GitHub mog\u0105 przeczyta\u0107 inni, wi\u0119c najpierw go przejrzyj i usu\u0144 to, czego nie chcesz pokazywa\u0107."));
    }

    // ---- the licenses

    private void licenses() {
        note(Texts.t("The application is made of the parts below. Touch one to read its license.",
                "Aplikacja sk\u0142ada si\u0119 z poni\u017cszych cz\u0119\u015bci. Dotknij wybranej, aby przeczyta\u0107 jej licencj\u0119."));
        try {
            JSONArray all = new JSONObject(asset("index.json")).getJSONArray("components");
            String group = "";
            for (int i = 0; i < all.length(); ++i) {
                JSONObject c = all.getJSONObject(i);
                if (!group.equals(c.getString("group"))) {
                    group = c.getString("group");
                    TextView head = label(groupName(group), 20, CREAM);
                    head.setTypeface(Typeface.create("serif", Typeface.NORMAL));
                    head.setPadding(0, dp(10), 0, dp(8));
                    list.addView(head);
                }
                list.addView(row(c));
            }
        } catch (IOException | JSONException e) {
            note(Texts.t("The list of the licenses cannot be read: ", "Nie mo\u017cna odczyta\u0107 listy licencji: ") + e.getMessage());
        }
    }

    private static String groupName(String group) {
        switch (group) {
            case "engine": return Texts.t("The application and the engines", "Aplikacja i silniki");
            case "native": return Texts.t("Libraries of the engines", "Biblioteki silnik\u00f3w");
            case "java":   return Texts.t("Libraries of the launcher", "Biblioteki launchera");
            default:       return Texts.t("Font and pictures", "Czcionka i grafiki");
        }
    }

    private View row(final JSONObject c) throws JSONException {
        LinearLayout row = box();
        row.addView(label(local(c, "name"), 17, CREAM));
        row.addView(label(c.getString("license") + "   " + c.getString("copyright"), 12, GREY));
        row.addView(label(local(c, "use"), 13, LIGHT));
        if (c.has("note"))
            row.addView(label(local(c, "note"), 12, LIGHT));
        row.setOnClickListener(v -> read(c));
        return row;
    }

    /** The whole texts of the licenses of one part. */
    private void read(JSONObject c) {
        listPosition = scroll.getScrollY();
        reading = true;
        list.removeAllViews();
        scroll.scrollTo(0, 0);
        try {
            StringBuilder head = new StringBuilder();
            head.append(c.getString("license")).append('\n').append(c.getString("copyright")).append('\n').append(c.getString("url"));
            if (c.has("note"))
                head.append("\n\n").append(local(c, "note"));
            part(local(c, "name"), head.toString());
            JSONArray files = c.getJSONArray("files");
            for (int i = 0; i < files.length(); ++i) {
                TextView text = label(asset(files.getString(i)), 11, LIGHT);
                text.setTypeface(Typeface.MONOSPACE);
                text.setTextIsSelectable(true);
                text.setPadding(dp(14), dp(6), dp(14), dp(20));
                list.addView(text);
            }
        } catch (IOException | JSONException e) {
            note(Texts.t("The license cannot be read: ", "Nie mo\u017cna odczyta\u0107 licencji: ") + e.getMessage());
        }
    }

    /** A text that is the same in every language, or {"en": ..., "pl": ...}. */
    private static String local(JSONObject c, String key) throws JSONException {
        Object v = c.get(key);
        return v instanceof JSONObject ? Texts.t(((JSONObject) v).getString("en"), ((JSONObject) v).getString("pl")) : v.toString();
    }

    private String asset(String name) throws IOException {
        try (InputStream in = getAssets().open(DIR + name)) {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buffer = new byte[16 * 1024];
            for (int n; (n = in.read(buffer)) > 0; )
                out.write(buffer, 0, n);
            return new String(out.toByteArray(), StandardCharsets.UTF_8);
        }
    }

    private String version() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (android.content.pm.PackageManager.NameNotFoundException e) {
            return "";
        }
    }

    // ---- the look, the one of ModsActivity

    private void part(String title, String text) {
        LinearLayout box = box();
        TextView head = label(title, 18, CREAM);
        head.setTypeface(Typeface.create("serif", Typeface.NORMAL));
        box.addView(head);
        TextView body = label(text, 14, LIGHT);
        body.setPadding(0, dp(4), 0, 0);
        if (Linkify.addLinks(body, Linkify.WEB_URLS)) {
            body.setLinkTextColor(0xffe3cf9f);
            body.setMovementMethod(LinkMovementMethod.getInstance());
        }
        box.addView(body);
        list.addView(box);
    }

    private void note(String text) {
        TextView view = label(text, 13, GREY);
        view.setPadding(0, 0, 0, dp(6));
        list.addView(view);
    }

    private LinearLayout box() {
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(14), dp(10), dp(14), dp(10));
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(0x33172530);
        shape.setCornerRadius(dp(8));
        shape.setStroke(dp(1), 0xff425761);
        box.setBackground(shape);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-1, -2);
        lp.setMargins(0, 0, 0, dp(8));
        box.setLayoutParams(lp);
        return box;
    }

    private LinearLayout.LayoutParams tabParams() {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, dp(44), 1.f);
        lp.setMargins(0, 0, dp(8), 0);
        return lp;
    }

    private void paint(Button b, boolean chosen) {
        b.setTextColor(chosen ? 0xff171c20 : 0xffe0e7e9);
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(chosen ? 0xffd8c499 : 0x33172530);
        shape.setCornerRadius(dp(8));
        shape.setStroke(dp(1), chosen ? 0xffe3d4b2 : 0xff425761);
        b.setBackground(new RippleDrawable(ColorStateList.valueOf(0x557f9caa), shape, null));
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private TextView label(String text, int size, int color) {
        TextView view = new TextView(this);
        view.setText(text);
        view.setTextSize(size);
        view.setTextColor(color);
        return view;
    }
}
