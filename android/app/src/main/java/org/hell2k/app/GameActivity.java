// SPDX-License-Identifier: AGPL-3.0-only
package org.hell2k.app;

import android.content.Intent;
import android.content.SharedPreferences;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.RelativeLayout;

import org.json.JSONObject;
import org.libsdl.app.SDLActivity;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.Iterator;
import java.util.List;
import java.util.Map;

public class GameActivity extends SDLActivity {
    private boolean leavingToMenu = false;
    private final Handler hudHandler = new Handler(Looper.getMainLooper());
    private TouchOverlayView overlayView;
    private MemoryCardView memoryCardView;
    private boolean showFps = false;
    private String lastOverlayId = null;
    private TouchOverlayView.ControlProfile defaultProfile = new TouchOverlayView.ControlProfile();
    private final Map<String, TouchOverlayView.ControlProfile> overlayProfiles = new HashMap<>();

    private static native void nativeSetTouchInput(int buttons, int lx, int ly);
    private static native void nativeRequestExit();
    private static native int nativeGetFps();
    private static native int nativeGetJitBlocks();
    private static native String nativeGetActiveOverlay();
    private static native boolean nativeHasGamepad();
    private static native boolean nativeConsumeSaveSyncRequested();
    private static native void nativeSetPaused(boolean paused);
    private static native void nativeRequestReload();

    private final Runnable hudPoller = new Runnable() {
        @Override
        public void run() {
            if (isFinishing() || leavingToMenu) return;
            if (overlayView != null) {
                try {
                    if (showFps) {
                        overlayView.setFps(nativeGetFps(), nativeGetJitBlocks());
                    }
                    overlayView.setGamepadConnected(nativeHasGamepad());
                    if (nativeConsumeSaveSyncRequested()) {
                        openMemoryCardOverlay();
                    }
                    String ov = nativeGetActiveOverlay();
                    if (ov == null) ov = "";
                    if (!ov.equals(lastOverlayId)) {
                        lastOverlayId = ov;
                        TouchOverlayView.ControlProfile prof = overlayProfiles.get(ov);
                        overlayView.setControlProfile(prof != null ? prof : defaultProfile);
                    }
                } catch (UnsatisfiedLinkError ignored) {
                }
            }
            hudHandler.postDelayed(this, 400);
        }
    };

    private static TouchOverlayView.ControlProfile parseProfile(JSONObject obj, TouchOverlayView.ControlProfile base) {
        TouchOverlayView.ControlProfile p = new TouchOverlayView.ControlProfile();
        p.dpad = obj.optBoolean("dpad", base.dpad);
        p.analog = obj.optBoolean("analog", base.analog);
        p.l = obj.optBoolean("l", base.l);
        p.r = obj.optBoolean("r", base.r);
        p.cross = obj.optBoolean("cross", base.cross);
        p.circle = obj.optBoolean("circle", base.circle);
        p.square = obj.optBoolean("square", base.square);
        p.triangle = obj.optBoolean("triangle", base.triangle);
        p.startSelect = obj.optBoolean("start_select", base.startSelect);
        return p;
    }

    private void loadControlProfiles() {
        try (InputStream is = getAssets().open("controls.json")) {
            ByteArrayOutputStream bos = new ByteArrayOutputStream();
            byte[] buf = new byte[4096];
            int n;
            while ((n = is.read(buf)) > 0) bos.write(buf, 0, n);
            JSONObject root = new JSONObject(new String(bos.toByteArray(), StandardCharsets.UTF_8));
            JSONObject def = root.optJSONObject("default");
            if (def != null) {
                defaultProfile = parseProfile(def, defaultProfile);
            }
            JSONObject ovs = root.optJSONObject("overlays");
            if (ovs != null) {
                Iterator<String> keys = ovs.keys();
                while (keys.hasNext()) {
                    String k = keys.next();
                    JSONObject o = ovs.optJSONObject(k);
                    if (o != null) {
                        overlayProfiles.put(k, parseProfile(o, defaultProfile));
                    }
                }
            }
        } catch (Exception ignored) {
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        if (!GameFiles.isReady(this)) {
            super.onCreate(savedInstanceState);
            leavingToMenu = true;
            startActivity(new Intent(this, LauncherActivity.class));
            finish();
            return;
        }
        SharedPreferences prefs = getSharedPreferences(LauncherActivity.PREFS_NAME, MODE_PRIVATE);
        showFps = prefs.getBoolean(LauncherActivity.PREF_SHOW_FPS, false);
        loadControlProfiles();
        super.onCreate(savedInstanceState);

        if (mLayout != null) {
            overlayView = new TouchOverlayView(this, new TouchOverlayView.Listener() {
                @Override
                public void onInputChanged(int buttons, int lx, int ly) {
                    try {
                        nativeSetTouchInput(buttons, lx, ly);
                    } catch (UnsatisfiedLinkError ignored) {
                    }
                }

                @Override
                public void onMenuRequested() {
                    requestExitToLauncher();
                }
            });
            overlayView.setShowFps(showFps);
            overlayView.setControlProfile(defaultProfile);
            RelativeLayout.LayoutParams lp = new RelativeLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.MATCH_PARENT
            );
            mLayout.addView(overlayView, lp);
            overlayView.bringToFront();
            hudHandler.postDelayed(hudPoller, 400);
        }
    }

