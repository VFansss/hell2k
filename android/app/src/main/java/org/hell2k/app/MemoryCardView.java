// SPDX-License-Identifier: MIT
// Streamlined cross-platform Memory Card Sync UI View for Android (Phone portrait/landscape & Retroid Pocket).
// Reusable in both MemoryCardActivity (from Launcher) and directly overlaid inside GameActivity (in-game, zero EGL crash).
package org.hell2k.app;

import android.app.AlertDialog;
import android.content.Context;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.os.Handler;
import android.os.Looper;
import android.text.Editable;
import android.text.InputFilter;
import android.text.InputType;
import android.text.TextWatcher;
import android.util.DisplayMetrics;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.util.List;
import java.util.Locale;

public final class MemoryCardView extends FrameLayout implements MemoryCardEngine.Callback {
    private static final String CODE_ALPHABET = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

    private enum Stage {
        HOME,
        DEVICES,
        PAIR,
        VERIFY,
        WAITING_PAIRED,
        CONNECTED,
    }

    private final Handler main = new Handler(Looper.getMainLooper());
    private final Runnable onCloseRequested;
    private final MemoryCardEngine engine;

    private Stage stage = Stage.HOME;
    private boolean isLandscape = false;
    private boolean serverOnline = false;
    private boolean checkingHealth = false;
    private int healthLatencyMs = 0;

    private String statusText = "Checking sync service...";
    private boolean statusOk = false;
    private String errorText = "";

    private String generatedCode = "";
    private String peerDevice = "";
    private String sasCode = "";
    private SaveSummary localSummary;
    private SaveSummary remoteSummary;
    private boolean remoteMetaReceived = false;
    private boolean transferBusy = false;
    private boolean saveModified = false;

    private final char[] codeSlots = new char[]{' ', ' ', ' ', ' ', ' ', ' '};
    private boolean syncingTextFields = false;

    // Persistent top chrome views
    private TextView healthPill;
    private Button retryHealthBtn;
    private LinearLayout errorBox;
    private TextView errorBoxText;
    private TextView statusBar;
    private LinearLayout stageContainer;

    // Dynamic pair views refreshed without losing focus
    private TextView generatedCodeText;
    private final Button[] slotButtons = new Button[6];
    private EditText codeEditText;
    private Button applyCodeBtn;

    public MemoryCardView(Context context, File ms0Dir, Runnable onCloseRequested) {
        super(context);
        this.onCloseRequested = onCloseRequested;
        this.engine = new MemoryCardEngine(context, ms0Dir, this);

        DisplayMetrics dm = getResources().getDisplayMetrics();
        this.isLandscape = dm.widthPixels >= dm.heightPixels;

        setBackgroundColor(Color.rgb(10, 14, 22));
        setClickable(true);
        setFocusable(true);
        setDescendantFocusability(FOCUS_AFTER_DESCENDANTS);

        buildScaffold();
        refreshLocal();
        renderStage();
        runHealthCheck();
    }

    public void shutdown() {
        engine.shutdown();
    }

    public boolean wasSaveModified() {
        return saveModified;
    }

    public boolean handleBackPress() {
        if (stage == Stage.CONNECTED || stage == Stage.WAITING_PAIRED) {
            engine.disconnect();
            stage = Stage.DEVICES;
            renderStage();
            return true;
        }
        if (stage == Stage.VERIFY) {
            engine.rejectPairing();
            stage = Stage.DEVICES;
            renderStage();
            return true;
        }
        if (stage == Stage.PAIR) {
            engine.disconnect();
            stage = Stage.DEVICES;
            renderStage();
            return true;
        }
        if (stage == Stage.DEVICES) {
            stage = Stage.HOME;
            renderStage();
            return true;
        }
        if (onCloseRequested != null) onCloseRequested.run();
        return true;
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        if (w > 0 && h > 0) {
            boolean nextLand = w >= h;
            if (nextLand != isLandscape) {
                isLandscape = nextLand;
                main.post(this::renderStage);
            }
        }
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    private StateListDrawable focusableBg(int fillColor, int borderColor, int radiusDp) {
        GradientDrawable normal = new GradientDrawable();
        normal.setColor(fillColor);
        normal.setCornerRadius(dp(radiusDp));
        normal.setStroke(dp(1), borderColor);

        GradientDrawable focused = new GradientDrawable();
        focused.setColor(lighten(fillColor, 18));
        focused.setCornerRadius(dp(radiusDp));
        focused.setStroke(dp(3), Color.rgb(34, 184, 199));

        GradientDrawable disabled = new GradientDrawable();
        disabled.setColor(Color.rgb(30, 36, 52));
        disabled.setCornerRadius(dp(radiusDp));
        disabled.setStroke(dp(1), Color.rgb(48, 56, 78));

        StateListDrawable sld = new StateListDrawable();
        sld.addState(new int[]{-android.R.attr.state_enabled}, disabled);
        sld.addState(new int[]{android.R.attr.state_focused}, focused);
        sld.addState(new int[]{android.R.attr.state_pressed}, focused);
        sld.addState(new int[]{}, normal);
        return sld;
    }

    private static int lighten(int color, int delta) {
        int r = Math.min(255, Color.red(color) + delta);
        int g = Math.min(255, Color.green(color) + delta);
        int b = Math.min(255, Color.blue(color) + delta);
        return Color.rgb(r, g, b);
    }

    private GradientDrawable cardBg(int fill, int stroke, int strokeDp) {
        GradientDrawable g = new GradientDrawable();
        g.setColor(fill);
        g.setCornerRadius(dp(12));
        g.setStroke(dp(strokeDp), stroke);
        return g;
    }

    private Button makeBtn(String text, int bgColor, int fgColor) {
        Button b = new Button(getContext());
        b.setText(text);
        b.setTextColor(fgColor);
        b.setAllCaps(false);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setFocusable(true);
        b.setFocusableInTouchMode(false);
        b.setBackground(focusableBg(bgColor, lighten(bgColor, 26), 10));
        b.setPadding(dp(14), dp(8), dp(14), dp(8));
        b.setMinimumHeight(dp(42));
        return b;
    }

    private void buildScaffold() {
        LinearLayout outer = new LinearLayout(getContext());
        outer.setOrientation(LinearLayout.VERTICAL);
        outer.setLayoutParams(new LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        // ---- Top bar (Title + Live Health + Close) ----
        LinearLayout header = new LinearLayout(getContext());
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setBackgroundColor(Color.rgb(16, 22, 36));
        header.setPadding(dp(14), dp(10), dp(14), dp(10));

        TextView title = new TextView(getContext());
        title.setText("Memory Card Sync");
        title.setTextColor(Color.WHITE);
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 18);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        header.addView(title, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        healthPill = new TextView(getContext());
        healthPill.setText("Checking...");
        healthPill.setTextColor(Color.rgb(240, 180, 76));
        healthPill.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        healthPill.setTypeface(Typeface.DEFAULT_BOLD);
        healthPill.setPadding(dp(10), dp(4), dp(10), dp(4));
        healthPill.setBackground(cardBg(Color.rgb(22, 30, 48), Color.rgb(240, 180, 76), 1));
        LinearLayout.LayoutParams hpLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        hpLp.rightMargin = dp(8);
        header.addView(healthPill, hpLp);

        retryHealthBtn = makeBtn("Retry", Color.rgb(42, 54, 82), Color.WHITE);
        retryHealthBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        retryHealthBtn.setMinimumHeight(dp(32));
        retryHealthBtn.setPadding(dp(10), dp(4), dp(10), dp(4));
        retryHealthBtn.setVisibility(GONE);
        retryHealthBtn.setOnClickListener(v -> runHealthCheck());
        LinearLayout.LayoutParams rhLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, dp(34));
        rhLp.rightMargin = dp(8);
        header.addView(retryHealthBtn, rhLp);

        Button closeBtn = makeBtn("Close", Color.rgb(52, 62, 86), Color.WHITE);
        closeBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        closeBtn.setMinimumHeight(dp(34));
        closeBtn.setPadding(dp(12), dp(4), dp(12), dp(4));
        closeBtn.setOnClickListener(v -> {
            if (onCloseRequested != null) onCloseRequested.run();
        });
        header.addView(closeBtn, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, dp(34)));

        outer.addView(header);

        // Thin cyan accent divider
        View divider = new View(getContext());
        divider.setBackgroundColor(Color.rgb(34, 184, 199));
        outer.addView(divider, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(1)));

