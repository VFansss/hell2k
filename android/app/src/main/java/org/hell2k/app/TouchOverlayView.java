// SPDX-License-Identifier: AGPL-3.0-only
package org.hell2k.app;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RectF;
import android.view.MotionEvent;
import android.view.View;

public final class TouchOverlayView extends View {
    // PSP SceCtrlButtons bitmasks (matching src/host/kernel.hpp).
    private static final int BTN_SELECT   = 0x0001;
    private static final int BTN_START    = 0x0008;
    private static final int BTN_UP       = 0x0010;
    private static final int BTN_RIGHT    = 0x0020;
    private static final int BTN_DOWN     = 0x0040;
    private static final int BTN_LEFT     = 0x0080;
    private static final int BTN_L        = 0x0100;
    private static final int BTN_R        = 0x0200;
    private static final int BTN_TRIANGLE = 0x1000;
    private static final int BTN_CIRCLE   = 0x2000;
    private static final int BTN_CROSS    = 0x4000;
    private static final int BTN_SQUARE   = 0x8000;

    public interface Listener {
        void onInputChanged(int buttons, int lx, int ly);
        void onMenuRequested();
    }

    private final Listener listener;
    private final float dp;

    private final Paint fillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint activeFillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint strokePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint textPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint menuFillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);

    private boolean padVisible = true;
    private boolean showFps = true;
    private int currentFps = 0;
    private int currentButtons = 0;

    // Layout geometry (recomputed on size change).
    private final RectF menuRect = new RectF();
    private final RectF padToggleRect = new RectF();
    private final RectF fpsRect = new RectF();
    private final RectF lRect = new RectF();
    private final RectF rRect = new RectF();
    private final RectF selectRect = new RectF();
    private final RectF startRect = new RectF();

    private float dpadCx, dpadCy, dpadRadius;
    private float faceCx, faceCy, faceOrbit, faceBtnR;

    public TouchOverlayView(Context context, Listener listener) {
        super(context);
        this.listener = listener;
        this.dp = context.getResources().getDisplayMetrics().density;

        fillPaint.setStyle(Paint.Style.FILL);
        fillPaint.setColor(Color.argb(90, 20, 24, 34));

        activeFillPaint.setStyle(Paint.Style.FILL);
        activeFillPaint.setColor(Color.argb(180, 74, 158, 255));

        menuFillPaint.setStyle(Paint.Style.FILL);
        menuFillPaint.setColor(Color.argb(155, 196, 48, 60));

        strokePaint.setStyle(Paint.Style.STROKE);
        strokePaint.setStrokeWidth(1.5f * dp);
        strokePaint.setColor(Color.argb(175, 235, 240, 255));

        textPaint.setColor(Color.WHITE);
        textPaint.setTextAlign(Paint.Align.CENTER);
        textPaint.setFakeBoldText(true);
    }

    public void setShowFps(boolean show) {
        this.showFps = show;
        invalidate();
    }

    public void setFps(int fps) {
        if (this.currentFps != fps) {
            this.currentFps = fps;
            if (showFps) invalidate();
        }
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        float margin = 14f * dp;
        float topY = 12f * dp;
        float pillH = 34f * dp;
        float menuW = 86f * dp;
        float toggleW = 64f * dp;
        float fpsW = 72f * dp;

        padToggleRect.set(margin, topY, margin + toggleW, topY + pillH);
        fpsRect.set((w - fpsW) * 0.5f, topY, (w + fpsW) * 0.5f, topY + pillH);
        menuRect.set(w - margin - menuW, topY, w - margin, topY + pillH);

        float shoulderW = 84f * dp;
        float shoulderH = 38f * dp;
        float shoulderY = topY + pillH + 10f * dp;
        lRect.set(margin, shoulderY, margin + shoulderW, shoulderY + shoulderH);
        rRect.set(w - margin - shoulderW, shoulderY, w - margin, shoulderY + shoulderH);

        float unit = Math.min(w, h);
        dpadRadius = Math.max(54f * dp, Math.min(76f * dp, unit * 0.21f));
        dpadCx = margin + dpadRadius + 12f * dp;
        dpadCy = h - margin - dpadRadius - 12f * dp;

        faceBtnR = Math.max(24f * dp, Math.min(32f * dp, unit * 0.088f));
        faceOrbit = faceBtnR * 1.55f;
        faceCx = w - margin - faceOrbit - faceBtnR - 8f * dp;
        faceCy = h - margin - faceOrbit - faceBtnR - 8f * dp;

        float ssW = 74f * dp;
        float ssH = 30f * dp;
        float ssGap = 16f * dp;
        float ssY = h - margin - ssH;
        selectRect.set(w * 0.5f - ssW - ssGap * 0.5f, ssY, w * 0.5f - ssGap * 0.5f, ssY + ssH);
        startRect.set(w * 0.5f + ssGap * 0.5f, ssY, w * 0.5f + ssW + ssGap * 0.5f, ssY + ssH);
    }

    @Override
    protected void onDraw(Canvas c) {
        super.onDraw(c);
        float corner = 16f * dp;

        // Always draw top bar pills (PAD toggle, optional FPS badge, MENU/close).
        drawPill(c, padToggleRect, corner, padVisible ? "PAD ON" : "PAD", false, fillPaint, 11f * dp);
        if (showFps) {
            drawPill(c, fpsRect, corner, currentFps > 0 ? (currentFps + " FPS") : "-- FPS", false, fillPaint, 11f * dp);
        }
        drawPill(c, menuRect, corner, "MENU  \u2715", false, menuFillPaint, 12f * dp);

        if (!padVisible) return;

        // Shoulders + Start/Select
        drawPill(c, lRect, 12f * dp, "L", (currentButtons & BTN_L) != 0, fillPaint, 14f * dp);
        drawPill(c, rRect, 12f * dp, "R", (currentButtons & BTN_R) != 0, fillPaint, 14f * dp);
        drawPill(c, selectRect, 14f * dp, "SELECT", (currentButtons & BTN_SELECT) != 0, fillPaint, 11f * dp);
        drawPill(c, startRect, 14f * dp, "START", (currentButtons & BTN_START) != 0, fillPaint, 11f * dp);

        // D-Pad outer circle + directional arms
        c.drawCircle(dpadCx, dpadCy, dpadRadius, fillPaint);
        c.drawCircle(dpadCx, dpadCy, dpadRadius, strokePaint);
        float armW = dpadRadius * 0.38f;
        float armLen = dpadRadius * 0.86f;
        drawDpadArm(c, dpadCx - armW * 0.5f, dpadCy - armLen, dpadCx + armW * 0.5f, dpadCy - armW * 0.45f, (currentButtons & BTN_UP) != 0, "\u25B2");
        drawDpadArm(c, dpadCx - armW * 0.5f, dpadCy + armW * 0.45f, dpadCx + armW * 0.5f, dpadCy + armLen, (currentButtons & BTN_DOWN) != 0, "\u25BC");
        drawDpadArm(c, dpadCx - armLen, dpadCy - armW * 0.5f, dpadCx - armW * 0.45f, dpadCy + armW * 0.5f, (currentButtons & BTN_LEFT) != 0, "\u25C0");
        drawDpadArm(c, dpadCx + armW * 0.45f, dpadCy - armW * 0.5f, dpadCx + armLen, dpadCy + armW * 0.5f, (currentButtons & BTN_RIGHT) != 0, "\u25B6");

        // PSP Face Buttons (Triangle, Circle, Cross, Square)
        drawFaceButton(c, faceCx, faceCy - faceOrbit, "\u25B3", Color.rgb(90, 220, 150), (currentButtons & BTN_TRIANGLE) != 0);
        drawFaceButton(c, faceCx + faceOrbit, faceCy, "\u25CB", Color.rgb(255, 110, 110), (currentButtons & BTN_CIRCLE) != 0);
        drawFaceButton(c, faceCx, faceCy + faceOrbit, "\u00D7", Color.rgb(120, 180, 255), (currentButtons & BTN_CROSS) != 0);
        drawFaceButton(c, faceCx - faceOrbit, faceCy, "\u25A1", Color.rgb(235, 130, 215), (currentButtons & BTN_SQUARE) != 0);
    }

    private void drawPill(Canvas c, RectF r, float radius, String label, boolean active, Paint bg, float textSize) {
        c.drawRoundRect(r, radius, radius, active ? activeFillPaint : bg);
        c.drawRoundRect(r, radius, radius, strokePaint);
        textPaint.setTextSize(textSize);
        textPaint.setColor(Color.WHITE);
        Paint.FontMetrics fm = textPaint.getFontMetrics();
        float y = r.centerY() - (fm.ascent + fm.descent) * 0.5f;
        c.drawText(label, r.centerX(), y, textPaint);
    }

    private void drawDpadArm(Canvas c, float l, float t, float r, float b, boolean active, String glyph) {
        RectF rect = new RectF(l, t, r, b);
        c.drawRoundRect(rect, 6f * dp, 6f * dp, active ? activeFillPaint : fillPaint);
        textPaint.setTextSize(13f * dp);
        textPaint.setColor(active ? Color.WHITE : Color.argb(200, 230, 235, 245));
        Paint.FontMetrics fm = textPaint.getFontMetrics();
        float y = rect.centerY() - (fm.ascent + fm.descent) * 0.5f;
        c.drawText(glyph, rect.centerX(), y, textPaint);
    }

    private void drawFaceButton(Canvas c, float cx, float cy, String glyph, int accent, boolean active) {
        c.drawCircle(cx, cy, faceBtnR, active ? activeFillPaint : fillPaint);
        c.drawCircle(cx, cy, faceBtnR, strokePaint);
        textPaint.setTextSize(19f * dp);
        textPaint.setColor(active ? Color.WHITE : accent);
        Paint.FontMetrics fm = textPaint.getFontMetrics();
        float y = cy - (fm.ascent + fm.descent) * 0.5f;
        c.drawText(glyph, cx, y, textPaint);
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        int action = event.getActionMasked();
        int actionIndex = event.getActionIndex();

        // Handle top-bar tap actions on pointer down.
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
            float x = event.getX(actionIndex);
            float y = event.getY(actionIndex);
            if (menuRect.contains(x, y)) {
                if (listener != null) listener.onMenuRequested();
                return true;
            }
            if (padToggleRect.contains(x, y)) {
                padVisible = !padVisible;
                if (!padVisible && currentButtons != 0) {
                    currentButtons = 0;
                    if (listener != null) listener.onInputChanged(0, 128, 128);
                }
                invalidate();
                return true;
            }
        }

        if (!padVisible) {
            return false;
        }

        int buttons = 0;
        boolean hitAny = false;
        int count = event.getPointerCount();
        for (int i = 0; i < count; i++) {
            if ((action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP) && i == actionIndex) {
                continue;
            }
            if (action == MotionEvent.ACTION_CANCEL) {
                continue;
            }
            float x = event.getX(i);
            float y = event.getY(i);

            if (lRect.contains(x, y)) { buttons |= BTN_L; hitAny = true; continue; }
            if (rRect.contains(x, y)) { buttons |= BTN_R; hitAny = true; continue; }
            if (selectRect.contains(x, y)) { buttons |= BTN_SELECT; hitAny = true; continue; }
            if (startRect.contains(x, y)) { buttons |= BTN_START; hitAny = true; continue; }

            // D-Pad hit test (generous radius for comfortable thumb movement)
            float dx = x - dpadCx;
            float dy = y - dpadCy;
            float dist2 = dx * dx + dy * dy;
            float maxR = dpadRadius * 1.25f;
            if (dist2 <= maxR * maxR) {
                hitAny = true;
                float deadzone = dpadRadius * 0.22f;
                if (dist2 >= deadzone * deadzone) {
                    double angle = Math.atan2(dy, dx); // -PI..PI
                    if (angle > -Math.PI * 0.875 && angle < -Math.PI * 0.125) buttons |= BTN_UP;
                    if (angle > Math.PI * 0.125 && angle < Math.PI * 0.875) buttons |= BTN_DOWN;
                    if (angle > -Math.PI * 0.375 && angle < Math.PI * 0.375) buttons |= BTN_RIGHT;
                    if (angle > Math.PI * 0.625 || angle < -Math.PI * 0.625) buttons |= BTN_LEFT;
                }
                continue;
            }

            // Face buttons hit test
            float hitR = faceBtnR * 1.35f;
            float hitR2 = hitR * hitR;
            if (distSq(x, y, faceCx, faceCy - faceOrbit) <= hitR2) { buttons |= BTN_TRIANGLE; hitAny = true; }
            if (distSq(x, y, faceCx + faceOrbit, faceCy) <= hitR2) { buttons |= BTN_CIRCLE; hitAny = true; }
            if (distSq(x, y, faceCx, faceCy + faceOrbit) <= hitR2) { buttons |= BTN_CROSS; hitAny = true; }
            if (distSq(x, y, faceCx - faceOrbit, faceCy) <= hitR2) { buttons |= BTN_SQUARE; hitAny = true; }
        }

        if (buttons != currentButtons) {
            currentButtons = buttons;
            if (listener != null) listener.onInputChanged(currentButtons, 128, 128);
            invalidate();
        }
        return hitAny || currentButtons != 0 || action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL;
    }

    private static float distSq(float x1, float y1, float x2, float y2) {
        float dx = x1 - x2;
        float dy = y1 - y2;
        return dx * dx + dy * dy;
    }
}
