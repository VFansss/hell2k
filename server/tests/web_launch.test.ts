import { expect, test } from "bun:test";
import { readFileSync } from "node:fs";
import vm from "node:vm";

const bridge = readFileSync(new URL("../../web/scripts/iso_bridge.js", import.meta.url), "utf-8");

function launchFixture(cachedFile = null) {
  const elements = new Map();
  function element(id) {
    if (!elements.has(id)) {
      elements.set(id, {
        dataset: {},
        handlers: {},
        classList: { toggle() {} },
        addEventListener(type, handler) { this.handlers[type] = handler; },
      });
    }
    return elements.get(id);
  }

  let starts = 0;
  let message = "";
  const Module = {
    _hell2k_start_web() { starts++; return 1; },
    setStatus(text) { message = text; },
  };
  const window = { Module };
  vm.runInNewContext(bridge, {
    window,
    Module,
    document: { getElementById: element, querySelector: () => null },
    navigator: {
      storage: {
        async getDirectory() {
          return {
            async getFileHandle() {
              if (!cachedFile) throw new Error("No cached ISO");
              return { async getFile() { return cachedFile; } };
            },
          };
        },
      },
    },
  });
  window.hell2kAttachIsoBridge(Module);
  return { Module, element, starts: () => starts, message: () => message };
}

test("preloaded game data shows Play and starts once only after the button is pressed", async () => {
  const { Module, element, starts, message } = launchFixture();
  Module.pspReadyToPlay();
  expect(element("stage").dataset.state).toBe("ready");
  expect(element("btn-clear-iso").hidden).toBe(true);
  expect(message()).toBe("Ready to play");
  expect(starts()).toBe(0);
  const play = element("btn-start");
  expect(play.disabled).toBe(false);
  await play.handlers.click();
  await play.handlers.click();
  expect(starts()).toBe(1);
});

test("cached and missing ISOs both wait for user input", async () => {
  for (const cachedFile of [null, { name: "game.iso", size: 2 * 1024 * 1024 }]) {
    const { Module, element, starts } = launchFixture(cachedFile);
    Module.pspNeedIso();
    await new Promise(resolve => setTimeout(resolve, 0));
    expect(element("stage").dataset.state).toBe(cachedFile ? "ready" : "setup");
    expect(element("btn-start").disabled).toBe(!cachedFile);
    expect(starts()).toBe(0);
  }
});
