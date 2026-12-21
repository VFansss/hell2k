// SPDX-License-Identifier: AGPL-3.0-only
package org.hell2k.app;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.SharedPreferences;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.OpenableColumns;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * BYO-ISO Android launcher for hell2k (modeled after smashset-forever).
 * Asks the user to pick their legal Work Time Fun (ULUS-10172) .iso via the system document picker
 * (no storage permission required), extracts it into app-private storage, and launches GameActivity.
 */
public class LauncherActivity extends Activity {
    public static final String ACTION_GAME_EXITED = "org.hell2k.app.action.GAME_EXITED";
    public static final String PREFS_NAME = "hell2k_prefs";
    public static final String PREF_SKIP_INTRO = "skip_intro";
    public static final String PREF_SHOW_FPS = "show_fps";
    public static final String PREF_HD_SCALE = "hd_scale";
    public static final String PREF_ENABLE_JIT = "enable_jit";
    public static final String PREF_DEBUG_MODE = "debug_mode";
    private static final int REQUEST_PICK_ISO = 1001;

    private final ExecutorService io = Executors.newSingleThreadExecutor();
    private final Handler main = new Handler(Looper.getMainLooper());

    private TextView statusView;
    private TextView readyFileView;
    private TextView saveRecapView;
    private ProgressBar progressBar;
    private Button playButton;
    private Button pickButton;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        boolean backFromGame = ACTION_GAME_EXITED.equals(getIntent() != null ? getIntent().getAction() : null);
        if (savedInstanceState == null && !backFromGame && GameFiles.isReady(this)) {
            startGame();
            return;
        }

