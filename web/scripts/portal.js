// Keep keyboard and screen reader order aligned with the visible mobile layout.
(function prioritizeMobileMemoryCard() {
  var compact = matchMedia('(max-width: 680px), (hover: none) and (pointer: coarse)');
  var memoryCard = document.getElementById('saves-section');
  var play = document.getElementById('mobile-play');
  var notice = document.getElementById('portal-notice');
  var player = document.getElementById('player');

  function updateOrder() {
    if (compact.matches) {
      notice.before(memoryCard, play);
    } else {
      notice.after(play);
      player.after(memoryCard);
    }
  }

  updateOrder();
  compact.addEventListener('change', updateOrder);
})();

(function initPortalNotice() {
  var features = document.documentElement.dataset;
  var nativeDownloads = features.nativeDownloads === 'true';
  var box = document.getElementById('portal-notice');
  var textEl = document.getElementById('portal-notice-text');
  var closeBtn = document.getElementById('portal-notice-close');
  if (!box || !textEl) return;
  try { if (sessionStorage.getItem('hell2k-notice-dismissed') === '1') return; } catch (e) {}

  var q = location.search || '';
  var force = /[?&]notice=([a-z-]+)/.exec(q);
  var ua = navigator.userAgent || '';
  var isFirefox = /Firefox\//i.test(ua) && !/Seamonkey\//i.test(ua);
  var isMobile = matchMedia('(pointer: coarse)').matches || /Android|iPhone|iPad|Mobile/i.test(ua);
  if (force) {
    if (force[1] === 'firefox') { isFirefox = true; isMobile = false; }
    else if (force[1] === 'firefox-mobile') { isFirefox = true; isMobile = true; }
    else if (force[1] === 'mobile') { isFirefox = false; isMobile = true; }
  }

  var showFirefoxNotice = isFirefox && features.firefoxNotice === 'true';
  if (showFirefoxNotice) {
    var praise = document.createElement('strong');
    praise.textContent = 'We love Firefox, but…';
    var performanceNote = isMobile
      ? ' This port uses single-threaded WebGL in Firefox, which can lower frame rates on mobile.'
      : ' This port uses single-threaded WebGL in Firefox, which can lower frame rates.';
    textEl.replaceChildren(
      praise,
      performanceNote + ' For smoother play, try a Chromium-based browser'
    );
  } else if (isMobile && nativeDownloads && features.mobileNotice === 'true') {
    textEl.textContent = 'On mobile, the native build can run faster and use less battery.';
  } else {
    return;
  }

  if (nativeDownloads) {
    var downloadLink = document.createElement('a');
    downloadLink.href = '#download-native';
    downloadLink.textContent = showFirefoxNotice ? 'try the native build' : 'Get the native build';
    textEl.append(showFirefoxNotice ? ' or ' : ' ', downloadLink, '.');
  } else {
    textEl.append('.');
  }
  if (showFirefoxNotice) textEl.append(' Thanks for helping keep the web open and independent.');
  box.hidden = false;
  if (closeBtn) {
    closeBtn.addEventListener('click', function () {
      box.hidden = true;
      try { sessionStorage.setItem('hell2k-notice-dismissed', '1'); } catch (e) {}
    });
  }
})();

var logEl = document.getElementById('log');
var statusEl = document.getElementById('status');
var versionBadge = document.getElementById('version-badge');
var gamepadPill = document.getElementById('gamepad-pill');

if (!window.crossOriginIsolated) {
  statusEl.textContent = 'This page requires Cross-Origin-Opener-Policy and Cross-Origin-Embedder-Policy headers.';
  statusEl.className = 'status err';
}
var fpsEl = document.getElementById('fps');
function appendLog(text) {
  logEl.textContent += text + '\n';
  if (logEl.textContent.length > 200000) logEl.textContent = logEl.textContent.slice(-150000);
  logEl.scrollTop = logEl.scrollHeight;
  var vm = /^\[hell2k\] version (v\S+)/.exec(text);
  if (vm && versionBadge) versionBadge.textContent = vm[1];
}

// Folder tabs in Memory Card section
(function () {
  var tabs = Array.prototype.slice.call(document.querySelectorAll('.tabs [role="tab"]'));
  tabs.forEach(function (tab) {
    tab.addEventListener('click', function () {
      tabs.forEach(function (t) {
        var sel = t === tab;
        t.setAttribute('aria-selected', sel ? 'true' : 'false');
        t.tabIndex = sel ? 0 : -1;
        var panel = document.getElementById(t.getAttribute('aria-controls'));
        if (panel) panel.hidden = !sel;
      });
    });
  });
})();

function refreshSaveSummary() {
  var box = document.getElementById('mc-inline-status');
  if (!box) return;
  var summary = null;
  if (window.Hell2kSaveParser && typeof FS !== 'undefined') {
    try {
      var savePath = SAVE_ROOT + '/ULUS10172DATA00/BH2000.BIN';
      var st = FS.stat(savePath);
      var bytes = FS.readFile(savePath);
      var mtimeMs = st && st.mtime ? new Date(st.mtime).getTime() : Date.now();
      summary = window.Hell2kSaveParser.summarizeSave(bytes, mtimeMs);
    } catch (e) {
      summary = null;
    }
  }
  if (window.hell2kRenderSaveCardHtml) {
    box.innerHTML = window.hell2kRenderSaveCardHtml('Browser Memory Card', summary);
  } else if (!summary) {
    box.innerHTML = '<div class="mc-card-head"><b>Browser Memory Card</b></div><div class="mc-none">No savegame found on this device.</div>';
  }
}
window.hell2kRefreshSaveStatus = refreshSaveSummary;

