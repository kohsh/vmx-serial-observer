// Integration test: the web mixer page against a real `server --web`.
//
//   node test_web_mixer.mjs <path to server>
//
// Starts the server on a mock mixer, then plays two browsers: it fetches the
// page, the loader (vmxdeck-client.mjs) and the WebAssembly module the server
// serves, opens /ws with each, and checks that a volume set by one reaches
// the other through the host, then that the server exits cleanly on SIGINT
// (POSIX only). Exits 77 (skipped) when this Node has no WebSocket or the
// server was built without the module.

import { spawn } from "node:child_process";
import { once } from "node:events";

const SKIP = 77;
const serverPath = process.argv[2];
if (!serverPath) {
  console.error("usage: node test_web_mixer.mjs <server>");
  process.exit(2);
}
if (typeof WebSocket === "undefined") {
  console.log("SKIP: this Node has no global WebSocket (needs Node 22+)");
  process.exit(SKIP);
}

function check(condition, message) {
  if (!condition) throw new Error(message);
}

async function waitFor(predicate, label, timeoutMs = 5000) {
  const deadline = Date.now() + timeoutMs;
  while (Date.now() < deadline) {
    if (predicate()) return;
    await new Promise((resolve) => setTimeout(resolve, 10));
  }
  throw new Error(`timed out waiting for ${label}`);
}

/** Starts the server and resolves with its web endpoint. */
async function startServer() {
  // --tcp 0 keeps serial auto-detect off; the web mixer stays on loopback.
  const server = spawn(serverPath, ["--mock-mixer", "--tcp", "0", "--web", "0", "--web-bind", "127.0.0.1", "-q"], {
    stdio: ["ignore", "pipe", "inherit"],
  });
  let buffered = "";
  const endpoint = await new Promise((resolve, reject) => {
    const timer = setTimeout(() => reject(new Error(`no web endpoint; output:\n${buffered}`)), 10000);
    server.stdout.setEncoding("utf8");
    server.stdout.on("data", (chunk) => {
      buffered += chunk;
      const match = buffered.match(/LISTENING (http:\/\/127\.0\.0\.1:\d+)/);
      if (match) {
        clearTimeout(timer);
        resolve(match[1]);
      }
    });
    server.on("exit", (code) => reject(new Error(`server exited (${code}); output:\n${buffered}`)));
  });
  return { server, endpoint };
}

/** One browser: the page's loader and module on a WebSocket. */
async function openBrowser(VmxDeckClient, wasm, endpoint) {
  const client = await VmxDeckClient.load(wasm);
  const socket = new WebSocket(endpoint.replace("http://", "ws://") + "/ws");
  socket.binaryType = "arraybuffer";
  const start = performance.now();
  const now = () => performance.now() - start;
  const flush = () => {
    const tx = client.takeTx();
    if (tx && socket.readyState === WebSocket.OPEN) socket.send(tx);
  };
  socket.onmessage = (event) => {
    client.feed(new Uint8Array(event.data), now());
    flush();
  };
  await new Promise((resolve, reject) => {
    socket.onopen = resolve;
    socket.onerror = () => reject(new Error("WebSocket failed to open"));
  });
  client.linkUp(now());
  flush();
  const timer = setInterval(() => {
    client.tick(now());
    flush();
  }, 20);
  return {
    client,
    now,
    flush,
    close() {
      clearInterval(timer);
      socket.close();
    },
  };
}

async function main() {
  const { server, endpoint } = await startServer();
  const browsers = [];
  let passed = false;
  try {
    const page = await fetch(`${endpoint}/`);
    check(page.status === 200, `GET / returned ${page.status}`);
    check((await page.text()).includes("app.js"), "the page does not load app.js");
    check((await fetch(`${endpoint}/app.js`)).status === 200, "GET /app.js failed");
    check((await fetch(`${endpoint}/nope`)).status === 404, "a missing file was served");

    const wasmResponse = await fetch(`${endpoint}/vmxdeck_web_client.wasm`);
    if (wasmResponse.status === 404) {
      console.log("SKIP: the server was built without vmxdeck_web_client.wasm");
      process.exitCode = SKIP;
      return;
    }
    check(wasmResponse.headers.get("content-type") === "application/wasm", "wrong .wasm content type");
    const wasm = new Uint8Array(await wasmResponse.arrayBuffer());

    // Import the loader exactly as the server serves it.
    const loaderSource = await (await fetch(`${endpoint}/vmxdeck-client.mjs`)).text();
    const { VmxDeckClient, LinkState } = await import(
      `data:text/javascript;charset=utf-8,${encodeURIComponent(loaderSource)}`
    );

    const a = await openBrowser(VmxDeckClient, wasm, endpoint);
    const b = await openBrowser(VmxDeckClient, wasm, endpoint);
    browsers.push(a, b);
    for (const [name, browser] of [["A", a], ["B", b]]) {
      await waitFor(
        () => browser.client.linkState === LinkState.ready && browser.client.devices().length > 0,
        `browser ${name} to sync the mock mixer`,
      );
    }
    const device = a.client.devices()[0];
    console.log(`synced: ${a.client.devices().length} devices, ${a.client.sessions().length} sessions`);
    check(device.name.length > 0, "a device has no name");

    const target = device.volume > 0.5 ? 0.2 : 0.8;
    a.client.setVolume(true, device.handle, target, a.now());
    a.flush();
    await waitFor(() => {
      const seen = b.client.devices().find((d) => d.handle === device.handle);
      return seen && Math.abs(seen.volume - target) < 0.01;
    }, "browser B to see browser A's volume");

    // Peak meters: the page asks for them once synced, as here.
    check(a.client.setPeakPeriod(50), "setPeakPeriod was not sent");
    a.flush();
    await waitFor(
      () => a.client.devices().some((d) => d.peak > 0) || a.client.sessions().some((s) => s.peak > 0),
      "peak levels to arrive",
    );

    const muted = !device.muted;
    check(a.client.setMute(true, device.handle, muted), "setMute was not sent");
    a.flush();
    await waitFor(
      () => b.client.devices().find((d) => d.handle === device.handle)?.muted === muted,
      "browser B to see browser A's mute",
    );
    console.log("PASS: web mixer page, module and /ws served; changes reach other browsers");
    passed = true;
  } finally {
    for (const browser of browsers) browser.close();
    server.kill("SIGINT");
    await Promise.race([once(server, "exit"), new Promise((r) => setTimeout(r, 3000))]);
    if (server.exitCode === null && server.signalCode === null) {
      // Still running after SIGINT (POSIX), or kill() did not take (Windows).
      server.kill("SIGKILL");
      // Only when the test passed so far: do not hide an earlier failure.
      if (passed) throw new Error("server did not exit on SIGINT");
    }
  }
  // Windows has no SIGINT to send: kill() terminates the process there.
  if (passed && process.platform !== "win32") {
    check(server.exitCode === 0, `server exited with ${server.exitCode} (signal ${server.signalCode})`);
  }
}

main().catch((error) => {
  console.error(`FAIL: ${error.message}`);
  process.exit(1);
});
