// Playground logic that does not touch the DOM: the VM session wrapper,
// framebuffer colour conversion and the shareable URL hash. app.js wires it
// to the page; tests/site.mjs uses it directly.

export const FRAME_SIZE = 4096;
export const FRAME_WIDTH = 64;
export const PRELOAD_ADDRESS = 0x6000;
export const REGISTER_NAMES = ["AX", "BX", "CX", "DX", "SP", "IP"];
// Bits of the FLAGS register (include/inventix.h).
export const FLAG_BITS = [
  ["E", 0x08, "equal"],
  ["G", 0x04, "greater"],
  ["H", 0x02, "higher (unsigned)"],
  ["L", 0x01, "lower"],
];

// Each framebuffer byte is RGB332: red in bits 7..5, green in 4..2, blue in
// 1..0. Channels are scaled so the largest value of each is full brightness.
export function rgb332ToRgba(frame, out = new Uint8ClampedArray(frame.length * 4)) {
  for (let i = 0; i < frame.length; i++) {
    const p = frame[i];
    out[i * 4] = Math.round(((p >> 5) & 7) * 255 / 7);
    out[i * 4 + 1] = Math.round(((p >> 2) & 7) * 255 / 7);
    out[i * 4 + 2] = (p & 3) * 85;
    out[i * 4 + 3] = 255;
  }
  return out;
}

export function hex16(value) {
  return "0x" + (value & 0xffff).toString(16).toUpperCase().padStart(4, "0");
}

// Programs travel in the URL hash as base64url-encoded UTF-8.
export function encodeProgram(source) {
  const bytes = new TextEncoder().encode(source);
  let binary = "";
  for (let i = 0; i < bytes.length; i += 0x8000) {
    binary += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
  }
  return btoa(binary).replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/, "");
}

// Returns the decoded source, or null if the text is not a valid encoding.
export function decodeProgram(text) {
  if (!/^[A-Za-z0-9_-]*$/.test(text)) return null;
  try {
    const binary = atob(text.replace(/-/g, "+").replace(/_/g, "/"));
    const bytes = Uint8Array.from(binary, (c) => c.charCodeAt(0));
    return new TextDecoder("utf-8", { fatal: true }).decode(bytes);
  } catch {
    return null;
  }
}

// "#program=...&preload=0" -> { source, preload }. Missing parts are null.
export function parseHash(hash) {
  const params = new URLSearchParams(hash.replace(/^#/, ""));
  const encoded = params.get("program");
  const preload = params.get("preload");
  return {
    source: encoded === null ? null : decodeProgram(encoded),
    preload: preload === null ? null : preload !== "0",
  };
}

export function formatHash({ source, preload }) {
  const parts = [];
  if (source !== null) parts.push("program=" + encodeProgram(source));
  if (!preload) parts.push("preload=0");
  return parts.length ? "#" + parts.join("&") : "";
}

// One VM in the WebAssembly module, as exported by wasm/api.c.
export class Session {
  constructor(module) {
    this.module = module;
    this.loaded = false;
  }

  // Starts a fresh VM, assembles `source` at 0 and copies `preload` (if any)
  // to PRELOAD_ADDRESS. Returns { ok, size, errorLine, message }.
  load(source, preload = null) {
    const m = this.module;
    this.loaded = false;
    if (m._ivm_reset() !== 0) return { ok: false, size: 0, errorLine: 0, message: "Out of memory" };

    const text = m.stringToNewUTF8(source);
    let size;
    try {
      size = m._ivm_assemble(text);
    } finally {
      m._free(text);
    }
    if (size < 0) {
      const errorLine = m._ivm_error_line();
      return { ok: false, size: 0, errorLine, message: `Assembly error on line ${errorLine}` };
    }

    if (preload && preload.length) {
      const ptr = m._malloc(preload.length);
      let rc;
      try {
        m.HEAPU8.set(preload, ptr);
        rc = m._ivm_load(PRELOAD_ADDRESS, ptr, preload.length);
      } finally {
        m._free(ptr);
      }
      if (rc !== 0) return { ok: false, size, errorLine: 0, message: "Preload does not fit in memory" };
    }
    this.loaded = true;
    return { ok: true, size, errorLine: 0, message: `Assembled ${size} bytes` };
  }

  // Interprets up to `budget` instructions; true once the VM has stopped.
  run(budget) {
    return this.loaded && this.module._ivm_run(budget) === 1;
  }

  step() {
    return this.run(1);
  }

  get halted() {
    return this.loaded && this.module._ivm_halted() === 1;
  }

  get exitReason() {
    return this.loaded ? this.module.UTF8ToString(this.module._ivm_exit_reason()) : "";
  }

  get exitCode() {
    return this.module._ivm_exit_code();
  }

  get retired() {
    return this.loaded ? this.module._ivm_retired() : 0;
  }

  get presents() {
    return this.loaded ? this.module._ivm_presents() : 0;
  }

  registers() {
    const values = {};
    REGISTER_NAMES.forEach((name, index) => {
      values[name] = this.loaded ? this.module._ivm_reg(index) : 0;
    });
    values.FLAGS = this.loaded ? this.module._ivm_reg(6) : 0;
    return values;
  }

  // A copy of the 4096-byte framebuffer, or zeros before the first load.
  frame() {
    if (!this.loaded) return new Uint8Array(FRAME_SIZE);
    const ptr = this.module._ivm_framebuffer();
    return this.module.HEAPU8.slice(ptr, ptr + FRAME_SIZE);
  }
}
