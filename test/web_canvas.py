"""Check a local release with Playwright Chromium, WebGL2 and silent headless output."""
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Thread
from io import BytesIO
import base64
import os
import json
import sys

from PIL import Image
from playwright.sync_api import sync_playwright


class Release(SimpleHTTPRequestHandler):
    def do_GET(self):
        if self.path == "/embed":
            body = b'<!doctype html><link rel="icon" href="data:,"><script src="dnc.js"></script>'
            self.send_response(200)
            self.send_header("Content-Type", "text/html")
            self.end_headers()
            self.wfile.write(body)
        elif self.path in ("/dnc.js", "/dnc.html", "/dnc.wasm"):
            super().do_GET()
        else:
            self.send_error(404)

    def log_message(self, *args):
        pass


def fixture(w=640, h=480):
    # A solid field exposes the exact four presentation edges. The contrasting
    # square follows the script's mouse coordinates, including synthetic touch.
    texture = BytesIO()
    Image.new("RGBA", (2, 2), "white").save(texture, "PNG")
    script = f"""#TouhouDanmakufu[Package]
#Title["Web viewport"]
let cursor;
@Initialize {{
    let path = GetCurrentScriptDirectory() ~ "white.png";
    let field = ObjPrim_Create(OBJ_SPRITE_2D);
    cursor = ObjPrim_Create(OBJ_SPRITE_2D);
    ObjPrim_SetTexture(field,path);
    ObjPrim_SetTexture(cursor,path);
    ObjSprite2D_SetSourceRect(field,0,0,2,2);
    ObjSprite2D_SetSourceRect(cursor,0,0,2,2);
    ObjSprite2D_SetDestRect(field,0,0,{w},{h});
    ObjSprite2D_SetDestRect(cursor,-8,-8,8,8);
    ObjRender_SetColor(field,32,192,96);
    ObjRender_SetColor(cursor,255,0,0);
    Obj_SetRenderPriorityI(field,20);
    Obj_SetRenderPriorityI(cursor,40);
}}
@MainLoop {{
    ObjRender_SetPosition(cursor,GetMouseX(),GetMouseY(),0);
    yield;
}}
"""
    data = {"th_dnh.def": f"package.script.main=main.dnh\nscreen.width={w}\nscreen.height={h}\n".encode(),
            "main.dnh": script.encode(), "white.png": texture.getvalue()}
    return {name: base64.b64encode(value).decode() for name, value in data.items()}


probe = r"""
window.directory = files => ({kind:"directory", async *entries() {
  for (const [name, data] of Object.entries(files))
    yield [name, {kind:"file", getFile: async () => new File([Uint8Array.from(atob(data), c=>c.charCodeAt(0))], name)}];
}});
window.openDBs = 0;
const dbOpen = indexedDB.open.bind(indexedDB);
indexedDB.open = (...args) => {
  const request = dbOpen(...args);
  request.addEventListener("success", () => {
    ++openDBs;
    const close = request.result.close.bind(request.result);
    request.result.close = () => { --openDBs; close(); };
  });
  return request;
};
const proto = WebGL2RenderingContext.prototype, draw = proto.drawArrays;
window.framesDrawn = 0;
proto.drawArrays = function(...args) {
  const result = draw.apply(this,args);
  if (!this.getParameter(this.DRAW_FRAMEBUFFER_BINDING)) {
    ++framesDrawn;
    window.current = [this.drawingBufferWidth, this.drawingBufferHeight, ...this.getParameter(this.VIEWPORT)];
    if (window.readNext) {
      const pixel = new Uint8Array(4);
      this.readPixels(this.drawingBufferWidth >> 1, this.drawingBufferHeight >> 1, 1, 1, this.RGBA, this.UNSIGNED_BYTE, pixel);
      window.sample = [Array.from(pixel),this.getError()];
      window.readNext = false;
    }
  }
  return result;
};
window.calls = [];
window.showDirectoryPicker = async options => {
  calls.push(options);
  return directory(game);
};
"""


def check_dom(page):
    result = page.evaluate("""() => ({
      visible: [...document.body.querySelectorAll('*')].filter(e=>e.getClientRects().length).map(e=>e.tagName),
      controls: document.querySelectorAll('h1,p,button,footer,output,#hint,#open,#full').length,
      input: document.querySelectorAll('input#files[hidden][multiple][webkitdirectory][type=file]').length,
      canvas: document.querySelectorAll('canvas#canvas[tabindex="0"][aria-label=dnc]').length,
      background: getComputedStyle(document.body).backgroundColor
    })""")
    print("DOM", result)
    assert result == dict(visible=["CANVAS"], controls=0, input=1, canvas=1, background="rgb(0, 0, 0)")