        buildUi();
        refreshState(backFromGame);
        if (!GameFiles.isReady(this) && GameFiles.hasBundledDisc(this)) {
            unpackBundledDisc();
        }
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        boolean backFromGame = ACTION_GAME_EXITED.equals(intent != null ? intent.getAction() : null);
        refreshState(backFromGame);
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (playButton != null) refreshState(false);
    }

    @Override
    protected void onDestroy() {
        io.shutdownNow();
        super.onDestroy();
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    private void buildUi() {
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setBackgroundColor(Color.rgb(15, 17, 24));

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER_HORIZONTAL);
        int screenWidthDp = getResources().getConfiguration().screenWidthDp;
        int extraPad = Math.max(0, (screenWidthDp - 560) / 2);
        root.setPadding(dp(20 + extraPad), dp(32), dp(20 + extraPad), dp(32));

        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(dp(22), dp(24), dp(22), dp(24));
        GradientDrawable cardBg = new GradientDrawable();
        cardBg.setColor(Color.rgb(24, 28, 40));
        cardBg.setCornerRadius(dp(16));
        cardBg.setStroke(dp(1), Color.rgb(52, 60, 84));
        card.setBackground(cardBg);

        LinearLayout.LayoutParams cardLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT
        );
        cardLp.gravity = Gravity.CENTER_HORIZONTAL;

        TextView title = new TextView(this);
        title.setText("hell2k v" + BuildConfig.VERSION_NAME + " \u2014 Work Time Fun");
        title.setTextColor(Color.WHITE);
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 24);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        card.addView(title);

        TextView subtitle = new TextView(this);
        subtitle.setText("Select your legal PSP UMD .iso (USA ULUS-10172) to import and play.");
        subtitle.setTextColor(Color.rgb(180, 188, 210));
        subtitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        subtitle.setPadding(0, dp(6), 0, dp(18));
        card.addView(subtitle);

        readyFileView = new TextView(this);
        readyFileView.setTextColor(Color.rgb(130, 230, 165));
        readyFileView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        readyFileView.setPadding(0, 0, 0, dp(8));
        card.addView(readyFileView);

        saveRecapView = new TextView(this);
        saveRecapView.setTextColor(Color.rgb(215, 224, 245));
        saveRecapView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        saveRecapView.setPadding(dp(12), dp(10), dp(12), dp(10));
        GradientDrawable recapBg = new GradientDrawable();
        recapBg.setColor(Color.rgb(18, 22, 34));
        recapBg.setCornerRadius(dp(10));
        recapBg.setStroke(dp(1), Color.rgb(46, 56, 82));
        saveRecapView.setBackground(recapBg);
        LinearLayout.LayoutParams recapLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        recapLp.bottomMargin = dp(12);
        saveRecapView.setVisibility(View.GONE);
        card.addView(saveRecapView, recapLp);

        playButton = makeButton("PLAY", Color.rgb(46, 160, 90), Color.WHITE);
        playButton.setOnClickListener(v -> startGame());
        LinearLayout.LayoutParams playLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(52));
        playLp.bottomMargin = dp(12);
        card.addView(playButton, playLp);

        pickButton = makeButton("Select PSP .ISO", Color.rgb(55, 98, 215), Color.WHITE);
        pickButton.setOnClickListener(v -> openIsoPicker());
        LinearLayout.LayoutParams pickLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(48));
        pickLp.bottomMargin = dp(10);
        card.addView(pickButton, pickLp);

        Button syncButton = makeButton("Memory Card Sync (E2EE)", Color.rgb(9, 125, 138), Color.WHITE);
        syncButton.setOnClickListener(v -> startActivity(new Intent(this, MemoryCardActivity.class)));
        LinearLayout.LayoutParams syncLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(46));
        syncLp.bottomMargin = dp(14);
        card.addView(syncButton, syncLp);

        progressBar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progressBar.setMax(100);
        progressBar.setVisibility(View.GONE);
        LinearLayout.LayoutParams pbLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(10));
        pbLp.bottomMargin = dp(10);
        card.addView(progressBar, pbLp);

        statusView = new TextView(this);
        statusView.setTextColor(Color.rgb(190, 200, 220));
        statusView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        card.addView(statusView);

        // Improvements & Debug toggles (cleanly separated from game code via CLI flags).
        SharedPreferences prefs = getSharedPreferences(PREFS_NAME, MODE_PRIVATE);
        TextView optsHeader = new TextView(this);
        optsHeader.setText("Improvements & Debug");
        optsHeader.setTextColor(Color.rgb(150, 175, 220));
        optsHeader.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        optsHeader.setTypeface(Typeface.DEFAULT_BOLD);
        optsHeader.setPadding(0, dp(16), 0, dp(6));
        card.addView(optsHeader);

        card.addView(makeToggle("Skip intro logos (D3 / Sony)", PREF_SKIP_INTRO, false, prefs));
        card.addView(makeToggle("Show FPS counter", PREF_SHOW_FPS, false, prefs));
        card.addView(makeToggle("2x HD resolution (960x544)", PREF_HD_SCALE, false, prefs));
        card.addView(makeToggle("Dynamic ARM64 JIT (faster non-AOT)", PREF_ENABLE_JIT, true, prefs));
        card.addView(makeToggle("Debug mode (isolated save, unlocks all)", PREF_DEBUG_MODE, false, prefs));

        TextView footer = new TextView(this);
        footer.setText("hell2k v" + BuildConfig.VERSION_NAME + "  \u2022  In-game: hold MENU (top-right) to return here, tap LITE/FULL (top-left) for touch layout.");
        footer.setTextColor(Color.rgb(125, 134, 160));
        footer.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        footer.setPadding(0, dp(16), 0, 0);
        card.addView(footer);

        root.addView(card, cardLp);
        scroll.addView(root);
        setContentView(scroll);
    }

    private CheckBox makeToggle(String label, String key, boolean defVal, SharedPreferences prefs) {
        CheckBox cb = new CheckBox(this);
        cb.setText(label);
        cb.setTextColor(Color.rgb(225, 232, 248));
        cb.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        cb.setChecked(prefs.getBoolean(key, defVal));
        cb.setOnCheckedChangeListener((buttonView, isChecked) -> {
            prefs.edit().putBoolean(key, isChecked).apply();
            if (PREF_DEBUG_MODE.equals(key)) {
                refreshState(false);
            }
        });
        return cb;
    }

    private Button makeButton(String text, int bgColor, int fgColor) {
        Button b = new Button(this);
        b.setText(text);
        b.setTextColor(fgColor);
        b.setAllCaps(false);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(bgColor);
        bg.setCornerRadius(dp(10));
        b.setBackground(bg);
        return b;
    }

    private void refreshState(boolean backFromGame) {
        boolean ready = GameFiles.isReady(this);
        playButton.setVisibility(ready ? View.VISIBLE : View.GONE);
        readyFileView.setVisibility(ready ? View.VISIBLE : View.GONE);
        if (ready) {
            String name = GameFiles.sourceName(this);
            readyFileView.setText("Ready: " + (name != null ? name : "Work Time Fun (imported)"));
            SharedPreferences prefs = getSharedPreferences(PREFS_NAME, MODE_PRIVATE);
            boolean debugMode = prefs.getBoolean(PREF_DEBUG_MODE, false);
            SaveSummary recap = SaveSummary.load(GameFiles.ms0Dir(this, debugMode));
            if (recap != null) {
                String prefix = debugMode ? "[DEBUG SAVE \u2014 isolated, never synced]\n" : "";
                saveRecapView.setText(prefix + String.format(Locale.US,
                        "Player: %s   \u2022   %s\nJobs: %d/%d   \u2022   Tools: %d/%d   \u2022   Trinkets: %d/%d",
                        recap.playerName.isEmpty() ? "Wtf Jr." : recap.playerName,
                        SaveSummary.formatMoney(recap.money),
                        recap.jobsUnlocked, recap.jobsTotal,
                        recap.toolsUnlocked, recap.toolsTotal,
                        recap.trinketsOwned, recap.trinketsTotal));
                saveRecapView.setTextColor(debugMode ? Color.rgb(255, 215, 130) : Color.rgb(215, 224, 245));
                saveRecapView.setVisibility(View.VISIBLE);
            } else if (debugMode) {
                saveRecapView.setText("[DEBUG SAVE \u2014 isolated, never synced]\nNo debug save yet (main save is untouched).");
                saveRecapView.setTextColor(Color.rgb(255, 215, 130));
                saveRecapView.setVisibility(View.VISIBLE);
            } else {
                saveRecapView.setVisibility(View.GONE);
            }
            pickButton.setText("Change .ISO");
            statusView.setText(backFromGame ? "Game closed. Tap PLAY to resume or select another ISO." : "");
            statusView.setTextColor(Color.rgb(180, 192, 215));
        } else {
            pickButton.setText("Select PSP .ISO");
            statusView.setText("No ISO imported yet. Tap 'Select PSP .ISO' to choose your disc image.");
            statusView.setTextColor(Color.rgb(190, 200, 220));
        }
    }

    private void openIsoPicker() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        try {
            startActivityForResult(intent, REQUEST_PICK_ISO);
        } catch (ActivityNotFoundException e) {
            setError("No system file picker available on this device.");
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_PICK_ISO || resultCode != RESULT_OK || data == null || data.getData() == null) {
            return;
        }
        importIso(data.getData());
    }

    private void unpackBundledDisc() {
        setBusy(true);
        progressBar.setProgress(0);
        statusView.setTextColor(Color.rgb(170, 210, 255));
        statusView.setText("Preparing bundled game data...");

        io.execute(() -> {
            try {
                GameFiles.importBundledDisc(getApplicationContext(), (done, total, bytesDone, totalBytes, current) -> {
                    int pct = total > 0 ? (done * 100) / total : 0;
                    String msg = String.format(Locale.US, "Unpacking %d/%d (%d%%) \u2014 %s", done, total, pct, current);
                    main.post(() -> {
                        progressBar.setProgress(pct);
                        statusView.setText(msg);
                    });
                });
                main.post(() -> {
                    setBusy(false);
                    refreshState(false);
                    startGame();
                });
            } catch (Exception e) {
                final String err = e.getMessage() != null ? e.getMessage() : e.getClass().getSimpleName();
                main.post(() -> {
                    setBusy(false);
                    setError("Bundled unpack failed: " + err);
                });
            }
        });
    }

    private void importIso(Uri uri) {
        setBusy(true);
        progressBar.setProgress(0);
        statusView.setTextColor(Color.rgb(170, 210, 255));
        statusView.setText("Opening ISO...");

        final String name = queryDisplayName(uri);
        io.execute(() -> {
            try {
                GameFiles.importIso(getApplicationContext(), uri, name, (done, total, bytesDone, totalBytes, current) -> {
                    int pct = totalBytes > 0 ? (int) ((bytesDone * 100L) / totalBytes) : 0;
                    String msg = String.format(Locale.US, "Extracting %d/%d (%d%%) \u2014 %s", done, total, pct, current);
                    main.post(() -> {
                        progressBar.setProgress(pct);
                        statusView.setText(msg);
                    });
                });
                main.post(() -> {
                    setBusy(false);
                    refreshState(false);
                    startGame();
                });
            } catch (Exception e) {
                final String err = e.getMessage() != null ? e.getMessage() : e.getClass().getSimpleName();
                main.post(() -> {
                    setBusy(false);
                    setError("Import failed: " + err);
                });
            }
        });
    }

    private void setBusy(boolean busy) {
        playButton.setEnabled(!busy);
        pickButton.setEnabled(!busy);
        progressBar.setVisibility(busy ? View.VISIBLE : View.GONE);
    }

    private void setError(String msg) {
        statusView.setTextColor(Color.rgb(255, 130, 130));
        statusView.setText(msg);
    }

    private String queryDisplayName(Uri uri) {
        try (Cursor c = getContentResolver().query(uri, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (c != null && c.moveToFirst()) {
                return c.getString(0);
            }
        } catch (Exception ignored) {
        }
        return uri.getLastPathSegment();
    }

    private void startGame() {
        Intent intent = new Intent(this, GameActivity.class);
        startActivity(intent);
        finish();
    }
}
