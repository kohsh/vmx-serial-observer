// Captures the web mixer page as a phone would show it, for the README.
//
//   node tools/web/page_screenshot.mjs <server> <out.png> [dark|light]
//
// Starts `server --mock-mixer --web` on loopback, opens the page in headless
// Chrome (CHROME overrides its path) with phone-sized mobile emulation over
// the DevTools protocol, waits for the mixer to sync, and saves a PNG.
// Needs Node 22+ (global WebSocket and fetch).

import { spawn } from "node:child_process";
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

const [serverPath, out, scheme = "dark"] = process.argv.slice(2);
if (!serverPath || !out) {
  console.error("usage: node tools/web/page_screenshot.mjs <server> <out.png> [dark|light]");
  process.exit(2);
}
const chromePath = process.env.CHROME ?? "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome";
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

const server = spawn(serverPath, ["--mock-mixer", "--tcp", "0", "--web", "0", "--web-bind", "127.0.0.1", "-q"], {
  stdio: ["ignore", "pipe", "inherit"],
});
let output = "";
server.stdout.setEncoding("utf8");
server.stdout.on("data", (chunk) => (output += chunk));
let url;
for (let i = 0; i < 200 && !url; i++) {
  url = output.match(/LISTENING (http:\/\/127\.0\.0\.1:\d+)/)?.[1];
  if (!url) await sleep(25);
}
if (!url) throw new Error(`server printed no web endpoint:\n${output}`);

const profile = mkdtempSync(join(tmpdir(), "vmxdeck-shot-"));
const chrome = spawn(
  chromePath,
  ["--headless=new", "--disable-gpu", "--no-first-run", "--hide-scrollbars", `--user-data-dir=${profile}`, "--remote-debugging-port=0", "about:blank"],
  { stdio: "ignore" },
);
try {
  let port;
  for (let i = 0; i < 200 && !port; i++) {
    try {
      port = readFileSync(join(profile, "DevToolsActivePort"), "utf8").split("\n")[0];
    } catch {
      await sleep(25);
    }
  }
  const targets = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
  const socket = new WebSocket(targets.find((t) => t.type === "page").webSocketDebuggerUrl);
  await new Promise((resolve) => (socket.onopen = resolve));
  let nextId = 0;
  const pending = new Map();
  socket.onmessage = (event) => {
    const message = JSON.parse(event.data);
    pending.get(message.id)?.(message);
    pending.delete(message.id);
  };
  const send = (method, params = {}) =>
    new Promise((resolve) => {
      pending.set(++nextId, resolve);
      socket.send(JSON.stringify({ id: nextId, method, params }));
    });

  await send("Emulation.setDeviceMetricsOverride", { width: 390, height: 520, deviceScaleFactor: 2, mobile: true });
  await send("Emulation.setEmulatedMedia", { features: [{ name: "prefers-color-scheme", value: scheme }] });
  await send("Page.navigate", { url: `${url}/` });
  for (let i = 0; i < 100; i++) {
    const probe = await send("Runtime.evaluate", {
      returnByValue: true,
      expression: `document.getElementById("link").dataset.state === "ready" && document.querySelectorAll(".channel").length > 0`,
    });
    if (probe.result.result.value) break;
    await sleep(50);
  }
  await sleep(600); // let the peak meters fill
  const shot = await send("Page.captureScreenshot", { format: "png" });
  writeFileSync(out, Buffer.from(shot.result.data, "base64"));
  socket.close();
  console.log(`wrote ${out}`);
} finally {
  chrome.kill();
  server.kill("SIGINT");
  await sleep(200);
  rmSync(profile, { recursive: true, force: true });
}
process.exit(0);
