// SecretBlox for Android: the launcher. Your games (added with a link or the game's number, or "shared" from the Roblox
// app), their icons from Roblox, the public servers (players, average ping, FPS) and joining one of them.
// Joining opens roblox://experiences/start?placeId=...&gameInstanceId=..., Roblox's own link, so the Roblox app starts
// the game. Names, icons and servers come from Roblox's public web API, without logging in.
//
// With root (Magisk, KernelSU...) it also writes Roblox's FastFlags, like on the computers: only flags on Roblox's
// allowlist, in /data/data/com.roblox.client/files/exe/ClientSettings/ClientAppSettings.json, keeping a copy of every
// value it changes so "Restore originals" puts them back. Without root Android lets no other app touch Roblox.
// A motion blur would have to record the screen and draw over the game a picture late at 60 FPS: not on Android.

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
import android.graphics.LinearGradient;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffXfermode;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.TextPaint;
import android.text.TextUtils;
import android.text.style.BulletSpan;
import android.text.style.ForegroundColorSpan;
import android.text.style.MetricAffectingSpan;
import android.text.style.RelativeSizeSpan;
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
import java.io.OutputStream;
import android.app.ActivityManager;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

public class MainActivity extends Activity {
    static final int BUILD = 26;
    static final String VERSION = "1.12 alpha";
    static final String RELEASE = "https://github.com/SecretOfEternity/SecretBlox/releases/latest/download/";
    static final int PURPLE = 0xFF7F00FF, LILAC = 0xFFF3ECFF, PAGE = 0xFFF6F3FB;
    // The look: galaxy (a still picture behind the page, dark see-through cards, light text), classic (light) or classic
    // dark (the classic page in dark colours)
    boolean galaxy = true, dark = false;
    int INK, DIM, ORANGE, CARD, CARD_EDGE, BTN, BTN_EDGE, ROW_A, ROW_B, TILE_SEL;

    void pickLook() {
        String t = prefs.getString("theme", "galaxy");
        dark = "dark".equals(t);
        galaxy = !dark && !"classic".equals(t);
        boolean light = !galaxy && !dark;
        INK = light ? 0xFF1E1530 : galaxy ? 0xFFEFE8FF : 0xFFECECF1;
        DIM = light ? 0xFF6A5F80 : galaxy ? 0xFFB9ABD8 : 0xFFA49FB0;
        ORANGE = light ? 0xFFB04800 : 0xFFFFB36B;
        CARD = light ? Color.WHITE : galaxy ? 0xC70E0522 : 0xFF26222E;
        CARD_EDGE = light ? 0xFFE2DBEF : galaxy ? 0x80B98CFF : 0xFF3C3648;
        BTN = light ? Color.WHITE : galaxy ? 0x26FFFFFF : 0xFF322D3C;
        BTN_EDGE = light ? 0xFFCFC6E0 : galaxy ? 0x96C3A0FF : 0xFF4E475E;
        ROW_A = light ? 0xFFF8F5FD : galaxy ? 0x24FFFFFF : 0xFF2E2938;
        ROW_B = light ? Color.WHITE : galaxy ? 0x10FFFFFF : 0xFF26222E;
        TILE_SEL = light ? LILAC : galaxy ? 0x707F00FF : 0xFF3A2C5A;
    }