def frame(page, width, height, logical=(640, 480)):
    page.wait_for_function("""([w,h]) => {
      const canvas = document.querySelector("canvas[tabindex]");
      return canvas.width === w && canvas.height === h && window.current?.[0] === w && current[1] === h;
    }""", arg=[width, height])
    page.evaluate("window.readNext = true")
    page.wait_for_function("!window.readNext")
    actual, (pixel, error) = page.evaluate("[current,sample]")
    assert any(pixel[:3]) and not error, (pixel, error)
    scale = min(width / logical[0], height / logical[1])
    w, h = (side * scale for side in logical)
    expected = ((width - w) / 2, (height - h) / 2, w, h)
    assert all(abs(a-b) <= 1 for a, b in zip(actual[2:], expected)), (actual, expected)
    return actual[2:], pixel


def cursor(page, cdp, x, y, touch):
    if touch:
        page.touchscreen.tap(x, y)
    else:
        page.mouse.move(x, y)
    page.wait_for_function("start => framesDrawn >= start + 4", arg=page.evaluate("framesDrawn"))
    image = Image.open(BytesIO(base64.b64decode(cdp.send("Page.captureScreenshot", {"format":"png"})["data"]))).convert("RGB")
    r, g, _ = image.split()
    dot = r.point(lambda i: 255 if i > 180 else 0).getbbox()
    assert dot, (x, y, touch)
    mx, my = (dot[0]+dot[2])/2, (dot[1]+dot[3])/2
    ratio = page.evaluate("devicePixelRatio")
    assert max(abs(mx-x*ratio), abs(my-y*ratio)) <= 4, (dot, x, y, ratio, touch)
    return image, (mx, my)


def fullscreen(page):
    page.evaluate("""() => {
      window.f11 = [];
      for (const type of ["keydown","keyup"]) {
        const event = new KeyboardEvent(type,{key:"F11",code:"F11",bubbles:true,cancelable:true});
        let received = false;
        window.addEventListener(type, () => { received = true; }, {once:true});
        f11.push(document.querySelector("canvas").dispatchEvent(event) && received);
      }
    }""")
    assert page.evaluate("f11") == [True, True]
    page.keyboard.press("F11")
    page.evaluate("document.documentElement.requestFullscreen()")
    page.wait_for_function("!!document.fullscreenElement")
    frame(page, 800, 600)
    page.evaluate("document.exitFullscreen()")
    page.wait_for_function("!document.fullscreenElement")
    frame(page, 800, 600)
    print("F11 uncancelled, fullscreen enter/exit OK")


def viewport(page):
    cdp = page.context.new_cdp_session(page)
    for w, h, ratio in [(800,600,1), (1280,1024,1.25), (1920,1080,1),
                         (600,900,1.5), (600,900,1.25), (1600,600,1.5), (800,600,1)]:
        cdp.send("Emulation.setDeviceMetricsOverride", {
            "width":w, "height":h, "deviceScaleFactor":ratio, "mobile":False})
        width, height = round(w*ratio), round(h*ratio)
        rect, pixel = frame(page, width, height)
        image, mouse = cursor(page, cdp, w*0.44, h*0.45, False)
        assert image.size == (width, height)
        left, top, right, bottom = image.getbbox()
        x, y, sw, sh = rect
        assert (left, top, right, bottom) == (x, height-y-sh, x+sw, height-y), (image.getbbox(), rect)
        _, touch = cursor(page, cdp, w*0.55, h*0.56, True)
        bars = (left, top, width-right, height-bottom)
        print(f"{w}x{h} DPR={ratio} buffer={width}x{height} viewport={sw}x{sh} bars={bars}",
              f"RGBA={pixel} mouse={mouse} touch={touch}")
    fullscreen(page)


