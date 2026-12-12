// The web mixer page: a WebSocket to the host's /ws, the C wire client (in
// WebAssembly) behind it, and the DOM drawn from that client's model.

import { LinkState, VmxDeckClient } from "./vmxdeck-client.mjs";

const TICK_MS = 25;
const PEAK_PERIOD_MS = 50;
const RECONNECT_MS = [500, 1000, 2000, 4000];

const mixerEl = document.getElementById("mixer");
const linkEl = document.getElementById("link");
const noticeEl = document.getElementById("notice");

const now = () => performance.now();

let client;
let socket = null;
let reconnects = 0;
let drawnRevision = -1;
let peakEpoch = -1;
/** Faders being dragged: "d:<handle>" / "s:<handle>" -> true. */
const dragging = new Set();
/** Channel rows by key, so redraws keep the DOM (and the fader under a finger). */
const rows = new Map();
/** Device sections by device handle, kept for the same reason. */
const sections = new Map();

function showNotice(text) {
  noticeEl.textContent = text;
  noticeEl.hidden = !text;
}

/* ---- Connection ---- */

function connect() {
  const scheme = location.protocol === "https:" ? "wss" : "ws";
  socket = new WebSocket(`${scheme}://${location.host}/ws`);
  socket.binaryType = "arraybuffer";
  socket.onopen = () => {
    reconnects = 0;
    client.linkUp(now());
    flush();
  };
  socket.onmessage = (event) => {
    if (event.data instanceof ArrayBuffer) {
      client.feed(new Uint8Array(event.data), now());
      flush();
    }
  };
  socket.onclose = () => {
    socket = null;
    client.linkDown(now());
    const delay = RECONNECT_MS[Math.min(reconnects++, RECONNECT_MS.length - 1)];
    setTimeout(connect, delay);
  };
}

function flush() {
  const tx = client.takeTx();
  if (tx && socket && socket.readyState === WebSocket.OPEN) socket.send(tx);
}

function tick() {
  client.tick(now());
  if (client.linkState === LinkState.ready && peakEpoch !== client.epoch) {
    peakEpoch = client.epoch;
    client.setPeakPeriod(PEAK_PERIOD_MS);
  }
  flush();
}

/* ---- Drawing ---- */

const LINK_TEXT = {
  [LinkState.disconnected]: ["disconnected", "Disconnected"],
  [LinkState.handshaking]: ["connecting", "Connecting…"],
  [LinkState.syncing]: ["connecting", "Syncing…"],
  [LinkState.ready]: ["ready", "Connected"],
};

function el(tag, className, text) {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text !== undefined) node.textContent = text;
  return node;
}

function makeRow(key, isDevice, handle) {
  const row = el("div", "channel");
  const name = el("div", "name");
  const label = el("span");
  const value = el("span", "value");
  name.append(label, value);

  const fader = el("input");
  fader.type = "range";
  fader.min = "0";
  fader.max = "100";
  fader.step = "1";
  const release = () => dragging.delete(key);
  fader.addEventListener("pointerdown", () => dragging.add(key));
  fader.addEventListener("pointerup", release);
  fader.addEventListener("pointercancel", release);
  fader.addEventListener("change", release);
  fader.addEventListener("input", () => {
    const volume = Number(fader.value) / 100;
    client.setVolume(isDevice, handle, volume, now());
    value.textContent = `${fader.value}%`;
    fader.style.setProperty("--fill", `${fader.value}%`);
    flush();
  });

  const meter = el("div", "meter");
  const bar = el("span");
  meter.append(bar);

  const mute = el("button", "mute", "Mute");
  mute.type = "button";
  mute.addEventListener("click", () => {
    const pressed = mute.getAttribute("aria-pressed") === "true";
    client.setMute(isDevice, handle, !pressed);
    flush();
  });

  row.append(name, fader, meter, mute);
  return { row, label, value, fader, bar, mute };
}

