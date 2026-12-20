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

  async function bootIsoFile(file, cacheInOpfs) {
    const status = (msg) => { if (window.Module && Module.pspStatus) Module.pspStatus(msg); };
    status("Indexing ISO9660 (" + (file.size / (1024 * 1024)).toFixed(1) + " MB)...");
    const { entries, byLower } = await parseIso9660(file);
    const bootEntry = byLower.get("psp_game/sysdir/boot.bin");
    if (!bootEntry) throw new Error("PSP_GAME/SYSDIR/BOOT.BIN not found in ISO");
    const bootBytes = await readSlice(file, bootEntry.lba * SECTOR, bootEntry.size);
    if (bootBytes[0] !== 0x7F || bootBytes[1] !== 0x45 || bootBytes[2] !== 0x4C || bootBytes[3] !== 0x46) {
      throw new Error("BOOT.BIN is zeroed or encrypted (decrypted ELF required for Zero-Build Web Mode)");
    }

    FS.mkdirTree("/game/ms0");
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

    const panel = document.getElementById("iso-drop-panel");
    if (panel) panel.style.display = "none";
    if (cacheInOpfs) saveToOpfs(file);
    status("Booting hell2k...");
    Module._hell2k_start_web();
  }

  function showIsoPicker() {
    let panel = document.getElementById("iso-drop-panel");
    if (!panel) {
      panel = document.createElement("div");
      panel.id = "iso-drop-panel";
      panel.style.cssText =
        "margin:12px 0;padding:20px;border:2px dashed var(--accent,#6c9cff);border-radius:10px;text-align:center;background:var(--panel,#1b1b1f);";
      panel.innerHTML =
        "<p style='margin:0 0 10px;font-weight:600'>Drop your legal <code>WTF: Work Time Fun (USA).iso</code> here</p>" +
        "<p style='margin:0 0 12px;color:var(--muted,#9a9aa6);font-size:13px'>Processed 100% locally in your browser via File.slice() &amp; OPFS — never uploaded.</p>" +
        "<label style='display:inline-flex;align-items:center;gap:6px;margin-right:12px;font-size:13px'><input id='iso-opfs' type='checkbox' checked> Save in browser (OPFS)</label>" +
        "<button id='iso-pick-btn' type='button'>Choose .iso file</button>" +
        " <button id='iso-mc-btn' type='button' style='margin-left:6px'>Memory Card Sync</button>" +
        "<input id='iso-pick-input' type='file' accept='.iso' style='display:none'>";
      const screen = document.querySelector(".screen");
      if (screen && screen.parentNode) screen.parentNode.insertBefore(panel, screen);
      else document.body.prepend(panel);

      const input = document.getElementById("iso-pick-input");
      document.getElementById("iso-pick-btn").addEventListener("click", () => input.click());
      const mcBtn = document.getElementById("iso-mc-btn");
      if (mcBtn) mcBtn.addEventListener("click", () => { if (window.hell2kOpenMemoryCard) window.hell2kOpenMemoryCard(); });
      const handleFile = (f) => {
        if (!f) return;
        const cache = !!document.getElementById("iso-opfs").checked;
        bootIsoFile(f, cache).catch((err) => {
          if (window.Module && Module.pspStatus) Module.pspStatus("ISO error: " + err.message);
        });
      };
      input.addEventListener("change", () => handleFile(input.files[0]));
      panel.addEventListener("dragover", (e) => { e.preventDefault(); panel.style.opacity = "0.85"; });
      panel.addEventListener("dragleave", () => { panel.style.opacity = "1"; });
      panel.addEventListener("drop", (e) => {
        e.preventDefault();
        panel.style.opacity = "1";
        handleFile(e.dataTransfer && e.dataTransfer.files[0]);
      });
    }
    panel.style.display = "block";
    loadFromOpfs().then((cached) => {
      if (cached) bootIsoFile(cached, false).catch(() => {});
    });
  }

  window.hell2kAttachIsoBridge = function (mod) {
    mod.pspNeedIso = showIsoPicker;
  };
})();
