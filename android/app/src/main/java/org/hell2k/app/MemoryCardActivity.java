// SPDX-License-Identifier: MIT
// Standalone Activity wrapper for MemoryCardView (opened from LauncherActivity).
package org.hell2k.app;

import android.app.Activity;
import android.content.SharedPreferences;
import android.os.Bundle;
import android.view.KeyEvent;

import java.io.File;

public class MemoryCardActivity extends Activity {
    private MemoryCardView view;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        SharedPreferences prefs = getSharedPreferences(LauncherActivity.PREFS_NAME, MODE_PRIVATE);
        boolean debugMode = prefs.getBoolean(LauncherActivity.PREF_DEBUG_MODE, false);
        if (debugMode) {
            finish();
            return;
        }
        File ms0Dir = GameFiles.ms0Dir(this, false);
        view = new MemoryCardView(this, ms0Dir, this::finish);
        setContentView(view);
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK || event.getKeyCode() == KeyEvent.KEYCODE_BUTTON_B) {
            if (event.getAction() == KeyEvent.ACTION_UP && view != null) {
                view.handleBackPress();
            }
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    protected void onDestroy() {
        if (view != null) {
            view.shutdown();
            view = null;
        }
        super.onDestroy();
    }
}
