// SecretBlox for Android: the launcher. Your games (added with a link or the game's number, or "shared" from the Roblox
// app), their icons from Roblox, the public servers (players, average ping, FPS) and joining one of them.
// Joining opens roblox://experiences/start?placeId=...&gameInstanceId=..., Roblox's own link, so the Roblox app starts
// the game. Names, icons and servers come from Roblox's public web API, without logging in.
//
// Android does not let another app change Roblox (no FastFlags without root), and a motion blur would have to record
// the screen and draw over the game a picture late at 60 FPS: so this version is the launcher only.

package io.github.secretofeternity.secretblox;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.res.Configuration;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.inputmethod.EditorInfo;
import android.widget.AdapterView;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.CompoundButton;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.Spinner;
import android.widget.TextView;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

public class MainActivity extends Activity {
    static final int BUILD = 23;
    static final String VERSION = "1.11.1 alpha";
    static final String RELEASE = "https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/";
    static final int PURPLE = 0xFF7F00FF, LILAC = 0xFFF3ECFF, ORANGE = 0xFFB04800, PAGE = 0xFFF6F3FB;

    // ---- language: Italian and English are in the code, the others in Lang (written by i18n/make.py)
    static final String[] LANG_CODES = {"auto", "it", "en", "ro", "es", "es-MX", "pt", "pt-BR", "fr", "fr-CA"};
    static final String[] LANG_NAMES = {null, "Italiano", "English", "Română", "Español (España)", "Español (México)",
                                        "Português (Portugal)", "Português (Brasil)", "Français (France)", "Français (Canada)"};
    static int lang = 2;   // 1 it, 2 en, 3 ro, 4 es, 5 es-MX, 6 pt, 7 pt-BR, 8 fr, 9 fr-CA

    static int langFromCode(String c) {
        if (c == null || c.length() < 2) return 0;
        String l = c.substring(0, 2).toLowerCase(Locale.ROOT);
        String r = c.length() >= 5 && (c.charAt(2) == '_' || c.charAt(2) == '-') ? c.substring(3, 5).toUpperCase(Locale.ROOT) : "";
        if (l.equals("it")) return 1;
        if (l.equals("en")) return 2;
        if (l.equals("ro")) return 3;
        if (l.equals("es")) return r.isEmpty() || r.equals("ES") ? 4 : 5;
        if (l.equals("pt")) return r.equals("BR") ? 7 : 6;
        if (l.equals("fr")) return r.equals("CA") ? 9 : 8;
        return 0;
    }

    static String T(String it, String en) {
        if (lang == 1) return it;
        if (lang < 3 || lang > 9) return en;
        String[] row = Lang.T.get(en);
        if (row == null) return en;
        int c = lang - 3;   // 0 ro, 1 es, 2 es-MX, 3 pt, 4 pt-BR, 5 fr, 6 fr-CA
        String v = row[c];
        if (v == null && (c == 2 || c == 4 || c == 6)) v = row[c - 1];
        return v != null ? v : en;
    }

    // ---- games
    static class Game {
        long universe, rootPlace, lastPlace, lastTime;
        String job = "", name = "";
        long place() { return rootPlace > 0 ? rootPlace : lastPlace; }
        JSONObject json() throws Exception {
            JSONObject o = new JSONObject();
            o.put("universe", universe).put("rootPlace", rootPlace).put("lastPlace", lastPlace).put("lastTime", lastTime)
                .put("job", job).put("name", name);
            return o;
        }
        static Game from(JSONObject o) {
            Game g = new Game();
            g.universe = o.optLong("universe");
            g.rootPlace = o.optLong("rootPlace");
            g.lastPlace = o.optLong("lastPlace");
            g.lastTime = o.optLong("lastTime");
            g.job = o.optString("job", "");
            g.name = o.optString("name", "");
            return g;
        }
    }

    static class Server {
        String id;
        int playing, maxPlayers, ping;
        double fps;
    }

    final Handler ui = new Handler(Looper.getMainLooper());
    SharedPreferences prefs;
    Typeface comic, comicBold;
    final ArrayList<Game> games = new ArrayList<Game>();
    ArrayList<Server> servers = new ArrayList<Server>();
    int sel = 0, srvSerial = 0;
    String updVersion = "", updNotes = "";
    int updBuild = 0;