var frames = 0, cpuTotal = 0, stepTotal = 0, lastFps = performance.now(), image = null;
// Also the name of the browser's database: all GitHub Pages sites of one owner share one storage.
var SAVE_ROOT = '/hell2k/ms0/PSP/SAVEDATA';
function mountSaves() {
  try {
    FS.mkdirTree(SAVE_ROOT);
    FS.mount(IDBFS, {}, SAVE_ROOT);
    addRunDependency('saves');
    FS.syncfs(true, function (err) {
      if (err) console.warn('saves: could not read browser storage', err);
      refreshSaveSummary();
      removeRunDependency('saves');
    });
  } catch (e) {
    console.warn('saves: browser storage is not available', e);
  }
}
(function () {
  try {
    var gl = document.createElement('canvas').getContext('webgl2');
    var info = gl && gl.getExtension('WEBGL_debug_renderer_info');
    var name = gl ? (info ? gl.getParameter(info.UNMASKED_RENDERER_WEBGL) : gl.getParameter(gl.RENDERER)) : 'no WebGL2';
    appendLog('[page] WebGL renderer: ' + name);
    fpsEl.title = 'Renderer: ' + name;
  } catch (e) {}
})();

var Module = {
  canvas: document.getElementById('canvas'),
  preRun: [mountSaves].concat(/[?&]profile\b/.test(location.search) ? [function () { ENV.PSPWEB_FRAME_PROFILE = '1'; }] : []),
  print: function (text) { console.log(text); appendLog(text); },
  printErr: function (text) { console.warn(text); appendLog(text); },
  setStatus: function (text) {
    if (!text) return;
    statusEl.textContent = text;
    statusEl.className = /^(ISO|Start) error:/.test(text) ? 'status err' : 'status';
  },
  pspVersion: function (ver) { if (versionBadge && ver) versionBadge.textContent = ver; },
  pspStatus: function (text) {
    var running = text === 'running';
    statusEl.textContent = running ? 'Running' : 'Stopped: ' + text;
    statusEl.className = 'status ' + (running || text === 'exit' ? 'ok' : 'err');
    if (running) {
      gameHasStarted = true;
      updateSaveSyncAvailability();
      if (window.hell2kSetStageState) window.hell2kSetStageState('running');
    }
    if (document.body.classList.contains('touch')) {
      document.body.classList.toggle('touch-running', running);
      if (running && touchOverlay) touchOverlay.resize();
    }
  },
  pspOverlayChanged: function (ov) {
    if (touchOverlay) touchOverlay.setOverlayId(ov);
  },
  pspPresent: function (pixels, width, height) {
    var ctx = Module.canvas.getContext('2d');
    if (!image) image = ctx.createImageData(width, height);
    image.data.set(pixels);
    ctx.putImageData(image, 0, 0);
    Module.pspFrame(0);
  },
  pspProfile: function (text) {
    var el = document.getElementById('profile');
    el.hidden = false;
    if (sound.stats) text += ' | audio ' + Math.round(sound.stats.queued / 44.1) + ' ms queued, ' + sound.stats.under + ' underruns';
    el.textContent = text;
  },
  pspFrame: function (cpuMs, steps) {
    frames++;
    cpuTotal += cpuMs || 0;
    stepTotal += steps || 1;
    var now = performance.now();
    if (now - lastFps >= 1000) {
      var fpsNum = Math.round(frames * 1000 / (now - lastFps));
      fpsEl.textContent = fpsNum + ' FPS' +
        (cpuTotal > 0 ? ' · CPU ' + (cpuTotal / stepTotal).toFixed(1) + ' ms' : '');
      if (touchOverlay) touchOverlay.setFpsText(fpsNum + ' FPS');
      frames = 0; cpuTotal = 0; stepTotal = 0; lastFps = now;
    }
  }
};

var KEYS = { ArrowUp: 0x10, ArrowRight: 0x20, ArrowDown: 0x40, ArrowLeft: 0x80, KeyZ: 0x4000, KeyX: 0x2000,
             KeyA: 0x8000, KeyS: 0x1000, KeyQ: 0x100, KeyW: 0x200, Enter: 0x8, ShiftLeft: 0x1, ShiftRight: 0x1 };
var STICK = { KeyJ: [-1, 0], KeyL: [1, 0], KeyI: [0, -1], KeyK: [0, 1] };
var held = {};
var saveUi = { info: null, index: 0, confirming: false, urls: [] };
function onKey(e, down) {
  if (window.hell2kMemoryCardOpen || (optionsModal && !optionsModal.hidden)) {
    if (down && e.code === 'Escape' && optionsModal && !optionsModal.hidden) closeOptionsModal();
    return;
  }
  if (e.target && (e.target.tagName === 'INPUT' || e.target.tagName === 'TEXTAREA' || e.target.tagName === 'SELECT')) return;
  if (saveUi.info) {
    if (down && saveKey(e.code)) e.preventDefault();
    return;
  }
  if (!(e.code in KEYS) && !(e.code in STICK)) return;
  held[e.code] = down; e.preventDefault();
}
window.addEventListener('keydown', function (e) { onKey(e, true); });
window.addEventListener('keyup', function (e) { onKey(e, false); });

