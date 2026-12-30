// Exercise the actual host mount with an in-memory substitute for Emscripten FS.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const files = new Map();
globalThis.DncModule = async () => ({
  FS: {mkdirTree() {}, chdir() {}, writeFile(path, bytes) { files.set(path, bytes); }}
});
require("../app/dnc/host.js");

async function main() {
  const host = await Dnc.create();
  const image = new Uint8Array(2 * 65536);
  image.set([77, 90]);
  image[60] = 64;
  image.set([80, 69], 64);
  image[84] = 3;
  image.set([11, 2, 14], 88);
  image.set(Buffer.from("ph3sx v1.31", "utf16le"), 65531);
  const invalid = image.slice();
  invalid[84] = 2;
  const self = image.slice();
  self.set(Buffer.from("dnc_config.dat"), 120);
  await host.mountVirtual({
    "th_dnh.def": new Uint8Array(),
    "test.exe": new Blob([image]),
    "config.EXE": image.buffer,
    "broken.exe": invalid,
    "self.exe": self,
    "script/nested.exe": image
  });
  assert.deepEqual([...files.keys()], ["/game/th_dnh.def", "/dnc-pe/test.exe", "/dnc-pe/config.EXE"]);
  const summary = files.get("/dnc-pe/test.exe");
  assert.deepEqual(summary, files.get("/dnc-pe/config.EXE"));
  assert.ok(summary.length < 256);
  assert.ok(Buffer.from(summary).includes(Buffer.from("v1.31", "utf16le")));
  assert.equal(summary[90], 14);
  for (const name of process.argv.slice(2)) {
    const game = await Dnc.create();
    files.clear();
    await game.mountVirtual({"th_dnh.def": new Uint8Array(), "game.exe": new Blob([fs.readFileSync(name)])});
    const evidence = files.get("/dnc-pe/game.exe");
    assert.ok(evidence && evidence.length < 1024);
    console.log(name, evidence.length, Buffer.from(evidence.subarray(91)).toString().replaceAll("\0", "").split("\n"));
  }
}
main().catch(error => { console.error(error); process.exitCode = 1; });