    // the banner over the galaxy: its lower half fades into the picture behind
    static final class FadeImage extends ImageView {
        FadeImage(Context c) { super(c); }
        @Override
        protected void onDraw(Canvas canvas) {
            int saved = canvas.saveLayer(0, 0, getWidth(), getHeight(), null);
            super.onDraw(canvas);
            Paint p = new Paint();
            p.setShader(new LinearGradient(0, getHeight() * 0.55f, 0, getHeight(), 0xFF000000, 0x00000000, Shader.TileMode.CLAMP));
            p.setXfermode(new PorterDuffXfermode(PorterDuff.Mode.DST_IN));
            canvas.drawRect(0, 0, getWidth(), getHeight(), p);
            canvas.restoreToCount(saved);
        }
    }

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
        prefs = getSharedPreferences("secretblox", MODE_PRIVATE);
        pickLook();
        // galaxy: Android's dark look, so its own parts (dialogs, check boxes, lists) have light text too
        setTheme(galaxy || dark ? android.R.style.Theme_Material_NoActionBar : android.R.style.Theme_Material_Light_NoActionBar);
        super.onCreate(saved);
        boolean usedBefore = !prefs.getAll().isEmpty();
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
        // just updated (not a new install): what is new, once
        if (!usedBefore) prefs.edit().putInt("changesSeen", BUILD).apply();
        else if (saved == null && prefs.getInt("changesSeen", 0) < BUILD) showChanges();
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
        t.setTextColor(INK);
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
        bg.setColor(main ? PURPLE : BTN);
        bg.setStroke(dp(1), main ? (galaxy || dark ? 0xFFB388FF : PURPLE) : BTN_EDGE);
        b.setBackground(bg);
        b.setTextColor(main ? Color.WHITE : INK);
        b.setPadding(dp(14), 0, dp(14), 0);
        b.setMinHeight(dp(42));
        return b;
    }

    LinearLayout card(String title) {
        LinearLayout c = new LinearLayout(this);
        c.setOrientation(LinearLayout.VERTICAL);
        GradientDrawable bg = new GradientDrawable();
        bg.setCornerRadius(dp(14));
        bg.setColor(CARD);
        bg.setStroke(dp(1), CARD_EDGE);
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
        if (galaxy) getWindow().setNavigationBarColor(0xFF12062A);
        if (dark) getWindow().setNavigationBarColor(0xFF17141D);
        ScrollView scroll = new ScrollView(this);
        FrameLayout screen = new FrameLayout(this);   // galaxy: the picture stays still behind the scrolling page
        if (galaxy) {
            ImageView sky = new ImageView(this);
            sky.setImageResource(getResources().getIdentifier("galaxy_tall", "drawable", getPackageName()));
            sky.setScaleType(ImageView.ScaleType.CENTER_CROP);
            screen.setBackgroundColor(0xFF14062A);
            screen.addView(sky, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        } else {
            scroll.setBackgroundColor(dark ? 0xFF17141D : PAGE);
        }
        screen.addView(scroll, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(0, 0, 0, dp(24));
        scroll.addView(page);

        // banner: the galaxy picture with the name on it
        FrameLayout banner = new FrameLayout(this);
        ImageView bimg = galaxy ? new FadeImage(this) : new ImageView(this);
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

        // ---- Roblox optimization (root)
        page.addView(buildOptimization());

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
        LinearLayout lookRow = row();
        lookRow.addView(text(T("Aspetto", "Look") + "  ", 15, false));
        final int lookNow = galaxy ? 0 : dark ? 2 : 1;
        final Spinner lookSpinner = spinner(new String[] {T("Galassia", "Galaxy"), T("Classico", "Classic"),
                                                          T("Classico (scuro)", "Classic (dark)")}, lookNow);
        lookRow.addView(lookSpinner, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        set.addView(lookRow);
        lookSpinner.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            public void onItemSelected(AdapterView<?> p, View v, int pos, long id) {
                if (pos == lookNow) return;
                prefs.edit().putString("theme", pos == 0 ? "galaxy" : pos == 2 ? "dark" : "classic").apply();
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
        gap(ur, 8);
        Button changesBtn = button(T("Novità", "What's new"), false);
        ur.addView(changesBtn);
        set.addView(ur);
        changesBtn.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) { showChanges(); }
        });
        updateBtn.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) { open(RELEASE + "SecretBlox-Android.apk"); }
        });
        TextView note = text(T("Su Android non c'è il motion blur: dovrebbe registrare lo schermo e disegnare sopra il gioco "
                               + "in ritardo. L'ottimizzazione funziona solo con il root.",
                               "There is no motion blur on Android: it would have to record the screen and draw over the "
                               + "game late. The optimization works only with root."), 13, false);
        note.setTextColor(DIM);
        note.setPadding(0, dp(12), 0, 0);
        set.addView(note);
        page.addView(set);
        setContentView(screen);
        updateVersionLine();
    }

    // ---- Roblox optimization with root
    static final String RBX_PKG = "com.roblox.client";
    static final String RBX_DIR = "/data/data/" + RBX_PKG + "/files/exe/ClientSettings";
    static final String RBX_FILE = RBX_DIR + "/ClientAppSettings.json";
    // the profiles' flags (max quality, balanced, max performance; null: not set), the same as on Windows
    static final String[][] PROFILE_FLAGS = {
        {"DFFlagTextureQualityOverrideEnabled", "True", "True", "True"},
        {"DFIntTextureQualityOverride", "3", "2", "1"},
        {"FIntDebugForceMSAASamples", null, "1", "1"},
        {"DFIntCSGLevelOfDetailSwitchingDistance", null, "2000", "100"},
        {"DFIntCSGLevelOfDetailSwitchingDistanceL12", null, "1000", "75"},
        {"DFIntCSGLevelOfDetailSwitchingDistanceL23", null, "1500", "100"},
        {"DFIntCSGLevelOfDetailSwitchingDistanceL34", null, "2500", "150"},
        {"FIntGrassMovementReducedMotionFactor", null, "50", "0"},
        {"FIntFRMMinGrassDistance", null, null, "0"},
        {"FIntFRMMaxGrassDistance", null, null, "0"},
        {"DFFlagDebugPauseVoxelizer", null, null, "True"},
    };
    static final String[] EXTRA_KEYS = {"DFIntDebugFRMQualityLevelOverride", "FFlagDebugSkyGray"};

    Spinner profileSpinner, fpsSpinner;
    int[] fpsValues;   // the frame rate limits offered (0: Roblox's own, 60), up to the screen's refresh rate
    final Spinner[] optSpinners = new Spinner[5];
    CheckBox voxelBox, skyBox;
    TextView optStatus;

    int recommendedProfile() {   // by the phone's memory: 8 GB or more max quality, 4 GB balanced, less max performance
        ActivityManager.MemoryInfo m = new ActivityManager.MemoryInfo();
        ((ActivityManager) getSystemService(Context.ACTIVITY_SERVICE)).getMemoryInfo(m);
        double gb = m.totalMem / 1073741824.0;
        return gb >= 7.5 ? 1 : gb >= 3.5 ? 2 : 3;
    }

    static String profileName(int p) {
        switch (p) {
            case 1: return T("Qualità massima", "Max quality");
            case 2: return T("Bilanciato", "Balanced");
            case 3: return T("Prestazioni massime", "Max performance");
            case 4: return T("Non modificare Roblox", "Leave Roblox alone");
            default: return T("Automatico", "Automatic");
        }
    }

    LinearLayout buildOptimization() {
        LinearLayout c = card(T("Ottimizzazione di Roblox  (root)", "Roblox optimization  (root)"));
        TextView intro = text(T("Serve il root (Magisk o KernelSU): Android lo chiede quando premi Applica. Solo FastFlag "
                                + "permesse da Roblox, e SecretBlox tiene una copia di ogni valore che cambia.",
                                "It needs root (Magisk or KernelSU): Android asks for it when you tap Apply. Only FastFlags "
                                + "allowed by Roblox, and SecretBlox keeps a copy of every value it changes."), 13, false);
        intro.setPadding(0, dp(6), 0, 0);
        c.addView(intro);
        LinearLayout pr = row();
        pr.addView(text(T("Profilo", "Profile") + "  ", 15, true));
        String[] profiles = new String[5];
        profiles[0] = String.format(Locale.ROOT, T("Automatico (%s)", "Automatic (%s)"), profileName(recommendedProfile()));
        for (int i = 1; i < 5; i++) profiles[i] = profileName(i);
        profileSpinner = spinner(profiles, Math.max(0, Math.min(4, prefs.getInt("profile", 0))));
        pr.addView(profileSpinner, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        c.addView(pr);
        String[][] rows = {
            {T("Dettaglio grafico", "Graphics detail"), T("Automatico", "Automatic"), T("Basso (+FPS)", "Low (+FPS)"),
             T("Medio", "Medium"), T("Alto", "High"), T("Massimo", "Highest")},
            {T("Texture", "Textures"), T("Automatiche", "Automatic"), T("Basse", "Low"), T("Medie", "Medium"),
             T("Alte", "High"), T("Massime", "Highest")},
            {T("Erba", "Grass"), T("Automatica", "Automatic"), T("Come nel gioco", "As in the game"), T("Ferma", "Still"),
             T("Niente erba (+FPS)", "No grass (+FPS)")},
            {T("Anti-aliasing", "Anti-aliasing"), T("Automatico", "Automatic"), T("Spento (+FPS)", "Off (+FPS)"), "2x", "4x"},
            {T("Distanza dettagli", "Detail distance"), T("Automatica", "Automatic"), T("Vicina (+FPS)", "Near (+FPS)"),
             T("Media", "Medium"), T("Lontana (+dettagli)", "Far (+detail)")},
        };
        String[] keys = {"detail", "textures", "grass", "msaa", "lod"};
        for (int i = 0; i < rows.length; i++) {
            LinearLayout r = row();
            r.addView(text(rows[i][0], 14, false), new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
            String[] items = new String[rows[i].length - 1];
            System.arraycopy(rows[i], 1, items, 0, items.length);
            optSpinners[i] = spinner(items, Math.max(0, Math.min(items.length - 1, prefs.getInt(keys[i], 0))));
            r.addView(optSpinners[i], new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1.2f));
            c.addView(r);
        }
        // Frame rate limit (a test): Roblox's own setting, the one the PC menu writes, in Roblox's settings file. The
        // phone's Roblox may ignore it (it is held at 60 FPS); nothing in the game is touched.
        float maxHz = 60;
        try {
            for (android.view.Display.Mode mode : getWindowManager().getDefaultDisplay().getSupportedModes())
                maxHz = Math.max(maxHz, mode.getRefreshRate());
        } catch (Exception e) { }
        ArrayList<Integer> fv = new ArrayList<Integer>();
        fv.add(0);
        for (int hz : new int[] {90, 120, 144}) if (hz <= maxHz + 1) fv.add(hz);
        fpsValues = new int[fv.size()];
        String[] fpsItems = new String[fv.size()];
        int fpsSel = 0;
        for (int i = 0; i < fpsValues.length; i++) {
            fpsValues[i] = fv.get(i);
            fpsItems[i] = i == 0 ? T("Come Roblox (60)", "Like Roblox (60)") : fpsValues[i] + " FPS";
            if (fpsValues[i] == prefs.getInt("fpsCap", 0)) fpsSel = i;
        }
        LinearLayout fr = row();
        fr.addView(text(T("Limite FPS (prova)", "FPS limit (test)"), 14, false),
                   new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        fpsSpinner = spinner(fpsItems, fpsSel);
        fr.addView(fpsSpinner, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1.2f));
        c.addView(fr);
        TextView fpsNote = text(String.format(Locale.ROOT,
            T("Prova: scrive il limite FPS nelle impostazioni di Roblox (le stesse che usa il PC), senza toccare il gioco. "
              + "Roblox sul telefono potrebbe ignorarlo e restare a 60. Il tuo schermo arriva a %d Hz. Più FPS = più batteria e calore.",
              "A test: it writes the FPS limit into Roblox's settings (the same ones the PC uses), without touching the game. "
              + "Roblox on the phone may ignore it and stay at 60. Your screen goes up to %d Hz. More FPS = more battery and heat."),
            Math.round(maxHz)), 12, false);
        fpsNote.setTextColor(ORANGE);
        fpsNote.setPadding(0, dp(4), 0, 0);
        c.addView(fpsNote);
        voxelBox = new CheckBox(this);
        voxelBox.setText(T("Luce più semplice (+FPS)", "Simpler lighting (+FPS)"));
        voxelBox.setTypeface(comic);
        voxelBox.setChecked(prefs.getBoolean("voxel", false));
        skyBox = new CheckBox(this);
        skyBox.setText(T("Cielo grigio semplice (+FPS)", "Plain grey sky (+FPS)"));
        skyBox.setTypeface(comic);
        skyBox.setChecked(prefs.getBoolean("sky", false));
        c.addView(voxelBox);
        c.addView(skyBox);
        LinearLayout br = row();
        Button apply = button(T("Applica", "Apply"), true);
        Button restore = button(T("Ripristina originali", "Restore originals"), false);
        br.addView(apply);
        gap(br, 8);
        br.addView(restore);
        c.addView(br);
        optStatus = text("", 13, false);
        optStatus.setPadding(0, dp(8), 0, 0);
        c.addView(optStatus);
        apply.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) {
                SharedPreferences.Editor e = prefs.edit().putInt("profile", profileSpinner.getSelectedItemPosition());
                String[] k = {"detail", "textures", "grass", "msaa", "lod"};
                for (int i = 0; i < k.length; i++) e.putInt(k[i], optSpinners[i].getSelectedItemPosition());
                e.putBoolean("voxel", voxelBox.isChecked()).putBoolean("sky", skyBox.isChecked());
                e.putInt("fpsCap", fpsValues[Math.max(0, fpsSpinner.getSelectedItemPosition())]).apply();
                writeFlags(false, null);
            }
        });
        restore.setOnClickListener(new View.OnClickListener() {
            public void onClick(View v) { writeFlags(true, null); }
        });
        return c;
    }

    // what SecretBlox wants in Roblox's flags: the profile's, then the choices (as on Windows)
    JSONObject wantedFlags() throws Exception {
        JSONObject w = new JSONObject();
        int prof = prefs.getInt("profile", 0);
        if (prof == 0) prof = recommendedProfile();
        if (prof >= 1 && prof <= 3)
            for (String[] f : PROFILE_FLAGS)
                if (f[prof] != null) w.put(f[0], f[prof]);
        int detail = prefs.getInt("detail", 0), tex = prefs.getInt("textures", 0), grass = prefs.getInt("grass", 0);
        int msaa = prefs.getInt("msaa", 0), lod = prefs.getInt("lod", 0);
        String[] detailV = {null, "3", "8", "14", "21"};
        if (detail > 0) w.put("DFIntDebugFRMQualityLevelOverride", detailV[detail]);
        if (tex > 0) {
            w.put("DFFlagTextureQualityOverrideEnabled", "True");
            w.put("DFIntTextureQualityOverride", String.valueOf(tex - 1));
        }
        String[] msaaV = {null, "1", "2", "4"};
        if (msaa > 0) w.put("FIntDebugForceMSAASamples", msaaV[msaa]);
        if (grass > 0) {   // 1: the game's own grass (the profile's grass flags are dropped)
            w.remove("FIntGrassMovementReducedMotionFactor");
            w.remove("FIntFRMMinGrassDistance");
            w.remove("FIntFRMMaxGrassDistance");
            if (grass >= 2) w.put("FIntGrassMovementReducedMotionFactor", "0");
            if (grass == 3) {
                w.put("FIntFRMMinGrassDistance", "0");
                w.put("FIntFRMMaxGrassDistance", "0");
            }
        }
        if (lod > 0) {
            String[][] lodV = {{}, {"100", "75", "100", "150"}, {"500", "250", "500", "750"}, {"1000", "1000", "1000", "1000"}};
            w.put("DFIntCSGLevelOfDetailSwitchingDistance", lodV[lod][0]);
            w.put("DFIntCSGLevelOfDetailSwitchingDistanceL12", lodV[lod][1]);
            w.put("DFIntCSGLevelOfDetailSwitchingDistanceL23", lodV[lod][2]);
            w.put("DFIntCSGLevelOfDetailSwitchingDistanceL34", lodV[lod][3]);
        }
        if (prefs.getBoolean("voxel", false)) w.put("DFFlagDebugPauseVoxelizer", "True");
        if (prefs.getBoolean("sky", false)) w.put("FFlagDebugSkyGray", "True");
        return w;
    }

    static String shellQuote(String s) { return "'" + s.replace("'", "'\\''") + "'"; }

    // runs a shell script as root (the phone asks the first time); null when there is no root or it was refused
    static String su(String script) {
        try {
            Process p = Runtime.getRuntime().exec("su");
            OutputStream o = p.getOutputStream();
            o.write((script + "\nexit\n").getBytes("UTF-8"));
            o.flush();
            o.close();
            InputStream in = p.getInputStream();
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] b = new byte[8192];
            int n;
            while ((n = in.read(b)) > 0 && out.size() < (4 << 20)) out.write(b, 0, n);
            return p.waitFor() == 0 ? out.toString("UTF-8") : null;
        } catch (Exception e) {
            return null;
        }
    }

    // restore: false writes SecretBlox's flags, true puts back the values it had changed. Every other flag stays.
    // closeRoblox: null = not asked yet; the FPS limit can only be changed with Roblox closed (it writes its settings
    // back when it closes), so if it is open the player is asked first.
    void writeFlags(final boolean restore, final Boolean closeRoblox) {
        optStatus.setText(T("Chiedo il root...", "Asking for root..."));
        new Thread(new Runnable() {
            public void run() {
                String msg;
                try {
                    String check = su("id; [ -d /data/data/" + RBX_PKG + " ] && echo ROBLOX_OK");
                    final boolean fpsChange = restore ? prefs.contains("fpsBackup")
                                                      : prefs.getInt("fpsCap", 0) > 0 || prefs.contains("fpsBackup");
                    if (check != null && check.contains("uid=0") && check.contains("ROBLOX_OK") && fpsChange
                        && closeRoblox == null && robloxRunning()) {
                        ui.post(new Runnable() {
                            public void run() { askCloseRoblox(restore); }
                        });
                        return;
                    }
                    if (check == null || !check.contains("uid=0")) {
                        msg = T("Niente root: il telefono non ce l'ha o hai rifiutato. Senza root Android non lascia cambiare Roblox.",
                                "No root: the phone does not have it, or it was refused. Without root Android does not let anyone change Roblox.");
                    } else if (!check.contains("ROBLOX_OK")) {
                        msg = T("Roblox non è installato su questo telefono.", "Roblox is not installed on this phone.");
                    } else {
                        String cur = su("cat " + shellQuote(RBX_FILE) + " 2>/dev/null");
                        JSONObject flags = new JSONObject(cur == null || cur.trim().isEmpty() ? "{}" : cur.trim());
                        JSONObject backup = new JSONObject(prefs.getString("flagBackup", "{}"));
                        ArrayList<String> ours = new ArrayList<String>();
                        for (String[] f : PROFILE_FLAGS) ours.add(f[0]);
                        Collections.addAll(ours, EXTRA_KEYS);
                        JSONObject want = restore ? new JSONObject() : wantedFlags();
                        for (String k : ours) {
                            if (!backup.has(k)) backup.put(k, flags.has(k) ? flags.get(k) : JSONObject.NULL);   // the original
                            if (want.has(k)) flags.put(k, want.get(k));
                            else if (backup.isNull(k)) flags.remove(k);
                            else flags.put(k, backup.get(k));
                        }
                        File tmp = new File(getFilesDir(), "ClientAppSettings.json");
                        FileOutputStream fo = new FileOutputStream(tmp);
                        fo.write(flags.toString(2).getBytes("UTF-8"));
                        fo.close();
                        String dir = shellQuote(RBX_DIR), file = shellQuote(RBX_FILE);
                        String done = su("U=$(stat -c %u /data/data/" + RBX_PKG + ")\n"
                                         + "mkdir -p " + dir + " && cat " + shellQuote(tmp.getPath()) + " > " + file
                                         + " && chown $U:$U " + dir + " " + file + " && chmod 771 " + dir + " && chmod 660 " + file
                                         + " && (restorecon -R /data/data/" + RBX_PKG + "/files 2>/dev/null; true) && echo WRITTEN");
                        tmp.delete();
                        if (done == null || !done.contains("WRITTEN")) {
                            msg = T("Non sono riuscito a scrivere le FastFlag di Roblox.", "Could not write Roblox's FastFlags.");
                        } else {
                            if (restore) prefs.edit().remove("flagBackup").apply();
                            else prefs.edit().putString("flagBackup", backup.toString()).apply();
                            msg = restore ? T("FastFlag originali ripristinate. Valgono dal prossimo avvio di Roblox (chiudilo dalle app recenti).",
                                              "Original FastFlags restored. They take effect the next time Roblox starts (close it from the recent apps).")
                                          : T("Fatto. Vale dal prossimo avvio di Roblox (chiudilo dalle app recenti).",
                                              "Done. It takes effect the next time Roblox starts (close it from the recent apps).");
                        }
                        if (fpsChange) {
                            if (Boolean.FALSE.equals(closeRoblox))
                                msg += "\n" + T("Limite FPS non cambiato: Roblox è aperto.", "FPS limit not changed: Roblox is open.");
                            else {
                                if (Boolean.TRUE.equals(closeRoblox)) su("am force-stop " + RBX_PKG + "; sleep 1; echo END");
                                msg += "\n" + writeFpsCap(restore ? 0 : prefs.getInt("fpsCap", 0));
                            }
                        }
                    }
                } catch (Exception e) {
                    msg = T("Non sono riuscito a scrivere le FastFlag di Roblox.", "Could not write Roblox's FastFlags.");
                }
                final String m = msg;
                ui.post(new Runnable() {
                    public void run() { optStatus.setText(m); }
                });
            }
        }).start();
    }

    // ---- the FPS limit (a test): Roblox's own setting, FramerateCap in its settings file (GlobalBasicSettings_N.xml,
    // the file Roblox's settings menu writes, also on the PC). The original value is kept and put back by "Restore".
    static final Pattern CAP = Pattern.compile("<int name=\"FramerateCap\">(-?\\d+)</int>");

    // Roblox's settings file with FramerateCap set to target (null: the element taken out)
    static String setCap(String x, String target) {
        Matcher m = CAP.matcher(x);
        if (m.find())
            return target == null ? x.replaceFirst("\\s*" + Pattern.quote(m.group(0)), "")
                                  : x.replace(m.group(0), "<int name=\"FramerateCap\">" + target + "</int>");
        if (target == null) return x;
        return x.replaceFirst("<Properties>",
                              Matcher.quoteReplacement("<Properties>\n\t\t\t<int name=\"FramerateCap\">" + target + "</int>"));
    }

    static boolean robloxRunning() {
        String r = su("pidof " + RBX_PKG + " 2>/dev/null; echo END");
        return r != null && r.replace("END", "").trim().matches("[0-9 ]+");
    }

    void askCloseRoblox(final boolean restore) {
        new AlertDialog.Builder(this)
            .setMessage(T("Roblox è aperto: per cambiare il limite FPS va chiuso, altrimenti quando si chiude rimette il suo. "
                          + "Chiudo Roblox adesso?",
                          "Roblox is open: to change the FPS limit it has to be closed, or it puts its own back when it closes. "
                          + "Close Roblox now?"))
            .setPositiveButton(T("Chiudi Roblox", "Close Roblox"), new DialogInterface.OnClickListener() {
                public void onClick(DialogInterface d, int w) { writeFlags(restore, Boolean.TRUE); }
            })
            .setNegativeButton(T("Non ora", "Not now"), new DialogInterface.OnClickListener() {
                public void onClick(DialogInterface d, int w) { writeFlags(restore, Boolean.FALSE); }
            })
            .setCancelable(false)
            .show();
    }

    // want: the limit to write, 0 = Roblox's original value back. Runs on a background thread (root); says what it did.
    String writeFpsCap(int want) {
        try {
            String found = su("find /data/data/" + RBX_PKG + "/files -maxdepth 3 -name 'GlobalBasicSettings_*.xml' 2>/dev/null | sort; echo END");
            String path = null;
            if (found != null)
                for (String l : found.split("\n"))
                    if (l.trim().endsWith(".xml")) path = l.trim();
            if (path == null)
                return T("Limite FPS: non trovo le impostazioni di Roblox. Apri Roblox una volta, chiudilo e riprova.",
                         "FPS limit: Roblox's settings file is not there yet. Open Roblox once, close it and try again.");
            String x = su("cat " + shellQuote(path));
            if (x == null || !x.contains("<Properties>"))
                return T("Non sono riuscito a scrivere il limite FPS.", "Could not write the FPS limit.");
            Matcher m = CAP.matcher(x);
            String cur = m.find() ? m.group(1) : null;
            String note = "";
            int written = prefs.getInt("fpsWritten", 0);
            if (written > 0 && cur != null && !cur.equals(String.valueOf(written)))   // Roblox put another one back
                note = String.format(Locale.ROOT, T(" (Roblox aveva rimesso %s: forse sul telefono non lo accetta.)",
                                                    " (Roblox had put %s back: the phone may not accept it.)"), cur);
            String backup = prefs.getString("fpsBackup", null);
            String target;   // null: the element goes away (it was not there)
            if (want > 0) {
                if (backup == null) backup = cur == null ? "none" : cur;
                target = String.valueOf(want);
            } else {
                if (backup == null) return T("Limite FPS: già quello di Roblox.", "FPS limit: already Roblox's own.");
                target = backup.equals("none") ? null : backup;
            }
            String y = setCap(x, target);
            File tmp = new File(getFilesDir(), "gbs.xml");
            FileOutputStream fo = new FileOutputStream(tmp);
            fo.write(y.getBytes("UTF-8"));
            fo.close();
            String q = shellQuote(path);
            String done = su("O=$(stat -c %u:%g " + q + ")\n"
                             + "cat " + shellQuote(tmp.getPath()) + " > " + q + " && chown $O " + q
                             + " && (restorecon " + q + " 2>/dev/null; true) && echo WRITTEN");
            tmp.delete();
            if (done == null || !done.contains("WRITTEN"))
                return T("Non sono riuscito a scrivere il limite FPS.", "Could not write the FPS limit.");
            if (want > 0) {
                prefs.edit().putString("fpsBackup", backup).putInt("fpsWritten", want).apply();
                return String.format(Locale.ROOT,
                    T("Limite FPS: %d. Apri Roblox per provarlo; per vedere gli FPS usa il contatore del telefono "
                      + "(Game Booster, Game Turbo o simili).",
                      "FPS limit: %d. Open Roblox to try it; to see the FPS use the phone's counter "
                      + "(Game Booster, Game Turbo or similar)."), want) + note;
            }
            prefs.edit().remove("fpsBackup").remove("fpsWritten").apply();
            return T("Limite FPS originale di Roblox ripristinato.", "Roblox's original FPS limit restored.") + note;
        } catch (Exception e) {
            return T("Non sono riuscito a scrivere il limite FPS.", "Could not write the FPS limit.");
        }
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
                bg.setColor(TILE_SEL);
                bg.setStroke(dp(2), galaxy || dark ? 0xFFB388FF : PURPLE);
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

    // ---- the update log ("What's new"): every version, newest first, in the language in use (Changelog.java, written
    // by i18n/make.py from i18n/changelog.txt). Opens from its button, and by itself once after an update.
    static final class FontSpan extends MetricAffectingSpan {
        final Typeface tf;
        FontSpan(Typeface tf) { this.tf = tf; }
        @Override public void updateDrawState(TextPaint p) { p.setTypeface(tf); }
        @Override public void updateMeasureState(TextPaint p) { p.setTypeface(tf); }
    }

    CharSequence changesText() {
        String[] lines = Changelog.TEXT[Math.max(1, Math.min(9, lang)) - 1].split("\n");
        SpannableStringBuilder b = new SpannableStringBuilder();
        boolean first = true;
        for (String l : lines) {
            if (l.isEmpty()) continue;
            boolean point = l.startsWith("\u2022 ");
            if (b.length() > 0) b.append('\n');
            if (!point && !first) {   // a little space before the next version
                int gs = b.length();
                b.append('\n');
                b.setSpan(new RelativeSizeSpan(0.6f), gs, b.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            }
            int start = b.length();
            b.append(point ? l.substring(2) : l);
            int end = b.length();
            if (point) {
                b.setSpan(new BulletSpan(dp(8), PURPLE), start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            } else {
                b.setSpan(new FontSpan(comicBold), start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                b.setSpan(new ForegroundColorSpan(0xFF6800D6), start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                b.setSpan(new RelativeSizeSpan(1.15f), start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                first = false;
            }
        }
        return b;
    }

    void showChanges() {
        prefs.edit().putInt("changesSeen", BUILD).apply();
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(20), dp(8), dp(20), 0);
        TextView head = text(String.format(Locale.ROOT, T("Tutte le versioni, dalla più nuova. Tu hai la %s.",
                                                          "Every version, newest first. You have %s."), VERSION), 14, true);
        box.addView(head);
        TextView body = text("", 14, false);
        body.setText(changesText());
        body.setLineSpacing(dp(3), 1f);
        body.setPadding(0, dp(10), 0, dp(10));
        box.addView(body);
        ScrollView sv = new ScrollView(this);
        sv.addView(box);
        TextView title = text("SecretBlox: " + T("cronologia degli aggiornamenti", "update log"), 18, true);
        title.setPadding(dp(20), dp(18), dp(20), dp(4));
        new AlertDialog.Builder(this)
            .setCustomTitle(title)
            .setView(sv)
            .setPositiveButton(T("Chiudi", "Close"), null)
            .show();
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
            bg.setColor(i % 2 == 0 ? ROW_A : ROW_B);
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