var touchCanvas = document.getElementById('touch-overlay');
var touchMenuEl = document.getElementById('touch-menu');
var touchPad = { buttons: 0, lx: 128, ly: 128 };
var touchOverlay = null;
var body = document.body, root = document.documentElement;
var controlsButton = document.getElementById('controls-toggle');
var fullscreenButton = document.getElementById('fullscreen');
var startFullscreenBox = document.getElementById('start-fullscreen');
var landscape = matchMedia('(orientation: landscape)');
var requestFullscreen = root.requestFullscreen || root.webkitRequestFullscreen;
var exitFullscreen = document.exitFullscreen || document.webkitExitFullscreen;
var prefs = {}, fullscreen = false;
var gameHasStarted = false, debugSaveSyncLocked = false;
try { prefs = JSON.parse(localStorage.getItem('hell2k-settings') || '{}') || {}; } catch (e) {}
function savePrefs() { try { localStorage.setItem('hell2k-settings', JSON.stringify(prefs)); } catch (e) {} }
if (matchMedia('(pointer: coarse)').matches || /[?&]touch\b/.test(location.search)) body.classList.add('touch');

if (startFullscreenBox) {
  startFullscreenBox.checked = !!prefs.startFullscreen;
  startFullscreenBox.addEventListener('change', function () {
    prefs.startFullscreen = !!startFullscreenBox.checked;
    var optFs = document.getElementById('opt-start-fs');
    if (optFs) optFs.checked = prefs.startFullscreen;
    savePrefs();
  });
}
window.hell2kOnBeforeStart = function () {
  if (startFullscreenBox && startFullscreenBox.checked && !fullscreen) {
    toggleFullscreen();
  }
};

// Extra Options modal (persisted in localStorage, synced with WASM runtime)
var optionsModal = document.getElementById('options-modal');
var optionsBtn = document.getElementById('options-btn');
var optSkipIntro = document.getElementById('opt-skip-intro');
var optShowFps = document.getElementById('opt-show-fps');
var optEnableJit = document.getElementById('opt-enable-jit');
var optDebugMode = document.getElementById('opt-debug-mode');
var optStartFs = document.getElementById('opt-start-fs');

window.hell2kSaveSyncAllowed = function () {
  return !prefs.debugMode && !debugSaveSyncLocked;
};

function updateSaveSyncAvailability() {
  if (gameHasStarted && prefs.debugMode) debugSaveSyncLocked = true;
  var blocked = !window.hell2kSaveSyncAllowed();
  var sync = document.getElementById('memory-card-btn');
  var touchSync = document.getElementById('tm-mc');
  var note = document.getElementById('save-sync-debug-note');
  if (sync) sync.disabled = blocked;
  if (touchSync) {
    touchSync.disabled = blocked;
    touchSync.textContent = blocked ? 'Sync unavailable in debug mode' : 'Memory Card Sync (E2EE)';
  }
  if (note) {
    note.hidden = !blocked;
    note.textContent = debugSaveSyncLocked && !prefs.debugMode
      ? 'Reload the page to sync saves after using debug mode.'
      : 'Save sync is unavailable in debug mode.';
  }
  if (blocked && window.hell2kMemoryCardOpen && window.hell2kCloseMemoryCard) {
    window.hell2kCloseMemoryCard();
  }
}

function applyExtraOptions() {
  updateSaveSyncAvailability();
  var showFps = typeof prefs.showFps === 'boolean' ? prefs.showFps : !body.classList.contains('touch');
  if (fpsEl) fpsEl.hidden = !showFps;
  if (touchOverlay) touchOverlay.setShowFps(!!prefs.showTouchFps || showFps && body.classList.contains('touch') || /[?&]profile\b/.test(location.search));
  if (Module._pspweb_set_extra_options) {
    var jitOn = typeof prefs.enableJit === 'boolean' ? prefs.enableJit : true;
    Module._pspweb_set_extra_options(prefs.skipIntro ? 1 : 0, prefs.debugMode ? 1 : 0, jitOn ? 1 : 0);
  }
}
function openOptionsModal() {
  if (!optionsModal) return;
  if (optSkipIntro) optSkipIntro.checked = !!prefs.skipIntro;
  if (optShowFps) optShowFps.checked = typeof prefs.showFps === 'boolean' ? prefs.showFps : !body.classList.contains('touch');
  if (optEnableJit) optEnableJit.checked = typeof prefs.enableJit === 'boolean' ? prefs.enableJit : true;
  if (optDebugMode) optDebugMode.checked = !!prefs.debugMode;
  if (optStartFs) optStartFs.checked = !!prefs.startFullscreen;
  optionsModal.hidden = false;
}
function closeOptionsModal() {
  if (optionsModal) optionsModal.hidden = true;
}
if (optionsBtn) optionsBtn.addEventListener('click', openOptionsModal);
if (optionsModal) {
  optionsModal.addEventListener('click', function (e) { if (e.target === optionsModal) closeOptionsModal(); });
  document.getElementById('opt-close').addEventListener('click', closeOptionsModal);
  optSkipIntro.addEventListener('change', function () { prefs.skipIntro = optSkipIntro.checked; savePrefs(); applyExtraOptions(); });
  optShowFps.addEventListener('change', function () {
    prefs.showFps = optShowFps.checked;
    prefs.showTouchFps = optShowFps.checked;
    savePrefs();
    applyExtraOptions();
  });
  optEnableJit.addEventListener('change', function () { prefs.enableJit = optEnableJit.checked; savePrefs(); applyExtraOptions(); });
  optDebugMode.addEventListener('change', function () { prefs.debugMode = optDebugMode.checked; savePrefs(); applyExtraOptions(); });
  optStartFs.addEventListener('change', function () {
    prefs.startFullscreen = optStartFs.checked;
    if (startFullscreenBox) startFullscreenBox.checked = prefs.startFullscreen;
    savePrefs();
  });
}
applyExtraOptions();

