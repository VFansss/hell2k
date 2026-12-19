// SPDX-License-Identifier: AGPL-3.0-only
package org.hell2k.app;

import android.content.Intent;
import android.os.Bundle;
import android.view.ViewGroup;
import android.widget.RelativeLayout;

import org.libsdl.app.SDLActivity;

public class GameActivity extends SDLActivity {
    private boolean leavingToMenu = false;

    private static native void nativeSetTouchInput(int buttons, int lx, int ly);
    private static native void nativeRequestExit();

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        if (!GameFiles.isReady(this)) {
            super.onCreate(savedInstanceState);
            leavingToMenu = true;
            startActivity(new Intent(this, LauncherActivity.class));
            finish();
            return;
        }
        super.onCreate(savedInstanceState);

        if (mLayout != null) {
            TouchOverlayView overlay = new TouchOverlayView(this, new TouchOverlayView.Listener() {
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
            RelativeLayout.LayoutParams lp = new RelativeLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.MATCH_PARENT
            );
            mLayout.addView(overlay, lp);
            overlay.bringToFront();
        }
    }

    private void requestExitToLauncher() {
        try {
            nativeSetTouchInput(0, 128, 128);
            nativeRequestExit();
        } catch (UnsatisfiedLinkError ignored) {
        }
        // Let SDL's main loop exit cleanly so SDL_Quit() finishes before returning to LauncherActivity.
        // Fallback after 1s in case native main was not yet running.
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
        return new String[] {
            "--disc", GameFiles.discDir(this).getAbsolutePath(),
            "--ms", GameFiles.ms0Dir(this).getAbsolutePath()
        };
    }

    @Override
    public void finish() {
        if (!leavingToMenu && mSDLMainFinished) {
            openLauncher();
        }
        super.finish();
    }
}
