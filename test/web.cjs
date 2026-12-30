// Exercise the generated module and its real MEMFS without opening a browser.
const assert = require("node:assert/strict");
const createModule = require(process.argv[2]);

async function run() {
  const messages = [];
  const log = line => messages.push(line);
  let onExit;
  const done = new Promise(resolve => { onExit = resolve; });
  const game = await createModule({print: log, printErr: log, onExit});
  // SDL reads URL hints before the first application callback, including headless startup.
  globalThis.window = {location: {search: "?SDL_AUDIO_DRIVER=dummy&SDL_VIDEO_DRIVER=offscreen"}};
  globalThis.requestAnimationFrame = callback => setImmediate(() => callback(performance.now()));
  const fs = game.FS;
  fs.mkdirTree("/game/script");
  fs.chdir("/game");
  fs.writeFile("th_dnh.def", "package.script.main=script/test.dnh\n");
  const typed = process.argv[3] === "zlabel";
  const script = typed ? `#TouhouDanmakufu[Package]
#Title["Session"]
@Initialize {
  let level = trunc(93 / 100);
  let offsets = [[11], [22], [33], [44]];
  ascent (i in 0 .. 4) {
    if (offsets[level - 1][i % level] != 44) { RaiseError("option"); }
  }
  if (GetOwnScriptID() < 0) { RaiseError("managed binding"); }
  WriteLog("WASM_SESSION_OK");
}
@MainLoop {}
` : `#TouhouDanmakufu[Package]
#Title["Session"]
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
`;
  if (process.argv[3] === "mixed") {
    // CP932 directive and shared key, a single kana, then a GBK-only sibling.
    const key = Buffer.from("93ef88d59378", "hex");
    fs.writeFile("script/test.dnh", Buffer.concat([
      Buffer.from("23938c95fb9265968b9597", "hex"),
      Buffer.from('[Package]\n// \xb1\n#include "./part.txt"\n@Initialize { CreateCommonDataArea("System"); SetAreaCommonData("System","', "latin1"),
      key, Buffer.from('",42); Verify(); }\n@MainLoop {}\n')
    ]));
    fs.writeFile("script/part.txt", Buffer.concat([
      Buffer.from('function Verify(){ if (GetAreaCommonData("System","'), key,
      Buffer.from('",0)!=42){ RaiseError("split key"); } WriteLog("WASM_SESSION_OK"); }\n// \xb9\xfa\n', "latin1")
    ]));
  } else {
    fs.writeFile("script/test.dnh", script);
  }
  const mode = typed ? "zlabel" : "ph3";
  const code = game.callMain(["--headless", "--mute=1", "--no-update", "--game-mode=" + mode, "--frames", "3"]);
  assert.equal(code, 0, messages.join("\n"));
  // SDL schedules frames after callMain returns. Only onExit signals that the log is complete.
  assert.equal(await done, 0, messages.join("\n"));
  assert.match(messages.join("\n"), /headless frames=3 .*audio_voices_played=0/);
  assert.match(fs.readFile("/dnc.log", {encoding: "utf8"}), /WASM_SESSION_OK/);
}

process.on("beforeExit", () => {
  if (!finished) {
    console.error("Missing SDL shutdown");
    process.exitCode = 1;
  }
});
let finished = false;
run().then(() => { finished = true; }).catch(error => {
  console.error(error);
  process.exit(1);
});