function openTouchMenu() {
  if (!touchMenuEl) return;
  if (touchOverlay) touchOverlay.clearInput();
  var tmScale = document.getElementById('tm-scale');
  if (tmScale) tmScale.value = String(wantedScale);
  var tmFps = document.getElementById('tm-fps');
  if (tmFps) tmFps.textContent = prefs.showTouchFps ? 'Hide FPS' : 'Show FPS';
  var tmMute = document.getElementById('tm-mute');
  if (tmMute) tmMute.textContent = sound.muted ? 'Unmute' : 'Mute';
  var tmFs = document.getElementById('tm-fullscreen');
  if (tmFs) tmFs.textContent = fullscreen ? 'Exit Fullscreen' : 'Fullscreen';
  touchMenuEl.hidden = false;
}
function closeTouchMenu() {
  if (touchMenuEl) touchMenuEl.hidden = true;
}
if (touchCanvas && window.hell2kCreateTouchOverlay) {
  touchOverlay = window.hell2kCreateTouchOverlay(touchCanvas, {
    initialMode: prefs.padMode === 'FULL' ? 'FULL' : 'LITE',
    showFps: !!prefs.showTouchFps || /[?&]profile\b/.test(location.search),
    onInputChanged: function (buttons, lx, ly) {
      touchPad.buttons = buttons;
      touchPad.lx = lx;
      touchPad.ly = ly;
    },
    onModeChanged: function (mode) {
      prefs.padMode = mode;
      savePrefs();
    },
    onMenuRequested: openTouchMenu
  });
}
if (touchMenuEl) {
  touchMenuEl.addEventListener('click', function (e) { if (e.target === touchMenuEl) closeTouchMenu(); });
  document.getElementById('tm-resume').addEventListener('click', closeTouchMenu);
  document.getElementById('tm-scale').addEventListener('change', function (e) {
    wantedScale = Number(e.target.value);
    prefs.scale = wantedScale;
    scaleSelect.value = String(wantedScale);
    savePrefs();
  });
  document.getElementById('tm-mc').addEventListener('click', function () {
    closeTouchMenu();
    if (window.hell2kOpenMemoryCard) window.hell2kOpenMemoryCard();
  });
  document.getElementById('tm-options').addEventListener('click', function () {
    closeTouchMenu();
    openOptionsModal();
  });
  document.getElementById('tm-fps').addEventListener('click', function (e) {
    prefs.showTouchFps = !prefs.showTouchFps;
    savePrefs();
    if (touchOverlay) touchOverlay.setShowFps(prefs.showTouchFps);
    e.target.textContent = prefs.showTouchFps ? 'Hide FPS' : 'Show FPS';
  });
  document.getElementById('tm-mute').addEventListener('click', function (e) {
    soundButton.click();
    e.target.textContent = sound.muted ? 'Unmute' : 'Mute';
  });
  document.getElementById('tm-fullscreen').addEventListener('click', function () {
    toggleFullscreen();
    closeTouchMenu();
  });
  document.getElementById('tm-diag').addEventListener('click', function () {
    var btn = document.getElementById('copy-diag');
    if (btn) btn.click();
    closeTouchMenu();
  });
  document.getElementById('tm-export').addEventListener('click', function () {
    document.getElementById('export-saves').click();
    closeTouchMenu();
  });
  document.getElementById('tm-import').addEventListener('click', function () {
    closeTouchMenu();
    document.getElementById('import-saves').click();
  });
}

function nativeFullscreen() { return document.fullscreenElement || document.webkitFullscreenElement; }
function updateLayout() {
  var touch = body.classList.contains('touch');
  body.classList.toggle('no-controls', !!prefs.hideControls);
  body.classList.toggle('immersive', !touch && fullscreen);
  controlsButton.hidden = !touch;
  controlsButton.textContent = prefs.hideControls ? 'Show controls' : 'Hide controls';
  var fsSpan = fullscreenButton.querySelector('span');
  if (fsSpan) fsSpan.textContent = fullscreen ? 'Exit fullscreen' : 'Fullscreen';
  if (touchOverlay) touchOverlay.resize();
}
function toggleFullscreen() {
  if (fullscreen) {
    fullscreen = false;
    if (nativeFullscreen() && exitFullscreen) exitFullscreen.call(document);
  } else {
    fullscreen = true;
    var result = requestFullscreen ? requestFullscreen.call(root, { navigationUI: 'hide' }) : null;
    if (result && result.then) result.then(function () {
      if (body.classList.contains('touch') && screen.orientation && screen.orientation.lock)
        screen.orientation.lock('landscape').catch(function () {});
    }).catch(function () {});
  }
  updateLayout();
}
function onFullscreenChange() {
  if (!nativeFullscreen() && fullscreen && requestFullscreen) { fullscreen = false; updateLayout(); }
}
document.addEventListener('fullscreenchange', onFullscreenChange);
document.addEventListener('webkitfullscreenchange', onFullscreenChange);
if (landscape.addEventListener) landscape.addEventListener('change', updateLayout);
else if (landscape.addListener) landscape.addListener(updateLayout);
controlsButton.addEventListener('click', function () {
  prefs.hideControls = !prefs.hideControls;
  savePrefs();
  updateLayout();
});
fullscreenButton.addEventListener('click', toggleFullscreen);
window.addEventListener('keydown', function (e) {
  if (window.hell2kMemoryCardOpen) return;
  if (e.target && (e.target.tagName === 'INPUT' || e.target.tagName === 'TEXTAREA')) return;
  if (e.code === 'KeyF' && !e.repeat && !e.ctrlKey && !e.metaKey && !e.altKey) toggleFullscreen();
});
updateLayout();

