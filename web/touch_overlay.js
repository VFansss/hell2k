// SPDX-License-Identifier: MIT
// Unified Canvas Touch Overlay for hell2k Web — 1:1 visual & ergonomic parity with Android TouchOverlayView.java.
// Reads the shared config/controls.json single source of truth so LITE mode shows only the buttons needed
// by the active minigame/tool, auto-hides on physical gamepad, and provides a neutral 650 ms HOLD MENU pill.
(function () {
  'use strict';

  var BTN_SELECT   = 0x0001;
  var BTN_START    = 0x0008;
  var BTN_UP       = 0x0010;
  var BTN_RIGHT    = 0x0020;
  var BTN_DOWN     = 0x0040;
  var BTN_LEFT     = 0x0080;
  var BTN_L        = 0x0100;
  var BTN_R        = 0x0200;
  var BTN_TRIANGLE = 0x1000;
  var BTN_CIRCLE   = 0x2000;
  var BTN_CROSS    = 0x4000;
  var BTN_SQUARE   = 0x8000;
  var MENU_HOLD_MS = 650;

  function defaultProfile() {
    return {
      dpad: true, analog: false, l: false, r: false,
      cross: true, circle: true, square: false, triangle: false,
      start_select: true
    };
  }

  function mergeProfile(obj, base) {
    var b = base || defaultProfile();
    if (!obj) return Object.assign({}, b);
    return {
      dpad: obj.dpad !== undefined ? !!obj.dpad : b.dpad,
      analog: obj.analog !== undefined ? !!obj.analog : b.analog,
      l: obj.l !== undefined ? !!obj.l : b.l,
      r: obj.r !== undefined ? !!obj.r : b.r,
      cross: obj.cross !== undefined ? !!obj.cross : b.cross,
      circle: obj.circle !== undefined ? !!obj.circle : b.circle,
      square: obj.square !== undefined ? !!obj.square : b.square,
      triangle: obj.triangle !== undefined ? !!obj.triangle : b.triangle,
      start_select: obj.start_select !== undefined ? !!obj.start_select : b.start_select
    };
  }

  function inRect(r, x, y, pad) {
    var p = pad || 0;
    return x >= r.l - p && x <= r.r + p && y >= r.t - p && y <= r.b + p;
  }

  function roundRectPath(ctx, l, t, r, b, rad) {
    var w = r - l, h = b - t;
    var rr = Math.min(rad, w * 0.5, h * 0.5);
    ctx.beginPath();
    ctx.moveTo(l + rr, t);
    ctx.arcTo(r, t, r, b, rr);
    ctx.arcTo(r, b, l, b, rr);
    ctx.arcTo(l, b, l, t, rr);
    ctx.arcTo(l, t, r, t, rr);
    ctx.closePath();
  }

  function createTouchOverlay(canvas, opts) {
    opts = opts || {};
    var ctx = canvas.getContext('2d');
    var padMode = opts.initialMode === 'FULL' ? 'FULL' : 'LITE';
    var showFps = !!opts.showFps;
    var gamepadConnected = false;
    var currentFpsText = '-- FPS';
    var baseProfile = defaultProfile();
    var overlayProfiles = {};
    var activeProfile = baseProfile;
    var activeOverlayId = '';

    var currentButtons = 0;
    var currentLx = 128;
    var currentLy = 128;

    var analogPointerId = null;
    var menuPointerId = null;
    var menuHoldStartMs = 0;
    var menuHoldTriggered = false;
    var activePointers = new Map(); // id -> { x, y }
    var holdRaf = 0;

    // Layout geometry (CSS pixels)
    var W = 0, H = 0, dpr = 1;
    var padToggleRect = { l: 0, t: 0, r: 0, b: 0 };
    var fpsRect       = { l: 0, t: 0, r: 0, b: 0 };
    var menuRect      = { l: 0, t: 0, r: 0, b: 0 };
    var lRect         = { l: 0, t: 0, r: 0, b: 0 };
    var rRect         = { l: 0, t: 0, r: 0, b: 0 };
    var selectRect    = { l: 0, t: 0, r: 0, b: 0 };
    var startRect     = { l: 0, t: 0, r: 0, b: 0 };
    var dpadCx = 0, dpadCy = 0, dpadRadius = 56;
    var analogCx = 0, analogCy = 0, analogRadius = 30, analogThumbR = 13;
    var faceCx = 0, faceCy = 0, faceOrbit = 40, faceBtnR = 26;

    function isPadVisible() { return !gamepadConnected; }
    function isFull() { return padMode === 'FULL'; }
    function isDpadEnabled() { return isFull() || activeProfile.dpad; }
    function isAnalogEnabled() { return isFull() || activeProfile.analog; }
    function isLEnabled() { return isFull() || activeProfile.l; }
    function isREnabled() { return isFull() || activeProfile.r; }
    function isCrossEnabled() { return isFull() || activeProfile.cross; }
    function isCircleEnabled() { return isFull() || activeProfile.circle; }
    function isSquareEnabled() { return isFull() || activeProfile.square; }
    function isTriangleEnabled() { return isFull() || activeProfile.triangle; }
    function isStartSelectEnabled() { return isFull() || activeProfile.start_select; }

    function notifyInput() {
      if (opts.onInputChanged) opts.onInputChanged(currentButtons, currentLx, currentLy);
    }

    function computeLayout() {
      W = window.innerWidth;
      H = window.innerHeight;
      dpr = Math.min(window.devicePixelRatio || 1, 3);
      canvas.width = Math.max(1, Math.round(W * dpr));
      canvas.height = Math.max(1, Math.round(H * dpr));
      canvas.style.width = W + 'px';
      canvas.style.height = H + 'px';

      var portrait = H > W;
      var margin = 14;
      var topY = portrait ? 16 : 10;
      var pillH = 34;
      var menuW = 96;
      var toggleW = 64;
      var fpsW = 140;

      padToggleRect = { l: margin, t: topY, r: margin + toggleW, b: topY + pillH };
      fpsRect       = { l: (W - fpsW) * 0.5, t: topY, r: (W + fpsW) * 0.5, b: topY + pillH };
      menuRect      = { l: W - margin - menuW, t: topY, r: W - margin, b: topY + pillH };

      var shoulderW = 84;
      var shoulderH = 38;
      var shoulderY = topY + pillH + 10;
      lRect = { l: margin, t: shoulderY, r: margin + shoulderW, b: shoulderY + shoulderH };
      rRect = { l: W - margin - shoulderW, t: shoulderY, r: W - margin, b: shoulderY + shoulderH };

      var unit = Math.min(W, H);
      var ssW = 74;
      var ssH = 30;
      var ssGap = 16;

      if (portrait) {
        // Exact same raised portrait geometry as Android TouchOverlayView.java:
        // 16:9 PSP viewport centered vertically, SELECT/START cleanly at bottom,
        // D-pad & face buttons centered in the open band beneath the viewport.
        var gameH = W * (272 / 480);
        var gameBottom = H * 0.5 + gameH * 0.5;
        var ssY = H - margin - ssH - 18;
        selectRect = { l: W * 0.5 - ssW - ssGap * 0.5, t: ssY, r: W * 0.5 - ssGap * 0.5, b: ssY + ssH };
        startRect  = { l: W * 0.5 + ssGap * 0.5, t: ssY, r: W * 0.5 + ssW + ssGap * 0.5, b: ssY + ssH };

        dpadRadius = Math.max(50, Math.min(68, unit * 0.185));
        faceBtnR   = Math.max(23, Math.min(30, unit * 0.082));
        faceOrbit  = faceBtnR * 1.52;

        var bandTop = gameBottom + 14;
        var bandBottom = ssY - 16;
        var clusterRadius = Math.max(dpadRadius, faceOrbit + faceBtnR);
        var controlsCy = (bandTop + bandBottom) * 0.5;
        var minCy = bandTop + clusterRadius;
        var maxCy = bandBottom - clusterRadius;
        if (minCy <= maxCy) {
          controlsCy = Math.max(minCy, Math.min(maxCy, controlsCy));
        } else {
          controlsCy = bandBottom - clusterRadius;
        }

        dpadCx = margin + dpadRadius + 6;
        dpadCy = controlsCy;
        faceCx = W - margin - faceOrbit - faceBtnR - 6;
        faceCy = controlsCy;

        analogRadius = Math.max(26, Math.min(34, unit * 0.095));
        analogThumbR = analogRadius * 0.44;
        analogCx = dpadCx + dpadRadius + analogRadius + 8;
        analogCy = Math.min(bandBottom - analogRadius, controlsCy + dpadRadius * 0.45);
      } else {
        dpadRadius = Math.max(52, Math.min(72, unit * 0.20));
        dpadCx = margin + dpadRadius + 12;
        dpadCy = H - margin - dpadRadius - 12;

        analogRadius = Math.max(30, Math.min(40, unit * 0.11));
        analogThumbR = analogRadius * 0.44;
        analogCx = dpadCx + dpadRadius + analogRadius + 14;
        analogCy = H - margin - analogRadius - 8;

        faceBtnR  = Math.max(24, Math.min(32, unit * 0.088));
        faceOrbit = faceBtnR * 1.55;
        faceCx = W - margin - faceOrbit - faceBtnR - 12;
        faceCy = H - margin - faceOrbit - faceBtnR - 12;

        var lsSsY = H - margin - ssH;
        selectRect = { l: W * 0.5 - ssW - ssGap * 0.5, t: lsSsY, r: W * 0.5 - ssGap * 0.5, b: lsSsY + ssH };
        startRect  = { l: W * 0.5 + ssGap * 0.5, t: lsSsY, r: W * 0.5 + ssW + ssGap * 0.5, b: lsSsY + ssH };
      }
      draw();
    }

    var FILL_BG     = 'rgba(20, 24, 34, 0.35)';
    var FILL_ACTIVE = 'rgba(74, 158, 255, 0.71)';
    var FILL_HOLD   = 'rgba(195, 215, 245, 0.73)';
    var STROKE_COL  = 'rgba(235, 240, 255, 0.69)';

    function drawPill(r, rad, label, active, fontSize) {
      roundRectPath(ctx, r.l, r.t, r.r, r.b, rad);
      ctx.fillStyle = active ? FILL_ACTIVE : FILL_BG;
      ctx.fill();
      ctx.strokeStyle = STROKE_COL;
      ctx.lineWidth = 1.5;
      ctx.stroke();

      ctx.fillStyle = '#ffffff';
      ctx.font = '700 ' + fontSize + 'px system-ui, -apple-system, "Segoe UI", sans-serif';
      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.fillText(label, (r.l + r.r) * 0.5, (r.t + r.b) * 0.5 + 0.5);
    }

    function drawDpadArm(l, t, r, b, active, glyph) {
      roundRectPath(ctx, l, t, r, b, 6);
      ctx.fillStyle = active ? FILL_ACTIVE : FILL_BG;
      ctx.fill();
      ctx.fillStyle = active ? '#ffffff' : 'rgba(230, 235, 245, 0.78)';
      ctx.font = '700 13px system-ui, -apple-system, sans-serif';
      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.fillText(glyph, (l + r) * 0.5, (t + b) * 0.5 + 0.5);
    }

    function drawFaceButton(cx, cy, glyph, accent, active) {
      ctx.beginPath();
      ctx.arc(cx, cy, faceBtnR, 0, Math.PI * 2);
      ctx.fillStyle = active ? FILL_ACTIVE : FILL_BG;
      ctx.fill();
      ctx.strokeStyle = STROKE_COL;
      ctx.lineWidth = 1.5;
      ctx.stroke();

      ctx.fillStyle = active ? '#ffffff' : accent;
      ctx.font = '700 19px system-ui, -apple-system, sans-serif';
      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.fillText(glyph, cx, cy + 0.5);
    }

    function getMenuHoldProgress() {
      if (menuPointerId === null) return 0;
      return Math.min(1, Math.max(0, (performance.now() - menuHoldStartMs) / MENU_HOLD_MS));
    }

    function scheduleHoldAnim() {
      if (holdRaf) return;
      holdRaf = requestAnimationFrame(function () {
        holdRaf = 0;
        draw();
      });
    }

    function draw() {
      if (!ctx || W === 0 || H === 0) return;
      ctx.save();
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
      ctx.clearRect(0, 0, W, H);

      var corner = 16;
      var minimalGamepadHud = gamepadConnected;

      if (!minimalGamepadHud) {
        drawPill(padToggleRect, corner, padMode, false, 11);
      }
      if (showFps) {
        drawPill(fpsRect, corner, currentFpsText, false, 10);
      }

      // Neutral HOLD MENU pill with smooth 650 ms left-to-right progress fill
      var holdProgress = getMenuHoldProgress();
      if (menuPointerId !== null && !menuHoldTriggered) {
        if (holdProgress >= 1) {
          menuHoldTriggered = true;
          menuPointerId = null;
          if (opts.onMenuRequested) opts.onMenuRequested();
        } else {
          scheduleHoldAnim();
        }
      }

      roundRectPath(ctx, menuRect.l, menuRect.t, menuRect.r, menuRect.b, corner);
      ctx.fillStyle = (minimalGamepadHud && holdProgress <= 0) ? 'rgba(20, 24, 34, 0.22)' : FILL_BG;
      ctx.fill();
      if (holdProgress > 0) {
        ctx.save();
        roundRectPath(ctx, menuRect.l, menuRect.t, menuRect.r, menuRect.b, corner);
        ctx.clip();
        ctx.fillStyle = FILL_HOLD;
        ctx.fillRect(menuRect.l, menuRect.t, (menuRect.r - menuRect.l) * holdProgress, menuRect.b - menuRect.t);
        ctx.restore();
      }
      roundRectPath(ctx, menuRect.l, menuRect.t, menuRect.r, menuRect.b, corner);
      ctx.strokeStyle = (minimalGamepadHud && holdProgress <= 0) ? 'rgba(235, 240, 255, 0.37)' : STROKE_COL;
      ctx.lineWidth = 1.5;
      ctx.stroke();

      ctx.fillStyle = holdProgress > 0.45
        ? 'rgb(18, 22, 34)'
        : (minimalGamepadHud ? 'rgba(255, 255, 255, 0.59)' : '#ffffff');
      ctx.font = '700 10.5px system-ui, -apple-system, "Segoe UI", sans-serif';
      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.fillText(holdProgress > 0 ? 'HOLD...' : 'HOLD MENU', (menuRect.l + menuRect.r) * 0.5, (menuRect.t + menuRect.b) * 0.5 + 0.5);

      if (!isPadVisible()) {
        ctx.restore();
        return;
      }

      if (isLEnabled()) drawPill(lRect, 12, 'L', (currentButtons & BTN_L) !== 0, 14);
      if (isREnabled()) drawPill(rRect, 12, 'R', (currentButtons & BTN_R) !== 0, 14);
      if (isStartSelectEnabled()) {
        drawPill(selectRect, 14, 'SELECT', (currentButtons & BTN_SELECT) !== 0, 11);
        drawPill(startRect, 14, 'START', (currentButtons & BTN_START) !== 0, 11);
      }

      if (isDpadEnabled()) {
        ctx.beginPath();
        ctx.arc(dpadCx, dpadCy, dpadRadius, 0, Math.PI * 2);
        ctx.fillStyle = FILL_BG;
        ctx.fill();
        ctx.strokeStyle = STROKE_COL;
        ctx.lineWidth = 1.5;
        ctx.stroke();
        var armW = dpadRadius * 0.38;
        var armLen = dpadRadius * 0.86;
        drawDpadArm(dpadCx - armW * 0.5, dpadCy - armLen, dpadCx + armW * 0.5, dpadCy - armW * 0.45, (currentButtons & BTN_UP) !== 0, '\u25B2');
        drawDpadArm(dpadCx - armW * 0.5, dpadCy + armW * 0.45, dpadCx + armW * 0.5, dpadCy + armLen, (currentButtons & BTN_DOWN) !== 0, '\u25BC');
        drawDpadArm(dpadCx - armLen, dpadCy - armW * 0.5, dpadCx - armW * 0.45, dpadCy + armW * 0.5, (currentButtons & BTN_LEFT) !== 0, '\u25C0');
        drawDpadArm(dpadCx + armW * 0.45, dpadCy - armW * 0.5, dpadCx + armLen, dpadCy + armW * 0.5, (currentButtons & BTN_RIGHT) !== 0, '\u25B6');
      }

      if (isAnalogEnabled()) {
        ctx.beginPath();
        ctx.arc(analogCx, analogCy, analogRadius, 0, Math.PI * 2);
        ctx.fillStyle = FILL_BG;
        ctx.fill();
        ctx.strokeStyle = STROKE_COL;
        ctx.lineWidth = 1.5;
        ctx.stroke();
        var nubX = analogCx + ((currentLx - 128) / 128) * (analogRadius - analogThumbR * 0.6);
        var nubY = analogCy + ((currentLy - 128) / 128) * (analogRadius - analogThumbR * 0.6);
        ctx.beginPath();
        ctx.arc(nubX, nubY, analogThumbR, 0, Math.PI * 2);
        ctx.fillStyle = analogPointerId !== null ? FILL_ACTIVE : FILL_BG;
        ctx.fill();
        ctx.strokeStyle = STROKE_COL;
        ctx.lineWidth = 1.5;
        ctx.stroke();
      }

      if (isTriangleEnabled()) drawFaceButton(faceCx, faceCy - faceOrbit, '\u25B3', 'rgb(90, 220, 150)', (currentButtons & BTN_TRIANGLE) !== 0);
      if (isCircleEnabled())   drawFaceButton(faceCx + faceOrbit, faceCy, '\u25CB', 'rgb(255, 110, 110)', (currentButtons & BTN_CIRCLE) !== 0);
      if (isCrossEnabled())    drawFaceButton(faceCx, faceCy + faceOrbit, '\u00D7', 'rgb(120, 180, 255)', (currentButtons & BTN_CROSS) !== 0);
      if (isSquareEnabled())   drawFaceButton(faceCx - faceOrbit, faceCy, '\u25A1', 'rgb(235, 130, 215)', (currentButtons & BTN_SQUARE) !== 0);

      ctx.restore();
    }

    function recomputeInput() {
      var buttons = 0, lx = 128, ly = 128;
      if (isPadVisible()) {
        activePointers.forEach(function (pt, id) {
          if (id === menuPointerId) return;
          var x = pt.x, y = pt.y;
          if (id === analogPointerId && isAnalogEnabled()) {
            var adx = x - analogCx, ady = y - analogCy;
            var adist = Math.hypot(adx, ady);
            if (adist > analogRadius) {
              adx = (adx / adist) * analogRadius;
              ady = (ady / adist) * analogRadius;
            }
            lx = Math.max(0, Math.min(255, Math.round(128 + (adx / analogRadius) * 127)));
            ly = Math.max(0, Math.min(255, Math.round(128 + (ady / analogRadius) * 127)));
            return;
          }
          if (isLEnabled() && inRect(lRect, x, y, 8)) { buttons |= BTN_L; return; }
          if (isREnabled() && inRect(rRect, x, y, 8)) { buttons |= BTN_R; return; }
          if (isStartSelectEnabled() && inRect(selectRect, x, y, 8)) { buttons |= BTN_SELECT; return; }
          if (isStartSelectEnabled() && inRect(startRect, x, y, 8)) { buttons |= BTN_START; return; }

          if (isDpadEnabled()) {
            var dx = x - dpadCx, dy = y - dpadCy;
            var hitD = dpadRadius * 1.25;
            if (dx * dx + dy * dy <= hitD * hitD) {
              var dead = dpadRadius * 0.22;
              if (Math.abs(dx) > dead || Math.abs(dy) > dead) {
                var angle = Math.atan2(dy, dx) * 180 / Math.PI;
                if (angle > -67.5 && angle < 67.5) buttons |= BTN_RIGHT;
                if (angle > 22.5 && angle < 157.5) buttons |= BTN_DOWN;
                if (angle > 112.5 || angle < -112.5) buttons |= BTN_LEFT;
                if (angle > -157.5 && angle < -22.5) buttons |= BTN_UP;
              }
              return;
            }
          }

          var fHit = faceBtnR * 1.25;
          var fHit2 = fHit * fHit;
          if (isTriangleEnabled() && ((x - faceCx) * (x - faceCx) + (y - (faceCy - faceOrbit)) * (y - (faceCy - faceOrbit)) <= fHit2)) buttons |= BTN_TRIANGLE;
          if (isCircleEnabled()   && ((x - (faceCx + faceOrbit)) * (x - (faceCx + faceOrbit)) + (y - faceCy) * (y - faceCy) <= fHit2)) buttons |= BTN_CIRCLE;
          if (isCrossEnabled()    && ((x - faceCx) * (x - faceCx) + (y - (faceCy + faceOrbit)) * (y - (faceCy + faceOrbit)) <= fHit2)) buttons |= BTN_CROSS;
          if (isSquareEnabled()   && ((x - (faceCx - faceOrbit)) * (x - (faceCx - faceOrbit)) + (y - faceCy) * (y - faceCy) <= fHit2)) buttons |= BTN_SQUARE;
        });
      }
      if (buttons !== currentButtons || lx !== currentLx || ly !== currentLy) {
        currentButtons = buttons;
        currentLx = lx;
        currentLy = ly;
        notifyInput();
      }
      draw();
    }

    function onTouchStart(e) {
      e.preventDefault();
      var rect = canvas.getBoundingClientRect();
      for (var i = 0; i < e.changedTouches.length; i++) {
        var t = e.changedTouches[i];
        var x = t.clientX - rect.left;
        var y = t.clientY - rect.top;
        if (inRect(menuRect, x, y, 4) && menuPointerId === null) {
          menuPointerId = t.identifier;
          menuHoldStartMs = performance.now();
          menuHoldTriggered = false;
          scheduleHoldAnim();
          continue;
        }
        if (!gamepadConnected && inRect(padToggleRect, x, y, 4)) {
          padMode = (padMode === 'LITE') ? 'FULL' : 'LITE';
          if (opts.onModeChanged) opts.onModeChanged(padMode);
          recomputeInput();
          continue;
        }
        if (isPadVisible() && isAnalogEnabled() && analogPointerId === null) {
          var adx = x - analogCx, ady = y - analogCy;
          var hitA = analogRadius * 1.35;
          if (adx * adx + ady * ady <= hitA * hitA) {
            analogPointerId = t.identifier;
          }
        }
        activePointers.set(t.identifier, { x: x, y: y });
      }
      recomputeInput();
    }

    function onTouchMove(e) {
      e.preventDefault();
      var rect = canvas.getBoundingClientRect();
      for (var i = 0; i < e.changedTouches.length; i++) {
        var t = e.changedTouches[i];
        var x = t.clientX - rect.left;
        var y = t.clientY - rect.top;
        if (t.identifier === menuPointerId) {
          if (!inRect(menuRect, x, y, 10)) {
            menuPointerId = null;
            menuHoldTriggered = false;
            draw();
          }
          continue;
        }
        if (activePointers.has(t.identifier)) {
          activePointers.set(t.identifier, { x: x, y: y });
        }
      }
      recomputeInput();
    }

    function onTouchEnd(e) {
      e.preventDefault();
      for (var i = 0; i < e.changedTouches.length; i++) {
        var id = e.changedTouches[i].identifier;
        if (id === menuPointerId) {
          menuPointerId = null;
          menuHoldTriggered = false;
        }
        if (id === analogPointerId) {
          analogPointerId = null;
        }
        activePointers.delete(id);
      }
      recomputeInput();
    }

    canvas.addEventListener('touchstart', onTouchStart, { passive: false });
    canvas.addEventListener('touchmove', onTouchMove, { passive: false });
    canvas.addEventListener('touchend', onTouchEnd, { passive: false });
    canvas.addEventListener('touchcancel', onTouchEnd, { passive: false });
    window.addEventListener('resize', computeLayout);
    window.addEventListener('orientationchange', function () { setTimeout(computeLayout, 60); });

    // Load shared config/controls.json
    fetch('./controls.json').then(function (r) { return r.ok ? r.json() : null; }).then(function (cfg) {
      if (!cfg) return;
      if (cfg.default) baseProfile = mergeProfile(cfg.default, defaultProfile());
      if (cfg.overlays) {
        Object.keys(cfg.overlays).forEach(function (k) {
          overlayProfiles[k] = mergeProfile(cfg.overlays[k], baseProfile);
        });
      }
      activeProfile = overlayProfiles[activeOverlayId] || baseProfile;
      draw();
    }).catch(function () {});

    computeLayout();

    return {
      setOverlayId: function (ov) {
        var id = ov || '';
        if (id === activeOverlayId) return;
        activeOverlayId = id;
        activeProfile = overlayProfiles[id] || baseProfile;
        if (!isAnalogEnabled() && analogPointerId !== null) {
          analogPointerId = null;
          currentLx = 128;
          currentLy = 128;
          notifyInput();
        }
        draw();
      },
      setGamepadConnected: function (connected) {
        connected = !!connected;
        if (gamepadConnected === connected) return;
        gamepadConnected = connected;
        if (connected && (currentButtons !== 0 || currentLx !== 128 || currentLy !== 128)) {
          currentButtons = 0;
          currentLx = 128;
          currentLy = 128;
          analogPointerId = null;
          activePointers.clear();
          notifyInput();
        }
        draw();
      },
      setShowFps: function (v) {
        showFps = !!v;
        draw();
      },
      setFpsText: function (txt) {
        if (currentFpsText === txt) return;
        currentFpsText = txt;
        if (showFps) draw();
      },
      clearInput: function () {
        activePointers.clear();
        analogPointerId = null;
        menuPointerId = null;
        menuHoldTriggered = false;
        if (currentButtons !== 0 || currentLx !== 128 || currentLy !== 128) {
          currentButtons = 0;
          currentLx = 128;
          currentLy = 128;
          notifyInput();
        }
        draw();
      },
      resize: computeLayout
    };
  }

  window.hell2kCreateTouchOverlay = createTouchOverlay;
})();
