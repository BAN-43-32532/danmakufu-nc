// Exercise the generated module and its real MEMFS without opening a browser.
const assert = require("node:assert/strict");
const createModule = require(process.argv[2]);

async function run() {
  const messages = [];
  const log = line => messages.push(line);
  const game = await createModule({print: log, printErr: log});
  // SDL reads URL hints before the first application callback, including headless startup.
  globalThis.window = {location: {search: "?SDL_AUDIO_DRIVER=dummy&SDL_VIDEO_DRIVER=offscreen"}};
  globalThis.requestAnimationFrame = callback => setImmediate(() => callback(performance.now()));
  const fs = game.FS;
  fs.mkdirTree("/game/script");
  fs.chdir("/game");
  fs.writeFile("th_dnh.def", "package.script.main=script/test.dnh\n");
  fs.writeFile("script/test.dnh", `#TouhouDanmakufu[Package]
@Initialize {
  function add(a,b) { return 22; }
  function GetPlayerX() { return 19; }
  if (GetPlayerX()+add(0,0)+1 != 42) { RaiseError("operator shadow"); }
  CreateCommonDataArea("System");
  SetAreaCommonData("System", "key", 42);
  if (GetAreaCommonData("System","key",0) != 42) { RaiseError("data"); }
  if (GetOwnScriptID() < 0) { RaiseError("managed binding"); }
  let n=0;
  task Outer() {
    ascent(i in 0..3) {
      task Child() { if (true) { break; } n=100; }
      Child();
      n++;
    }
  }
  Outer();
  loop(2) { loop(4) { n++; break; } n++; }
  if (n != 7) { RaiseError("loop "~ToString(n)); }
  WriteLog("WASM_SESSION_OK");
}
@MainLoop {}
`);
  const code = game.callMain(["--headless", "--mute=1", "--no-update", "--frames", "3"]);
  assert.equal(code, 0, messages.join("\n"));
  assert.match(messages.join("\n"), /headless frames=3 .*audio_voices_played=0/);
  assert.match(fs.readFile("/dnc.log", {encoding: "utf8"}), /WASM_SESSION_OK/);
}

run().catch(error => {
  console.error(error);
  process.exitCode = 1;
});
