// SPDX-License-Identifier: AGPL-3.0-only
package org.hell2k.app;

import android.content.Intent;
import android.content.SharedPreferences;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.ViewGroup;
import android.widget.RelativeLayout;

import org.libsdl.app.SDLActivity;

import java.util.ArrayList;
import java.util.List;

public class GameActivity extends SDLActivity {
    private boolean leavingToMenu = false;
    private final Handler fpsHandler = new Handler(Looper.getMainLooper());
    private TouchOverlayView overlayView;
    private boolean showFps = true;

    private static native void nativeSetTouchInput(int buttons, int lx, int ly);
    private static native void nativeRequestExit();
    private static native int nativeGetFps();

    private final Runnable fpsPoller = new Runnable() {
        @Override
        public void run() {
            if (isFinishing() || leavingToMenu) return;
            if (overlayView != null && showFps) {
                try {
                    overlayView.setFps(nativeGetFps());
                } catch (UnsatisfiedLinkError ignored) {
                }
            }
            fpsHandler.postDelayed(this, 500);
        }
    };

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
        showFps = prefs.getBoolean(LauncherActivity.PREF_SHOW_FPS, true);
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
            RelativeLayout.LayoutParams lp = new RelativeLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.MATCH_PARENT
            );
            mLayout.addView(overlayView, lp);
            overlayView.bringToFront();
            if (showFps) {
                fpsHandler.postDelayed(fpsPoller, 500);
            }
        }
    }

    @Override
    protected void onDestroy() {
        fpsHandler.removeCallbacks(fpsPoller);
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
        boolean skipIntro = prefs.getBoolean(LauncherActivity.PREF_SKIP_INTRO, true);
        boolean debugMode = prefs.getBoolean(LauncherActivity.PREF_DEBUG_MODE, false);
        boolean hdScale = prefs.getBoolean(LauncherActivity.PREF_HD_SCALE, false);
        boolean fpsOn = prefs.getBoolean(LauncherActivity.PREF_SHOW_FPS, true);

        List<String> args = new ArrayList<>();
        args.add("--disc");
        args.add(GameFiles.discDir(this).getAbsolutePath());
        args.add("--ms");
        args.add(GameFiles.ms0Dir(this).getAbsolutePath());
        args.add(skipIntro ? "--skip-intro" : "--no-skip-intro");
        args.add(fpsOn ? "--show-fps" : "--no-fps");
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
