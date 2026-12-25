import { expect, test } from "bun:test";
import { readFileSync } from "node:fs";
import vm from "node:vm";

const script = readFileSync(new URL("../../web/scripts/storage.js", import.meta.url), "utf-8");

function load(storage?: object) {
  const line = { textContent: "" };
  const window: any = { navigator: { storage }, document: { getElementById: () => line } };
  vm.runInNewContext(script, { window, console: { warn() {} } });
  return { api: window.hell2kStorage, line };
}

test("persistent storage is requested once and the result is shown", async () => {
  let requests = 0, kept = false;
  const { api, line } = load({ persisted: async () => kept, persist: async () => { requests++; return (kept = true); } });
  await api.refresh();
  expect(requests).toBe(0);
  expect(line.textContent).toContain("not protected");
  expect(await api.protect()).toBe(true);
  expect(await api.protect()).toBe(true);
  expect(requests).toBe(1);
  expect(line.textContent).toContain("Storage: protected");
});

test("a refusal is not asked again in the same visit", async () => {
  let requests = 0;
  const { api } = load({ persisted: async () => false, persist: async () => { requests++; return false; } });
  await Promise.all([api.protect(), api.protect()]);
  expect(await api.protect()).toBe(false);
  expect(requests).toBe(1);
  expect(api.state()).toBe("not protected");
});

test("the ISO is not stored unless the player asks", () => {
  const page = readFileSync(new URL("../../web/index.html", import.meta.url), "utf-8");
  expect(page).toContain('<input id="iso-opfs" type="checkbox">');
});

test("missing or failing storage never throws", async () => {
  const failing = { persisted: async () => false, persist: async () => { throw new Error("no"); } };
  for (const storage of [undefined, {}, failing, { ...failing, persisted: failing.persist }]) {
    expect(await load(storage).api.protect()).toBe(false);
  }
});
