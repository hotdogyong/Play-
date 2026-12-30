// Runs a PS2 program with two builds of the emulator and compares what they display.
// Usage: node compare.mjs <chromium|webkit> <program.elf> <reference site> <new site> <output directory>
import { createServer } from "node:http";
import { mkdir, readFile, writeFile } from "node:fs/promises";
import { extname, join, normalize } from "node:path";
import * as playwright from "playwright";
import pixelmatch from "pixelmatch";
import { PNG } from "pngjs";

const [browserName, programPath, referencePath, newPath, outputPath] = process.argv.slice(2);
const FRAME_COUNT = 300;
const MEASURE_TIME = 5000;
const MIME_TYPES = { ".js": "text/javascript", ".wasm": "application/wasm", ".html": "text/html" };

// Counts the calls made to WebGL and looks for errors.
const HOOK = `
(() => {
  if (typeof OffscreenCanvas === "undefined" || typeof WorkerGlobalScope === "undefined") return;
  const channel = new BroadcastChannel("gl");
  let calls = {}, errors = {}, frames = 0, gl = null, getError = null;
  const prototype = WebGL2RenderingContext.prototype;
  for (const name of Object.getOwnPropertyNames(prototype)) {
    const descriptor = Object.getOwnPropertyDescriptor(prototype, name);
    if (typeof descriptor.value !== "function" || name === "constructor") continue;
    if (name === "getError") { getError = descriptor.value; continue; }
    prototype[name] = function (...args) {
      gl = this;
      calls[name] = (calls[name] ?? 0) + 1;
      return descriptor.value.apply(this, args);
    };
  }
  const present = OffscreenCanvas.prototype.transferToImageBitmap;
  OffscreenCanvas.prototype.transferToImageBitmap = function () {
    if (gl) for (let error; (error = getError.call(gl)); ) errors[error] = (errors[error] ?? 0) + 1;
    if (++frames === 60) {
      channel.postMessage({ calls, errors, frames });
      calls = {}; errors = {}; frames = 0;
    }
    return present.call(this);
  };
})();
`;

const PAGE = `<!DOCTYPE html><canvas id="outputCanvas" width="640" height="480" style="position:absolute;inset:0"></canvas>`;

function serve(sitePath) {
  const server = createServer(async (request, response) => {
    const path = normalize(new URL(request.url, "http://localhost").pathname);
    response.setHeader("Cross-Origin-Embedder-Policy", "require-corp");
    response.setHeader("Cross-Origin-Opener-Policy", "same-origin");
    response.setHeader("Content-Type", MIME_TYPES[extname(path)] ?? "application/octet-stream");
    try {
      if (path === "/test.html") response.end(PAGE);
      else if (path === "/test.elf") response.end(await readFile(programPath));
      else if (path === "/Play.js") response.end(HOOK + (await readFile(join(sitePath, path), "utf8")));
      else response.end(await readFile(join(sitePath, path)));
    } catch {
      response.statusCode = 404;
      response.end();
    }
  });
  return new Promise((resolve) => server.listen(0, "127.0.0.1", () => resolve(server)));
}

async function run(browser, name, sitePath, pipelines) {
  const server = await serve(sitePath);
  const page = await browser.newPage({ viewport: { width: 640, height: 480 } });
  page.on("pageerror", (error) => console.log(`[${name}] ${error}`));
  page.on("console", (message) => {
    if (!message.text().startsWith("Registered function")) console.log(`[${name}] ${message.text()}`);
  });
  await page.goto(`http://127.0.0.1:${server.address().port}/test.html`);
  const result = await page.evaluate(
    async ({ frameCount, measureTime, pipelines }) => {
      let gl = null;
      new BroadcastChannel("gl").onmessage = (event) => (gl = event.data);
      const { default: createPlay } = await import("/Play.js");
      const baseUrl = `${location.origin}/`;
      const play = await createPlay({ locateFile: (path) => baseUrl + path, mainScriptUrlOrBlob: `${baseUrl}Play.js` });
      play.ccall("initVm", "", [], []);
      if (pipelines) play.preparePipelines(pipelines);
      play.FS.writeFile("/test.elf", new Uint8Array(await (await fetch("/test.elf")).arrayBuffer()));
      play.bootElf("/test.elf");
      const startTime = performance.now();
      while (play.getFrames() < frameCount) {
        if (performance.now() - startTime > 240000) throw new Error(`Only ${play.getFrames()} frames were drawn.`);
        await new Promise((resolve) => setTimeout(resolve, 100));
      }
      const loadTime = performance.now() - startTime;
      const counters = play.fetchPerfCounters?.();
      play.clearStats();
      await new Promise((resolve) => setTimeout(resolve, measureTime));
      return {
        loadTime,
        framesPerSecond: (play.getFrames() * 1000) / measureTime,
        loadCounters: counters,
        counters: play.fetchPerfCounters?.(),
        pipelines: play.getPipelines?.(),
        gl,
      };
    },
    { frameCount: FRAME_COUNT, measureTime: MEASURE_TIME, pipelines }
  );
  const image = await page.locator("#outputCanvas").screenshot();
  await writeFile(join(outputPath, `${name}.png`), image);
  await page.close();
  server.close();
  return { ...result, image: PNG.sync.read(image) };
}

