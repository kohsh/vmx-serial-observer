// The VMX Deck wire client, in the browser: loads vmxdeck_web_client.wasm (the C
// client_core compiled with Emscripten) and wraps its C API. The module has
// no imports and needs no runtime; this file is all the glue there is.

const decoder = new TextDecoder();

/** Link states, as `vmxDeckClientLinkState_t`. */
export const LinkState = Object.freeze({
  disconnected: 0,
  handshaking: 1,
  syncing: 2,
  ready: 3,
});

export class VmxDeckClient {
  /**
   * Loads the module. `source` is a URL, a Response, or the bytes.
   * @returns {Promise<VmxDeckClient>}
   */
  static async load(source) {
    let instance;
    if (source instanceof ArrayBuffer || ArrayBuffer.isView(source)) {
      ({ instance } = await WebAssembly.instantiate(source, {}));
    } else {
      const response = source instanceof Response ? source : await fetch(source);
      if (WebAssembly.instantiateStreaming && response.headers.get("content-type") === "application/wasm") {
        ({ instance } = await WebAssembly.instantiateStreaming(response, {}));
      } else {
        ({ instance } = await WebAssembly.instantiate(await response.arrayBuffer(), {}));
      }
    }
    return new VmxDeckClient(instance);
  }

  constructor(instance) {
    this.x = instance.exports;
    this.memory = this.x.memory;
    // Standalone modules call their C constructors from _initialize.
    if (this.x._initialize) this.x._initialize();
    this.p = this.x.vmxDeckWebClientCreate();
    if (!this.p) throw new Error("vmxDeckWebClientCreate failed");
    this.rxCapacity = this.x.vmxDeckWebClientRxCapacity();
  }

  /** The socket opened. */
  linkUp(nowMs) { this.x.vmxDeckWebClientLinkUp(this.p, nowMs >>> 0); }

  /** The socket closed. */
  linkDown(nowMs) { this.x.vmxDeckWebClientLinkDown(this.p, nowMs >>> 0); }

  /** Feeds received bytes. Returns true if the mixer changed. */
  feed(bytes, nowMs) {
    let changed = false;
    for (let at = 0; at < bytes.length; at += this.rxCapacity) {
      const chunk = bytes.subarray(at, at + this.rxCapacity);
      new Uint8Array(this.memory.buffer, this.x.vmxDeckWebClientRxBuffer(this.p), chunk.length).set(chunk);
      changed = this.x.vmxDeckWebClientFeed(this.p, chunk.length, nowMs >>> 0) !== 0 || changed;
    }
    return changed;
  }

  /** Runs timers. Returns true if the mixer changed. */
  tick(nowMs) { return this.x.vmxDeckWebClientTick(this.p, nowMs >>> 0) !== 0; }

  /** Takes the bytes to send (a copy), or null if there are none. */
  takeTx() {
    const size = this.x.vmxDeckWebClientTxSize(this.p);
    if (size === 0) return null;
    const out = new Uint8Array(this.memory.buffer, this.x.vmxDeckWebClientTxData(this.p), size).slice();
    this.x.vmxDeckWebClientTxClear(this.p);
    return out;
  }

  get revision() { return this.x.vmxDeckWebClientRevision(this.p) >>> 0; }
  get linkState() { return this.x.vmxDeckWebClientLinkState(this.p); }
  get epoch() { return this.x.vmxDeckWebClientEpoch(this.p) >>> 0; }

  /** The devices, default first as the host lists them. */
  devices() {
    const x = this.x, p = this.p, out = [];
    for (let i = 0, n = x.vmxDeckWebClientDeviceCount(p); i < n; i++) {
      out.push({
        handle: x.vmxDeckWebClientDeviceHandle(p, i),
        name: this.string(x.vmxDeckWebClientDeviceName(p, i)),
        volume: x.vmxDeckWebClientDeviceVolume(p, i),
        peak: x.vmxDeckWebClientDevicePeak(p, i),
        muted: x.vmxDeckWebClientDeviceMuted(p, i) !== 0,
        isDefault: x.vmxDeckWebClientDeviceIsDefault(p, i) !== 0,
      });
    }
    return out;
  }

  /** The app sessions. */
  sessions() {
    const x = this.x, p = this.p, out = [];
    for (let i = 0, n = x.vmxDeckWebClientSessionCount(p); i < n; i++) {
      out.push({
        handle: x.vmxDeckWebClientSessionHandle(p, i),
        device: x.vmxDeckWebClientSessionDevice(p, i),
        name: this.string(x.vmxDeckWebClientSessionName(p, i)),
        volume: x.vmxDeckWebClientSessionVolume(p, i),
        peak: x.vmxDeckWebClientSessionPeak(p, i),
        muted: x.vmxDeckWebClientSessionMuted(p, i) !== 0,
        controllable: x.vmxDeckWebClientSessionControllable(p, i) !== 0,
        isSystemSounds: x.vmxDeckWebClientSessionIsSystemSounds(p, i) !== 0,
      });
    }
    return out;
  }

  setVolume(isDevice, handle, volume, nowMs) {
    this.x.vmxDeckWebClientSetVolume(this.p, isDevice ? 1 : 0, handle, volume, nowMs >>> 0);
  }

  setMute(isDevice, handle, muted) {
    return this.x.vmxDeckWebClientSetMute(this.p, isDevice ? 1 : 0, handle, muted ? 1 : 0) !== 0;
  }

  setPeakPeriod(periodMs) { return this.x.vmxDeckWebClientSetPeakPeriod(this.p, periodMs >>> 0) !== 0; }

  string(ptr) {
    const bytes = new Uint8Array(this.memory.buffer, ptr);
    const end = bytes.indexOf(0);
    return decoder.decode(bytes.subarray(0, end < 0 ? 0 : end));
  }
}
