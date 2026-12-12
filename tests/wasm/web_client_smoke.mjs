// Smoke test of vmxdeck_web_client.wasm through the page's own loader
// (src/web_client/page/vmxdeck-client.mjs), under Node. The full protocol is
// tested on the host (WebClientTest) and end to end against the server.
//
// Usage: node web_client_smoke.mjs <vmxdeck_web_client.wasm>

import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import { LinkState, VmxDeckClient } from "../../src/web_client/page/vmxdeck-client.mjs";

const client = await VmxDeckClient.load(await readFile(process.argv[2]));

assert.equal(client.linkState, LinkState.disconnected);
assert.deepEqual(client.devices(), []);
assert.equal(client.takeTx(), null);

// Link up: a CLIENT_HELLO frame, COBS-encoded and 0-terminated.
client.linkUp(100);
assert.equal(client.linkState, LinkState.handshaking);
const hello = client.takeTx();
assert.ok(hello && hello.length > 4, "a hello frame");
assert.equal(hello[hello.length - 1], 0);
assert.ok(!hello.subarray(0, -1).includes(0), "no 0 inside a COBS frame");
assert.equal(client.takeTx(), null, "taken once");

// Noise, longer than the receive buffer, decodes to nothing.
const noise = new Uint8Array(client.rxCapacity * 3).fill(0xa5);
assert.equal(client.feed(noise, 200), false);
assert.deepEqual(client.sessions(), []);

// With no server the client retries its hello, and goes on ticking.
let retried = false;
for (let t = 300; t < 5000; t += 100) {
  client.tick(t);
  if (client.takeTx()) retried = true;
}
assert.ok(retried, "hello is retried");
client.linkDown(5000);
assert.equal(client.linkState, LinkState.disconnected);

console.log("web_client_smoke: OK");