function printGlCalls(name, gl) {
  if (!gl) {
    console.log(`\n${name}: No statistics, rendering doesn't have its own thread.`);
    return;
  }
  const { calls, frames, errors } = gl;
  const total = Object.values(calls).reduce((sum, count) => sum + count, 0);
  console.log(`\n${name}: ${Math.round(total / frames)} WebGL calls per frame, errors: ${JSON.stringify(errors)}`);
  for (const [call, count] of Object.entries(calls).sort((a, b) => b[1] - a[1]).slice(0, 14)) {
    console.log(`  ${call}: ${(count / frames).toFixed(1)}`);
  }
}

await mkdir(outputPath, { recursive: true });
const browser = await playwright[browserName].launch({
  args: browserName === "chromium" ? ["--use-angle=swiftshader", "--enable-unsafe-swiftshader"] : [],
});
const reference = await run(browser, "reference", referencePath);
const current = await run(browser, "new", newPath);
const prepared = await run(browser, "new_prepared", newPath, current.pipelines);
// Performance isn't always the same, measure more than once.
const currentAgain = await run(browser, "new_again", newPath);
const preparedAgain = await run(browser, "new_prepared_again", newPath, current.pipelines);
await browser.close();

function printCounters(title, counters) {
  const values = Object.entries(counters).map(([name, { count, time, maxTime }]) => `${name} ${count}/${time.toFixed(0)}/${maxTime.toFixed(0)}`);
  console.log(`  ${title} (count/ms/longest ms): ${values.join(", ")}`);
}

for (const [name, result] of Object.entries({ reference, current })) printGlCalls(name, result.gl);
for (const [name, result] of Object.entries({ reference, current, prepared, currentAgain, preparedAgain })) {
  console.log(`\n${name}: ${result.framesPerSecond} FPS, ${result.loadTime.toFixed(0)} ms for the first ${FRAME_COUNT} frames`);
  if (!result.counters) continue;
  printCounters("start", result.loadCounters);
  printCounters("after", result.counters);
}

let failed = false;
const uniqueColors = new Set(new Uint32Array(reference.image.data.buffer, reference.image.data.byteOffset, reference.image.data.length / 4)).size;
console.log(`\nColors in the picture: ${uniqueColors}`);
if (uniqueColors < 1000) {
  console.log("The program didn't draw what it's supposed to.");
  failed = true;
}
for (const [name, result] of Object.entries({ current, prepared })) {
  const { width, height } = reference.image;
  const difference = new PNG({ width, height });
  const count = pixelmatch(reference.image.data, result.image.data, difference.data, width, height, { threshold: 0, includeAA: true });
  await writeFile(join(outputPath, `difference_${name}.png`), PNG.sync.write(difference));
  console.log(`${name}: ${count} different pixels`);
  if (count !== 0) failed = true;
  if (Object.keys(result.gl?.errors ?? {}).length !== 0) {
    console.log(`${name}: WebGL errors`);
    failed = true;
  }
}
if (prepared.loadCounters.pipeline.count !== 0) {
  console.log("Some pipelines were not prepared.");
  failed = true;
}
process.exit(failed ? 1 : 0);