var scaleSelect = document.getElementById('scale');
var wantedScale = Number(prefs.scale) || (body.classList.contains('touch') ? 1 : 3), appliedScale = 0;
scaleSelect.value = String(wantedScale);
scaleSelect.addEventListener('change', function () {
  wantedScale = Number(scaleSelect.value);
  prefs.scale = wantedScale;
  savePrefs();
});
function applyScale() {
  if (appliedScale === wantedScale || !Module._pspweb_set_render_scale) return;
  var used = Module._pspweb_set_render_scale(wantedScale);
  if (used === 0) return;
  appliedScale = wantedScale;
  if (used !== wantedScale) { wantedScale = appliedScale = used; scaleSelect.value = String(used); }
  Module.canvas.style.imageRendering = used > 1 ? 'auto' : 'pixelated';
}

var WORKLET = [
  'class PspOutput extends AudioWorkletProcessor {',
  '  constructor(options) {',
  '    super();',
  '    this.queue = []; this.pos = 0; this.frames = 0; this.primed = false;',
  '    this.base = 44100 / options.processorOptions.rate; this.drift = 0; this.target = 4410; this.under = 0; this.blocks = 0;',
  '    this.port.onmessage = (e) => {',
  '      this.queue.push(e.data); this.frames += e.data.length / 2;',
  '      while (this.frames > 44100 * 0.25 && this.queue.length > 1) {',
  '        this.frames -= this.queue[0].length / 2 - this.pos; this.queue.shift(); this.pos = 0;',
  '      }',
  '    };',
  '  }',
  '  process(inputs, outputs) {',
  '    const left = outputs[0][0], right = outputs[0][1] || outputs[0][0];',
  '    if (++this.blocks % 344 === 0) this.port.postMessage({ queued: this.frames, under: this.under });',
  '    if (!this.primed) { if (this.frames < 2048) { left.fill(0); right.fill(0); return true; } this.primed = true; }',
  '    const error = Math.max(-1, Math.min(1, (this.frames - this.target) / this.target));',
  '    this.drift = Math.max(-0.008, Math.min(0.008, this.drift + error * 0.00000025));',
  '    const step = this.base * (1 + Math.max(-0.01, Math.min(0.01, this.drift + error * 0.004)));',
  '    for (let i = 0; i < left.length; i++) {',
  '      const chunk = this.queue[0];',
  '      if (!chunk) { left[i] = right[i] = 0; if (this.primed) this.under++; this.primed = false; continue; }',
  '      const whole = Math.floor(this.pos), at = whole * 2, f = this.pos - whole;',
  '      const next = at + 2 < chunk.length ? chunk : this.queue[1], n = at + 2 < chunk.length ? at + 2 : 0;',
  '      const l = chunk[at], r = chunk[at + 1];',
  '      left[i] = next ? l + (next[n] - l) * f : l; right[i] = next ? r + (next[n + 1] - r) * f : r;',
  '      this.pos += step;',
  '      this.frames -= Math.floor(this.pos) - whole;',
  '      if (this.pos * 2 >= chunk.length) { this.pos -= chunk.length / 2; this.queue.shift(); }',
  '    }',
  '    return true;',
  '  }',
  '}',
  "registerProcessor('psp-output', PspOutput);"
].join('\n');
var sound = { context: null, node: null, gain: null, muted: !!prefs.muted };
var soundButton = document.getElementById('sound');
function updateSoundButton() { soundButton.textContent = sound.muted ? 'Unmute' : 'Mute'; }
updateSoundButton();
function startSound() {
  if (sound.context) {
    if (sound.context.state === 'suspended') sound.context.resume();
    return;
  }
  var AudioContextClass = window.AudioContext || window.webkitAudioContext;
  if (!AudioContextClass || !window.AudioWorkletNode) return;
  try { sound.context = new AudioContextClass({ sampleRate: 44100, latencyHint: 'interactive' }); }
  catch (e) { sound.context = new AudioContextClass(); }
  var url = URL.createObjectURL(new Blob([WORKLET], { type: 'application/javascript' }));
  sound.context.audioWorklet.addModule(url).then(function () {
    sound.node = new AudioWorkletNode(sound.context, 'psp-output',
      { outputChannelCount: [2], processorOptions: { rate: sound.context.sampleRate } });
    sound.node.port.onmessage = function (e) { sound.stats = e.data; };
    sound.gain = sound.context.createGain();
    sound.gain.gain.value = sound.muted ? 0 : 1;
    sound.node.connect(sound.gain).connect(sound.context.destination);
  }).catch(function (e) { console.warn('audio unavailable', e); });
}
['pointerup', 'touchend', 'keydown', 'mousedown'].forEach(function (type) {
  window.addEventListener(type, startSound, { passive: true });
});
soundButton.addEventListener('click', function () {
  sound.muted = !sound.muted;
  prefs.muted = sound.muted;
  savePrefs();
  if (sound.gain) sound.gain.gain.value = sound.muted ? 0 : 1;
  updateSoundButton();
});
Module.pspAudio = function (samples) {
  if (!sound.node || sound.muted || sound.context.state !== 'running') return;
  var data = new Float32Array(samples.length);
  for (var i = 0; i < samples.length; i++) data[i] = samples[i] / 32768;
  sound.node.port.postMessage(data, [data.buffer]);
};