        // ---- Scrollable body ----
        ScrollView scroll = new ScrollView(getContext());
        scroll.setFillViewport(true);
        LinearLayout body = new LinearLayout(getContext());
        body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(dp(14), dp(12), dp(14), dp(18));

        // Dedicated Red-Bordered Error Box
        errorBox = new LinearLayout(getContext());
        errorBox.setOrientation(LinearLayout.HORIZONTAL);
        errorBox.setGravity(Gravity.CENTER_VERTICAL);
        errorBox.setPadding(dp(12), dp(10), dp(12), dp(10));
        errorBox.setBackground(cardBg(Color.rgb(58, 18, 24), Color.rgb(255, 92, 92), 2));
        errorBox.setVisibility(GONE);
        errorBoxText = new TextView(getContext());
        errorBoxText.setTextColor(Color.rgb(255, 165, 165));
        errorBoxText.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        errorBoxText.setTypeface(Typeface.DEFAULT_BOLD);
        errorBox.addView(errorBoxText, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        Button dismissErr = makeBtn("OK", Color.rgb(92, 28, 36), Color.WHITE);
        dismissErr.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        dismissErr.setMinimumHeight(dp(28));
        dismissErr.setPadding(dp(10), dp(2), dp(10), dp(2));
        dismissErr.setOnClickListener(v -> clearError());
        errorBox.addView(dismissErr, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, dp(30)));
        LinearLayout.LayoutParams ebLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        ebLp.bottomMargin = dp(10);
        body.addView(errorBox, ebLp);

        // Status strip
        statusBar = new TextView(getContext());
        statusBar.setTextColor(Color.rgb(190, 204, 232));
        statusBar.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        statusBar.setPadding(dp(10), dp(6), dp(10), dp(6));
        statusBar.setBackground(cardBg(Color.rgb(18, 24, 38), Color.rgb(46, 58, 86), 1));
        LinearLayout.LayoutParams sbLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        sbLp.bottomMargin = dp(12);
        body.addView(statusBar, sbLp);