def retry(page, url, errors):
    page.add_init_script("""window.failures = [];
    const report = console.error.bind(console);
    console.error = (...args) => {
      if (args[0] instanceof Error) failures.push(String(args[0]));
      report(...args);
    };
    window.showDirectoryPicker = async options => {
      calls.push(options);
      switch (calls.length) {
        case 1: throw new DOMException("Gesture required", "SecurityError");
        case 2: throw new DOMException("User cancelled", "AbortError");
        case 3: return directory({});
        case 4: return directory({"readme.txt": btoa("not a game")});
        case 5: return directory({"th_dnh.def": btoa("package.script.main=missing.dnh\\n")});
        default: return directory(game);
      }
    };""")
    page.goto(url + "/dnc.html")
    page.wait_for_function("calls.length === 1")
    check_dom(page)
    page.keyboard.press("F11")
    assert page.evaluate("calls.length") == 1
    page.mouse.click(15, 15)
    page.wait_for_function("calls.length === 3")
    assert any("User cancelled" in e for e in errors), errors
    page.wait_for_function("openDBs === 0 && failures.length >= 2")
    page.keyboard.press("Enter")
    page.wait_for_function("calls.length >= 4 && openDBs === 0 && failures.length >= 3")
    if page.evaluate("calls.length === 4"):
        page.keyboard.press("Space")
        page.wait_for_function("calls.length >= 5 && openDBs === 0 && failures.length >= 4")
    page.wait_for_function("document.activeElement.id === 'canvas'")
    check_dom(page)
    assert all(opt == {"mode":"read"} for opt in page.evaluate("calls"))
    page.wait_for_function("openDBs === 0 && failures.length === 4")
    assert any("No playable package" in e for e in errors)
    assert any("missing.dnh" in e for e in errors)
    print("Expected picker failures", page.evaluate("failures"))
    errors.clear()
    if page.evaluate("calls.length === 5"):
        page.mouse.click(20, 20)
    page.wait_for_function("framesDrawn > 15 && calls.length === 6 && openDBs === 1")
    frame(page, 800, 600)
    page.keyboard.press("F12")
    page.wait_for_function("openDBs === 0")
    assert page.evaluate("calls.length") == 6
    print("Gesture, cancel, empty, invalid, missing entry, restart and exit OK")


def fallback(page, url, errors):
    page.add_init_script("""window.showDirectoryPicker = undefined;
    HTMLInputElement.prototype.click = async function() {
      calls.push(this.id);
      if (calls.length === 1) return this.dispatchEvent(new Event("cancel"));
      const data = new DataTransfer();
      for await (const [name, entry] of directory(game).entries()) {
        const file = await entry.getFile();
        Object.defineProperty(file, "webkitRelativePath", {value:"test/"+name});
        data.items.add(file);
      }
      this.files = data.files;
      this.dispatchEvent(new Event("change"));
    };""")
    page.goto(url + "/dnc.html")
    page.touchscreen.tap(90, 90)
    page.wait_for_function("framesDrawn > 15")
    assert page.evaluate("calls") == ["files","files"]
    assert len(errors) == 1 and "AbortError" in errors.pop(), errors
    frame(page, 800, 600)
    print("Directory input cancel and FileList fallback OK")


def embed(page, url, errors):
    page.goto(url + "/embed")
    page.evaluate("""() => {
      document.body.innerHTML = '<canvas id="canvas"></canvas><div style="width:720px;height:540px">' +
        '<canvas id="custom" tabindex="0" style="width:100%;height:100%"></canvas></div>';
      window.other = document.getElementById("canvas");
      window.surface = document.getElementById("custom");
    }""")
    cdp = page.context.new_cdp_session(page)
    def listeners():
        return cdp.send("Runtime.evaluate", {
            "expression": """[window, document, surface].map(t =>
                Object.entries(getEventListeners(t)).map(([type,list])=>[type, list.length]).sort())""",
            "includeCommandLineAPI":True, "returnByValue":True
        })["result"]["value"]
    # Playwright installs its own page listeners on the first wait.
    page.wait_for_function("!!window.surface")
    initial = listeners()
    page.evaluate("""async files => {
      window.host = await Dnc.create({canvas:surface});
      await host.mountDirectory(directory(files));
      surface.focus();
      await host.start();
    }""", fixture(960, 540))
    page.wait_for_function("framesDrawn > 15")
    frame(page, 720, 540, (960, 540))
    page.evaluate("""() => {
      surface.parentElement.style.width = "1100px";
      surface.width = 1100;
    }""")
    frame(page, 1100, 540, (960, 540))
    assert page.evaluate("other.width === 300 && other.height === 150 && !other.GLctxObject")
    assert page.evaluate("host.stop()") == 0
    assert page.evaluate("host.stop()") == 0
    assert page.evaluate("openDBs === 0 && surface.width === 300 && surface.height === 150")
    page.evaluate("surface.parentElement.style.width = '850px'")
    page.evaluate("""async () => {
      window.host = await Dnc.create({canvas:surface});
      await host.mountDirectory(directory(game));
      surface.focus();
      await host.start();
    }""")
    frame(page, 850, 540)
    assert page.evaluate("host.stop()") == 0
    assert page.evaluate("openDBs === 0 && document.body.querySelectorAll('*').length === 3")
    print("listeners before/after", initial, listeners())
    assert page.evaluate("surface.getContext === HTMLCanvasElement.prototype.getContext")
    assert page.evaluate("!document.sdlEventHandlerLockKeysCheck && !surface.GLctxObject")
    assert listeners() == initial
    print("Independent embed, 16:9 logic, CSS-only resize, stop and restart OK")


