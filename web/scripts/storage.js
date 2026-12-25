// SPDX-License-Identifier: MIT
// Asks the browser not to evict this site's storage when disk space runs low.
// The permission covers the whole origin: saves, settings, the cached ISO, and every other site of the same owner
// on GitHub Pages. It never stops the player from clearing the site's data by hand.
(function (root) {
  "use strict";

  var manager = root.navigator && root.navigator.storage;
  var state = "unknown";  // "protected", "not protected", "unsupported"
  var asked = false;
  var TEXT = {
    "protected": "Storage: protected from automatic cleanup. Clearing this site's data still deletes your saves.",
    "not protected": "Storage: not protected. The browser may delete your saves when space runs low, so export a ZIP backup.",
    "unsupported": "Storage: this browser cannot protect it. Export a ZIP backup of your saves."
  };

  function setState(next) {
    state = next;
    var line = root.document && root.document.getElementById("storage-status");
    if (line) line.textContent = TEXT[next];
  }

  async function refresh() {
    if (!manager || !manager.persisted || !manager.persist) { setState("unsupported"); return false; }
    try {
      var kept = await manager.persisted();
      setState(kept ? "protected" : "not protected");
      return kept;
    } catch (e) {
      setState("unsupported");
      return false;
    }
  }

  // Call it from a click: Firefox shows a permission prompt. It never throws, and asks once per visit at most.
  async function protect() {
    if (await refresh() || state === "unsupported" || asked) return state === "protected";
    asked = true;
    try {
      setState(await manager.persist() ? "protected" : "not protected");
    } catch (e) {
      console.warn("[storage] could not ask for persistent storage", e);
    }
    return state === "protected";
  }

  root.hell2kStorage = { protect: protect, refresh: refresh, state: function () { return state; } };
})(typeof window !== "undefined" ? window : globalThis);
