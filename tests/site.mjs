// Checks the browser playground: the helpers in web/playground.js, the site
// bundle in build/site under Node, and the page itself in headless Chromium.
// Run with `make test-site`. With SITE_URL set, the browser tests load that
// URL (for example the GitHub Pages deployment) instead of build/site.
import assert from "node:assert/strict";
import { createHash } from "node:crypto";
import { readFile, readFileSync } from "node:fs";
import { createServer } from "node:http";
import { createRequire } from "node:module";
import { extname, normalize, sep } from "node:path";
import { after, before, test } from "node:test";
import { fileURLToPath } from "node:url";

import {
  FRAME_SIZE, Session, decodeProgram, encodeProgram, formatHash, parseHash, rgb332ToRgba,
} from "../web/playground.js";

const root = new URL("../", import.meta.url);
const siteDir = fileURLToPath(new URL("build/site/", root));
const golden = readFileSync(new URL("tests/fixtures/field.sha256", root), "ascii").trim();
const sha256 = (bytes) => createHash("sha256").update(bytes).digest("hex");

test("RGB332 bytes expand to full-range RGBA", () => {
  const rgba = rgb332ToRgba(Uint8Array.of(0x00, 0xff, 0xe0, 0x1c, 0x03, 0x49));
  assert.deepEqual([...rgba], [
    0, 0, 0, 255,
    255, 255, 255, 255,
    255, 0, 0, 255,
    0, 255, 0, 255,
    0, 0, 255, 255,
    73, 73, 85, 255,
  ]);
});

test("programs round-trip through the URL hash", () => {
  const source = "; comment with ünïcode and + / = characters\nMOV AX, 1\nHLT\n";
  const encoded = encodeProgram(source);
  assert.match(encoded, /^[A-Za-z0-9_-]+$/);
  assert.equal(decodeProgram(encoded), source);
  assert.equal(decodeProgram(encodeProgram("")), "");

  assert.equal(formatHash({ source: null, preload: true }), "");
  assert.deepEqual(parseHash(formatHash({ source, preload: false })), { source, preload: false });
  assert.deepEqual(parseHash(formatHash({ source, preload: true })), { source, preload: null });
  assert.deepEqual(parseHash(""), { source: null, preload: null });
});

test("malformed program links are rejected", () => {
  assert.equal(decodeProgram("not base64!"), null);
  assert.equal(decodeProgram("_w"), null, "0xFF alone is not UTF-8");
  assert.equal(parseHash("#program=%%%").source, null);
});

// The deployed copy is only reachable over HTTP, which the browser tests cover.
const bundleSkip = process.env.SITE_URL ? "SITE_URL is set; build/site is not used" : false;

test("the site bundle renders the golden frame under Node", { skip: bundleSkip }, async () => {
  const { default: createInventix } = await import(new URL("build/site/inventix.mjs", root));
  const session = new Session(await createInventix({ print: () => {}, printErr: () => {} }));
  const source = readFileSync(new URL("build/site/field.asm", root), "utf8");
  const moons = readFileSync(new URL("build/site/field.bin", root));

  assert.equal(session.frame().length, FRAME_SIZE);
  assert.ok(session.load(source, moons).ok);
  let stopped = false;
  for (let i = 0; i < 50 && !stopped; i++) stopped = session.run(1_000_000);
  assert.ok(stopped);
  assert.equal(session.exitReason, "hlt");
  assert.equal(session.presents, 1);
  assert.equal(sha256(session.frame()), golden);

  const bad = session.load("NOP\nBOGUS AX\n");
  assert.equal(bad.ok, false);
  assert.equal(bad.errorLine, 2);
  assert.equal(session.loaded, false);
});

// Browser tests ------------------------------------------------------------

const MIME = {
  ".html": "text/html; charset=utf-8", ".css": "text/css; charset=utf-8",
  ".js": "text/javascript; charset=utf-8", ".mjs": "text/javascript; charset=utf-8",
  ".wasm": "application/wasm", ".asm": "text/plain; charset=utf-8",
  ".bin": "application/octet-stream",
};

function serveSite() {
  const server = createServer((request, response) => {
    let path = decodeURIComponent(new URL(request.url, "http://localhost").pathname);
    if (path.endsWith("/")) path += "index.html";
    const file = normalize(siteDir + path);
    if (!file.startsWith(siteDir.endsWith(sep) ? siteDir : siteDir + sep)) {
      response.writeHead(403).end();
      return;
    }
    readFile(file, (error, data) => {
      if (error) {
        response.writeHead(404).end();
        return;
      }
      response.writeHead(200, { "content-type": MIME[extname(file)] ?? "application/octet-stream" });
      response.end(data);
    });
  });
  return new Promise((resolve) => server.listen(0, "127.0.0.1", () => resolve(server)));
}