var PAD_BUTTONS = [0x4000, 0x2000, 0x8000, 0x1000, 0x100, 0x200, 0, 0, 0x1, 0x8, 0, 0, 0x10, 0x40, 0x80, 0x20];
var padPrev = { nav: 0, ok: false, back: false }, padQuiet = false, lastPadState = null;
function pollSaveDialog(pads) {
  var nav = 0, ok = false, back = false;
  for (var i = 0; i < pads.length; i++) {
    var p = pads[i]; if (!p) continue;
    if ((p.buttons[12] && p.buttons[12].pressed) || p.axes[1] < -0.5) nav = -1;
    if ((p.buttons[13] && p.buttons[13].pressed) || p.axes[1] > 0.5) nav = 1;
    ok = ok || (p.buttons[0] && p.buttons[0].pressed);
    back = back || (p.buttons[1] && p.buttons[1].pressed);
  }
  if (nav && nav !== padPrev.nav) moveSave(nav);
  if (ok && !padPrev.ok) confirmSave();
  else if (back && !padPrev.back) cancelSave();
  padPrev = { nav: nav, ok: ok, back: back };
}
function pollInput() {
  var buttons = touchPad.buttons, ax = 0, ay = 0;
  if (saveUi.info) {
    pollSaveDialog(navigator.getGamepads ? navigator.getGamepads() : []);
    padQuiet = true;
    if (Module._pspweb_set_pad) Module._pspweb_set_pad(0, 128, 128);
    requestAnimationFrame(pollInput);
    return;
  }
  for (var code in held) if (held[code]) {
    if (code in KEYS) buttons |= KEYS[code];
    if (code in STICK) { ax += STICK[code][0]; ay += STICK[code][1]; }
  }
  if (touchPad.lx !== 128) ax = (touchPad.lx - 128) / 127;
  if (touchPad.ly !== 128) ay = (touchPad.ly - 128) / 127;
  var pads = navigator.getGamepads ? navigator.getGamepads() : [];
  var hasPad = false;
  for (var i = 0; i < pads.length; i++) {
    var p = pads[i]; if (!p) continue;
    hasPad = true;
    p.buttons.forEach(function (b, n) { if (b.pressed && PAD_BUTTONS[n]) buttons |= PAD_BUTTONS[n]; });
    if (Math.abs(p.axes[0]) > 0.15) ax = p.axes[0];
    if (Math.abs(p.axes[1]) > 0.15) ay = p.axes[1];
  }
  if (hasPad !== lastPadState) {
    lastPadState = hasPad;
    if (gamepadPill) gamepadPill.textContent = hasPad ? '· Gamepad connected' : '';
  }
  if (touchOverlay) touchOverlay.setGamepadConnected(hasPad);
  applyScale();
  if (padQuiet) {
    if (buttons === 0) padQuiet = false;
    buttons = 0;
  }
  if (window.hell2kMemoryCardOpen || (touchMenuEl && !touchMenuEl.hidden)) {
    buttons = 0; ax = 0; ay = 0;
  }
  if (Module._pspweb_set_pad) {
    var lx = Math.max(0, Math.min(255, Math.round(128 + ax * 127)));
    var ly = Math.max(0, Math.min(255, Math.round(128 + ay * 127)));
    Module._pspweb_set_pad(buttons, lx, ly);
  }
  requestAnimationFrame(pollInput);
}
requestAnimationFrame(pollInput);

var noteEl = document.getElementById('note'), noteTimer = 0;
function note(text) {
  noteEl.textContent = text;
  clearTimeout(noteTimer);
  noteTimer = setTimeout(function () { noteEl.textContent = ''; }, 6000);
}
var syncTimer = 0;
function storeSaves() {
  clearTimeout(syncTimer);
  syncTimer = setTimeout(function () {
    try {
      refreshSaveSummary();
      FS.syncfs(false, function (err) { if (err) console.warn('saves: could not write browser storage', err); });
    } catch (e) {}
  }, 300);
}
Module.pspSavesChanged = storeSaves;