        stageContainer = new LinearLayout(getContext());
        stageContainer.setOrientation(LinearLayout.VERTICAL);
        body.addView(stageContainer, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        scroll.addView(body);
        outer.addView(scroll, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        addView(outer);
    }

    private void refreshLocal() {
        localSummary = engine.readLocalSummary();
    }

    private void showError(String msg) {
        errorText = (msg == null || msg.trim().isEmpty()) ? "Unknown error" : msg.trim();
        errorBoxText.setText("Error: " + errorText);
        errorBox.setVisibility(VISIBLE);
        Toast.makeText(getContext(), "Error \u2014 check the error box", Toast.LENGTH_SHORT).show();
    }

    private void clearError() {
        errorText = "";
        errorBox.setVisibility(GONE);
    }

    private void updateStatusUi() {
        statusBar.setText(statusText);
        statusBar.setTextColor(statusOk ? Color.rgb(110, 224, 156) : Color.rgb(195, 208, 234));
    }

    private void runHealthCheck() {
        checkingHealth = true;
        healthPill.setText("Checking...");
        healthPill.setTextColor(Color.rgb(240, 180, 76));
        healthPill.setBackground(cardBg(Color.rgb(22, 30, 48), Color.rgb(240, 180, 76), 1));
        retryHealthBtn.setVisibility(GONE);

        engine.checkHealth(res -> main.post(() -> {
            checkingHealth = false;
            serverOnline = res.online;
            healthLatencyMs = res.latencyMs;
            if (res.online) {
                healthPill.setText("Online \u00B7 " + res.latencyMs + "ms");
                healthPill.setTextColor(Color.rgb(76, 194, 127));
                healthPill.setBackground(cardBg(Color.rgb(18, 42, 32), Color.rgb(76, 194, 127), 1));
                retryHealthBtn.setVisibility(GONE);
                if (stage == Stage.HOME) {
                    statusText = "Sync service online (end-to-end encrypted, zero server storage).";
                    statusOk = true;
                    updateStatusUi();
                }
            } else {
                healthPill.setText("Offline");
                healthPill.setTextColor(Color.rgb(255, 110, 110));
                healthPill.setBackground(cardBg(Color.rgb(52, 20, 26), Color.rgb(255, 92, 92), 1));
                retryHealthBtn.setVisibility(VISIBLE);
                showError("Sync service is offline" + (res.error != null ? " (" + res.error + ")" : ""));
                statusText = "Sync service offline. Check your connection and tap Retry.";
                statusOk = false;
                updateStatusUi();
            }
            renderStage();
        }));
    }

    // ---- Savegame Card Builder with colored 0-100% progress bars & +/- deltas ----

    private LinearLayout buildSaveCard(String title, SaveSummary s, String emptyNote, SaveSummary.SaveDelta delta) {
        LinearLayout card = new LinearLayout(getContext());
        card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(dp(14), dp(12), dp(14), dp(12));
        card.setBackground(cardBg(Color.rgb(18, 24, 38), Color.rgb(52, 68, 98), 1));

        TextView head = new TextView(getContext());
        head.setText(title);
        head.setTextColor(Color.rgb(34, 184, 199));
        head.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        head.setTypeface(Typeface.DEFAULT_BOLD);
        card.addView(head);

        if (s == null) {
            TextView empty = new TextView(getContext());
            empty.setText(emptyNote);
            empty.setTextColor(Color.rgb(148, 160, 186));
            empty.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
            empty.setPadding(0, dp(10), 0, dp(6));
            card.addView(empty);
            return card;
        }

        // Subtitle: Saved timestamp + player name
        TextView sub = new TextView(getContext());
        String pName = (s.playerName == null || s.playerName.isEmpty()) ? "Wtf Jr." : s.playerName;
        sub.setText("Saved: " + s.displayTimestamp() + "  \u2022  " + pName);
        sub.setTextColor(Color.rgb(156, 170, 198));
        sub.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        sub.setPadding(0, dp(3), 0, dp(8));
        card.addView(sub);

        // Money row with cents formatting & optional +/- delta
        LinearLayout moneyRow = new LinearLayout(getContext());
        moneyRow.setOrientation(LinearLayout.HORIZONTAL);
        moneyRow.setGravity(Gravity.CENTER_VERTICAL);
        TextView moneyVal = new TextView(getContext());
        moneyVal.setText(SaveSummary.formatMoney(s.money));
        moneyVal.setTextColor(Color.rgb(76, 194, 127));
        moneyVal.setTextSize(TypedValue.COMPLEX_UNIT_SP, 18);
        moneyVal.setTypeface(Typeface.DEFAULT_BOLD);
        moneyRow.addView(moneyVal);
        if (delta != null && delta.money != 0) {
            moneyRow.addView(makeDeltaBadge(SaveSummary.formatMoneyDelta(delta.money), delta.money > 0));
        }
        LinearLayout.LayoutParams mrLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        mrLp.bottomMargin = dp(8);
        card.addView(moneyRow, mrLp);

        // 3 colored 0-100% progress rows: Jobs, Trinkets, Tools
        card.addView(makeProgressRow("Jobs", s.jobsUnlocked, s.jobsTotal > 0 ? s.jobsTotal : 40,
                Color.rgb(34, 184, 199), delta != null ? delta.jobs : 0, delta != null));
        card.addView(makeProgressRow("Trinkets", s.trinketsOwned, s.trinketsTotal > 0 ? s.trinketsTotal : 255,
                Color.rgb(240, 180, 76), delta != null ? delta.trinkets : 0, delta != null));
        card.addView(makeProgressRow("Tools", s.toolsUnlocked, s.toolsTotal > 0 ? s.toolsTotal : 10,
                Color.rgb(76, 194, 127), delta != null ? delta.tools : 0, delta != null));

        return card;
    }

    private TextView makeDeltaBadge(String text, boolean positive) {
        TextView tv = new TextView(getContext());
        tv.setText(text);
        tv.setTextColor(positive ? Color.rgb(110, 232, 158) : Color.rgb(255, 130, 130));
        tv.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        tv.setTypeface(Typeface.DEFAULT_BOLD);
        tv.setPadding(dp(6), dp(2), dp(6), dp(2));
        tv.setBackground(cardBg(
                positive ? Color.rgb(20, 56, 36) : Color.rgb(66, 22, 28),
                positive ? Color.rgb(76, 194, 127) : Color.rgb(255, 92, 92), 1));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.leftMargin = dp(8);
        tv.setLayoutParams(lp);
        return tv;
    }

    private LinearLayout makeProgressRow(String label, int count, int total, int barColor, int deltaVal, boolean showDelta) {
        int pct = total > 0 ? Math.max(0, Math.min(100, Math.round((count * 100f) / total))) : 0;

        LinearLayout wrap = new LinearLayout(getContext());
        wrap.setOrientation(LinearLayout.VERTICAL);
        LinearLayout.LayoutParams wlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        wlp.bottomMargin = dp(7);
        wrap.setLayoutParams(wlp);

        LinearLayout row = new LinearLayout(getContext());
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);

        TextView lbl = new TextView(getContext());
        lbl.setText(String.format(Locale.US, "%s  %d/%d", label, count, total));
        lbl.setTextColor(Color.rgb(230, 236, 248));
        lbl.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        row.addView(lbl, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        if (showDelta && deltaVal != 0) {
            row.addView(makeDeltaBadge((deltaVal > 0 ? "+" : "") + deltaVal, deltaVal > 0));
        }

        TextView pctTv = new TextView(getContext());
        pctTv.setText(pct + "%");
        pctTv.setTextColor(barColor);
        pctTv.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        pctTv.setTypeface(Typeface.DEFAULT_BOLD);
        LinearLayout.LayoutParams plp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        plp.leftMargin = dp(8);
        row.addView(pctTv, plp);
        wrap.addView(row);

        // Colored horizontal bar track + fill
        LinearLayout track = new LinearLayout(getContext());
        track.setOrientation(LinearLayout.HORIZONTAL);
        track.setBackground(cardBg(Color.rgb(32, 42, 62), Color.rgb(32, 42, 62), 0));
        LinearLayout.LayoutParams tlp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(6));
        tlp.topMargin = dp(3);
        if (pct > 0) {
            View fill = new View(getContext());
            GradientDrawable fg = new GradientDrawable();
            fg.setColor(barColor);
            fg.setCornerRadius(dp(3));
            fill.setBackground(fg);
            track.addView(fill, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, pct));
        }
        if (pct < 100) {
            View rem = new View(getContext());
            track.addView(rem, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 100 - pct));
        }
        wrap.addView(track, tlp);
        return wrap;
    }

    /** Lays out two cards side-by-side (left-to-right horizontal scroll if narrow) in landscape, or stacked in portrait. */
    private View buildResponsivePair(View first, View second) {
        if (!isLandscape) {
            LinearLayout col = new LinearLayout(getContext());
            col.setOrientation(LinearLayout.VERTICAL);
            LinearLayout.LayoutParams lp1 = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            lp1.bottomMargin = dp(10);
            col.addView(first, lp1);
            col.addView(second, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
            return col;
        }
        HorizontalScrollView hsv = new HorizontalScrollView(getContext());
        hsv.setFillViewport(true);
        LinearLayout row = new LinearLayout(getContext());
        row.setOrientation(LinearLayout.HORIZONTAL);
        int minCardW = dp(280);
        first.setMinimumWidth(minCardW);
        second.setMinimumWidth(minCardW);
        LinearLayout.LayoutParams lp1 = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        lp1.rightMargin = dp(10);
        row.addView(first, lp1);
        row.addView(second, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        hsv.addView(row);
        return hsv;
    }

    // ---- Stage Rendering ----

    private void renderStage() {
        stageContainer.removeAllViews();
        generatedCodeText = null;
        codeEditText = null;
        applyCodeBtn = null;
        for (int i = 0; i < 6; i++) slotButtons[i] = null;

        updateStatusUi();

        switch (stage) {
            case HOME:
                renderHome();
                break;
            case DEVICES:
                renderDevices();
                break;
            case PAIR:
                renderPair();
                break;
            case VERIFY:
                renderVerify();
                break;
            case WAITING_PAIRED:
                renderWaitingPaired();
                break;
            case CONNECTED:
                renderConnected();
                break;
        }
    }

    private void renderHome() {
        refreshLocal();
        LinearLayout hero = buildSaveCard(
                "Your savegame (" + engine.getDeviceName() + ")",
                localSummary,
                "No local save found yet (BH2000.BIN).",
                null);
        LinearLayout.LayoutParams hlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        hlp.bottomMargin = dp(12);
        stageContainer.addView(hero, hlp);

        Button syncBtn = makeBtn(
                serverOnline ? "Sync with another device" : "Sync with another device (Offline)",
                Color.rgb(12, 134, 150), Color.WHITE);
        syncBtn.setEnabled(serverOnline);
        syncBtn.setOnClickListener(v -> {
            clearError();
            stage = Stage.DEVICES;
            renderStage();
        });
        LinearLayout.LayoutParams slp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(48));
        slp.bottomMargin = dp(10);
        stageContainer.addView(syncBtn, slp);
        syncBtn.requestFocus();

        if (engine.readBackupSummary() != null) {
            Button restoreBtn = makeBtn("Restore previous safety backup", Color.rgb(42, 54, 82), Color.WHITE);
            restoreBtn.setOnClickListener(v -> new AlertDialog.Builder(getContext())
                    .setTitle("Restore previous backup?")
                    .setMessage("This will restore your local save from the automatic backup made before the last transfer.")
                    .setPositiveButton("Restore", (d, w) -> {
                        if (engine.restoreBackup()) {
                            saveModified = true;
                            statusText = "Previous safety backup restored! Closing will reload the game.";
                            statusOk = true;
                            refreshLocal();
                            renderStage();
                        } else {
                            showError("Could not restore backup.");
                        }
                    })
                    .setNegativeButton("Cancel", null)
                    .show());
            stageContainer.addView(restoreBtn, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, dp(44)));
        }
    }

    private void renderDevices() {
        List<MemoryCardEngine.PairedPeer> peers = engine.loadPeers();

        LinearLayout card = new LinearLayout(getContext());
        card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(dp(14), dp(12), dp(14), dp(12));
        card.setBackground(cardBg(Color.rgb(18, 24, 38), Color.rgb(52, 68, 98), 1));

        TextView head = new TextView(getContext());
        head.setText("Paired devices");
        head.setTextColor(Color.rgb(34, 184, 199));
        head.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        head.setTypeface(Typeface.DEFAULT_BOLD);
        card.addView(head);

        View firstFocus = null;
        if (peers.isEmpty()) {
            TextView note = new TextView(getContext());
            note.setText("This device doesn't know any other devices yet. Press '+ Add new device' to pair once.");
            note.setTextColor(Color.rgb(176, 190, 218));
            note.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
            note.setPadding(0, dp(8), 0, dp(10));
            card.addView(note);
        } else {
            TextView hint = new TextView(getContext());
            hint.setText("Select a device to start syncing (open Sync on the other device too):");
            hint.setTextColor(Color.rgb(156, 170, 198));
            hint.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
            hint.setPadding(0, dp(4), 0, dp(8));
            card.addView(hint);

            for (MemoryCardEngine.PairedPeer peer : peers) {
                LinearLayout row = new LinearLayout(getContext());
                row.setOrientation(LinearLayout.HORIZONTAL);
                row.setGravity(Gravity.CENTER_VERTICAL);
                LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
                rlp.bottomMargin = dp(8);

                Button connBtn = makeBtn("Sync with " + peer.name, Color.rgb(24, 96, 126), Color.WHITE);
                connBtn.setEnabled(serverOnline);
                connBtn.setOnClickListener(v -> {
                    clearError();
                    peerDevice = peer.name;
                    remoteSummary = null;
                    remoteMetaReceived = false;
                    stage = Stage.WAITING_PAIRED;
                    renderStage();
                    engine.startPairedConnect(peer);
                });
                row.addView(connBtn, new LinearLayout.LayoutParams(0, dp(44), 1f));
                if (firstFocus == null) firstFocus = connBtn;

                Button forgetBtn = makeBtn("Forget", Color.rgb(72, 32, 38), Color.rgb(255, 185, 185));
                forgetBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
                forgetBtn.setOnClickListener(v -> new AlertDialog.Builder(getContext())
                        .setTitle("Forget " + peer.name + "?")
                        .setMessage("You will need to pair again with a 6-character code next time.")
                        .setPositiveButton("Forget", (d, w) -> {
                            engine.forgetPeer(peer.pairId);
                            renderStage();
                        })
                        .setNegativeButton("Cancel", null)
                        .show());
                LinearLayout.LayoutParams flp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, dp(44));
                flp.leftMargin = dp(8);
                row.addView(forgetBtn, flp);
                card.addView(row, rlp);
            }
        }

        LinearLayout actions = new LinearLayout(getContext());
        actions.setOrientation(LinearLayout.HORIZONTAL);
        Button addBtn = makeBtn("+ Add new device", Color.rgb(42, 148, 86), Color.WHITE);
        addBtn.setEnabled(serverOnline);
        addBtn.setOnClickListener(v -> {
            clearError();
            generatedCode = "";
            for (int i = 0; i < 6; i++) codeSlots[i] = ' ';
            stage = Stage.PAIR;
            renderStage();
            engine.startCreateCode();
        });
        LinearLayout.LayoutParams alp = new LinearLayout.LayoutParams(0, dp(46), 1f);
        alp.rightMargin = dp(8);
        actions.addView(addBtn, alp);
        if (firstFocus == null) firstFocus = addBtn;

        Button backBtn = makeBtn("Back", Color.rgb(42, 54, 82), Color.WHITE);
        backBtn.setOnClickListener(v -> {
            stage = Stage.HOME;
            renderStage();
        });
        actions.addView(backBtn, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, dp(46)));

        LinearLayout.LayoutParams actLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        actLp.topMargin = dp(6);
        card.addView(actions, actLp);

        stageContainer.addView(card);
        if (firstFocus != null) firstFocus.requestFocus();
    }

    private void renderPair() {
        // Card 1: Auto-generated pairing code for this device
        LinearLayout left = new LinearLayout(getContext());
        left.setOrientation(LinearLayout.VERTICAL);
        left.setPadding(dp(14), dp(12), dp(14), dp(12));
        left.setBackground(cardBg(Color.rgb(18, 24, 38), Color.rgb(52, 68, 98), 1));

        TextView lTitle = new TextView(getContext());
        lTitle.setText("Your pairing code");
        lTitle.setTextColor(Color.rgb(34, 184, 199));
        lTitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        lTitle.setTypeface(Typeface.DEFAULT_BOLD);
        left.addView(lTitle);

        TextView lHint = new TextView(getContext());
        lHint.setText("Enter this code on your other device:");
        lHint.setTextColor(Color.rgb(156, 170, 198));
        lHint.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        lHint.setPadding(0, dp(4), 0, dp(8));
        left.addView(lHint);

        generatedCodeText = new TextView(getContext());
        generatedCodeText.setText(generatedCode.isEmpty() ? "..." : generatedCode);
        generatedCodeText.setTextColor(Color.rgb(110, 232, 158));
        generatedCodeText.setTextSize(TypedValue.COMPLEX_UNIT_SP, 28);
        generatedCodeText.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        generatedCodeText.setGravity(Gravity.CENTER);
        generatedCodeText.setPadding(dp(8), dp(12), dp(8), dp(12));
        generatedCodeText.setBackground(cardBg(Color.rgb(12, 18, 30), Color.rgb(46, 62, 92), 1));
        left.addView(generatedCodeText);

        TextView lFoot = new TextView(getContext());
        lFoot.setText("Expires in 5 minutes. Both devices stay paired permanently once confirmed.");
        lFoot.setTextColor(Color.rgb(138, 152, 180));
        lFoot.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        lFoot.setPadding(0, dp(8), 0, 0);
        left.addView(lFoot);

        // Card 2: Enter other device's code (Gamepad 6-slot picker + Touch EditText)
        LinearLayout right = new LinearLayout(getContext());
        right.setOrientation(LinearLayout.VERTICAL);
        right.setPadding(dp(14), dp(12), dp(14), dp(12));
        right.setBackground(cardBg(Color.rgb(18, 24, 38), Color.rgb(34, 184, 199), 1));

        TextView rTitle = new TextView(getContext());
        rTitle.setText("Or enter other device's code");
        rTitle.setTextColor(Color.rgb(34, 184, 199));
        rTitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        rTitle.setTypeface(Typeface.DEFAULT_BOLD);
        right.addView(rTitle);

        TextView rHint = new TextView(getContext());
        rHint.setText("Gamepad: D-Pad Left/Right selects slot, Up/Down picks char, A advances.");
        rHint.setTextColor(Color.rgb(156, 170, 198));
        rHint.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        rHint.setPadding(0, dp(3), 0, dp(8));
        right.addView(rHint);

        // 6 Gamepad-friendly character slot buttons
        LinearLayout slotsRow = new LinearLayout(getContext());
        slotsRow.setOrientation(LinearLayout.HORIZONTAL);
        slotsRow.setGravity(Gravity.CENTER);
        for (int i = 0; i < 6; i++) {
            final int idx = i;
            if (i == 3) {
                TextView dash = new TextView(getContext());
                dash.setText("-");
                dash.setTextColor(Color.rgb(148, 160, 186));
                dash.setTextSize(TypedValue.COMPLEX_UNIT_SP, 18);
                dash.setPadding(dp(4), 0, dp(4), 0);
                slotsRow.addView(dash);
            }
            Button slotBtn = new Button(getContext());
            slotBtn.setText(codeSlots[i] == ' ' ? "_" : String.valueOf(codeSlots[i]));
            slotBtn.setTextColor(Color.WHITE);
            slotBtn.setTextSize(TypedValue.COMPLEX_UNIT_SP, 18);
            slotBtn.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
            slotBtn.setPadding(0, 0, 0, 0);
            slotBtn.setFocusable(true);
            slotBtn.setBackground(focusableBg(Color.rgb(14, 20, 34), Color.rgb(60, 78, 112), 8));
            slotBtn.setOnClickListener(v -> {
                cycleCodeSlot(idx, 1);
            });
            slotBtn.setOnKeyListener((v, keyCode, ev) -> {
                if (ev.getAction() != KeyEvent.ACTION_DOWN) return false;
                if (keyCode == KeyEvent.KEYCODE_DPAD_UP) {
                    cycleCodeSlot(idx, 1);
                    return true;
                }
                if (keyCode == KeyEvent.KEYCODE_DPAD_DOWN) {
                    cycleCodeSlot(idx, -1);
                    return true;
                }
                if (keyCode == KeyEvent.KEYCODE_DPAD_LEFT && idx > 0) {
                    slotButtons[idx - 1].requestFocus();
                    return true;
                }
                if (keyCode == KeyEvent.KEYCODE_DPAD_RIGHT && idx < 5) {
                    slotButtons[idx + 1].requestFocus();
                    return true;
                }
                if (keyCode == KeyEvent.KEYCODE_BUTTON_A || keyCode == KeyEvent.KEYCODE_DPAD_CENTER || keyCode == KeyEvent.KEYCODE_ENTER) {
                    if (codeSlots[idx] == ' ') {
                        cycleCodeSlot(idx, 1);
                    } else if (idx < 5) {
                        slotButtons[idx + 1].requestFocus();
                    } else if (applyCodeBtn != null && applyCodeBtn.isEnabled()) {
                        applyCodeBtn.performClick();
                    }
                    return true;
                }
                if (keyCode == KeyEvent.KEYCODE_BUTTON_X || keyCode == KeyEvent.KEYCODE_DEL) {
                    codeSlots[idx] = ' ';
                    syncSlotUiToEditText();
                    if (idx > 0) slotButtons[idx - 1].requestFocus();
                    return true;
                }
                if (keyCode == KeyEvent.KEYCODE_BUTTON_START && applyCodeBtn != null && applyCodeBtn.isEnabled()) {
                    applyCodeBtn.performClick();
                    return true;
                }
                return false;
            });
            LinearLayout.LayoutParams slp = new LinearLayout.LayoutParams(dp(38), dp(46));
            slp.leftMargin = dp(2);
            slp.rightMargin = dp(2);
            slotsRow.addView(slotBtn, slp);
            slotButtons[i] = slotBtn;
        }
        LinearLayout.LayoutParams srlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        srlp.bottomMargin = dp(10);
        right.addView(slotsRow, srlp);

        // Touch / Keyboard EditText kept in sync with the 6 gamepad slots
        LinearLayout inputRow = new LinearLayout(getContext());
        inputRow.setOrientation(LinearLayout.HORIZONTAL);
        inputRow.setGravity(Gravity.CENTER_VERTICAL);

        codeEditText = new EditText(getContext());
        codeEditText.setHint("Or type 6-char code...");
        codeEditText.setHintTextColor(Color.rgb(120, 134, 160));
        codeEditText.setTextColor(Color.WHITE);
        codeEditText.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        codeEditText.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        codeEditText.setSingleLine(true);
        codeEditText.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_CHARACTERS | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        codeEditText.setFilters(new InputFilter[]{new InputFilter.LengthFilter(7)});
        codeEditText.setBackground(cardBg(Color.rgb(12, 18, 30), Color.rgb(54, 70, 102), 1));
        codeEditText.setPadding(dp(10), dp(8), dp(10), dp(8));
        codeEditText.setText(getEnteredCode());
        codeEditText.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int start, int count, int after) {}
            @Override public void onTextChanged(CharSequence s, int start, int before, int count) {}
            @Override public void afterTextChanged(Editable s) {
                if (syncingTextFields) return;
                String clean = s.toString().toUpperCase(Locale.US).replaceAll("[^A-Z0-9]", "");
                if (clean.length() > 6) clean = clean.substring(0, 6);
                for (int i = 0; i < 6; i++) {
                    codeSlots[i] = (i < clean.length()) ? clean.charAt(i) : ' ';
                }
                refreshSlotButtonsAndApply();
            }
        });
        LinearLayout.LayoutParams elp = new LinearLayout.LayoutParams(0, dp(42), 1f);
        elp.rightMargin = dp(8);
        inputRow.addView(codeEditText, elp);

        applyCodeBtn = makeBtn("Apply", Color.rgb(42, 148, 86), Color.WHITE);
        applyCodeBtn.setOnClickListener(v -> {
            String code = getEnteredCode();
            if (code.length() == 6) {
                clearError();
                engine.startJoinCode(code);
            } else {
                showError("Enter all 6 characters first.");
            }
        });
        inputRow.addView(applyCodeBtn, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, dp(42)));
        right.addView(inputRow);

        refreshSlotButtonsAndApply();

        stageContainer.addView(buildResponsivePair(left, right));

        Button cancelBtn = makeBtn("Cancel", Color.rgb(52, 62, 86), Color.WHITE);
        cancelBtn.setOnClickListener(v -> {
            engine.disconnect();
            stage = Stage.DEVICES;
            renderStage();
        });
        LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(44));
        clp.topMargin = dp(10);
        stageContainer.addView(cancelBtn, clp);

        if (slotButtons[0] != null) slotButtons[0].requestFocus();
    }

    private void cycleCodeSlot(int idx, int delta) {
        char cur = codeSlots[idx];
        if (cur == ' ') {
            codeSlots[idx] = (delta >= 0) ? CODE_ALPHABET.charAt(0) : CODE_ALPHABET.charAt(CODE_ALPHABET.length() - 1);
        } else {
            int pos = CODE_ALPHABET.indexOf(cur);
            if (pos < 0) pos = 0;
            pos = ((pos + delta) % CODE_ALPHABET.length() + CODE_ALPHABET.length()) % CODE_ALPHABET.length();
            codeSlots[idx] = CODE_ALPHABET.charAt(pos);
        }
        syncSlotUiToEditText();
    }

    private String getEnteredCode() {
        StringBuilder sb = new StringBuilder(6);
        for (char c : codeSlots) if (c != ' ') sb.append(c);
        return sb.toString();
    }

    private void syncSlotUiToEditText() {
        refreshSlotButtonsAndApply();
        if (codeEditText != null) {
            syncingTextFields = true;
            String code = getEnteredCode();
            codeEditText.setText(code);
            codeEditText.setSelection(code.length());
            syncingTextFields = false;
        }
    }

    private void refreshSlotButtonsAndApply() {
        boolean allFilled = true;
        for (int i = 0; i < 6; i++) {
            if (codeSlots[i] == ' ') allFilled = false;
            if (slotButtons[i] != null) {
                slotButtons[i].setText(codeSlots[i] == ' ' ? "_" : String.valueOf(codeSlots[i]));
                slotButtons[i].setTextColor(codeSlots[i] == ' ' ? Color.rgb(130, 146, 176) : Color.WHITE);
            }
        }
        if (applyCodeBtn != null) {
            applyCodeBtn.setEnabled(allFilled);
        }
    }

    private void renderVerify() {
        LinearLayout card = new LinearLayout(getContext());
        card.setOrientation(LinearLayout.VERTICAL);
        card.setGravity(Gravity.CENTER_HORIZONTAL);
        card.setPadding(dp(18), dp(16), dp(18), dp(16));
        card.setBackground(cardBg(Color.rgb(18, 24, 38), Color.rgb(34, 184, 199), 2));

        TextView head = new TextView(getContext());
        head.setText("Pairing with " + peerDevice);
        head.setTextColor(Color.rgb(34, 184, 199));
        head.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        head.setTypeface(Typeface.DEFAULT_BOLD);
        card.addView(head);

        TextView hint = new TextView(getContext());
        hint.setText("Confirm this 4-digit security code matches on both devices.\nBoth devices will stay paired permanently.");
        hint.setTextColor(Color.rgb(190, 204, 232));
        hint.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        hint.setGravity(Gravity.CENTER);
        hint.setPadding(0, dp(8), 0, dp(10));
        card.addView(hint);

        TextView sas = new TextView(getContext());
        sas.setText(sasCode);
        sas.setTextColor(Color.rgb(110, 232, 158));
        sas.setTextSize(TypedValue.COMPLEX_UNIT_SP, 38);
        sas.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        sas.setPadding(dp(18), dp(8), dp(18), dp(14));
        card.addView(sas);

        LinearLayout row = new LinearLayout(getContext());
        row.setOrientation(LinearLayout.HORIZONTAL);
        Button okBtn = makeBtn("Confirm & Pair", Color.rgb(42, 148, 86), Color.WHITE);
        okBtn.setOnClickListener(v -> {
            okBtn.setEnabled(false);
            engine.approvePairing(true); // Always pair permanently by default
        });
        LinearLayout.LayoutParams olp = new LinearLayout.LayoutParams(0, dp(46), 1f);
        olp.rightMargin = dp(8);
        row.addView(okBtn, olp);

        Button rejectBtn = makeBtn("Cancel", Color.rgb(110, 38, 46), Color.WHITE);
        rejectBtn.setOnClickListener(v -> {
            engine.rejectPairing();
            stage = Stage.DEVICES;
            renderStage();
        });
        row.addView(rejectBtn, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, dp(46)));
        card.addView(row, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        stageContainer.addView(card);
        okBtn.requestFocus();
    }

    private void renderWaitingPaired() {
        LinearLayout card = new LinearLayout(getContext());
        card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(dp(16), dp(16), dp(16), dp(16));
        card.setBackground(cardBg(Color.rgb(18, 24, 38), Color.rgb(52, 68, 98), 1));

        TextView head = new TextView(getContext());
        head.setText("Connecting to " + peerDevice + "...");
        head.setTextColor(Color.rgb(34, 184, 199));
        head.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        head.setTypeface(Typeface.DEFAULT_BOLD);
        card.addView(head);

        TextView note = new TextView(getContext());
        note.setText("Open Memory Card Sync on " + peerDevice + " and select this device to begin.");
        note.setTextColor(Color.rgb(176, 190, 218));
        note.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        note.setPadding(0, dp(8), 0, dp(14));
        card.addView(note);

        Button cancelBtn = makeBtn("Cancel", Color.rgb(52, 62, 86), Color.WHITE);
        cancelBtn.setOnClickListener(v -> {
            engine.disconnect();
            stage = Stage.DEVICES;
            renderStage();
        });
        card.addView(cancelBtn, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(44)));
        stageContainer.addView(card);
        cancelBtn.requestFocus();
    }

    private void renderConnected() {
        refreshLocal();
        SaveSummary.SaveDelta delta = (remoteMetaReceived && remoteSummary != null)
                ? SaveSummary.computeDelta(localSummary, remoteSummary)
                : null;

        LinearLayout localCard = buildSaveCard(
                "Your savegame (" + engine.getDeviceName() + ")",
                localSummary,
                "No local save found on this device.",
                null);

        LinearLayout remoteCard = buildSaveCard(
                peerDevice.isEmpty() ? "Remote device" : peerDevice,
                remoteSummary,
                remoteMetaReceived ? "No save found on remote device." : "Reading remote save...",
                delta);

        stageContainer.addView(buildResponsivePair(localCard, remoteCard));

        // Single Receive button + Disconnect
        LinearLayout actions = new LinearLayout(getContext());
        actions.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams alp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        alp.topMargin = dp(12);

        boolean canReceive = remoteMetaReceived && remoteSummary != null && !transferBusy
                && (delta == null || !delta.identical);
        String recvLabel;
        if (!remoteMetaReceived) {
            recvLabel = "Reading remote save...";
        } else if (delta != null && delta.identical) {
            recvLabel = "Already in sync (identical)";
        } else if (remoteSummary == null) {
            recvLabel = "No save on remote device";
        } else if (transferBusy) {
            recvLabel = "Transferring...";
        } else {
            recvLabel = "Receive save from " + (peerDevice.isEmpty() ? "remote" : peerDevice);
        }

        Button recvBtn = makeBtn(recvLabel,
                (delta != null && delta.isPureUpgrade) ? Color.rgb(42, 148, 86) : Color.rgb(12, 134, 150),
                Color.WHITE);
        recvBtn.setEnabled(canReceive);
        recvBtn.setOnClickListener(v -> {
            if (!canReceive) return;
            if (delta != null && delta.isPureUpgrade) {
                transferBusy = true;
                renderStage();
                engine.requestSave();
            } else {
                String warn;
                if (delta != null && !delta.regressions.isEmpty()) {
                    StringBuilder sb = new StringBuilder();
                    for (int i = 0; i < delta.regressions.size(); i++) {
                        if (i > 0) sb.append(", ");
                        sb.append(delta.regressions.get(i));
                    }
                    warn = "The remote save has less progress (" + sb + ") than your current save.\n\n"
                            + "Are you sure you want to overwrite your local save? (A safety backup will be kept.)";
                } else {
                    warn = "The remote save does not appear to have newer progress than your current save.\n\n"
                            + "Overwrite your local save anyway? (A safety backup will be kept.)";
                }
                new AlertDialog.Builder(getContext())
                        .setTitle("Confirm save overwrite")
                        .setMessage(warn)
                        .setPositiveButton("Receive anyway", (d, w) -> {
                            transferBusy = true;
                            renderStage();
                            engine.requestSave();
                        })
                        .setNegativeButton("Cancel", null)
                        .show();
            }
        });
        LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(0, dp(48), 1f);
        rlp.rightMargin = dp(8);
        actions.addView(recvBtn, rlp);

        Button discBtn = makeBtn("Disconnect", Color.rgb(52, 62, 86), Color.WHITE);
        discBtn.setOnClickListener(v -> {
            engine.disconnect();
            stage = Stage.DEVICES;
            renderStage();
        });
        actions.addView(discBtn, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, dp(48)));

        stageContainer.addView(actions, alp);
        if (canReceive) recvBtn.requestFocus();
        else discBtn.requestFocus();
    }

    // ---- MemoryCardEngine.Callback (marshalled onto UI thread) ----

    @Override
    public void onStatus(String message, boolean isOk, boolean isError) {
        main.post(() -> {
            statusText = message != null ? message : "";
            statusOk = isOk;
            updateStatusUi();
            if (isError) showError(message);
        });
    }

    @Override
    public void onError(String message) {
        main.post(() -> showError(message));
    }

    @Override
    public void onCode(String formattedCode) {
        main.post(() -> {
            generatedCode = formattedCode;
            if (generatedCodeText != null) {
                generatedCodeText.setText(formattedCode);
            }
        });
    }

    @Override
    public void onVerifySas(String peer, String sas) {
        main.post(() -> {
            clearError();
            peerDevice = peer != null ? peer : "Other device";
            sasCode = sas != null ? sas : "";
            stage = Stage.VERIFY;
            statusText = "Verify 4-digit security code on both devices.";
            statusOk = false;
            renderStage();
        });
    }

    @Override
    public void onConnected(String peer, boolean newlyPaired) {
        main.post(() -> {
            clearError();
            peerDevice = peer != null ? peer : peerDevice;
            remoteSummary = null;
            remoteMetaReceived = false;
            transferBusy = false;
            stage = Stage.CONNECTED;
            statusText = newlyPaired
                    ? ("Paired permanently and connected to " + peerDevice + "!")
                    : ("Encrypted link open with " + peerDevice + ".");
            statusOk = true;
            renderStage();
        });
    }

    @Override
    public void onRemoteMeta(String peer, SaveSummary summary) {
        main.post(() -> {
            if (peer != null && !peer.isEmpty()) peerDevice = peer;
            remoteSummary = summary;
            remoteMetaReceived = true;
            transferBusy = false;
            if (stage == Stage.CONNECTED) {
                SaveSummary.SaveDelta d = (summary != null) ? SaveSummary.computeDelta(localSummary, summary) : null;
                if (d != null && d.identical) {
                    statusText = "Both saves are identical (in sync).";
                    statusOk = true;
                }
                renderStage();
            }
        });
    }

    @Override
    public void onTransferComplete(boolean received) {
        main.post(() -> {
            transferBusy = false;
            if (received) saveModified = true;
            refreshLocal();
            statusText = received
                    ? "Save received and verified! Close to reload the game with your new save."
                    : "Save sent and verified by " + peerDevice + "!";
            statusOk = true;
            renderStage();
        });
    }

    @Override
    public void onDisconnected(String reason) {
        main.post(() -> {
            transferBusy = false;
            remoteSummary = null;
            remoteMetaReceived = false;
            if (stage == Stage.CONNECTED || stage == Stage.VERIFY || stage == Stage.WAITING_PAIRED) {
                stage = Stage.DEVICES;
                statusText = "Disconnected" + (reason != null && !reason.isEmpty() && !"closed".equals(reason) ? " (" + reason + ")" : ".");
                statusOk = false;
                renderStage();
            }
        });
    }
}