async function loadPlaywright() {
  try {
    return await import("playwright");
  } catch {
    // Fall back to CommonJS resolution, which honours NODE_PATH.
    return createRequire(import.meta.url)("playwright");
  }
}

let browser;
let server;
let siteUrl = process.env.SITE_URL && process.env.SITE_URL.replace(/\/?$/, "/");

before(async () => {
  const { chromium } = await loadPlaywright();
  browser = await chromium.launch();
  if (!siteUrl) {
    server = await serveSite();
    siteUrl = `http://127.0.0.1:${server.address().port}/`;
  }
});

after(async () => {
  await browser?.close();
  server?.close();
});

async function openPage(options = {}, hash = "") {
  const page = await browser.newPage(options);
  const errors = [];
  page.on("pageerror", (error) => errors.push(error.message));
  page.on("console", (message) => {
    if (message.type() === "error") errors.push(message.text());
  });
  await page.goto(new URL(hash, siteUrl).href);
  await page.evaluate(() => window.playground.ready);
  return { page, errors };
}

async function waitStopped(page) {
  await page.waitForFunction(() => window.playground.session.halted, null, { timeout: 30_000 });
}

test("the page runs field.asm and draws the golden frame", async () => {
  const { page, errors } = await openPage();
  assert.equal(await page.inputValue("#source"), readFileSync(new URL("examples/field.asm", root), "utf8"));
  assert.ok(await page.isChecked("#preload"));

  await page.click("#run");
  await waitStopped(page);

  const frame = Buffer.from(await page.evaluate(() => [...window.playground.session.frame()]));
  assert.equal(sha256(frame), golden);

  // The canvas shows exactly that frame.
  const pixels = await page.evaluate(() => {
    const canvas = document.getElementById("screen");
    return [...canvas.getContext("2d").getImageData(0, 0, 64, 64).data];
  });
  assert.deepEqual(pixels, [...rgb332ToRgba(frame)]);

  assert.match(await page.textContent("#status"), /Stopped: hlt, exit code 0/);
  assert.equal(await page.textContent("#presents"), "1");
  assert.match(await page.textContent("#reg-IP"), /^0x[0-9A-F]{4}$/);
  assert.deepEqual(errors, []);
  await page.close();
});

test("the page fits a 360 px wide screen", async () => {
  const { page, errors } = await openPage({ viewport: { width: 360, height: 740 } });
  const widths = await page.evaluate(() => ({
    document: document.documentElement.scrollWidth,
    canvas: document.getElementById("screen").getBoundingClientRect().width,
    editor: document.getElementById("source").getBoundingClientRect().right,
  }));
  assert.ok(widths.document <= 360, `page is ${widths.document} px wide`);
  assert.ok(widths.canvas >= 300, `canvas is only ${widths.canvas} px wide`);
  assert.ok(widths.editor <= 360);
  assert.deepEqual(errors, []);
  await page.close();
});

test("stepping, errors and shared links", async () => {
  const source = "MOV AX, 5\nCMP 5\nMOV BX, 0xA000\nSTBA\nHLT\n";
  const { page, errors } = await openPage({}, formatHash({ source, preload: false }));
  assert.equal(await page.inputValue("#source"), source);
  assert.equal(await page.isChecked("#preload"), false);

  await page.click("#step");
  assert.equal(await page.textContent("#reg-AX"), "0x0005");
  assert.equal(await page.textContent("#retired"), "1");
  await page.click("#step");
  assert.ok(await page.$eval('[data-flag="E"]', (el) => el.classList.contains("on")));
  await page.click("#run");
  await waitStopped(page);
  assert.equal(await page.textContent("#retired"), "5");
  assert.equal(await page.evaluate(() => window.playground.session.frame()[0]), 5);

  await page.click("#reset");
  assert.equal(await page.textContent("#retired"), "0");

  // An assembly error names and selects the line.
  await page.fill("#source", "NOP\nNOP\nBOGUS\nHLT\n");
  await page.click("#run");
  assert.match(await page.textContent("#status"), /line 3/);
  const selected = await page.$eval("#source", (el) => el.value.slice(el.selectionStart, el.selectionEnd));
  assert.equal(selected, "BOGUS");

  // Edits are written back to the hash so the address bar can be shared.
  const edited = formatHash({ source: "NOP\nNOP\nBOGUS\nHLT\n", preload: false });
  await page.waitForFunction((expected) => location.hash === expected, edited);

  // Restoring the default program and preload drops the hash again.
  await page.evaluate(async () => {
    const response = await fetch("field.asm");
    const source = document.getElementById("source");
    source.value = await response.text();
    source.dispatchEvent(new Event("input"));
  });
  await page.check("#preload");
  await page.waitForFunction(() => location.hash === "");

  assert.deepEqual(errors, []);
  await page.close();
});