var savesEl = document.getElementById('saves'), savesList = document.getElementById('saves-list');
var savesTitle = document.getElementById('saves-title'), savesOk = document.getElementById('saves-ok');
var SAVE_WORDS = { load: ['Load game', 'Load'], save: ['Save game', 'Save'], delete: ['Delete saved data', 'Delete'] };
function saveIcon(dir) {
  try {
    var url = URL.createObjectURL(new Blob([FS.readFile(SAVE_ROOT + '/' + dir + '/ICON0.PNG')], { type: 'image/png' }));
    saveUi.urls.push(url);
    return url;
  } catch (e) {
    return null;
  }
}
function renderSaves() {
  var info = saveUi.info;
  saveUi.urls.forEach(function (url) { URL.revokeObjectURL(url); });
  saveUi.urls = [];
  savesList.textContent = '';
  info.slots.forEach(function (slot, i) {
    var li = document.createElement('li');
    li.className = 'slot' + (i === saveUi.index ? ' sel' : '');
    var icon = slot.exists ? saveIcon(info.game + slot.name) : null;
    var pic = document.createElement(icon ? 'img' : 'div');
    pic.className = 'slot-icon';
    if (icon) { pic.src = icon; pic.alt = ''; }
    var text = document.createElement('div');
    text.className = 'slot-text';
    var head = document.createElement('b');
    head.textContent = slot.exists ? (slot.subtitle || slot.title || slot.name) : 'New save';
    var detail = document.createElement('span');
    detail.textContent = slot.exists ? slot.detail : slot.name;
    var when = document.createElement('small');
    when.textContent = slot.exists && slot.time ? new Date(slot.time * 1000).toLocaleString(undefined, { dateStyle: 'medium', timeStyle: 'short' }) : '';
    text.append(head, detail, when);
    li.append(pic, text);
    li.addEventListener('click', function () {
      if (saveUi.index === i) { confirmSave(); return; }
      saveUi.index = i;
      saveUi.confirming = false;
      renderSaves();
    });
    savesList.appendChild(li);
  });
  var words = SAVE_WORDS[info.mode] || SAVE_WORDS.load;
  savesTitle.textContent = saveUi.confirming ? (info.mode === 'delete' ? 'Delete this save?' : 'Overwrite this save?') : words[0];
  savesOk.textContent = saveUi.confirming ? (info.mode === 'delete' ? 'Delete' : 'Overwrite') : words[1];
  var selected = savesList.children[saveUi.index];
  if (selected) selected.scrollIntoView({ block: 'nearest' });
}
function closeSaves(choice) {
  savesEl.hidden = true;
  saveUi.urls.forEach(function (url) { URL.revokeObjectURL(url); });
  saveUi = { info: null, index: 0, confirming: false, urls: [] };
  if (Module._pspweb_save_choice) Module._pspweb_save_choice(choice);
}
function confirmSave() {
  var info = saveUi.info, slot = info.slots[saveUi.index];
  if (!saveUi.confirming && (info.mode === 'delete' || (info.mode === 'save' && slot.exists))) {
    saveUi.confirming = true;
    renderSaves();
    return;
  }
  closeSaves(saveUi.index);
}
function cancelSave() {
  if (saveUi.confirming) {
    saveUi.confirming = false;
    renderSaves();
    return;
  }
  closeSaves(-1);
}
function moveSave(step) {
  var n = saveUi.info.slots.length;
  saveUi.index = (saveUi.index + step + n) % n;
  saveUi.confirming = false;
  renderSaves();
}
function saveKey(code) {
  if (code === 'ArrowUp' || code === 'KeyI') moveSave(-1);
  else if (code === 'ArrowDown' || code === 'KeyK') moveSave(1);
  else if (code === 'Enter' || code === 'KeyZ' || code === 'Space') confirmSave();
  else if (code === 'Escape' || code === 'KeyX' || code === 'Backspace') cancelSave();
  else return false;
  return true;
}
Module.pspSaveDialog = function (info) {
  held = {};
  padPrev = { nav: 0, ok: true, back: true };
  saveUi = { info: info, index: Math.max(0, Math.min(info.focus, info.slots.length - 1)), confirming: false, urls: [] };
  renderSaves();
  savesEl.hidden = false;
};
savesOk.addEventListener('click', function () { if (saveUi.info) confirmSave(); });
document.getElementById('saves-cancel').addEventListener('click', function () { if (saveUi.info) cancelSave(); });

