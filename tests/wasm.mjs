// Checks the WebAssembly build against the native golden frame.
// Run with `make test-wasm` after `make wasm`.
import assert from "node:assert/strict";
import { createHash } from "node:crypto";
import { readFileSync } from "node:fs";
import { test } from "node:test";

const root = new URL("../", import.meta.url);
const { default: createInventix } = await import(new URL("build/wasm/inventix.mjs", root));
const stdout = [];
const vm = await createInventix({ print: (line) => stdout.push(line), printErr: () => {} });

function assemble(source) {
  assert.equal(vm._ivm_reset(), 0);
  const ptr = vm.stringToNewUTF8(source);
  try {
    return vm._ivm_assemble(ptr);
  } finally {
    vm._free(ptr);
  }
}

function load(address, bytes) {
  const ptr = vm._malloc(bytes.length);
  try {
    vm.HEAPU8.set(bytes, ptr);
    return vm._ivm_load(address, ptr, bytes.length);
  } finally {
    vm._free(ptr);
  }
}

const framebuffer = () => vm.HEAPU8.slice(vm._ivm_framebuffer(), vm._ivm_framebuffer() + 4096);
const reason = () => vm.UTF8ToString(vm._ivm_exit_reason());

test("field.asm renders the golden frame", () => {
  const source = readFileSync(new URL("examples/field.asm", root), "ascii");
  const fixture = readFileSync(new URL("tests/fixtures/field.bin", root));
  const golden = readFileSync(new URL("tests/fixtures/field.sha256", root), "ascii").trim();

  assert.ok(assemble(source) > 0);
  assert.equal(load(0x6000, fixture), 0);
  let stopped = 0;
  for (let chunk = 0; chunk < 50 && !stopped; chunk++) stopped = vm._ivm_run(1_000_000);
  assert.equal(stopped, 1);
  assert.equal(reason(), "hlt");
  assert.equal(vm._ivm_exit_code(), 0);
  assert.equal(vm._ivm_presents(), 1);
  assert.ok(vm._ivm_retired() > 0 && vm._ivm_retired() < 50_000_000);
  assert.equal(createHash("sha256").update(framebuffer()).digest("hex"), golden);
});

test("assembly errors report the line", () => {
  assert.equal(assemble("NOP\nHLT\nNOPE"), -1);
  assert.equal(vm._ivm_error_line(), 3);
  assert.equal(assemble("NOP\nHLT"), 2);
  assert.equal(vm._ivm_error_line(), 0);
});

test("single steps update registers, flags and the count", () => {
  assert.equal(assemble("MOV AX, 5\nCMP 5\nMOV BX, 0xA000\nSTBA\nHLT"), 11);
  assert.equal(vm._ivm_step(), 0);
  assert.equal(vm._ivm_reg(0), 5);
  assert.equal(vm._ivm_reg(5), 3);
  assert.equal(vm._ivm_retired(), 1);
  assert.equal(vm._ivm_step(), 0);
  assert.ok(vm._ivm_reg(6) & 0x08, "CMP 5 sets the equal flag");
  assert.equal(vm._ivm_run(2), 0);
  assert.equal(framebuffer()[0], 5);
  assert.equal(vm._ivm_step(), 1);
  assert.equal(reason(), "hlt");
  assert.equal(vm._ivm_retired(), 5);
  assert.equal(vm._ivm_step(), 1, "a halted VM stays halted");
  assert.equal(vm._ivm_retired(), 5);
});

test("the budget pauses a run that can be resumed", () => {
  assert.ok(assemble("loop: JMP loop") > 0);
  assert.equal(vm._ivm_run(1000), 0);
  assert.equal(vm._ivm_run(234), 0);
  assert.equal(vm._ivm_retired(), 1234);
  assert.equal(vm._ivm_halted(), 0);
});

test("guest output, faults, file access and loads", () => {
  assert.ok(assemble('MOV DX, msg\nMOV AX, 0x0900\nINT 0x21\nHLT\nmsg: DB "hi", 10, 0') > 0);
  assert.equal(vm._ivm_run(100), 1);
  assert.ok(stdout.join("\n").includes("hi"));

  assert.ok(assemble("DB 0xEE") > 0);
  assert.equal(vm._ivm_run(10), 1);
  assert.equal(reason(), "illegal_instruction");
  assert.equal(vm._ivm_exit_code(), 1);
  assert.equal(vm._ivm_retired(), 0);

  // INT 21h AH=3Dh (open) is denied: AX = 5 and the E flag is set.
  assert.ok(assemble("MOV DX, name\nMOV AX, 0x3D00\nINT 0x21\nHLT\nname: DB \"x\", 0") > 0);
  assert.equal(vm._ivm_run(10), 1);
  assert.equal(vm._ivm_reg(0), 5);
  assert.ok(vm._ivm_reg(6) & 0x08);

  assert.equal(load(0xFFFF, new Uint8Array(1)), 0);
  assert.equal(load(0xFFFF, new Uint8Array(2)), -1);
  assert.equal(load(0x10000, new Uint8Array(0)), 0);
  assert.equal(load(0x10001, new Uint8Array(0)), -1);
});