def storage(page, url, errors):
    page.goto(url + "/embed")
    page.add_script_tag(path=str(Path(__file__).with_name("web.js")))
    page.evaluate("verifyStorage(document.createElement('canvas'))")
    assert page.evaluate("openDBs === 0")
    print("IndexedDB save, restore and isolated game ID OK")


def bounds(page, url, errors):
    page.goto(url + "/dnc.html")
    page.wait_for_function("framesDrawn > 15")
    cdp = page.context.new_cdp_session(page)
    window_id = cdp.send("Browser.getWindowForTarget")["windowId"]
    for state in ["fullscreen", "normal"]:
        cdp.send("Browser.setWindowBounds", {"windowId":window_id, "bounds":{"windowState":state}})
        actual = cdp.send("Browser.getWindowBounds", {"windowId":window_id})["bounds"]
        assert actual["windowState"] == state, actual
        page.wait_for_function("start => framesDrawn >= start + 5", arg=page.evaluate("framesDrawn"))
        size = page.evaluate("[Math.round(innerWidth*devicePixelRatio),Math.round(innerHeight*devicePixelRatio)]")
        rect, pixel = frame(page, *size)
        print("Browser window", state, size, rect, pixel)


def browser_test(browser, url, mode):
    page = browser.new_page(no_viewport=True) if mode == "bounds" else browser.new_page(viewport={"width": 800, "height": 600}, has_touch=True)
    errors = []
    def log(msg):
        if msg.type == "error":
            errors.append(msg.text)
        print(msg.type, msg.text[:400])
    page.on("console", log)
    page.on("pageerror", lambda error: (errors.append(str(error)), print("pageerror", error)))
    page.add_init_script("window.game=" + json.dumps(fixture()) + ";\n" + probe)
    page.set_default_timeout(60000)
    try:
        if mode not in ("viewport","fullscreen"):
            {"retry":retry,"fallback":fallback,"embed":embed,"bounds":bounds,"storage":storage}[mode](page,url,errors)
            assert not errors, errors
            return
        page.goto(url + "/dnc.html")
        check_dom(page)
        page.wait_for_function("framesDrawn > 15")
        check_dom(page)
        print("first frame", page.evaluate("[calls, current, canvas.width, canvas.height, openDBs]"))
        (viewport if mode == "viewport" else fullscreen)(page)
        assert page.evaluate("calls") == [{"mode":"read"}]
        assert not errors, errors
    finally:
        print("last state", page.evaluate("[calls.length,framesDrawn,window.current,openDBs]"))
        page.close()


def main():
    folder = Path(sys.argv[1]).resolve()
    handler = partial(Release, directory=str(folder))
    with ThreadingHTTPServer(("127.0.0.1", 0), handler) as server, sync_playwright() as pw:
        Thread(target=server.serve_forever, daemon=True).start()
        flags = ["--headless=new", "--mute-audio", "--enable-unsafe-swiftshader", "--use-angle=swiftshader"]
        browser = pw.chromium.launch(executable_path=os.getenv("DNC_CHROMIUM", pw.chromium.executable_path), headless=True, args=flags)
        print("Chromium", browser.version, *flags)
        try:
            for mode in sys.argv[2:] or ["viewport", "bounds", "retry", "fallback", "embed", "storage"]:
                print("Checking", mode)
                browser_test(browser, "http://127.0.0.1:" + str(server.server_port), mode)
        finally:
            browser.close()
            server.shutdown()


if __name__ == "__main__":
    main()
