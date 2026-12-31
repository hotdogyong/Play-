// Runs the tests of the code generator and of the vector units inside a browser.
// Usage: node core_tests.mjs <chromium|webkit> <directory containing the test programs>
import { createServer } from "node:http";
import { readFile } from "node:fs/promises";
import { extname, join, normalize } from "node:path";
import * as playwright from "playwright";

const [browserName, programsPath] = process.argv.slice(2);
const PROGRAMS = ["CodeGenTestSuite", "VuTest"];
const MIME_TYPES = { ".js": "text/javascript", ".wasm": "application/wasm" };

const server = createServer(async (request, response) => {
  const path = normalize(new URL(request.url, "http://localhost").pathname);
  response.setHeader("Cross-Origin-Embedder-Policy", "require-corp");
  response.setHeader("Cross-Origin-Opener-Policy", "same-origin");
  response.setHeader("Content-Type", MIME_TYPES[extname(path)] ?? "text/html");
  try {
    response.end(path === "/" ? "<!DOCTYPE html>" : await readFile(join(programsPath, path)));
  } catch {
    response.statusCode = 404;
    response.end();
  }
});
await new Promise((resolve) => server.listen(0, "127.0.0.1", resolve));

const browser = await playwright[browserName].launch();
console.log(`${browserName} ${browser.version()}`);
let failed = false;
for (const program of PROGRAMS) {
  const page = await browser.newPage();
  await page.goto(`http://127.0.0.1:${server.address().port}/`);
  await page.addScriptTag({ url: `/${program}.js` });
  const { error, output, time } = await page.evaluate(async (name) => {
    const output = [];
    const print = (text) => output.push(text);
    const startTime = performance.now();
    let error = null;
    try {
      let exitCode = 0;
      await globalThis[name]({ print, printErr: print, onExit: (code) => (exitCode = code) });
      if (exitCode !== 0) error = `Exit code: ${exitCode}`;
    } catch (exception) {
      error = `${exception}\n${exception.stack ?? ""}`;
    }
    return { error, output, time: performance.now() - startTime };
  }, program);
  for (const line of output) {
    if (!line.startsWith("Registered function")) console.log(`[${program}] ${line}`);
  }
  console.log(`${program}: ${error ?? "Passed"} (${time.toFixed(0)} ms)`);
  if (error) failed = true;
  await page.close();
}
await browser.close();
server.close();
process.exit(failed ? 1 : 0);
