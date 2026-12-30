// Run against the release dnc.js in a headless browser with a WebGL 2 canvas.
// Use a fresh browser profile. The test writes only to this origin's IndexedDB.
async function verifyStorage(canvas) {
  const encode = text => new TextEncoder().encode(text);
  const definition = encode("package.script.main=main.dnh\nstandard.fps=60\n");
  const args = ["--headless", "--mute=1", "--no-update", "--frames", "3", "--game-mode=ph3sx"];
  const session = async (action, gameId) => {
    const host = await Dnc.create({canvas});
    await host.mountVirtual({
      "th_dnh.def": definition,
      "main.dnh": encode(`#TouhouDanmakufu[Package]
#Title["Storage"]
@Initialize {
  let path = GetCurrentScriptDirectory() ~ "data/test.dat";
  ${action}
}
@MainLoop { yield; }
`)
    });
    const key = await host.start({args, gameId});
    if (await host.done !== 0) throw new Error("Failed to run " + action);
    return key;
  };
  const first = await session(`CreateCommonDataArea("fixture");
  SetAreaCommonData("fixture","value",37);
  assert(SaveCommonDataAreaA2("fixture",path),"save");`);
  await session(`assert(LoadCommonDataAreaA2("fixture",path),"restore");
    assert(GetAreaCommonData("fixture","value",0)==37,"value");`, first);
  const other = await session('assert(!LoadCommonDataAreaA2("fixture",path),"shared save");');
  if (other === first) throw new Error("Directory identities collided");
}
