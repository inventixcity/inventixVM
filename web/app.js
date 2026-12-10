// Wires the playground page to the WebAssembly build of the VM.
import {
  FLAG_BITS, FRAME_WIDTH, REGISTER_NAMES, Session,
  formatHash, hex16, parseHash, rgb332ToRgba,
} from "./playground.js";

// Instructions interpreted per animation frame while running. field.asm
// needs a few million, so it finishes in well under a second.
const SLICE = 250_000;

const $ = (id) => document.getElementById(id);
const ui = {
  run: $("run"), step: $("step"), reset: $("reset"), share: $("share"),
  preload: $("preload"), source: $("source"), status: $("status"),
  screen: $("screen"), registers: $("registers"), retired: $("retired"),
  presents: $("presents"), state: $("state"), output: $("output"),
};

const context = ui.screen.getContext("2d");
const image = context.createImageData(FRAME_WIDTH, FRAME_WIDTH);

let session = null;
let defaultSource = "";
let moonsFrame = null;
let running = false;
let dirty = true;   // the editor or preload changed since the last assemble
let output = [];

function setStatus(message, isError = false) {
  ui.status.textContent = message;
  ui.status.classList.toggle("error", isError);
}

function appendOutput(line) {
  output.push(line);
  if (output.length > 200) output = output.slice(-200);
  ui.output.textContent = output.join("\n");
  ui.output.scrollTop = ui.output.scrollHeight;
}

function buildRegisterRows() {
  for (const name of [...REGISTER_NAMES, "FLAGS"]) {
    const row = document.createElement("tr");
    const th = document.createElement("th");
    th.scope = "row";
    th.textContent = name;
    const td = document.createElement("td");
    td.id = "reg-" + name;
    row.append(th, td);
    ui.registers.append(row);
  }
  const flags = $("reg-FLAGS");
  for (const [letter, , title] of FLAG_BITS) {
    const span = document.createElement("span");
    span.className = "flag";
    span.textContent = letter;
    span.title = title;
    span.dataset.flag = letter;
    flags.append(span);
  }
  flags.append(document.createElement("span"));
}

function stateText() {
  if (!session.loaded) return dirty ? "not assembled" : "idle";
  if (session.halted) return `stopped (${session.exitReason}, exit code ${session.exitCode})`;
  return running ? "running" : "paused";
}

function render() {
  rgb332ToRgba(session.frame(), image.data);
  context.putImageData(image, 0, 0);

  const regs = session.registers();
  for (const name of REGISTER_NAMES) $("reg-" + name).textContent = hex16(regs[name]);
  const flags = $("reg-FLAGS");
  for (const [letter, bit] of FLAG_BITS) {
    flags.querySelector(`[data-flag="${letter}"]`).classList.toggle("on", (regs.FLAGS & bit) !== 0);
  }
  flags.lastChild.textContent = " " + hex16(regs.FLAGS);

  ui.retired.textContent = session.retired.toLocaleString("en-US");
  ui.presents.textContent = String(session.presents);
  ui.state.textContent = stateText();
  ui.run.textContent = running ? "Pause"
    : session.loaded && !session.halted && !dirty && session.retired > 0 ? "Continue"
    : "Assemble and run";
}

function selectLine(line) {
  const lines = ui.source.value.split("\n");
  if (line < 1 || line > lines.length) return;
  let start = 0;
  for (let i = 0; i < line - 1; i++) start += lines[i].length + 1;
  ui.source.focus();
  ui.source.setSelectionRange(start, start + lines[line - 1].length);
  // Scroll the selected line into view.
  const lineHeight = parseFloat(getComputedStyle(ui.source).lineHeight) || 19;
  ui.source.scrollTop = Math.max(0, (line - 3) * lineHeight);
}

// Assembles the editor contents into a fresh VM. Returns false on error.
function assemble() {
  output = [];
  ui.output.textContent = "";
  const result = session.load(ui.source.value, ui.preload.checked ? moonsFrame : null);
  dirty = false;
  if (!result.ok) {
    setStatus(result.message, true);
    if (result.errorLine) selectLine(result.errorLine);
    render();
    return false;
  }
  setStatus(result.message);
  return true;
}