function updateRow(r, key, channel, isMaster) {
  r.row.classList.toggle("master", isMaster);
  r.row.classList.toggle("muted", channel.muted);
  const locked = channel.controllable === false;
  r.row.classList.toggle("locked", locked);
  // The device's name heads its card; its own row is its master volume.
  r.label.textContent = isMaster ? "Volume" : channel.name || "App";
  r.fader.disabled = locked;
  r.mute.disabled = locked;
  r.mute.setAttribute("aria-pressed", String(channel.muted));
  r.mute.textContent = channel.muted ? "Muted" : "Mute";
  r.fader.setAttribute("aria-label", `${channel.name || "App"} volume`);
  if (!dragging.has(key)) {
    const percent = Math.round(channel.volume * 100);
    r.fader.value = String(percent);
    r.value.textContent = `${percent}%`;
    r.fader.style.setProperty("--fill", `${percent}%`);
  }
}

function draw() {
  const state = LINK_TEXT[client.linkState] ?? LINK_TEXT[LinkState.disconnected];
  linkEl.dataset.state = state[0];
  linkEl.textContent = state[1];

  const revision = client.revision;
  if (revision !== drawnRevision) {
    drawnRevision = revision;
    drawMixer();
  }
  drawPeaks();
  requestAnimationFrame(draw);
}

function drawMixer() {
  const devices = client.devices();
  const sessions = client.sessions();
  const seenRows = new Set();
  const seenSections = new Set();
  const order = [];

  for (const device of devices) {
    let sec = sections.get(device.handle);
    if (!sec) {
      sec = { section: el("section", "device"), heading: el("h2") };
      sections.set(device.handle, sec);
    }
    seenSections.add(device.handle);
    sec.heading.replaceChildren(device.name || "Device");
    if (device.isDefault) sec.heading.append(el("span", "badge", "Default"));

    const channels = [{ isDevice: true, channel: device }];
    for (const s of sessions) if (s.device === device.handle) channels.push({ isDevice: false, channel: s });

    const children = [sec.heading];
    for (const { isDevice, channel } of channels) {
      const key = `${isDevice ? "d" : "s"}:${channel.handle}`;
      seenRows.add(key);
      let r = rows.get(key);
      if (!r) {
        r = makeRow(key, isDevice, channel.handle);
        rows.set(key, r);
      }
      updateRow(r, key, channel, isDevice);
      children.push(r.row);
    }
    placeChildren(sec.section, children);
    order.push(sec.section);
  }
  for (const key of rows.keys()) if (!seenRows.has(key)) { rows.delete(key); dragging.delete(key); }
  for (const handle of sections.keys()) if (!seenSections.has(handle)) sections.delete(handle);

  placeChildren(mixerEl, order);
  if (client.linkState === LinkState.ready && devices.length === 0) showNotice("The host has no audio devices.");
  else showNotice("");
}

/**
 * Makes `parent`'s children exactly `children`, in order, moving a node only
 * when it is out of place. A node taken out of the page, even briefly, loses
 * the pointer: a fader under a finger would stop following it mid-drag.
 */
function placeChildren(parent, children) {
  children.forEach((child, i) => {
    const current = parent.children[i] ?? null;
    if (current !== child) parent.insertBefore(child, current);
  });
  while (parent.children.length > children.length) parent.lastElementChild.remove();
}

function drawPeaks() {
  const devices = client.devices();
  const sessions = client.sessions();
  for (const d of devices) setPeak(`d:${d.handle}`, d.peak);
  for (const s of sessions) setPeak(`s:${s.handle}`, s.peak);
}

function setPeak(key, peak) {
  const r = rows.get(key);
  if (!r) return;
  const level = Math.max(0, Math.min(1, peak));
  r.bar.style.setProperty("--scale", level > 0 ? String(level) : "1");
  r.bar.style.transform = `scaleX(${level})`;
}

/* ---- Start ---- */

async function main() {
  try {
    client = await VmxDeckClient.load("vmxdeck_web_client.wasm");
  } catch (error) {
    linkEl.dataset.state = "disconnected";
    linkEl.textContent = "Unavailable";
    showNotice(
      "This host was built without the web client module. Build the web " +
        "preset (python3 vmxdeck.py --run web-test), then rebuild the server.",
    );
    console.error(error);
    return;
  }
  connect();
  setInterval(tick, TICK_MS);
  requestAnimationFrame(draw);
}

main();
