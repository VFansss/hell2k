// SPDX-License-Identifier: MIT
// Clean-room parser for WTF: Work Time Fun (ULUS-10172) savegame container (BH2000.BIN).
// Mirrors tools/savedata_inspect.py so Web, Desktop, Android, and Memory Card Sync show identical recaps.
(function (root) {
  "use strict";

  var PLACEHOLDER_NAME = "\uFF22"; // Fullwidth 'B' used for unused TBB 151 rows
  var FOOTER_TEXT = "*********FOOTER\0";
  var decoder = new TextDecoder("utf-8", { fatal: false });

  function u32le(bytes, off) {
    return (
      (bytes[off] |
        (bytes[off + 1] << 8) |
        (bytes[off + 2] << 16) |
        (bytes[off + 3] << 24)) >>>
      0
    );
  }

  function readAsciiZ(bytes, start, maxLen) {
    var end = start;
    var limit = Math.min(bytes.length, start + maxLen);
    while (end < limit && bytes[end] !== 0) end++;
    var out = "";
    for (var i = start; i < end; i++) out += String.fromCharCode(bytes[i]);
    return out;
  }

  function readUtf8Z(bytes, start, limit) {
    var end = start;
    var cap = Math.min(bytes.length, limit);
    while (end < cap && bytes[end] !== 0) end++;
    return decoder.decode(bytes.subarray(start, end));
  }

  function isRealName(val) {
    return typeof val === "string" && val.trim().length > 0 && val !== PLACEHOLDER_NAME;
  }

  function formatYyyymmdd(v) {
    var n = Number(v) || 0;
    if (n < 19900101 || n > 20991231) return null;
    var y = Math.floor(n / 10000);
    var m = Math.floor((n % 10000) / 100);
    var d = n % 100;
    if (m < 1 || m > 12 || d < 1 || d > 31) return null;
    return (
      String(y) +
      "-" +
      String(m).padStart(2, "0") +
      "-" +
      String(d).padStart(2, "0")
    );
  }

  function parseSections(bytes) {
    if (!(bytes instanceof Uint8Array) || bytes.length < 32) {
      throw new Error("BH2000.BIN too small");
    }
    var ver = u32le(bytes, 0);
    var numSec = u32le(bytes, 8);
    if (ver !== 100 || numSec === 0 || numSec > 32) {
      throw new Error("Unexpected BH2000.BIN header (ver=" + ver + ", sections=" + numSec + ")");
    }

    var tables = {};
    var pos = 16;
    for (var s = 0; s < numSec; s++) {
      if (pos + 32 > bytes.length) break;
      var secName = readAsciiZ(bytes, pos, 16);
      var bodySize = u32le(bytes, pos + 16);
      var body = pos + 32;
      if (
        body + 20 <= bytes.length &&
        bytes[body + 4] === 0x31 && // '1'
        bytes[body + 5] === 0x35 && // '5'
        bytes[body + 6] === 0x31 && // '1'
        bytes[body + 7] === 0x00
      ) {
        var basePtr = u32le(bytes, body);
        var ncols = u32le(bytes, body + 16);
        var cols = [];
        for (var c = 0; c < ncols; c++) {
          var cOff = body + 20 + c * 16;
          if (cOff + 16 > bytes.length) break;
          cols.push({
            type: u32le(bytes, cOff),
            name: readAsciiZ(bytes, cOff + 4, 12),
          });
        }
        var strOff = 20 + ncols * 16;
        if (body + strOff + 4 <= bytes.length) {
          var strSize = u32le(bytes, body + strOff);
          var strBase = (basePtr + strOff + 4) >>> 0;
          var rpos = (strOff + 4 + strSize + 3) & ~3;
          if (body + rpos + 20 <= bytes.length) {
            var nrows = u32le(bytes, body + rpos + 16);
            tables[secName] = {
              name: secName,
              bodyOffset: body,
              bodySize: bodySize,
              basePtr: basePtr,
              strBase: strBase,
              columns: cols,
              rowsOffset: rpos + 20,
              nrows: nrows,
            };
          }
        }
      }
      pos = (body + bodySize + 15) & ~15;
    }
    return tables;
  }

  function readRows(bytes, table) {
    if (!table) return [];
    var ncols = table.columns.length;
    var rows = [];
    var bodyEnd = Math.min(bytes.length, table.bodyOffset + table.bodySize);
    for (var r = 0; r < table.nrows; r++) {
      var off = table.bodyOffset + table.rowsOffset + r * ncols * 4;
      if (off + ncols * 4 > bytes.length) break;
      var row = {};
      for (var c = 0; c < ncols; c++) {
        var col = table.columns[c];
        var val = u32le(bytes, off + c * 4);
        if (col.type === 3 && val >= table.strBase) {
          var rel = (val - table.basePtr) >>> 0;
          if (rel < table.bodySize) {
            row[col.name] = readUtf8Z(bytes, table.bodyOffset + rel, bodyEnd);
            continue;
          }
        }
        row[col.name] = val;
      }
      rows.push(row);
    }
    return rows;
  }

  function hasValidFooter(bytes) {
    if (bytes.length < 16) return false;
    var start = bytes.length - 16;
    for (var i = 0; i < 16; i++) {
      if (bytes[start + i] !== FOOTER_TEXT.charCodeAt(i)) return false;
    }
    return true;
  }

  function summarizeSave(bytes, mtimeMs) {
    var tables = parseSections(bytes);
    var mainRows = readRows(bytes, tables.main_db);
    var profile = mainRows[0] || {};
    var jobRows = readRows(bytes, tables.beit_db).filter(function (r) {
      return isRealName(r.name);
    });
    var toolRows = readRows(bytes, tables.dougu_db).filter(function (r) {
      return isRealName(r.name);
    });
    var trinketRows = readRows(bytes, tables.hazure_db).filter(function (r) {
      return isRealName(r.name);
    });
    var titleRows = readRows(bytes, tables.shougou_db).filter(function (r) {
      return isRealName(r.name);
    });

    var jobsUnlocked = 0;
    var maxYmd = 0;
    for (var i = 0; i < jobRows.length; i++) {
      var gy = Number(jobRows[i].getyear) || 0;
      if (gy !== 0) {
        jobsUnlocked++;
        if (gy > maxYmd && gy <= 20991231) maxYmd = gy;
      }
    }

    var toolsUnlocked = 0;
    for (var j = 0; j < toolRows.length; j++) {
      var ty = Number(toolRows[j].getyear) || 0;
      if (ty !== 0) {
        toolsUnlocked++;
        if (ty > maxYmd && ty <= 20991231) maxYmd = ty;
      }
    }

    var trinketsOwnedUnique = 0;
    var trinketsOwnedTotal = 0;
    for (var k = 0; k < trinketRows.length; k++) {
      var num = Number(trinketRows[k].number) || 0;
      var hy0 = Number(trinketRows[k].getyear0) || 0;
      var hy1 = Number(trinketRows[k].getyear1) || 0;
      var hy2 = Number(trinketRows[k].getyear2) || 0;
      var owned = Math.max((hy0 !== 0 ? 1 : 0) + (hy1 !== 0 ? 1 : 0) + (hy2 !== 0 ? 1 : 0), num);
      if (owned > 0) {
        trinketsOwnedUnique++;
        trinketsOwnedTotal += owned;
      }
      if (hy0 > maxYmd && hy0 <= 20991231) maxYmd = hy0;
      if (hy1 > maxYmd && hy1 <= 20991231) maxYmd = hy1;
      if (hy2 > maxYmd && hy2 <= 20991231) maxYmd = hy2;
    }

    var titlesUnlocked = 0;
    for (var t = 0; t < titleRows.length; t++) {
      if ((Number(titleRows[t].f_having) || 0) !== 0) titlesUnlocked++;
    }

    var updatedAt =
      typeof mtimeMs === "number" && Number.isFinite(mtimeMs) && mtimeMs > 0
        ? new Date(mtimeMs).toISOString()
        : null;

    return {
      playerName: typeof profile.name === "string" && profile.name ? profile.name : "Wtf Jr.",
      comment: typeof profile.comment === "string" ? profile.comment : "",
      money: Number(profile.money) || 0,
      playTime: Number(profile.play_time) || 0,
      jobsUnlocked: jobsUnlocked,
      jobsTotal: jobRows.length,
      toolsUnlocked: toolsUnlocked,
      toolsTotal: toolRows.length,
      trinketsOwnedUnique: trinketsOwnedUnique,
      trinketsOwnedTotal: trinketsOwnedTotal,
      trinketsTotal: trinketRows.length,
      titlesUnlocked: titlesUnlocked,
      titlesTotal: titleRows.length,
      updatedAt: updatedAt,
      latestGameDate: formatYyyymmdd(maxYmd),
      size: bytes.length,
      validFooter: hasValidFooter(bytes),
    };
  }

  async function sha256Hex(bytes) {
    var digest = await crypto.subtle.digest("SHA-256", bytes);
    var view = new Uint8Array(digest);
    var out = "";
    for (var i = 0; i < view.length; i++) {
      out += view[i].toString(16).padStart(2, "0");
    }
    return out;
  }

  var api = {
    parseSections: parseSections,
    summarizeSave: summarizeSave,
    hasValidFooter: hasValidFooter,
    sha256Hex: sha256Hex,
  };

  root.Hell2kSaveParser = api;
  if (typeof module !== "undefined" && module.exports) {
    module.exports = api;
  }
})(typeof globalThis !== "undefined" ? globalThis : window);