function reportStop() {
  const count = session.retired.toLocaleString("en-US");
  setStatus(`Stopped: ${session.exitReason}, exit code ${session.exitCode}, after ${count} instructions`,
            session.exitCode !== 0);
}

function tick() {
  if (!running) return;
  if (session.run(SLICE)) {
    running = false;
    reportStop();
  }
  render();
  if (running) requestAnimationFrame(tick);
}

function run() {
  if (running) {
    running = false;
    setStatus("Paused");
    render();
    return;
  }
  if (dirty || !session.loaded || session.halted) {
    if (!assemble()) return;
  }
  running = true;
  render();
  requestAnimationFrame(tick);
}

function step() {
  running = false;
  if (dirty || !session.loaded) {
    if (!assemble()) return;
  }
  if (session.halted) {
    setStatus("The program has stopped. Reset to start again.");
  } else if (session.step()) {
    reportStop();
  } else {
    setStatus(`Stepped to IP ${hex16(session.registers().IP)}`);
  }
  render();
}

function reset() {
  running = false;
  assemble();
  render();
}

function currentHash() {
  const source = ui.source.value === defaultSource ? null : ui.source.value;
  return formatHash({ source, preload: ui.preload.checked });
}

let hashTimer = 0;
function scheduleHashUpdate() {
  clearTimeout(hashTimer);
  hashTimer = setTimeout(() => {
    const hash = currentHash();
    if (hash !== location.hash) {
      history.replaceState(null, "", hash || location.pathname + location.search);
    }
  }, 300);
}

function edited() {
  dirty = true;
  scheduleHashUpdate();
  render();
}

async function share() {
  clearTimeout(hashTimer);
  history.replaceState(null, "", currentHash() || location.pathname + location.search);
  try {
    await navigator.clipboard.writeText(location.href);
    setStatus("Link copied to the clipboard");
  } catch {
    setStatus("Copy the link from the address bar; the clipboard is not available here");
  }
}

// Fills the editor from the URL hash, falling back to the default program.
function applyHash() {
  const { source, preload } = parseHash(location.hash);
  const hasProgram = new URLSearchParams(location.hash.slice(1)).has("program");
  ui.source.value = source ?? defaultSource;
  ui.preload.checked = preload ?? true;
  running = false;
  dirty = true;
  if (hasProgram && source === null) {
    setStatus("The program in this link could not be decoded; showing the default program", true);
    return false;
  }
  return true;
}

async function fetchOk(path) {
  const response = await fetch(path);
  if (!response.ok) throw new Error(`${path}: HTTP ${response.status}`);
  return response;
}

async function init() {
  buildRegisterRows();
  const [{ default: createInventix }, asm, frame] = await Promise.all([
    import("./inventix.mjs"),
    fetchOk("field.asm").then((r) => r.text()),
    fetchOk("field.bin").then((r) => r.arrayBuffer()),
  ]);
  const module = await createInventix({ print: appendOutput, printErr: appendOutput });
  session = new Session(module);
  defaultSource = asm;
  moonsFrame = new Uint8Array(frame);

  ui.run.addEventListener("click", run);
  ui.step.addEventListener("click", step);
  ui.reset.addEventListener("click", reset);
  ui.share.addEventListener("click", share);
  ui.source.addEventListener("input", edited);
  ui.preload.addEventListener("change", edited);
  ui.source.addEventListener("keydown", (event) => {
    if ((event.ctrlKey || event.metaKey) && event.key === "Enter") {
      event.preventDefault();
      run();
    }
  });
  window.addEventListener("hashchange", () => {
    if (location.hash !== currentHash() && applyHash()) setStatus("Loaded the program from the link");
    render();
  });

  for (const button of [ui.run, ui.step, ui.reset, ui.share]) button.disabled = false;
  ui.run.classList.add("primary");
  if (applyHash()) setStatus("Ready. Ctrl+Enter also runs the program.");
  render();
}

const ready = init().catch((error) => {
  setStatus("Could not start the VM: " + error.message, true);
  throw error;
});

// Exposed for tests/site.mjs.
window.playground = { ready, get session() { return session; } };
