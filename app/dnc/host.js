// Appended outside the modularized Emscripten factory. One host owns one game session.
globalThis.Dnc = (() => {
  const root = "/game/";
  function relative(path) {
    if (typeof path !== "string" || path.includes("\0") || /[\\:]/.test(path) ||
        path.split("/").some(part => !part || part === "." || part === ".."))
      throw new Error("Invalid game path: " + path);
    return path;
  }

  function ignored(path) {
    return /^(?:dnc_cache\/|dnc\.log$)/i.test(path) || /\.(?:exe|dll|pdb)$/i.test(path);
  }

  async function* walk(dir, base = "") {
    for await (const [name, entry] of dir.entries()) {
      const path = base + relative(name);
      if (entry.kind === "directory") {
        if (!ignored(path + "/")) yield* walk(entry, path + "/");
      } else if (!ignored(path)) {
        yield [path, await entry.getFile()];
      }
    }
  }

  function storage() {
    return new Promise((resolve, reject) => {
      const request = indexedDB.open("dnc.save", 1);
      request.onupgradeneeded = () => {
        const files = request.result.createObjectStore("files", {keyPath: ["game", "path"]});
        files.createIndex("game", "game");
      };
      request.onsuccess = () => resolve(request.result);
      request.onerror = () => reject(request.error);
    });
  }

  function transaction(db, mode, run) {
    return new Promise((resolve, reject) => {
      const tx = db.transaction("files", mode);
      tx.onabort = () => reject(tx.error || new Error("Storage transaction aborted"));
      try {
        const request = run(tx.objectStore("files"));
        tx.oncomplete = () => resolve(request?.result);
      } catch (error) {
        tx.abort();
        reject(error);
      }
    });
  }

  async function create({canvas, onStatus, onLog, onError = console.error, locateFile} = {}) {
    const options = {canvas};
    if (onLog) options.print = onLog;
    if (onStatus) options.setStatus = onStatus;
    if (locateFile) options.locateFile = locateFile;
    options.printErr = onError;
    let resolveExit;
    const finished = new Promise(resolve => { resolveExit = resolve; });
    options.onExit = resolveExit;
    options.onAbort = reason => { onError(reason); resolveExit(1); };
    const module = await DncModule(options);
    const fs = module.FS;
    fs.mkdirTree("/game");
    fs.chdir("/game");
    let state = "empty", db, game, timer, pending = Promise.resolve();
    const changed = new Set();
    const initial = new Set();

    function install(path, bytes) {
      const full = root + relative(path);
      fs.mkdirTree(full.slice(0, full.lastIndexOf("/")));
      fs.writeFile(full, bytes);
    }

    async function mountVirtual(entries) {
      if (state !== "empty") throw new Error("Create a fresh host for each mount");
      state = "mounting";
      if (!entries[Symbol.iterator] && !entries[Symbol.asyncIterator]) entries = Object.entries(entries);
      for await (const [name, value] of entries) {
        const path = relative(name);
        if (initial.has(path)) throw new Error("Duplicate file: " + path);
        const bytes = value instanceof Blob ? new Uint8Array(await value.arrayBuffer()) :
                      value instanceof ArrayBuffer ? new Uint8Array(value) : value;
        if (!(bytes instanceof Uint8Array)) throw new TypeError(path);
        install(path, bytes);
        initial.add(path);
      }
      if (!initial.size) throw new Error("Empty game directory");
      state = "mounted";
    }

    async function fingerprint() {
      const names = Array.from(initial).sort();
      const def = names.find(path => path.toLowerCase() === "th_dnh.def");
      const definition = def ? fs.readFile(root + def) : new Uint8Array();
      const header = new TextDecoder().decode(definition).replaceAll("\0", "");
      const main = header.match(/^\s*package\.script\.main\s*=\s*"?([^"\r\n]+)/im)?.[1]
        .trim().replaceAll("\\", "/").replace(/^\.\//, "").toLowerCase();
      const entry = names.find(path => path.toLowerCase() === main) ??
        names.find(path => /\.(dnh|dat)$/i.test(path) && !/^(data|replay|dnc_cache)\//i.test(path));
      // Several games ship identical minimal definitions. Include the launch file
      // and its header without copying a whole multi-megabyte archive.
      const identity = new TextEncoder().encode(entry ?? names.join("\n"));
      const prefix = new Uint8Array(65536);
      let size = 0;
      if (entry) {
        const stream = fs.open(root + entry, "r");
        try { size = fs.read(stream, prefix, 0, prefix.length, 0); }
        finally { fs.close(stream); }
      }
      const input = new Blob([JSON.stringify([definition.length, identity.length]), definition, identity,
                              prefix.subarray(0, size)]);
      const hash = await crypto.subtle.digest("SHA-256", await input.arrayBuffer());
      return Array.from(new Uint8Array(hash), n => n.toString(16).padStart(2, "0")).join("");
    }

    function mark(path) {
      if (typeof path !== "string" || !path.startsWith(root)) return;
      const segments = [];
      for (const part of path.split("/")) {
        if (part === "..") segments.pop();
        else if (part && part !== ".") segments.push(part);
      }
      path = "/" + segments.join("/");
      if (!path.startsWith(root) || path.endsWith("/")) return;
      const local = path.slice(root.length);
      if (local.includes(":") || local.includes("\\")) return;
      if (/^(?:dnc_cache\/|dnc\.log$)/i.test(local) || local.endsWith(".tmp")) return;
      changed.add(local);
      if (!timer) timer = setTimeout(backgroundFlush, 800);
    }

    function watch() {
      // Track writes and atomic publication, including saves below script-defined paths.
      for (const method of ["write", "truncate", "rename", "unlink", "open"]) {
        const original = fs[method];
        fs[method] = function(...args) {
          const result = original.apply(this, args);
          if (method === "open") {
            if (result.flags & 3) mark(result.path);
          } else if (method === "write") {
            mark(args[0].path);
          } else {
            const path = arg => typeof arg === "string" ?
              (arg.startsWith("/") ? arg : fs.cwd() + "/" + arg) : fs.getPath(arg);
            mark(path(args[0]));
            if (method === "rename") mark(path(args[1]));
          }
          return result;
        };
      }
    }

    function flush() {
      clearTimeout(timer);
      timer = undefined;
      pending = pending.catch(() => {}).then(async () => {
        if (!db || !changed.size) return;
        const batch = Array.from(changed);
        changed.clear();
        try {
          const records = [];
          for (const path of batch) {
            const full = root + path;
            const entry = fs.analyzePath(full);
            if (entry.exists && !fs.isFile(entry.object.mode)) continue;
            records.push({game, path, bytes: entry.exists ? fs.readFile(full) : null});
          }
          await transaction(db, "readwrite", store => {
            for (const record of records) store.put(record);
          });
        } catch (error) {
          for (const path of batch) changed.add(path);
          throw error;
        }
      });
      return pending;
    }

    function backgroundFlush() { flush().catch(onError); }
    async function start({gameId, args = []} = {}) {
      if (state !== "mounted") throw new Error("Mount a game before starting");
      state = "starting";
      game = gameId ?? await fingerprint();
      if (typeof game !== "string" || !game.trim()) throw new TypeError("Invalid gameId");
      db = await storage();
      const records = await transaction(db, "readonly", store => store.index("game").getAll(game));
      for (const {path, bytes} of records) {
        if (bytes) install(path, bytes);
        else if (initial.has(relative(path))) fs.unlink(root + path);
      }
      watch();
      globalThis.addEventListener?.("pagehide", backgroundFlush);
      globalThis.document?.addEventListener("visibilitychange", backgroundFlush);
      state = "running";
      try {
        const code = module.callMain(args);
        if (code) throw new Error("dnc exited with code " + code);
      } catch (error) {
        resolveExit(1);
        throw error;
      }
      return game;
    }

    const done = finished.then(async code => {
      state = "closed";
      globalThis.removeEventListener?.("pagehide", backgroundFlush);
      globalThis.document?.removeEventListener("visibilitychange", backgroundFlush);
      await flush();
      db?.close();
      return code;
    });
    return {
      mountVirtual,
      mountDirectory: dir => mountVirtual(walk(dir)),
      mountFiles(files) {
        const list = Array.from(files);
        const prefix = list[0]?.webkitRelativePath?.split("/")[0];
        const entries = [];
        for (const file of list) {
          let path;
          if (!prefix) path = file.name;
          else if (!file.webkitRelativePath.startsWith(prefix + "/")) throw new Error("Select a single directory");
          else path = file.webkitRelativePath.slice(prefix.length + 1);
          if (!ignored(path)) entries.push([path, file]);
        }
        return mountVirtual(entries);
      },
      start, flush, done,
      stop() {
        if (state === "running") {
          if (!module._dnc_web_stop()) throw new Error("SDL quit request failed");
          state = "stopping";
        } else if (state !== "stopping") resolveExit(0);
        return done;
      }
    };
  }
  return Object.freeze({create});
})();
