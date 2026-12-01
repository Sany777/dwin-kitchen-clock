import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { setImmediate as flush } from "node:timers/promises";
import { createContext, runInContext } from "node:vm";

const assets = new URL("../../components/net/embedded/", import.meta.url);

function fixture(reducedMotion = false) {
  let now = 0;
  let nextId = 0;
  let motionChange;
  let resize;
  const tasks = new Map();
  const frames = new Map();
  const listeners = new Map();
  const requests = [];
  const storage = new Map();
  const fields = new Map(["clock", "room", "timer", "connection", "weather-age", "rates-age"]
    .map((dash) => [dash, { dataset: { dash }, textContent: "" }]));
  const fish = Array.from({ length: 5 }, () => ({ style: {} }));
  const elements = new Map([["aquarium", { dataset: {}, querySelectorAll: () => fish }]]);
  for (const id of ["aqua-pause", "aqua-speed", "aqua-light"]) {
    const control = {
      events: {},
      addEventListener(type, callback) { this.events[type] = callback; },
    };
    elements.set(id, control);
  }

  const document = {
    body: { dataset: {}, addEventListener() {} },
    hidden: false,
    getElementById: (id) => elements.get(id),
    querySelector(selector) {
      if (selector === "[data-dashboard]") return { querySelectorAll: () => fields.values() };
      assert.equal(selector, '[data-dash="clock"]');
      return fields.get("clock");
    },
    querySelectorAll: () => [],
    addEventListener(type, callback) {
      if (!listeners.has(type)) listeners.set(type, []);
      listeners.get(type).push(callback);
    },
  };

  function schedule(callback, delay, repeat = false) {
    tasks.set(++nextId, { callback, delay, repeat, at: now + delay });
    return nextId;
  }

  const context = createContext({
    window: { document },
    document,
    AbortController,
    performance: { now: () => now },
    setTimeout: schedule,
    clearTimeout: (id) => tasks.delete(id),
    setInterval: (fn, delay) => schedule(fn, delay, true),
    clearInterval: (id) => tasks.delete(id),
    localStorage: { getItem: (key) => storage.get(key), setItem: (key, value) => storage.set(key, value) },
    fetch(url, { signal, cache }) {
      assert.equal(url, "/api/v1/dashboard");
      assert.equal(cache, "no-store");
      return new Promise((resolve, reject) => {
        signal.addEventListener("abort", () => reject(signal.reason), { once: true });
        requests.push({ signal, resolve, reject });
      });
    },
    matchMedia() {
      return {
        matches: reducedMotion,
        addEventListener: (_, callback) => { motionChange = callback; },
      };
    },
    requestAnimationFrame(callback) { frames.set(++nextId, callback); return nextId; },
    cancelAnimationFrame: (id) => frames.delete(id),
    ResizeObserver: class {
      constructor(callback) { resize = callback; }
      observe() {}
    },
    MutationObserver: class { observe() {} },
  });

  function run(file) {
    runInContext(readFileSync(new URL(file, assets), "utf8"), context, { filename: file });
  }

  async function advance(ms) {
    const end = now + ms;
    for (;;) {
      const next = [...tasks.entries()].filter(([, task]) => task.at <= end)
        .sort(([, a], [, b]) => a.at - b.at)[0];
      if (!next) break;
      const [id, task] = next;
      now = task.at;
      if (task.repeat) task.at += task.delay;
      else tasks.delete(id);
      task.callback();
      await flush();
    }
    now = end;
  }

  function dispatch(type) {
    for (const callback of listeners.get(type) ?? []) callback();
  }

  function complete(clock = "23:59:59") {
    requests.at(-1).resolve({
      ok: true,
      json: async () => ({
        version: 1,
        clock,
        timer_s: 3,
        weather: { age_s: 10800 },
        room: { age_s: 10, temperature_c: 23.5, humidity_percent: 60 },
        rates: { age_s: 10800 },
        events: [],
      }),
    });
  }

  return {
    run, requests, advance, dispatch, complete, frames, fish, elements,
    visible(value) { document.hidden = !value; dispatch("visibilitychange"); },
    text: (key) => fields.get(key).textContent,
    motion: (matches) => motionChange({ matches }),
    resize: (width, height) => resize([{ contentRect: { width, height } }]),
  };
}

async function testPolling() {
  const browser = fixture();
  browser.run("script.js");
  browser.dispatch("dashboard-refresh");
  assert.equal(browser.requests.length, 1);
  browser.complete();
  await flush();
  assert.equal(browser.text("clock"), "23:59:59");
  assert.match(browser.text("weather-age"), /Оновлено 3 год/);
  assert.match(browser.text("rates-age"), /Оновлено 3 год/);
  await browser.advance(2000);
  assert.equal(browser.text("clock"), "00:00:01");
  assert.equal(browser.text("timer"), "00:01");

  await browser.advance(13000);
  assert.equal(browser.requests.length, 2);
  await browser.advance(8000);
  assert.equal(browser.requests[1].signal.aborted, true);
  assert.match(browser.text("connection"), /останні дані/);
  assert.match(browser.text("room"), /°C/);

  for (const delay of [30000, 60000, 120000, 120000]) {
    const before = browser.requests.length;
    await browser.advance(delay - 1);
    assert.equal(browser.requests.length, before);
    await browser.advance(1);
    assert.equal(browser.requests.length, before + 1);
    browser.requests.at(-1).reject(new Error("disconnected"));
    await flush();
  }
  await browser.advance(120000);
  browser.complete("08:00:00");
  await flush();
  assert.match(browser.text("connection"), /Локальний доступ/);

  const before = browser.requests.length;
  await browser.advance(15000);
  assert.equal(browser.requests.length, before + 1);
  browser.visible(false);
  browser.visible(true);
  await flush();
  await browser.advance(0);
  assert.equal(browser.requests[before].signal.reason, "hidden");
  assert.equal(browser.requests.length, before + 2);

  browser.visible(false);
  await flush();
  await browser.advance(240000);
  assert.equal(browser.requests.length, before + 2);
  assert.match(browser.text("connection"), /Локальний доступ/);
}

async function testAquarium() {
  const browser = fixture(true);
  browser.run("script.js");
  browser.complete("08:00:00");
  await flush();
  browser.run("aqua.js");
  assert.equal(browser.frames.size, 0);
  assert.equal(browser.elements.get("aquarium").dataset.light, "day");
  browser.resize(360, 260);
  assert.match(browser.fish[0].style.transform, /translate/);

  browser.motion(false);
  assert.equal(browser.frames.size, 1);
  const [[id, frame]] = browser.frames;
  browser.frames.delete(id);
  frame(100);
  assert.equal(browser.frames.size, 1);
  browser.visible(false);
  assert.equal(browser.frames.size, 0);
  browser.visible(true);
  assert.equal(browser.frames.size, 1);
  browser.elements.get("aqua-pause").events.click();
  assert.equal(browser.frames.size, 0);
}

if (process.argv[2] === "polling") await testPolling();
else if (process.argv[2] === "aquarium") await testAquarium();
else assert.fail("Expected polling or aquarium");