    LinearLayout tilesRow, serverRows;
    TextView noGames, lastPlayed, srvLabel, versionText, addStatus;
    Button playBtn, rejoinBtn, updateBtn, refreshBtn;
    Spinner sortSpinner;
    EditText addField;

    final Runnable updateEvery30Min = new Runnable() {
        public void run() {
            checkUpdate();
            ui.postDelayed(this, 30 * 60 * 1000);
        }
    };

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        prefs = getSharedPreferences("secretblox", MODE_PRIVATE);
        lang = langFromCode(prefs.getString("language", "auto"));
        if (lang == 0) lang = langFromCode(Locale.getDefault().toString());
        if (lang == 0) lang = 2;
        try {
            comic = Typeface.createFromAsset(getAssets(), "ComicRelief-Regular.ttf");
            comicBold = Typeface.createFromAsset(getAssets(), "ComicRelief-Bold.ttf");
        } catch (Exception e) {
            comic = Typeface.DEFAULT;
            comicBold = Typeface.DEFAULT_BOLD;
        }
        loadGames();
        build();
        handleShare(getIntent());
        refreshGames();
        fetchMeta();
        requestServers();
        ui.post(updateEvery30Min);
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        handleShare(intent);
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (!games.isEmpty()) refreshGames();   // "last played" times
    }

    @Override
    protected void onDestroy() {
        ui.removeCallbacks(updateEvery30Min);
        super.onDestroy();
    }

    // ---- small helpers for the layout
    int dp(float v) { return (int) TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, v, getResources().getDisplayMetrics()); }

    TextView text(String s, float sp, boolean bold) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(sp);
        t.setTypeface(bold ? comicBold : comic);
        t.setTextColor(0xFF1E1530);
        return t;
    }

    Button button(String s, boolean main) {
        Button b = new Button(this);
        b.setText(s);
        b.setAllCaps(false);
        b.setTypeface(main ? comicBold : comic);
        b.setTextSize(15);
        GradientDrawable bg = new GradientDrawable();
        bg.setCornerRadius(dp(10));
        bg.setColor(main ? PURPLE : Color.WHITE);
        bg.setStroke(dp(1), main ? PURPLE : 0xFFCFC6E0);
        b.setBackground(bg);
        b.setTextColor(main ? Color.WHITE : 0xFF1E1530);
        b.setPadding(dp(14), 0, dp(14), 0);
        b.setMinHeight(dp(42));
        return b;
    }

    LinearLayout card(String title) {
        LinearLayout c = new LinearLayout(this);
        c.setOrientation(LinearLayout.VERTICAL);
        GradientDrawable bg = new GradientDrawable();
        bg.setCornerRadius(dp(14));
        bg.setColor(Color.WHITE);
        bg.setStroke(dp(1), 0xFFE2DBEF);
        c.setBackground(bg);
        c.setPadding(dp(14), dp(12), dp(14), dp(14));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.setMargins(dp(12), dp(12), dp(12), 0);
        c.setLayoutParams(lp);
        c.addView(text(title, 17, true));
        return c;
    }

    LinearLayout row() {
        LinearLayout r = new LinearLayout(this);
        r.setOrientation(LinearLayout.HORIZONTAL);
        r.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.topMargin = dp(10);
        r.setLayoutParams(lp);
        return r;
    }

    void gap(LinearLayout r, int w) {
        View v = new View(this);
        r.addView(v, new LinearLayout.LayoutParams(dp(w), 1));
    }

    Spinner spinner(String[] items, int selected) {
        Spinner s = new Spinner(this);
        ArrayAdapter<String> a = new ArrayAdapter<String>(this, android.R.layout.simple_spinner_item, items) {
            @Override
            public View getView(int position, View convertView, ViewGroup parent) {
                TextView t = (TextView) super.getView(position, convertView, parent);
                t.setTypeface(comic);
                return t;
            }
            @Override
            public View getDropDownView(int position, View convertView, ViewGroup parent) {
                TextView t = (TextView) super.getDropDownView(position, convertView, parent);
                t.setTypeface(comic);
                return t;
            }
        };
        a.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        s.setAdapter(a);
        s.setSelection(selected);
        return s;
    }

    // ---- the screen
    void build() {
        getWindow().setStatusBarColor(0xFF1E0838);
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(PAGE);
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(0, 0, 0, dp(24));
        scroll.addView(page);

        // banner: the galaxy picture with the name on it
        FrameLayout banner = new FrameLayout(this);
        ImageView bimg = new ImageView(this);
        bimg.setImageResource(getResources().getIdentifier("banner", "drawable", getPackageName()));
        bimg.setScaleType(ImageView.ScaleType.CENTER_CROP);
        banner.addView(bimg, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(96)));
        TextView title = text("SecretBlox", 34, true);
        title.setTextColor(0xFFEBE1FF);
        title.setShadowLayer(dp(3), dp(1), dp(2), 0xFF7F00FF);
        FrameLayout.LayoutParams tlp = new FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                                                                    Gravity.CENTER_VERTICAL | Gravity.START);
        tlp.leftMargin = dp(92);
        banner.addView(title, tlp);
        page.addView(banner);

        // ---- Play
        LinearLayout play = card(T("Gioca  (i tuoi giochi)", "Play  (your games)"));
        HorizontalScrollView hs = new HorizontalScrollView(this);
        hs.setHorizontalScrollBarEnabled(false);
        tilesRow = new LinearLayout(this);
        tilesRow.setOrientation(LinearLayout.HORIZONTAL);
        hs.addView(tilesRow);
        LinearLayout.LayoutParams hlp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        hlp.topMargin = dp(8);
        play.addView(hs, hlp);
        noGames = text(T("Aggiungi un gioco qui sotto: incolla il suo link di Roblox (o il numero), oppure da Roblox "
                         + "usa \"Condividi\" e scegli SecretBlox.",
                         "Add a game below: paste its Roblox link (or its number), or in Roblox use \"Share\" and "
                         + "pick SecretBlox."), 14, false);
        play.addView(noGames);
        LinearLayout r = row();
        playBtn = button(T("Gioca", "Play"), true);
        rejoinBtn = button(T("Ultimo server", "Last server"), false);
        r.addView(playBtn);
        gap(r, 8);
        r.addView(rejoinBtn);
        play.addView(r);
        lastPlayed = text("", 14, false);
        lastPlayed.setPadding(0, dp(8), 0, 0);
        play.addView(lastPlayed);
        playBtn.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) { play(false); }
        });
        rejoinBtn.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) { play(true); }
        });
        LinearLayout ar = row();
        addField = new EditText(this);
        addField.setHint(T("Link o numero del gioco", "Game link or number"));
        addField.setTypeface(comic);
        addField.setSingleLine(true);
        addField.setImeOptions(EditorInfo.IME_ACTION_DONE);
        ar.addView(addField, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        Button add = button(T("Aggiungi", "Add"), false);
        ar.addView(add);
        play.addView(ar);
        addStatus = text("", 13, false);
        play.addView(addStatus);
        add.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) { addGame(addField.getText().toString()); }
        });
        page.addView(play);

        // ---- Servers
        LinearLayout srv = card(T("Server", "Servers"));
        LinearLayout sr = row();
        srvLabel = text("", 14, true);
        sr.addView(srvLabel, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        sortSpinner = spinner(new String[] {T("Ping più basso", "Lowest ping"), T("Più giocatori", "Most players"),
                                            T("Meno giocatori", "Fewest players")},
                              Math.max(0, Math.min(2, prefs.getInt("serverSort", 0))));
        sr.addView(sortSpinner);
        srv.addView(sr);
        sortSpinner.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                if (pos == prefs.getInt("serverSort", 0)) return;
                prefs.edit().putInt("serverSort", pos).apply();
                requestServers();
            }
            public void onNothingSelected(AdapterView<?> p) {}
        });
        TextView hint = text(T("Tocca un server per entrare. Il ping è quello medio dei giocatori di quel server.",
                               "Tap a server to join it. The ping is the average of the players in that server."), 13, false);
        hint.setPadding(0, dp(6), 0, dp(4));
        srv.addView(hint);
        serverRows = new LinearLayout(this);
        serverRows.setOrientation(LinearLayout.VERTICAL);
        srv.addView(serverRows);
        LinearLayout rr = row();
        refreshBtn = button(T("Aggiorna lista", "Refresh list"), false);
        rr.addView(refreshBtn);
        srv.addView(rr);
        refreshBtn.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) { requestServers(); }
        });
        page.addView(srv);

        // ---- Settings and updates
        LinearLayout set = card(T("Generale", "General"));
        LinearLayout lr = row();
        lr.addView(text(T("Lingua", "Language") + "  ", 15, false));
        String[] names = new String[10];
        names[0] = T("Come il telefono", "Like the phone");
        for (int i = 1; i < 10; i++) names[i] = LANG_NAMES[i];
        final Spinner langSpinner = spinner(names, langFromCode(prefs.getString("language", "auto")));
        lr.addView(langSpinner, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        set.addView(lr);
        langSpinner.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                if (pos == langFromCode(prefs.getString("language", "auto"))) return;
                prefs.edit().putString("language", LANG_CODES[pos]).apply();
                recreate();
            }
            public void onNothingSelected(AdapterView<?> p) {}
        });
        CheckBox updCheck = new CheckBox(this);
        updCheck.setText(T("Avvisami quando esce una nuova versione", "Tell me when a new version comes out"));
        updCheck.setTypeface(comic);
        updCheck.setChecked(prefs.getBoolean("updateCheck", true));
        updCheck.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
            public void onCheckedChanged(CompoundButton b, boolean on) {
                prefs.edit().putBoolean("updateCheck", on).apply();
                if (on) checkUpdate();
            }
        });
        LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        clp.topMargin = dp(8);
        set.addView(updCheck, clp);
        versionText = text("", 14, false);
        versionText.setPadding(0, dp(6), 0, 0);
        set.addView(versionText);
        LinearLayout ur = row();
        updateBtn = button(T("Scarica la nuova versione", "Download the new version"), true);
        ur.addView(updateBtn);
        set.addView(ur);
        updateBtn.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) { open(RELEASE + "SecretBlox-Android.apk"); }
        });
        TextView note = text(T("Su Android SecretBlox è il launcher: Android non permette ad altre app di cambiare Roblox "
                               + "(niente FastFlag) né di fare un motion blur senza registrare lo schermo.",
                               "On Android SecretBlox is the launcher: Android does not let other apps change Roblox "
                               + "(no FastFlags) or add a motion blur without recording the screen."), 13, false);
        note.setTextColor(0xFF6A5F80);
        note.setPadding(0, dp(12), 0, 0);
        set.addView(note);
        page.addView(set);
        setContentView(scroll);
        updateVersionLine();
    }

    // ---- games: stored in the app, newest first
    void loadGames() {
        games.clear();
        try {
            JSONArray a = new JSONArray(prefs.getString("games", "[]"));
            for (int i = 0; i < a.length(); i++) games.add(Game.from(a.getJSONObject(i)));
        } catch (Exception e) { /* none yet */ }
    }

    void saveGames() {
        try {
            JSONArray a = new JSONArray();
            for (Game g : games) a.put(g.json());
            prefs.edit().putString("games", a.toString()).apply();
        } catch (Exception e) { /* nothing to save */ }
    }

    File iconFile(long universe) {
        File d = new File(getFilesDir(), "icone");
        d.mkdirs();
        return new File(d, universe + ".png");
    }

    Bitmap roundIcon(long universe, int size) {
        Bitmap out = Bitmap.createBitmap(size, size, Bitmap.Config.ARGB_8888);
        Canvas c = new Canvas(out);
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
        Path clip = new Path();
        clip.addRoundRect(new RectF(0, 0, size, size), size * 0.18f, size * 0.18f, Path.Direction.CW);
        c.clipPath(clip);
        Bitmap src = BitmapFactory.decodeFile(iconFile(universe).getPath());
        if (src != null) {
            c.drawBitmap(Bitmap.createScaledBitmap(src, size, size, true), 0, 0, p);
        } else {   // no picture (yet): a purple square with a question mark
            c.drawColor(0xFF461478);
            p.setColor(0xFFE6D2FF);
            p.setTextSize(size * 0.5f);
            p.setTypeface(comicBold);
            p.setTextAlign(Paint.Align.CENTER);
            c.drawText("?", size / 2f, size * 0.68f, p);
        }
        return out;
    }

    static String ago(long t) {
        long d = Math.max(0, System.currentTimeMillis() / 1000 - t);
        if (d < 90) return T("adesso", "just now");
        if (d < 3600) return String.format(Locale.ROOT, T("%d minuti fa", "%d minutes ago"), (int) (d / 60));
        if (d < 7200) return T("un'ora fa", "an hour ago");
        if (d < 86400) return String.format(Locale.ROOT, T("%d ore fa", "%d hours ago"), (int) (d / 3600));
        if (d < 2 * 86400) return T("ieri", "yesterday");
        return String.format(Locale.ROOT, T("%d giorni fa", "%d days ago"), (int) (d / 86400));
    }

    void refreshGames() {
        tilesRow.removeAllViews();
        if (sel >= games.size()) sel = 0;
        for (int i = 0; i < games.size(); i++) {
            final int idx = i;
            Game g = games.get(i);
            LinearLayout t = new LinearLayout(this);
            t.setOrientation(LinearLayout.VERTICAL);
            t.setGravity(Gravity.CENTER_HORIZONTAL);
            t.setPadding(dp(6), dp(6), dp(6), dp(6));
            if (i == sel) {
                GradientDrawable bg = new GradientDrawable();
                bg.setCornerRadius(dp(12));
                bg.setColor(LILAC);
                bg.setStroke(dp(2), PURPLE);
                t.setBackground(bg);
            }
            ImageView iv = new ImageView(this);
            iv.setImageBitmap(roundIcon(g.universe, dp(72)));
            t.addView(iv, new LinearLayout.LayoutParams(dp(72), dp(72)));
            TextView name = text(TextUtils.isEmpty(g.name) ? String.format(Locale.ROOT, T("Gioco %lld", "Game %lld").replace("%lld", "%d"), g.place()) : g.name,
                                 13, i == sel);
            name.setGravity(Gravity.CENTER_HORIZONTAL);
            name.setMaxLines(2);
            name.setEllipsize(TextUtils.TruncateAt.END);
            t.addView(name, new LinearLayout.LayoutParams(dp(84), ViewGroup.LayoutParams.WRAP_CONTENT));
            t.setOnClickListener(new View.OnClickListener() {
                public void onClick(View v) {
                    if (idx == sel) return;
                    sel = idx;
                    refreshGames();
                    requestServers();
                }
            });
            t.setOnLongClickListener(new View.OnLongClickListener() {
                public boolean onLongClick(View v) {
                    askRemove(idx);
                    return true;
                }
            });
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            lp.rightMargin = dp(6);
            tilesRow.addView(t, lp);
        }
        boolean any = !games.isEmpty();
        noGames.setVisibility(any ? View.GONE : View.VISIBLE);
        playBtn.setEnabled(any);
        rejoinBtn.setEnabled(any && !games.get(sel).job.isEmpty());
        rejoinBtn.setAlpha(rejoinBtn.isEnabled() ? 1f : 0.45f);
        playBtn.setAlpha(any ? 1f : 0.45f);
        refreshBtn.setEnabled(any);
        lastPlayed.setText(any && games.get(sel).lastTime > 0 ? T("Ultima partita: ", "Last played: ") + ago(games.get(sel).lastTime) : "");
    }

    void askRemove(final int i) {
        if (i >= games.size()) return;
        new AlertDialog.Builder(this)
            .setMessage(String.format(Locale.ROOT, T("Togliere %s dalla lista?", "Remove %s from the list?"), games.get(i).name))
            .setPositiveButton(T("Togli", "Remove"), new DialogInterface.OnClickListener() {
                public void onClick(DialogInterface d, int w) {
                    games.remove(i);
                    saveGames();
                    sel = 0;
                    refreshGames();
                    requestServers();
                }
            })
            .setNegativeButton(T("Annulla", "Cancel"), null)
            .show();
    }

    // a game shared from Roblox or the browser: "https://www.roblox.com/games/123/Name" (or just a number)
    void handleShare(Intent in) {
        if (in == null || !Intent.ACTION_SEND.equals(in.getAction())) return;
        String s = in.getStringExtra(Intent.EXTRA_TEXT);
        if (s != null) addGame(s);
    }

    static long placeFromText(String s) {
        Matcher m = Pattern.compile("roblox\\.com/(?:[a-z]{2}/)?games/(\\d+)").matcher(s);
        if (m.find()) return Long.parseLong(m.group(1));
        m = Pattern.compile("placeId=(\\d+)").matcher(s);
        if (m.find()) return Long.parseLong(m.group(1));
        m = Pattern.compile("^\\s*(\\d{3,})\\s*$").matcher(s);
        if (m.find()) return Long.parseLong(m.group(1));
        return 0;
    }

    void addGame(String s) {
        final long place = placeFromText(s == null ? "" : s);
        if (place <= 0) {
            addStatus.setText(T("Non trovo il gioco in questo testo: incolla il link della pagina del gioco.",
                                "No game found in this text: paste the link of the game's page."));
            return;
        }
        addStatus.setText(T("Cerco il gioco...", "Looking for the game..."));
        new Thread(new Runnable() {
            public void run() {
                long universe = 0;
                try {
                    universe = new JSONObject(get("https://apis.roblox.com/universes/v1/places/" + place + "/universe", null))
                        .optLong("universeId");
                } catch (Exception e) { /* below */ }
                final long u = universe;
                ui.post(new Runnable() {
                    public void run() {
                        if (u <= 0) {
                            addStatus.setText(T("Roblox non conosce questo gioco (o non risponde).",
                                                "Roblox does not know this game (or does not answer)."));
                            return;
                        }
                        Game g = null;
                        for (Game x : games)
                            if (x.universe == u) g = x;
                        if (g == null) {
                            g = new Game();
                            g.universe = u;
                            g.lastPlace = place;
                            games.add(0, g);
                        } else {
                            games.remove(g);
                            games.add(0, g);
                        }
                        sel = 0;
                        saveGames();
                        addField.setText("");
                        addStatus.setText("");
                        refreshGames();
                        fetchMeta();
                        requestServers();
                    }
                });
            }
        }).start();
    }

    // ---- Roblox's public web API
    static String get(String url, int[] status) throws Exception {
        HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
        c.setConnectTimeout(20000);
        c.setReadTimeout(20000);
        c.setRequestProperty("User-Agent", "SecretBlox/" + BUILD);
        int code = c.getResponseCode();
        if (status != null) status[0] = code;
        if (code != 200) throw new Exception("HTTP " + code);
        InputStream in = c.getInputStream();
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] b = new byte[16384];
        int n;
        while ((n = in.read(b)) > 0 && out.size() < (8 << 20)) out.write(b, 0, n);
        in.close();
        c.disconnect();
        return out.toString("UTF-8");
    }

    static byte[] getBytes(String url) throws Exception {
        HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
        c.setConnectTimeout(20000);
        c.setReadTimeout(20000);
        if (c.getResponseCode() != 200) throw new Exception("HTTP " + c.getResponseCode());
        InputStream in = c.getInputStream();
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] b = new byte[16384];
        int n;
        while ((n = in.read(b)) > 0 && out.size() < (4 << 20)) out.write(b, 0, n);
        in.close();
        return out.toByteArray();
    }

    static String cleanName(String s) {   // without emoji, like on the computers
        StringBuilder b = new StringBuilder();
        for (int i = 0; i < s.length(); i++) {
            char c = s.charAt(i);
            if (Character.isSurrogate(c)) continue;
            if ((c >= 0x2600 && c <= 0x27BF) || (c >= 0x2B00 && c <= 0x2BFF) || c == 0xFE0F || c == 0x200D || c == 0x20E3) continue;
            b.append(c);
        }
        String out = b.toString().trim().replaceAll("\\s+", " ");
        for (String e : new String[] {"[] ", "() ", "[ ] "})
            if (out.startsWith(e)) out = out.substring(e.length());
        return out.isEmpty() ? "?" : out;
    }

    // names, start places and icons of the games in the list
    void fetchMeta() {
        if (games.isEmpty()) return;
        final StringBuilder ids = new StringBuilder();
        for (Game g : games) ids.append(ids.length() > 0 ? "," : "").append(g.universe);
        new Thread(new Runnable() {
            public void run() {
                try {
                    final JSONArray data = new JSONObject(get("https://games.roblox.com/v1/games?universeIds=" + ids, null)).optJSONArray("data");
                    ui.post(new Runnable() {
                        public void run() {
                            for (int i = 0; data != null && i < data.length(); i++) {
                                JSONObject o = data.optJSONObject(i);
                                for (Game g : games)
                                    if (o != null && g.universe == o.optLong("id")) {
                                        if (o.optLong("rootPlaceId") > 0) g.rootPlace = o.optLong("rootPlaceId");
                                        if (!o.optString("name").isEmpty()) g.name = cleanName(o.optString("name"));
                                    }
                            }
                            saveGames();
                            refreshGames();
                        }
                    });
                } catch (Exception e) { /* offline: the stored names stay */ }
                try {
                    StringBuilder need = new StringBuilder();
                    for (Game g : games) {
                        File f = iconFile(g.universe);
                        if (!f.exists() || System.currentTimeMillis() - f.lastModified() > 3L * 86400 * 1000)
                            need.append(need.length() > 0 ? "," : "").append(g.universe);
                    }
                    if (need.length() == 0) return;
                    JSONArray data = new JSONObject(get("https://thumbnails.roblox.com/v1/games/icons?universeIds=" + need
                                                        + "&returnPolicy=PlaceHolder&size=150x150&format=Png&isCircular=false", null))
                                         .optJSONArray("data");
                    for (int i = 0; data != null && i < data.length(); i++) {
                        JSONObject o = data.optJSONObject(i);
                        String url = o == null ? "" : o.optString("imageUrl");
                        if (!"Completed".equals(o == null ? "" : o.optString("state")) || !url.startsWith("https://")) continue;
                        byte[] png = getBytes(url);
                        if (png.length < 8 || png[1] != 'P') continue;
                        FileOutputStream fo = new FileOutputStream(iconFile(o.optLong("targetId")));
                        fo.write(png);
                        fo.close();
                    }
                    ui.post(new Runnable() {
                        public void run() { refreshGames(); }
                    });
                } catch (Exception e) { /* no icons now: later */ }
            }
        }).start();
    }

    void requestServers() {
        serverRows.removeAllViews();
        servers = new ArrayList<Server>();
        final int serial = ++srvSerial;
        if (games.isEmpty()) {
            srvLabel.setText("");
            return;
        }
        srvLabel.setText(T("Cerco i server...", "Looking for servers..."));
        final int sort = sortSpinner.getSelectedItemPosition();
        final long place = games.get(sel).place();
        new Thread(new Runnable() {
            public void run() {
                final int[] status = {0};
                final ArrayList<Server> list = new ArrayList<Server>();
                try {
                    JSONArray data = new JSONObject(get("https://games.roblox.com/v1/games/" + place + "/servers/Public?sortOrder="
                                                        + (sort == 2 ? "Asc" : "Desc") + "&excludeFullGames=true&limit=100", status))
                                         .optJSONArray("data");
                    for (int i = 0; data != null && i < data.length(); i++) {
                        JSONObject o = data.optJSONObject(i);
                        Server s = new Server();
                        s.id = o.optString("id");
                        s.playing = o.optInt("playing");
                        s.maxPlayers = o.optInt("maxPlayers");
                        s.ping = o.optInt("ping");
                        s.fps = o.optDouble("fps", 0);
                        if (!s.id.isEmpty() && s.id.length() <= 64 && s.id.matches("[0-9a-fA-F-]+")) list.add(s);
                    }
                } catch (Exception e) { /* status says why */ }
                Collections.sort(list, new Comparator<Server>() {
                    public int compare(Server a, Server b) {
                        if (sort == 0) return Integer.compare(a.ping > 0 ? a.ping : 99999, b.ping > 0 ? b.ping : 99999);
                        if (sort == 1) return Integer.compare(b.playing, a.playing);
                        return Integer.compare(a.playing, b.playing);
                    }
                });
                ui.post(new Runnable() {
                    public void run() {
                        if (serial != srvSerial) return;
                        showServers(list, status[0]);
                    }
                });
            }
        }).start();
    }

    void showServers(ArrayList<Server> list, int status) {
        servers = list;
        serverRows.removeAllViews();
        int shown = Math.min(list.size(), 50);
        for (int i = 0; i < shown; i++) {
            final Server s = list.get(i);
            LinearLayout r = row();
            r.setPadding(dp(10), dp(8), dp(10), dp(8));
            GradientDrawable bg = new GradientDrawable();
            bg.setCornerRadius(dp(10));
            bg.setColor(i % 2 == 0 ? 0xFFF8F5FD : Color.WHITE);
            r.setBackground(bg);
            ((LinearLayout.LayoutParams) r.getLayoutParams()).topMargin = dp(4);
            TextView a = text(s.playing + " / " + s.maxPlayers + "  " + T("giocatori", "players"), 14, true);
            TextView b = text(s.ping > 0 ? s.ping + " ms" : "-", 14, false);
            TextView c = text(String.format(Locale.ROOT, "%.0f FPS", s.fps), 14, false);
            r.addView(a, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1.4f));
            r.addView(b, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
            r.addView(c, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
            r.setOnClickListener(new View.OnClickListener() {
                public void onClick(View v) {
                    if (games.isEmpty()) return;
                    Game g = games.get(sel);
                    join(g.place(), s.id);
                }
            });
            serverRows.addView(r);
        }
        if (status == 200 && !list.isEmpty())
            srvLabel.setText(String.format(Locale.ROOT, T("%d server con posti liberi", "%d servers with free places"), list.size()));
        else
            srvLabel.setText(status == 200 ? T("Nessun server libero ora", "No free server right now")
                                           : status == 429 ? T("Roblox chiede di aspettare: riprova tra poco.", "Roblox asks to wait: try again soon.")
                                                           : T("Roblox non risponde (internet?).", "Roblox does not answer (internet?)."));
    }

    // ---- joining
    void play(boolean lastServer) {
        if (games.isEmpty()) return;
        Game g = games.get(sel);
        if (lastServer && !g.job.isEmpty()) join(g.lastPlace, g.job);
        else join(g.place(), "");
    }

    void join(long place, String job) {
        if (games.isEmpty()) return;
        Game g = games.get(sel);   // remembered: "Last server" and "Last played"
        g.lastTime = System.currentTimeMillis() / 1000;
        if (!job.isEmpty()) {
            g.job = job;
            g.lastPlace = place;
        }
        games.remove(g);
        games.add(0, g);
        sel = 0;
        saveGames();
        refreshGames();
        String q = "placeId=" + place + (job.isEmpty() ? "" : "&gameInstanceId=" + job);
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse("roblox://experiences/start?" + q)));
            lastPlayed.setText(T("Apro Roblox...", "Opening Roblox..."));
        } catch (ActivityNotFoundException e) {   // the web link: it opens the Roblox app, or its page in the browser
            open("https://www.roblox.com/games/start?" + q);
        }
    }

    void open(String url) {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
        } catch (ActivityNotFoundException e) {
            lastPlayed.setText(T("Non trovo Roblox (manca roblox://).", "Roblox not found (no roblox:// link)."));
        }
    }

    // ---- updates (version.txt next to the downloads on GitHub)
    void updateVersionLine() {
        if (updBuild > BUILD) {
            String t = String.format(Locale.ROOT, T("Nuova versione: SecretBlox %s!", "New version: SecretBlox %s!"), updVersion);
            if (!updNotes.isEmpty()) t += "\n" + updNotes;
            versionText.setText(t);
            updateBtn.setVisibility(View.VISIBLE);
        } else {
            versionText.setText("SecretBlox " + VERSION);
            updateBtn.setVisibility(View.GONE);
        }
    }

    void checkUpdate() {
        if (!prefs.getBoolean("updateCheck", true)) return;
        new Thread(new Runnable() {
            public void run() {
                try {
                    String t = get(RELEASE + "version.txt", null);
                    String[] codes = {"en", "it", "en", "ro", "es", "es", "pt", "pt", "fr", "fr"};
                    String mine = "notes_" + codes[lang], notes = "", en = "", ver = "";
                    int build = 0;
                    for (String line : t.split("\n")) {
                        int eq = line.indexOf('=');
                        if (eq < 0) continue;
                        String k = line.substring(0, eq), v = line.substring(eq + 1).trim();
                        if (k.equals("build")) build = Integer.parseInt(v);
                        else if (k.equals("version")) ver = v;
                        else if (k.equals(mine)) notes = v;
                        else if (k.equals("notes_en")) en = v;
                    }
                    final int b = build;
                    final String vv = ver, nn = notes.isEmpty() ? en : notes;
                    ui.post(new Runnable() {
                        public void run() {
                            updBuild = b;
                            updVersion = vv;
                            updNotes = nn;
                            updateVersionLine();
                        }
                    });
                } catch (Exception e) { /* offline: next time */ }
            }
        }).start();
    }
}