    private void openMemoryCardOverlay() {
        if (memoryCardView != null || mLayout == null) return;
        try {
            nativeSetTouchInput(0, 128, 128);
            nativeSetPaused(true);
        } catch (UnsatisfiedLinkError ignored) {
        }
        if (overlayView != null) {
            overlayView.setVisibility(View.GONE);
        }
        if (mSurface != null) {
            mSurface.setFocusable(false);
            mSurface.setFocusableInTouchMode(false);
        }
        SharedPreferences prefs = getSharedPreferences(LauncherActivity.PREFS_NAME, MODE_PRIVATE);
        boolean debugMode = prefs.getBoolean(LauncherActivity.PREF_DEBUG_MODE, false);
        memoryCardView = new MemoryCardView(this, GameFiles.ms0Dir(this, debugMode), this::closeMemoryCardOverlay);
        RelativeLayout.LayoutParams lp = new RelativeLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT
        );
        mLayout.addView(memoryCardView, lp);
        memoryCardView.bringToFront();
        memoryCardView.requestFocus();
    }

    private void closeMemoryCardOverlay() {
        boolean shouldReload = false;
        if (memoryCardView != null) {
            shouldReload = memoryCardView.wasSaveModified();
            memoryCardView.shutdown();
            if (mLayout != null) {
                mLayout.removeView(memoryCardView);
            }
            memoryCardView = null;
        }
        if (overlayView != null) {
            overlayView.setVisibility(View.VISIBLE);
        }
        if (mSurface != null) {
            mSurface.setFocusable(true);
            mSurface.setFocusableInTouchMode(true);
            mSurface.requestFocus();
        }
        try {
            if (shouldReload) {
                nativeRequestReload();
            }
            nativeSetPaused(false);
        } catch (UnsatisfiedLinkError ignored) {
        }
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (memoryCardView != null) {
            if (event.getKeyCode() == KeyEvent.KEYCODE_BACK
                    || event.getKeyCode() == KeyEvent.KEYCODE_BUTTON_B) {
                if (event.getAction() == KeyEvent.ACTION_UP) {
                    memoryCardView.handleBackPress();
                }
                return true;
            }
            // Route gamepad / keyboard events through Window focus traversal to MemoryCardView (bypassing SDL).
            return getWindow().superDispatchKeyEvent(event);
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    protected void onDestroy() {
        hudHandler.removeCallbacks(hudPoller);
        if (memoryCardView != null) {
            memoryCardView.shutdown();
            memoryCardView = null;
        }
        try {
            nativeSetPaused(false);
        } catch (UnsatisfiedLinkError ignored) {
        }
        super.onDestroy();
    }

    private void requestExitToLauncher() {
        try {
            nativeSetTouchInput(0, 128, 128);
            nativeRequestExit();
        } catch (UnsatisfiedLinkError ignored) {
        }
        getWindow().getDecorView().postDelayed(() -> {
            if (!isFinishing() && !leavingToMenu) {
                openLauncher();
                super.finish();
            }
        }, 1000);
    }

    private void openLauncher() {
        if (leavingToMenu) return;
        leavingToMenu = true;
        Intent intent = new Intent(this, LauncherActivity.class);
        intent.setAction(LauncherActivity.ACTION_GAME_EXITED);
        intent.addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP | Intent.FLAG_ACTIVITY_SINGLE_TOP);
        startActivity(intent);
    }

    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL3", "main" };
    }

    @Override
    protected String[] getArguments() {
        SharedPreferences prefs = getSharedPreferences(LauncherActivity.PREFS_NAME, MODE_PRIVATE);
        boolean skipIntro = prefs.getBoolean(LauncherActivity.PREF_SKIP_INTRO, false);
        boolean debugMode = prefs.getBoolean(LauncherActivity.PREF_DEBUG_MODE, false);
        boolean hdScale = prefs.getBoolean(LauncherActivity.PREF_HD_SCALE, false);
        boolean fpsOn = prefs.getBoolean(LauncherActivity.PREF_SHOW_FPS, false);
        boolean jitOn = prefs.getBoolean(LauncherActivity.PREF_ENABLE_JIT, true);

        List<String> args = new ArrayList<>();
        args.add("--disc");
        args.add(GameFiles.discDir(this).getAbsolutePath());
        args.add("--ms");
        args.add(GameFiles.ms0Dir(this, debugMode).getAbsolutePath());
        args.add(skipIntro ? "--skip-intro" : "--no-skip-intro");
        args.add(fpsOn ? "--show-fps" : "--no-fps");
        args.add(jitOn ? "--jit" : "--no-jit");
        args.add("--scale");
        args.add(hdScale ? "2" : "1");
        if (debugMode) {
            args.add("--debug");
        }
        return args.toArray(new String[0]);
    }

    @Override
    public void finish() {
        if (!leavingToMenu && mSDLMainFinished) {
            openLauncher();
        }
        super.finish();
    }
}
