// SPDX-License-Identifier: AGPL-3.0-only
package org.hell2k.app;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.res.ColorStateList;
import android.database.Cursor;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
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
import android.widget.ImageView;
import android.widget.Switch;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import static org.hell2k.app.PortalPalette.*;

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

    private ScrollView launcherView;
    private ScrollView settingsView;
    private boolean settingsOpen;
    private boolean busy;
    private TextView statusView;
    private TextView saveRecapView;
    private ProgressBar progressBar;
    private Button playButton;
    private Button pickButton;
    private Button syncButton;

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
        if (savedInstanceState != null && savedInstanceState.getBoolean("settings_open")) openSettings();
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

    private LinearLayout page(ScrollView scroll) {
        scroll.setFillViewport(true);
        scroll.setBackgroundColor(GRAPHITE);
        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        int inset = 20 + Math.max(0, (getResources().getConfiguration().screenWidthDp - 560) / 2);
        content.setPadding(dp(inset), dp(24), dp(inset), dp(24));
        scroll.addView(content);
        return content;
    }

    private TextView label(String text, int size, int color, boolean bold) {
        TextView view = new TextView(this);
        view.setText(text);
        view.setTextSize(TypedValue.COMPLEX_UNIT_SP, size);
        view.setTextColor(color);
        if (bold) view.setTypeface(Typeface.DEFAULT_BOLD);
        return view;
    }

    private GradientDrawable surface(int fill, int border) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(fill);
        shape.setCornerRadius(dp(6));
        shape.setStroke(dp(1), border);
        return shape;
    }

    private void add(LinearLayout parent, View child, int topDp) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        params.topMargin = dp(topDp);
        parent.addView(child, params);
    }

    private LinearLayout panel(int fill) {
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(dp(14), dp(14), dp(14), dp(14));
        panel.setBackground(surface(fill, LINE));
        return panel;
    }

    private void buildUi() {
        launcherView = new ScrollView(this);
        LinearLayout root = page(launcherView);

        LinearLayout header = new LinearLayout(this);
        header.setGravity(Gravity.CENTER_VERTICAL);
        ImageView logo = new ImageView(this);
        logo.setImageResource(R.mipmap.ic_launcher);
        logo.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        header.addView(logo, new LinearLayout.LayoutParams(dp(46), dp(46)));
        LinearLayout identity = new LinearLayout(this);
        identity.setOrientation(LinearLayout.VERTICAL);
        identity.setPadding(dp(12), 0, 0, 0);
        TextView wordmark = label("hell2k", 30, OLIVE, true);
        wordmark.setTypeface(Typeface.DEFAULT, Typeface.BOLD_ITALIC);
        identity.addView(wordmark);
        identity.addView(label("WTF: Work Time Fun", 14, MUTED, false));
        header.addView(identity);
        root.addView(header);
        View rule = new View(this);
        rule.setBackgroundColor(LINE);
        LinearLayout.LayoutParams ruleParams = new LinearLayout.LayoutParams(-1, dp(2));
        ruleParams.topMargin = dp(18);
        root.addView(rule, ruleParams);

        LinearLayout memory = panel(PANEL);
        memory.addView(label("Memory Card", 19, OLIVE, true));
        saveRecapView = label("", 14, INK, false);
        add(memory, saveRecapView, 8);
        syncButton = makeButton("Sync with another device", OLIVE, DARK_INK);
        syncButton.setOnClickListener(v -> startActivity(new Intent(this, MemoryCardActivity.class)));
        add(memory, syncButton, 12);
        add(root, memory, 20);

        LinearLayout terminal = panel(METAL);
        terminal.addView(label("Play Work Time Fun", 19, INK, true));
        pickButton = makeButton("Choose PSP ISO", PAPER, DARK_INK);
        pickButton.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        pickButton.setOnClickListener(v -> openIsoPicker());
        add(terminal, pickButton, 12);
        playButton = makeButton("Play", DISPLAY, PHOSPHOR);
        playButton.setMinimumHeight(dp(54));
        playButton.setOnClickListener(v -> startGame());
        add(terminal, playButton, 10);
        progressBar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progressBar.setProgressTintList(ColorStateList.valueOf(OLIVE));
        progressBar.setMax(100);
        progressBar.setVisibility(View.GONE);
        add(terminal, progressBar, 8);
        statusView = label("", 13, MUTED, false);
        add(terminal, statusView, 8);
        add(root, terminal, 22);

        LinearLayout footer = new LinearLayout(this);
        footer.setGravity(Gravity.CENTER_VERTICAL);
        Button github = makeButton("GitHub", PANEL, INK);
        github.setOnClickListener(v -> {
            try {
                startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse("https://github.com/VFansss/hell2k")));
            } catch (ActivityNotFoundException e) {
                Toast.makeText(this, "No app can open the GitHub link.", Toast.LENGTH_SHORT).show();
            }
        });
        LinearLayout.LayoutParams githubLayout = new LinearLayout.LayoutParams(0, -2, 1);
        githubLayout.setMarginEnd(dp(8));
        footer.addView(github, githubLayout);
        Button settings = makeButton("Settings", PANEL, INK);
        settings.setOnClickListener(v -> openSettings());
        footer.addView(settings, new LinearLayout.LayoutParams(0, -2, 1));
        add(root, footer, 18);
        TextView version = label("hell2k " + BuildConfig.VERSION_NAME, 13, MUTED, false);
        version.setGravity(Gravity.CENTER);
        add(root, version, 10);
        setContentView(launcherView);
    }

    private void openSettings() {
        if (settingsView == null) {
            settingsView = new ScrollView(this);
            LinearLayout content = page(settingsView);
            LinearLayout header = new LinearLayout(this);
            header.setGravity(Gravity.CENTER_VERTICAL);
            Button back = makeButton("\u2190", PANEL, INK);
            back.setContentDescription("Back to launcher");
            back.setOnClickListener(v -> closeSettings());
            header.addView(back, new LinearLayout.LayoutParams(dp(48), dp(48)));
            TextView title = label("Settings", 28, OLIVE, true);
            title.setAccessibilityHeading(true);
            LinearLayout.LayoutParams titleLayout = new LinearLayout.LayoutParams(0, -2, 1);
            titleLayout.setMarginStart(dp(14));
            header.addView(title, titleLayout);
            content.addView(header);
            SharedPreferences prefs = getSharedPreferences(PREFS_NAME, MODE_PRIVATE);
            add(content, label("Play", 18, OLIVE, true), 18);
            add(content, makeToggle("Skip intro logos", "Go straight to the title screen.", PREF_SKIP_INTRO, false, prefs), 4);
            add(content, makeToggle("HD resolution", "Render at 960 x 544.", PREF_HD_SCALE, false, prefs), 0);
            add(content, label("Runtime", 18, OLIVE, true), 22);
            add(content, makeToggle("Show FPS", "Display the frame rate during play.", PREF_SHOW_FPS, false, prefs), 4);
            add(content, makeToggle("PSP-V-JIT", "Dynamic recompilation on ARM64.", PREF_ENABLE_JIT, true, prefs), 0);
            add(content, makeToggle("Debug mode", "Unlocks jobs, tools, and trinkets in an isolated save.", PREF_DEBUG_MODE, false, prefs), 0);
        }
        settingsOpen = true;
        setContentView(settingsView);
    }

    private void closeSettings() {
        settingsOpen = false;
        setContentView(launcherView);
        if (!busy) refreshState(false);
    }

    @Override
    public void onBackPressed() {
        if (settingsOpen) closeSettings();
        else super.onBackPressed();
    }

    @Override
    protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        state.putBoolean("settings_open", settingsOpen);
    }

    private View makeToggle(String name, String detail, String key, boolean defVal, SharedPreferences prefs) {
        LinearLayout item = new LinearLayout(this);
        item.setOrientation(LinearLayout.VERTICAL);
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setMinimumHeight(dp(64));
        row.setPadding(0, dp(8), 0, dp(8));
        row.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);

        LinearLayout copy = new LinearLayout(this);
        copy.setOrientation(LinearLayout.VERTICAL);
        copy.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
        copy.addView(label(name, 15, INK, true));
        add(copy, label(detail, 13, MUTED, false), 2);
        LinearLayout.LayoutParams copyLayout = new LinearLayout.LayoutParams(0, -2, 1);
        copyLayout.setMarginEnd(dp(12));
        row.addView(copy, copyLayout);

        Switch toggle = new Switch(this);
        toggle.setShowText(false);
        toggle.setContentDescription(name + ". " + detail);
        toggle.setSwitchMinWidth(dp(40));
        toggle.setSplitTrack(false);
        toggle.setThumbDrawable(switchDrawable(16, 16, MUTED, PAPER));
        toggle.setTrackDrawable(switchDrawable(40, 22, LINE, MOSS));
        toggle.setGravity(Gravity.CENTER_VERTICAL);
        StateListDrawable focus = new StateListDrawable();
        focus.addState(new int[]{android.R.attr.state_focused}, surface(GRAPHITE, PHOSPHOR));
        focus.addState(new int[]{}, new GradientDrawable());
        toggle.setBackground(focus);
        toggle.setChecked(prefs.getBoolean(key, defVal));
        toggle.setOnCheckedChangeListener((view, checked) -> prefs.edit().putBoolean(key, checked).apply());
        row.addView(toggle, new LinearLayout.LayoutParams(dp(48), dp(48)));
        row.setOnClickListener(v -> toggle.performClick());
        row.setFocusable(false);
        item.addView(row);

        View divider = new View(this);
        divider.setBackgroundColor(LINE);
        item.addView(divider, new LinearLayout.LayoutParams(-1, dp(1)));
        return item;
    }

    private StateListDrawable switchDrawable(int width, int height, int off, int on) {
        GradientDrawable checked = new GradientDrawable();
        checked.setColor(on);
        checked.setCornerRadius(dp(height) / 2f);
        checked.setSize(dp(width), dp(height));
        GradientDrawable unchecked = new GradientDrawable();
        unchecked.setColor(off);
        unchecked.setCornerRadius(dp(height) / 2f);
        unchecked.setSize(dp(width), dp(height));

        StateListDrawable states = new StateListDrawable();
        states.addState(new int[]{android.R.attr.state_checked}, checked);
        states.addState(new int[]{}, unchecked);
        return states;
    }

    private Button makeButton(String text, int fill, int ink) {
        Button button = new Button(this);
        button.setText(text);
        button.setTextColor(new ColorStateList(
                new int[][] {{-android.R.attr.state_enabled}, {}}, new int[] {MUTED, ink}));
        button.setAllCaps(false);
        button.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        button.setTypeface(Typeface.DEFAULT_BOLD);
        button.setMinimumHeight(dp(48));
        button.setPadding(dp(12), dp(8), dp(12), dp(8));
        StateListDrawable background = new StateListDrawable();
        background.addState(new int[]{-android.R.attr.state_enabled}, surface(METAL, LINE));
        background.addState(new int[]{android.R.attr.state_focused}, surface(fill, PHOSPHOR));
        background.addState(new int[]{android.R.attr.state_pressed}, surface(fill, OLIVE));
        background.addState(new int[]{}, surface(fill, LINE));
        button.setBackground(background);
        return button;
    }

    private void refreshState(boolean backFromGame) {
        boolean debug = getSharedPreferences(PREFS_NAME, MODE_PRIVATE).getBoolean(PREF_DEBUG_MODE, false);
        syncButton.setEnabled(!debug);
        syncButton.setText(debug ? "Sync unavailable in debug mode" : "Sync with another device");
        if (busy) return;
        boolean ready = GameFiles.isReady(this);
        playButton.setEnabled(ready);
        String name = ready ? GameFiles.sourceName(this) : null;
        pickButton.setText(ready
                ? (name != null ? name : "Work Time Fun") + "\nTap to change ISO"
                : "Choose PSP ISO\nImport your copy to play");
        statusView.setText(ready
                ? (backFromGame ? "Game closed. Tap Play to resume." : "Touch controls or gamepad")
                : "Choose your ISO to enable Play.");
        statusView.setTextColor(ready ? MUTED : AMBER);

        SaveSummary recap = SaveSummary.load(GameFiles.ms0Dir(this, debug));
        String warning = debug ? "Debug save (isolated, never synced)\n" : "";
        saveRecapView.setTextColor(debug ? AMBER : MUTED);
        saveRecapView.setText(warning + (recap == null ? "No save on this phone yet."
                : String.format(Locale.US, "%s  \u2022  %s\nJobs %d/%d  \u2022  Tools %d/%d  \u2022  Trinkets %d/%d\n%s",
                        recap.playerName.isEmpty() ? "Local save" : recap.playerName,
                        SaveSummary.formatMoney(recap.money), recap.jobsUnlocked, recap.jobsTotal,
                        recap.toolsUnlocked, recap.toolsTotal, recap.trinketsOwned, recap.trinketsTotal,
                        recap.updatedAt)));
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
        statusView.setTextColor(AMBER);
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
        statusView.setTextColor(AMBER);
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
        this.busy = busy;
        playButton.setEnabled(!busy && GameFiles.isReady(this));
        pickButton.setEnabled(!busy);
        progressBar.setVisibility(busy ? View.VISIBLE : View.GONE);
    }

    private void setError(String msg) {
        statusView.setTextColor(ERROR);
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
