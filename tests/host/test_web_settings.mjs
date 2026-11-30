import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { createContext, runInContext } from "node:vm";

class Element {
  children = [];
  listeners = {};
  value = "";
  disabled = false;

  appendChild(child) { this.children.push(child); }
  append(...children) { children.forEach((child) => this.appendChild(child)); }
  addEventListener(event, handler) { this.listeners[event] = handler; }
  replaceChildren() { this.children = []; }
  querySelectorAll() {
    return this.children.flatMap((child) => child.children).filter((child) => child.tag === "input");
  }
  reportValidity() { return true; }
  focus() {}
}

const elements = new Map();
function getElementById(id) {
  if (!elements.has(id)) elements.set(id, new Element());
  return elements.get(id);
}

const requests = [];
const events = [];
let reply;
let confirm = true;
const context = createContext({
  document: {
    getElementById,
    createElement: (tag) => Object.assign(new Element(), { tag }),
    dispatchEvent: (event) => events.push(event.type),
  },
  window: { confirm: () => confirm },
  async fetch(url, options) {
    requests.push({ url, ...options });
    return { ok: reply.ok, text: async () => reply.body };
  },
  AbortController,
  Event,
  setTimeout,
  clearTimeout,
  showModal() {},
});
const asset = new URL("../../components/net/embedded/setting.js", import.meta.url);
runInContext(readFileSync(asset, "utf8"), context, { filename: asset.pathname });
const update = (method) => runInContext("updateAgenda(" + JSON.stringify(method) + ")", context);
const rows = getElementById("agenda-rows");
const status = getElementById("agenda-status");

await update("POST");
assert.equal(requests.length, 0);
reply = { ok: true, body: "2028-02-29 09:30 | Leap day\r\n2028-03-01 07:30 | Breakfast\r\n" };
await update("GET");
assert.equal(rows.children.length, 2);
const first = rows.children[0];
for (const invalid of ["2026-02-29 10:00", "2028-04-31 10:00", "2028-02-29 24:00"]) {
  reply = { ok: true, body: invalid + " | Invalid" };
  await update("GET");
  assert.equal(rows.children[0], first);
  assert.match(status.textContent, /форматі/);
}

reply = { ok: true, body: Array(13).fill("2028-02-29 09:30 | Event").join("\n") };
await update("GET");
assert.equal(rows.children[0], first);
assert.match(status.textContent, /форматі/);

const [date, , title] = first.querySelectorAll();
date.value = "2026-02-29";
const beforeInvalidSave = requests.length;
await update("POST");
assert.equal(requests.length, beforeInvalidSave);
date.value = "2028-02-29";
title.value = "Ранок";
await update("POST");
assert.equal(requests.length, beforeInvalidSave);

title.value = "Edited";
reply = { ok: false, body: "Save failed" };
await update("POST");
assert.equal(status.textContent, "Save failed");
assert.equal(title.value, "Edited");
assert.deepEqual(events, []);

reply = { ok: true, body: "" };
await update("POST");
assert.equal(requests.at(-1).body, "2028-02-29 09:30 | Edited\n2028-03-01 07:30 | Breakfast");
assert.deepEqual(events, ["dashboard-refresh"]);
await update("GET");
assert.equal(rows.children.length, 0);
await update("POST");
assert.equal(requests.at(-1).body, "");

const clear = runInContext("clearCredential", context);
const password = { id: "PWD", value: "draft" };
const button = {};
const beforeClear = requests.length;
confirm = false;
await clear(password, button);
assert.equal(requests.length, beforeClear);
confirm = true;
reply = { ok: false, body: "Clear failed" };
await clear(password, button);
assert.equal(password.value, "draft");
assert.equal(button.disabled, false);
reply = { ok: true, body: "" };
await clear(password, button);
assert.equal(requests.at(-1).url, "/api/v1/credentials/clear");
assert.equal(requests.at(-1).headers["X-Kitchen-Clock-Intent"], "clear-credential");
assert.equal(requests.at(-1).body, "wifi");
assert.equal(password.value, "");

const key = { id: "Key", value: "draft" };
await clear(key, button);
assert.equal(requests.at(-1).body, "weather");
assert.equal(key.value, "");