var CRC_TABLE = (function () {
  var table = new Uint32Array(256);
  for (var n = 0; n < 256; n++) {
    var c = n;
    for (var k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1;
    table[n] = c >>> 0;
  }
  return table;
})();
function crc32(data) {
  var c = 0xFFFFFFFF;
  for (var i = 0; i < data.length; i++) c = CRC_TABLE[(c ^ data[i]) & 255] ^ (c >>> 8);
  return (c ^ 0xFFFFFFFF) >>> 0;
}
function saveFiles(dir, prefix, out) {
  FS.readdir(dir).forEach(function (name) {
    if (name === '.' || name === '..') return;
    var path = dir + '/' + name, relative = prefix ? prefix + '/' + name : name;
    if (FS.isDir(FS.stat(path).mode)) saveFiles(path, relative, out);
    else out.push({ name: relative, data: FS.readFile(path) });
  });
  return out;
}
function makeZip(files) {
  var encoder = new TextEncoder(), parts = [], central = [], offset = 0, now = new Date();
  var time = (now.getHours() << 11) | (now.getMinutes() << 5) | (now.getSeconds() >> 1);
  var date = ((now.getFullYear() - 1980) << 9) | ((now.getMonth() + 1) << 5) | now.getDate();
  files.forEach(function (f) {
    var name = encoder.encode(f.name), crc = crc32(f.data), local = new DataView(new ArrayBuffer(30)), entry = new DataView(new ArrayBuffer(46));
    local.setUint32(0, 0x04034b50, true); local.setUint16(4, 20, true); local.setUint16(6, 0x800, true);
    local.setUint16(10, time, true); local.setUint16(12, date, true); local.setUint32(14, crc, true);
    local.setUint32(18, f.data.length, true); local.setUint32(22, f.data.length, true); local.setUint16(26, name.length, true);
    entry.setUint32(0, 0x02014b50, true); entry.setUint16(4, 20, true); entry.setUint16(6, 20, true); entry.setUint16(8, 0x800, true);
    entry.setUint16(12, time, true); entry.setUint16(14, date, true); entry.setUint32(16, crc, true);
    entry.setUint32(20, f.data.length, true); entry.setUint32(24, f.data.length, true); entry.setUint16(28, name.length, true);
    entry.setUint32(42, offset, true);
    parts.push(local, name, f.data);
    central.push(entry, name);
    offset += 30 + name.length + f.data.length;
  });
  var size = central.reduce(function (n, part) { return n + part.byteLength; }, 0), end = new DataView(new ArrayBuffer(22));
  end.setUint32(0, 0x06054b50, true); end.setUint16(8, files.length, true); end.setUint16(10, files.length, true);
  end.setUint32(12, size, true); end.setUint32(16, offset, true);
  return new Blob(parts.concat(central, [end]), { type: 'application/zip' });
}
async function readZip(buffer) {
  var view = new DataView(buffer), bytes = new Uint8Array(buffer), end = -1, files = [], decoder = new TextDecoder();
  for (var i = bytes.length - 22; i >= Math.max(0, bytes.length - 65557); i--)
    if (view.getUint32(i, true) === 0x06054b50) { end = i; break; }
  if (end < 0) throw new Error('this is not a ZIP file');
  var count = view.getUint16(end + 10, true), at = view.getUint32(end + 16, true);
  for (var n = 0; n < count; n++) {
    if (view.getUint32(at, true) !== 0x02014b50) throw new Error('the ZIP file is damaged');
    var method = view.getUint16(at + 10, true), packed = view.getUint32(at + 20, true), nameLength = view.getUint16(at + 28, true);
    var name = decoder.decode(bytes.subarray(at + 46, at + 46 + nameLength)), local = view.getUint32(at + 42, true);
    at += 46 + nameLength + view.getUint16(at + 30, true) + view.getUint16(at + 32, true);
    var start = local + 30 + view.getUint16(local + 26, true) + view.getUint16(local + 28, true);
    var data = bytes.slice(start, start + packed);
    if (method === 8) data = new Uint8Array(await new Response(new Blob([data]).stream().pipeThrough(new DecompressionStream('deflate-raw'))).arrayBuffer());
    else if (method !== 0) throw new Error(name + ' uses an unsupported compression method');
    files.push({ name: name, data: data });
  }
  return files;
}
document.getElementById('export-saves').addEventListener('click', function () {
  var files = [];
  try { files = saveFiles(SAVE_ROOT, '', []); } catch (e) {}
  if (!files.length) { note('No saves yet'); return; }
  var link = document.createElement('a');
  link.href = URL.createObjectURL(makeZip(files));
  link.download = 'hell2k-saves-' + new Date().toISOString().slice(0, 10) + '.zip';
  link.click();
  setTimeout(function () { URL.revokeObjectURL(link.href); }, 10000);
});
var importInput = document.getElementById('import-file');
document.getElementById('import-saves').addEventListener('click', function () { importInput.click(); });
importInput.addEventListener('change', async function () {
  var file = importInput.files[0];
  importInput.value = '';
  if (!file) return;
  try {
    var saves = {}, written = 0;
    (await readZip(await file.arrayBuffer())).forEach(function (f) {
      var parts = f.name.replace(/\\/g, '/').split('/').filter(Boolean);
      var at = parts.map(function (part) { return part.toUpperCase(); }).lastIndexOf('SAVEDATA');
      if (at >= 0) parts = parts.slice(at + 1);
      if (parts.length !== 2 || /\/$/.test(f.name)) return;
      FS.mkdirTree(SAVE_ROOT + '/' + parts[0]);
      FS.writeFile(SAVE_ROOT + '/' + parts[0] + '/' + parts[1], f.data);
      saves[parts[0]] = true;
      written++;
    });
    storeSaves();
    if (written) window.hell2kStorage.protect();
    var count = Object.keys(saves).length;
    note(count ? 'Imported ' + count + (count === 1 ? ' save' : ' saves') + ' (' + written + ' files)' : 'No saves found in that file');
  } catch (e) {
    note('Import failed: ' + e.message);
  }
});
var copyDiagBtn = document.getElementById('copy-diag');
if (copyDiagBtn) {
  copyDiagBtn.addEventListener('click', function () {
    var lines = (logEl.textContent || '').trim().split('\n').slice(-80);
    var report = [
      '=== hell2k Diagnostics ===',
      'Version: ' + (versionBadge ? versionBadge.textContent : ''),
      'URL: ' + location.href,
      'UA: ' + navigator.userAgent,
      'Storage: ' + window.hell2kStorage.state(),
      'COI: ' + window.crossOriginIsolated,
      'Status: ' + (statusEl.textContent || ''),
      'FPS: ' + (fpsEl.textContent || ''),
      'Profile: ' + (document.getElementById('profile').textContent || ''),
      '--- Recent Log ---',
    ].concat(lines).join('\n');
    if (navigator.clipboard && navigator.clipboard.writeText) {
      navigator.clipboard.writeText(report).then(function () {
        note('Diagnostics copied to clipboard!');
      }, function () {
        window.prompt('Copy diagnostics:', report);
      });
    } else {
      window.prompt('Copy diagnostics:', report);
    }
  });
}
window.hell2kStorage.refresh();
if (window.hell2kAttachIsoBridge) window.hell2kAttachIsoBridge(Module);
