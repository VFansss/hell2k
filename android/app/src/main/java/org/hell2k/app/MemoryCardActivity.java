// SPDX-License-Identifier: AGPL-3.0-only
// Native Android Memory Card Sync Activity (opened from LauncherActivity OR in-game System -> SAVE SYNC).
package org.hell2k.app;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.InputFilter;
import android.text.InputType;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.util.List;
import java.util.Locale;

public class MemoryCardActivity extends Activity implements MemoryCardEngine.Callback {
    private final Handler main = new Handler(Looper.getMainLooper());
    private MemoryCardEngine engine;

    private TextView healthBadge;
    private TextView statusView;
    private TextView localCardView;
    private TextView remoteCardView;
    private LinearLayout codeBox;
    private TextView codeValView;
    private LinearLayout verifyBox;
    private TextView verifyTitleView;
    private TextView sasValView;
    private LinearLayout syncActionsBox;
    private Button sendBtn;
    private Button recvBtn;
    private Button createBtn;
    private EditText joinInput;
    private Button joinBtn;
    private Button disconnectBtn;
    private LinearLayout peersBox;
    private Button restoreBackupBtn;
    private EditText relayInput;
    private EditText deviceInput;

    private boolean relayOnline = false;
    private boolean connected = false;
    private SaveSummary localSummary;
    private SaveSummary remoteSummary;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        SharedPreferences prefs = getSharedPreferences(LauncherActivity.PREFS_NAME, MODE_PRIVATE);
        boolean debugMode = prefs.getBoolean(LauncherActivity.PREF_DEBUG_MODE, false);
        File ms0Dir = GameFiles.ms0Dir(this, debugMode);

