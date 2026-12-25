// SPDX-License-Identifier: MIT
// Clean-room browser ISO9660 reader + OPFS storage bridge for Zero-Build Web Mode.
// Reads sectors on demand via File.slice() without loading the 439 MB ISO into RAM.
(function () {
  const SECTOR = 2048;
  const OPFS_ISO_NAME = "hell2k_wtf.iso";

  async function readSlice(file, offset, length) {
    return new Uint8Array(await file.slice(offset, offset + length).arrayBuffer());
  }

  function u32le(buf, off) {
    return (buf[off] | (buf[off + 1] << 8) | (buf[off + 2] << 16) | (buf[off + 3] << 24)) >>> 0;
  }

  function formatMb(bytes) {
    return (bytes / (1024 * 1024)).toFixed(1) + " MB";
  }

  async function parseIso9660(file) {
    const pvd = await readSlice(file, 16 * SECTOR, SECTOR);
    if (pvd[0] !== 1 || String.fromCharCode(pvd[1], pvd[2], pvd[3], pvd[4], pvd[5]) !== "CD001") {
      throw new Error("Not a valid ISO9660 image");
    }
    const rootLba = u32le(pvd, 156 + 2);
    const rootSize = u32le(pvd, 156 + 10);
    const entries = [];
    const byLower = new Map();

    async function walk(prefix, lba, size) {
      const data = await readSlice(file, lba * SECTOR, size);
      let pos = 0;
      while (pos < data.length) {
        const recLen = data[pos];
        if (recLen === 0) {
          const next = (Math.floor(pos / SECTOR) + 1) * SECTOR;
          if (next >= data.length) break;
          pos = next;
          continue;
        }
        const entLba = u32le(data, pos + 2);
        const entSize = u32le(data, pos + 10);
        const isDir = (data[pos + 25] & 0x02) !== 0;
        const nameLen = data[pos + 32];
        const raw = data.subarray(pos + 33, pos + 33 + nameLen);
        if (!(nameLen === 1 && (raw[0] === 0 || raw[0] === 1))) {
          let name = "";
          for (let i = 0; i < raw.length; i++) name += String.fromCharCode(raw[i]);
          name = name.split(";")[0];
          const rel = prefix ? prefix + "/" + name : name;
          const entry = { path: rel, lba: entLba, size: entSize, isDir };
          entries.push(entry);
          if (!isDir) byLower.set(rel.toLowerCase(), entry);
          if (isDir) await walk(rel, entLba, entSize);
        }
        pos += recLen;
      }
    }

    await walk("", rootLba, rootSize);
    return { entries, byLower };
  }

  async function saveToOpfs(file, statusCb) {
    if (!navigator.storage || !navigator.storage.getDirectory) return;
    try {
      const root = await navigator.storage.getDirectory();
      const handle = await root.getFileHandle(OPFS_ISO_NAME, { create: true });
      const writable = await handle.createWritable();
      await file.stream().pipeTo(writable);
      if (statusCb) statusCb("ISO cached in browser OPFS for instant next load.");
    } catch (e) {
      console.warn("[iso_bridge] OPFS cache skipped:", e);
    }
  }

  async function loadFromOpfs() {
    if (!navigator.storage || !navigator.storage.getDirectory) return null;
    try {
      const root = await navigator.storage.getDirectory();
      const handle = await root.getFileHandle(OPFS_ISO_NAME);
      const file = await handle.getFile();
      return file.size > 1024 * 1024 ? file : null;
    } catch {
      return null;
    }
  }

  async function removeFromOpfs() {
    if (!navigator.storage || !navigator.storage.getDirectory) return;
    try {
      const root = await navigator.storage.getDirectory();
      await root.removeEntry(OPFS_ISO_NAME);
    } catch {}
  }

  function status(message) {
    if (window.Module && Module.setStatus) Module.setStatus(message);
  }

  async function mountIsoFile(file, cacheInOpfs) {
    status("Indexing ISO9660 (" + formatMb(file.size) + ")…");
    const { entries, byLower } = await parseIso9660(file);
    const bootEntry = byLower.get("psp_game/sysdir/boot.bin");
    if (!bootEntry) throw new Error("PSP_GAME/SYSDIR/BOOT.BIN not found in ISO");
    const bootBytes = await readSlice(file, bootEntry.lba * SECTOR, bootEntry.size);
    if (bootBytes[0] !== 0x7F || bootBytes[1] !== 0x45 || bootBytes[2] !== 0x4C || bootBytes[3] !== 0x46) {
      throw new Error("BOOT.BIN is zeroed or encrypted (decrypted ELF required for Zero-Build Web Mode)");
    }

    FS.mkdirTree("/game");
    FS.writeFile("/game/EBOOT.BIN", bootBytes);
    const lines = entries.map((e) => (e.isDir ? "D " + e.path : "F " + e.size + " " + e.path));
    FS.writeFile("/game/disc.manifest", lines.join("\n") + "\n");

    Module.pspIsoReadRange = async function (url, start, end) {
      let rel = url.replace(/^\/?disc\//i, "").replace(/^\/+/, "");
      const ent = byLower.get(rel.toLowerCase());
      if (!ent) throw new Error("ISO file not found: " + rel);
      const s = Math.max(0, Math.floor(start));
      const e = Math.min(ent.size - 1, Math.floor(end));
      if (s > e) return new ArrayBuffer(0);
      return file.slice(ent.lba * SECTOR + s, ent.lba * SECTOR + e + 1).arrayBuffer();
    };

    if (cacheInOpfs) saveToOpfs(file);
  }

  let selectedFile = null;
  let selectedFromOpfs = false;
  let wired = false;
  let preloaded = false;
  let starting = false;

  function setStageState(state) {
    const stage = document.getElementById("stage");
    const loadingPanel = document.getElementById("loading-overlay");
    const setupPanel = document.getElementById("onboarding-overlay");
    const readyPanel = document.getElementById("ready-overlay");
    if (stage) stage.dataset.state = state;
    if (loadingPanel) loadingPanel.hidden = state !== "loading";
    if (setupPanel) setupPanel.hidden = state !== "setup";
    if (readyPanel) readyPanel.hidden = state !== "ready";

    // Move shared #play-control into whichever panel is visible (smashset-forever pattern).
    const playControl = document.getElementById("play-control");
    const targetSlot = document.querySelector('.play-row[data-slot="' + state + '"]');
    if (playControl && targetSlot && playControl.parentNode !== targetSlot) {
      targetSlot.appendChild(playControl);
    }
  }

  function updatePlayUi() {
    const btn = document.getElementById("btn-start");
    const reason = document.getElementById("play-reason");
    const dropzone = document.getElementById("dropzone");
    const isoStatus = document.getElementById("iso-status");
    const stepDrop = document.getElementById("step-drop");
    const readyArchive = document.getElementById("ready-archive");

    const canPlay = preloaded || !!selectedFile;
    if (btn) btn.disabled = !canPlay || starting;
    const clear = document.getElementById("btn-clear-iso");
    if (clear) clear.hidden = preloaded;
    if (stepDrop) stepDrop.classList.toggle("is-done", !!selectedFile);
    if (dropzone) dropzone.classList.toggle("has-file", !!selectedFile);
    if (isoStatus) {
      isoStatus.textContent = selectedFile
        ? selectedFile.name + " (" + formatMb(selectedFile.size) + ")"
        : "Nothing selected yet.";
    }
    const isoSize = document.getElementById("iso-size");
    if (isoSize && selectedFile) isoSize.textContent = formatMb(selectedFile.size);
    if (readyArchive) {
      readyArchive.textContent = preloaded ? "Game data is ready."
        : selectedFromOpfs && selectedFile
          ? selectedFile.name + " (" + formatMb(selectedFile.size) + ") cached in this browser" : "";
    }
    if (reason) {
      reason.textContent = canPlay ? "" : "Choose your legal ISO file first.";
    }
  }

  function wirePortalControls() {
    if (wired) return;
    wired = true;

    const dropzone = document.getElementById("dropzone");
    const input = document.getElementById("iso-pick-input");
    const btnStart = document.getElementById("btn-start");
    const btnClear = document.getElementById("btn-clear-iso");
    const rememberBox = document.getElementById("iso-opfs");
    const reason = document.getElementById("play-reason");

    const pickFile = (file) => {
      if (!file || starting) return;
      selectedFile = file;
      selectedFromOpfs = false;
      updatePlayUi();
      status("ISO selected. Press Play.");
    };

    if (dropzone && input) {
      dropzone.addEventListener("click", () => input.click());
      dropzone.addEventListener("keydown", (e) => {
        if (e.key === "Enter" || e.key === " ") { e.preventDefault(); input.click(); }
      });
      input.addEventListener("change", () => pickFile(input.files[0]));
      dropzone.addEventListener("dragover", (e) => { e.preventDefault(); dropzone.classList.add("drag-over"); });
      dropzone.addEventListener("dragleave", () => dropzone.classList.remove("drag-over"));
      dropzone.addEventListener("drop", (e) => {
        e.preventDefault();
        dropzone.classList.remove("drag-over");
        pickFile(e.dataTransfer && e.dataTransfer.files[0]);
      });
    }

    if (btnStart) {
      btnStart.addEventListener("click", async () => {
        if (btnStart.disabled || starting || (!preloaded && !selectedFile)) return;
        starting = true;
        // Not awaited: the game starts whatever the browser answers.
        if (window.hell2kStorage) window.hell2kStorage.protect();
        btnStart.disabled = true;
        if (btnClear) btnClear.disabled = true;
        if (reason) reason.textContent = "Starting…";
        let errorLabel = preloaded ? "Start error: " : "ISO error: ";
        try {
          if (!preloaded) {
            const shouldCache = !selectedFromOpfs && !!(rememberBox && rememberBox.checked);
            await mountIsoFile(selectedFile, shouldCache);
          }
          errorLabel = "Start error: ";
          if (window.hell2kOnBeforeStart) window.hell2kOnBeforeStart();
          status("Starting…");
          if (!Module._hell2k_start_web()) throw new Error("Unable to start the game.");
        } catch (err) {
          starting = false;
          btnStart.disabled = false;
          if (btnClear) btnClear.disabled = false;
          if (reason) reason.textContent = errorLabel + err.message;
          status(errorLabel + err.message);
        }
      });
    }

    if (btnClear) {
      btnClear.addEventListener("click", async () => {
        if (starting || preloaded) return;
        btnClear.disabled = true;
        if (btnStart) btnStart.disabled = true;
        await removeFromOpfs();
        selectedFile = null;
        selectedFromOpfs = false;
        setStageState("setup");
        updatePlayUi();
        btnClear.disabled = false;
        status("Select your ISO to play");
      });
    }
  }

  function showPreloadedGame() {
    preloaded = true;
    wirePortalControls();
    setStageState("ready");
    updatePlayUi();
    status("Ready to play");
  }

  function showIsoPicker() {
    wirePortalControls();
    loadFromOpfs().then((cached) => {
      if (cached) {
        selectedFile = cached;
        selectedFromOpfs = true;
        setStageState("ready");
      } else {
        selectedFile = null;
        selectedFromOpfs = false;
        setStageState("setup");
      }
      updatePlayUi();
      status(cached ? "Ready to play" : "Select your ISO to play");
    });
  }

  window.hell2kSetStageState = setStageState;
  window.hell2kAttachIsoBridge = function (mod) {
    mod.pspReadyToPlay = showPreloadedGame;
    mod.pspNeedIso = showIsoPicker;
  };
})();