        engine = new MemoryCardEngine(this, ms0Dir, this);
        buildUi(debugMode);
        refreshLocal();
        renderPeers();
        refreshHealth();
    }

    @Override
    protected void onDestroy() {
        if (engine != null) engine.shutdown();
        super.onDestroy();
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    private GradientDrawable roundedBox(int bg, int stroke, int radiusDp) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(bg);
        d.setCornerRadius(dp(radiusDp));
        if (stroke != 0) d.setStroke(dp(1), stroke);
        return d;
    }

    private Button makeBtn(String label, int bg, int fg) {
        Button b = new Button(this);
        b.setText(label);
        b.setAllCaps(false);
        b.setTextColor(fg);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setBackground(roundedBox(bg, 0, 8));
        b.setPadding(dp(12), dp(8), dp(12), dp(8));
        return b;
    }

    private void buildUi(boolean debugMode) {
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setBackgroundColor(Color.rgb(15, 17, 24));

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        int extraPad = Math.max(0, (getResources().getConfiguration().screenWidthDp - 640) / 2);
        root.setPadding(dp(16 + extraPad), dp(20), dp(16 + extraPad), dp(24));

        // Header row
        LinearLayout head = new LinearLayout(this);
        head.setOrientation(LinearLayout.HORIZONTAL);
        head.setGravity(Gravity.CENTER_VERTICAL);

        TextView title = new TextView(this);
        title.setText(debugMode ? "Memory Card Sync [DEBUG]" : "Memory Card Sync (E2EE)");
        title.setTextColor(Color.WHITE);
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 19);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        LinearLayout.LayoutParams tlp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        head.addView(title, tlp);

        Button closeBtn = makeBtn("Close", Color.rgb(48, 54, 72), Color.WHITE);
        closeBtn.setOnClickListener(v -> finish());
        head.addView(closeBtn);
        root.addView(head);

        // Health bar
        LinearLayout healthRow = new LinearLayout(this);
        healthRow.setOrientation(LinearLayout.HORIZONTAL);
        healthRow.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams hrLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        hrLp.topMargin = dp(10);
        hrLp.bottomMargin = dp(10);

        healthBadge = new TextView(this);
        healthBadge.setText("\u25CB Checking relay...");
        healthBadge.setTextColor(Color.rgb(240, 180, 76));
        healthBadge.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        healthBadge.setTypeface(Typeface.DEFAULT_BOLD);
        healthBadge.setPadding(dp(10), dp(6), dp(10), dp(6));
        healthBadge.setBackground(roundedBox(Color.rgb(24, 28, 40), Color.rgb(65, 75, 102), 20));
        healthRow.addView(healthBadge);

        View spacer = new View(this);
        healthRow.addView(spacer, new LinearLayout.LayoutParams(dp(8), 1));

        Button retryBtn = makeBtn("Retry", Color.rgb(40, 48, 68), Color.WHITE);
        retryBtn.setOnClickListener(v -> refreshHealth());
        healthRow.addView(retryBtn);
        root.addView(healthRow, hrLp);

        // Status banner
        statusView = new TextView(this);
        statusView.setText("Checking sync relay health...");
        statusView.setTextColor(Color.rgb(210, 220, 240));
        statusView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        statusView.setPadding(dp(12), dp(10), dp(12), dp(10));
        statusView.setBackground(roundedBox(Color.rgb(24, 28, 40), Color.rgb(52, 62, 88), 8));
        LinearLayout.LayoutParams stLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        stLp.bottomMargin = dp(12);
        root.addView(statusView, stLp);

        // Short code display box
        codeBox = new LinearLayout(this);
        codeBox.setOrientation(LinearLayout.VERTICAL);
        codeBox.setGravity(Gravity.CENTER_HORIZONTAL);
        codeBox.setPadding(dp(14), dp(14), dp(14), dp(14));
        codeBox.setBackground(roundedBox(Color.rgb(18, 28, 42), Color.rgb(34, 184, 199), 10));
        codeBox.setVisibility(View.GONE);
        TextView codeLbl = new TextView(this);
        codeLbl.setText("Enter this code on your other device:");
        codeLbl.setTextColor(Color.rgb(180, 195, 220));
        codeBox.addView(codeLbl);
        codeValView = new TextView(this);
        codeValView.setTextColor(Color.rgb(34, 184, 199));
        codeValView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 30);
        codeValView.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        codeValView.setPadding(0, dp(6), 0, dp(4));
        codeBox.addView(codeValView);
        TextView codeHint = new TextView(this);
        codeHint.setText("Expires in 5 minutes \u2022 End-to-end encrypted \u2022 Zero server storage");
        codeHint.setTextColor(Color.rgb(145, 160, 185));
        codeHint.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        codeBox.addView(codeHint);
        LinearLayout.LayoutParams boxLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        boxLp.bottomMargin = dp(12);
        root.addView(codeBox, boxLp);

        // 4-digit SAS verification box
        verifyBox = new LinearLayout(this);
        verifyBox.setOrientation(LinearLayout.VERTICAL);
        verifyBox.setGravity(Gravity.CENTER_HORIZONTAL);
        verifyBox.setPadding(dp(14), dp(14), dp(14), dp(14));
        verifyBox.setBackground(roundedBox(Color.rgb(18, 28, 42), Color.rgb(34, 184, 199), 10));
        verifyBox.setVisibility(View.GONE);
        verifyTitleView = new TextView(this);
        verifyTitleView.setTextColor(Color.WHITE);
        verifyTitleView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
        verifyBox.addView(verifyTitleView);
        sasValView = new TextView(this);
        sasValView.setTextColor(Color.rgb(34, 184, 199));
        sasValView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 32);
        sasValView.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        sasValView.setPadding(0, dp(6), 0, dp(8));
        verifyBox.addView(sasValView);
        LinearLayout vBtns = new LinearLayout(this);
        vBtns.setOrientation(LinearLayout.HORIZONTAL);
        Button acceptPair = makeBtn("Accept & Pair", Color.rgb(34, 155, 100), Color.WHITE);
        acceptPair.setOnClickListener(v -> { verifyBox.setVisibility(View.GONE); engine.approvePairing(true); });
        Button acceptOnce = makeBtn("One-time", Color.rgb(55, 98, 215), Color.WHITE);
        acceptOnce.setOnClickListener(v -> { verifyBox.setVisibility(View.GONE); engine.approvePairing(false); });
        Button rejectBtn = makeBtn("Reject", Color.rgb(180, 58, 58), Color.WHITE);
        rejectBtn.setOnClickListener(v -> { verifyBox.setVisibility(View.GONE); engine.rejectPairing(); });
        vBtns.addView(acceptPair);
        vBtns.addView(new View(this), new LinearLayout.LayoutParams(dp(8), 1));
        vBtns.addView(acceptOnce);
        vBtns.addView(new View(this), new LinearLayout.LayoutParams(dp(8), 1));
        vBtns.addView(rejectBtn);
        verifyBox.addView(vBtns);
        root.addView(verifyBox, boxLp);

        // Local & Remote save recap cards
        localCardView = makeRecapCard();
        remoteCardView = makeRecapCard();
        remoteCardView.setText("REMOTE DEVICE\nNot connected — create or join a code, or tap a paired device.");
        root.addView(localCardView, boxLp);
        root.addView(remoteCardView, boxLp);

        // Send / Receive buttons
        syncActionsBox = new LinearLayout(this);
        syncActionsBox.setOrientation(LinearLayout.HORIZONTAL);
        syncActionsBox.setVisibility(View.GONE);
        sendBtn = makeBtn("Send my save \u2192", Color.rgb(34, 155, 100), Color.WHITE);
        sendBtn.setOnClickListener(v -> onSendClicked());
        recvBtn = makeBtn("\u2190 Receive remote", Color.rgb(55, 98, 215), Color.WHITE);
        recvBtn.setOnClickListener(v -> onRecvClicked());
        syncActionsBox.addView(sendBtn, new LinearLayout.LayoutParams(0, dp(46), 1f));
        syncActionsBox.addView(new View(this), new LinearLayout.LayoutParams(dp(10), 1));
        syncActionsBox.addView(recvBtn, new LinearLayout.LayoutParams(0, dp(46), 1f));
        root.addView(syncActionsBox, boxLp);

        // Connect controls
        createBtn = makeBtn("Create 6-char code", Color.rgb(9, 125, 138), Color.WHITE);
        createBtn.setOnClickListener(v -> engine.startCreateCode());
        root.addView(createBtn, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(46)));

        LinearLayout joinRow = new LinearLayout(this);
        joinRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams jLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        jLp.topMargin = dp(10);
        jLp.bottomMargin = dp(10);

        joinInput = new EditText(this);
        joinInput.setHint("Enter code (e.g. K7M-4QP)");
        joinInput.setHintTextColor(Color.rgb(130, 140, 165));
        joinInput.setTextColor(Color.WHITE);
        joinInput.setTypeface(Typeface.MONOSPACE);
        joinInput.setInputType(InputType.TYPE_TEXT_FLAG_CAP_CHARACTERS | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        joinInput.setFilters(new InputFilter[] { new InputFilter.LengthFilter(7) });
        joinInput.setBackground(roundedBox(Color.rgb(24, 28, 40), Color.rgb(65, 75, 102), 8));
        joinInput.setPadding(dp(12), dp(10), dp(12), dp(10));
        joinRow.addView(joinInput, new LinearLayout.LayoutParams(0, dp(46), 1f));
        joinRow.addView(new View(this), new LinearLayout.LayoutParams(dp(8), 1));
        joinBtn = makeBtn("Join", Color.rgb(55, 98, 215), Color.WHITE);
        joinBtn.setOnClickListener(v -> engine.startJoinCode(joinInput.getText().toString()));
        joinRow.addView(joinBtn, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, dp(46)));
        root.addView(joinRow, jLp);

        disconnectBtn = makeBtn("Disconnect", Color.rgb(140, 50, 58), Color.WHITE);
        disconnectBtn.setVisibility(View.GONE);
        disconnectBtn.setOnClickListener(v -> {
            engine.disconnect();
            onDisconnected("disconnected");
        });
        root.addView(disconnectBtn, boxLp);

        // Paired devices section
        TextView peersLbl = new TextView(this);
        peersLbl.setText("Paired devices (1-tap reconnect):");
        peersLbl.setTextColor(Color.rgb(150, 175, 220));
        peersLbl.setTypeface(Typeface.DEFAULT_BOLD);
        peersLbl.setPadding(0, dp(8), 0, dp(6));
        root.addView(peersLbl);

        peersBox = new LinearLayout(this);
        peersBox.setOrientation(LinearLayout.VERTICAL);
        root.addView(peersBox, boxLp);

        // Restore safety backup button
        restoreBackupBtn = makeBtn("Restore previous local backup", Color.rgb(68, 76, 100), Color.WHITE);
        restoreBackupBtn.setVisibility(View.GONE);
        restoreBackupBtn.setOnClickListener(v -> new AlertDialog.Builder(this)
                .setTitle("Restore backup?")
                .setMessage("Replace current local save with your previous local safety backup?")
                .setPositiveButton("Restore", (d, w) -> {
                    if (engine.restoreBackup()) {
                        refreshLocal();
                        setStatus("Previous backup restored!", true, false);
                    } else {
                        setStatus("Backup restore failed.", false, true);
                    }
                })
                .setNegativeButton("Cancel", null)
                .show());
        root.addView(restoreBackupBtn, boxLp);

        // Relay URL & Device name settings
        TextView setLbl = new TextView(this);
        setLbl.setText("Relay server & device name:");
        setLbl.setTextColor(Color.rgb(150, 175, 220));
        setLbl.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
        setLbl.setPadding(0, dp(10), 0, dp(6));
        root.addView(setLbl);

        relayInput = new EditText(this);
        relayInput.setText(engine.getRelayUrl());
        relayInput.setTextColor(Color.WHITE);
        relayInput.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        relayInput.setBackground(roundedBox(Color.rgb(24, 28, 40), Color.rgb(60, 70, 96), 8));
        relayInput.setPadding(dp(10), dp(8), dp(10), dp(8));
        root.addView(relayInput, boxLp);

        LinearLayout devRow = new LinearLayout(this);
        devRow.setOrientation(LinearLayout.HORIZONTAL);
        deviceInput = new EditText(this);
        deviceInput.setText(engine.getDeviceName());
        deviceInput.setTextColor(Color.WHITE);
        deviceInput.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        deviceInput.setBackground(roundedBox(Color.rgb(24, 28, 40), Color.rgb(60, 70, 96), 8));
        deviceInput.setPadding(dp(10), dp(8), dp(10), dp(8));
        devRow.addView(deviceInput, new LinearLayout.LayoutParams(0, dp(42), 1f));
        devRow.addView(new View(this), new LinearLayout.LayoutParams(dp(8), 1));
        Button saveSet = makeBtn("Save", Color.rgb(48, 56, 78), Color.WHITE);
        saveSet.setOnClickListener(v -> {
            engine.setRelayUrl(relayInput.getText().toString());
            engine.setDeviceName(deviceInput.getText().toString());
            refreshLocal();
            refreshHealth();
        });
        devRow.addView(saveSet);
        root.addView(devRow);

        scroll.addView(root);
        setContentView(scroll);
    }

    private TextView makeRecapCard() {
        TextView tv = new TextView(this);
        tv.setTextColor(Color.rgb(225, 232, 248));
        tv.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13);
        tv.setPadding(dp(14), dp(12), dp(14), dp(12));
        tv.setBackground(roundedBox(Color.rgb(22, 26, 38), Color.rgb(52, 62, 88), 10));
        return tv;
    }

    private String formatRecap(String header, String device, SaveSummary s) {
        if (s == null) return header + " (" + device + ")\nNo save data on this device.";
        String date = !s.updatedAt.isEmpty() ? s.updatedAt.replace('T', ' ').replace("Z", " UTC")
                : (!s.latestGameDate.isEmpty() ? s.latestGameDate : "Unknown date");
        String sha = s.sha256 != null && s.sha256.length() >= 12 ? s.sha256.substring(0, 12) : "";
        return String.format(Locale.US,
                "%s (%s)\nPlayer: %s   \u2022   $%,d\nSaved: %s\nJobs: %d/%d   \u2022   Trinkets: %d/%d   \u2022   Tools: %d/%d\nSHA-256: %s",
                header, device, s.playerName, s.money, date,
                s.jobsUnlocked, s.jobsTotal > 0 ? s.jobsTotal : 40,
                s.trinketsOwned, s.trinketsTotal > 0 ? s.trinketsTotal : 255,
                s.toolsUnlocked, s.toolsTotal > 0 ? s.toolsTotal : 10, sha);
    }

    private void refreshLocal() {
        localSummary = engine.readLocalSummary();
        localCardView.setText(formatRecap("THIS DEVICE", engine.getDeviceName(), localSummary));
        SaveSummary bak = engine.readBackupSummary();
        restoreBackupBtn.setVisibility(bak != null ? View.VISIBLE : View.GONE);
        updateSyncButtons();
    }

    private void refreshHealth() {
        relayOnline = false;
        applyOnlineState();
        healthBadge.setText("\u25CB Checking relay...");
        healthBadge.setTextColor(Color.rgb(240, 180, 76));
        engine.checkHealth(res -> main.post(() -> {
            relayOnline = res.online;
            if (relayOnline) {
                healthBadge.setText("\u25CF Sync Online (" + res.latencyMs + " ms)");
                healthBadge.setTextColor(Color.rgb(76, 194, 127));
                if (!connected) setStatus("Ready \u2014 E2EE peer-to-peer sync (nothing stored on server).", true, false);
            } else {
                healthBadge.setText("\u25CF Sync Offline");
                healthBadge.setTextColor(Color.rgb(255, 107, 107));
                if (!connected) setStatus("Sync relay offline (" + res.error + "). Remote sync disabled.", false, true);
            }
            applyOnlineState();
        }));
    }

    private void applyOnlineState() {
        createBtn.setEnabled(relayOnline);
        createBtn.setAlpha(relayOnline ? 1f : 0.45f);
        joinInput.setEnabled(relayOnline);
        joinBtn.setEnabled(relayOnline);
        joinBtn.setAlpha(relayOnline ? 1f : 0.45f);
        for (int i = 0; i < peersBox.getChildCount(); i++) {
            View child = peersBox.getChildAt(i);
            if (child instanceof LinearLayout) {
                View btn = child.findViewWithTag("connect_peer");
                if (btn != null) {
                    btn.setEnabled(relayOnline);
                    btn.setAlpha(relayOnline ? 1f : 0.45f);
                }
            }
        }
    }

    private void renderPeers() {
        peersBox.removeAllViews();
        List<MemoryCardEngine.PairedPeer> peers = engine.loadPeers();
        if (peers.isEmpty()) {
            TextView empty = new TextView(this);
            empty.setText("No paired devices yet. Pair once with a 6-char code to reconnect with 1 tap.");
            empty.setTextColor(Color.rgb(135, 145, 170));
            empty.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12);
            peersBox.addView(empty);
            return;
        }
        for (MemoryCardEngine.PairedPeer p : peers) {
            LinearLayout row = new LinearLayout(this);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setPadding(dp(10), dp(8), dp(10), dp(8));
            row.setBackground(roundedBox(Color.rgb(24, 28, 40), Color.rgb(52, 62, 88), 8));

            TextView name = new TextView(this);
            name.setText(p.name);
            name.setTextColor(Color.WHITE);
            name.setTypeface(Typeface.DEFAULT_BOLD);
            row.addView(name, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

            Button cBtn = makeBtn("Connect", Color.rgb(9, 125, 138), Color.WHITE);
            cBtn.setTag("connect_peer");
            cBtn.setOnClickListener(v -> engine.startPairedConnect(p));
            row.addView(cBtn);
            row.addView(new View(this), new LinearLayout.LayoutParams(dp(6), 1));
            Button del = makeBtn("\u00D7", Color.rgb(70, 50, 58), Color.WHITE);
            del.setOnClickListener(v -> { engine.forgetPeer(p.pairId); renderPeers(); });
            row.addView(del);

            LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            rlp.bottomMargin = dp(6);
            peersBox.addView(row, rlp);
        }
        applyOnlineState();
    }

    private void updateSyncButtons() {
        syncActionsBox.setVisibility(connected ? View.VISIBLE : View.GONE);
        if (!connected) return;
        boolean same = localSummary != null && remoteSummary != null
                && !localSummary.sha256.isEmpty() && localSummary.sha256.equals(remoteSummary.sha256);
        sendBtn.setEnabled(localSummary != null && !same);
        sendBtn.setAlpha(sendBtn.isEnabled() ? 1f : 0.45f);
        recvBtn.setEnabled(remoteSummary != null && !same);
        recvBtn.setAlpha(recvBtn.isEnabled() ? 1f : 0.45f);
        if (same) setStatus("Both Memory Cards are already identical (in sync).", true, false);
    }

    private void onSendClicked() {
        if (localSummary == null) return;
        if (remoteSummary != null) {
            new AlertDialog.Builder(this)
                    .setTitle("Overwrite remote save?")
                    .setMessage(String.format(Locale.US,
                            "Replace remote save (%s, $%,d, %d jobs, %d trinkets) with your local save?",
                            remoteSummary.playerName, remoteSummary.money,
                            remoteSummary.jobsUnlocked, remoteSummary.trinketsOwned))
                    .setPositiveButton("Send", (d, w) -> engine.sendSave())
                    .setNegativeButton("Cancel", null)
                    .show();
        } else {
            engine.sendSave();
        }
    }

    private void onRecvClicked() {
        if (remoteSummary == null) return;
        if (localSummary != null) {
            new AlertDialog.Builder(this)
                    .setTitle("Overwrite local save?")
                    .setMessage(String.format(Locale.US,
                            "Replace YOUR save (%s, $%,d, %d jobs, %d trinkets)? A local safety backup will be kept.",
                            localSummary.playerName, localSummary.money,
                            localSummary.jobsUnlocked, localSummary.trinketsOwned))
                    .setPositiveButton("Receive", (d, w) -> engine.requestSave())
                    .setNegativeButton("Cancel", null)
                    .show();
        } else {
            engine.requestSave();
        }
    }

    private void setStatus(String msg, boolean ok, boolean err) {
        statusView.setText(msg);
        statusView.setTextColor(err ? Color.rgb(255, 107, 107)
                : (ok ? Color.rgb(76, 194, 127) : Color.rgb(210, 220, 240)));
    }

    // ---- MemoryCardEngine.Callback ----

    @Override
    public void onStatus(String message, boolean isOk, boolean isError) {
        main.post(() -> setStatus(message, isOk, isError));
    }

    @Override
    public void onCode(String formattedCode) {
        main.post(() -> {
            codeValView.setText(formattedCode);
            codeBox.setVisibility(View.VISIBLE);
            disconnectBtn.setVisibility(View.VISIBLE);
        });
    }

    @Override
    public void onVerifySas(String peerDevice, String sasCode) {
        main.post(() -> {
            codeBox.setVisibility(View.GONE);
            verifyTitleView.setText("Confirm code matches on " + peerDevice + ":");
            sasValView.setText(sasCode);
            verifyBox.setVisibility(View.VISIBLE);
            disconnectBtn.setVisibility(View.VISIBLE);
        });
    }

    @Override
    public void onConnected(String peerDevice, boolean newlyPaired) {
        main.post(() -> {
            connected = true;
            codeBox.setVisibility(View.GONE);
            verifyBox.setVisibility(View.GONE);
            disconnectBtn.setVisibility(View.VISIBLE);
            renderPeers();
            setStatus("E2EE link open with " + peerDevice + (newlyPaired ? " (paired!)" : ""), true, false);
            updateSyncButtons();
        });
    }

    @Override
    public void onRemoteMeta(String peerDevice, SaveSummary summary) {
        main.post(() -> {
            remoteSummary = summary;
            remoteCardView.setText(formatRecap("REMOTE DEVICE", peerDevice, summary));
            updateSyncButtons();
        });
    }

    @Override
    public void onTransferComplete(boolean received) {
        main.post(() -> {
            refreshLocal();
            setStatus(received
                    ? "Save received and written! Reload or return to title screen to play it."
                    : "Save sent and verified by remote device!", true, false);
        });
    }

    @Override
    public void onDisconnected(String reason) {
        main.post(() -> {
            connected = false;
            remoteSummary = null;
            codeBox.setVisibility(View.GONE);
            verifyBox.setVisibility(View.GONE);
            syncActionsBox.setVisibility(View.GONE);
            disconnectBtn.setVisibility(View.GONE);
            remoteCardView.setText("REMOTE DEVICE\nNot connected.");
            setStatus("Session ended: " + reason, false, false);
        });
    }
}
