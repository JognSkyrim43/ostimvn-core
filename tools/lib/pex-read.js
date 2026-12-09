/* Reads compiled Papyrus scripts (.pex, Skyrim SE). Core owns it (its tests read the shipped OStimVN.pex with it); the
   Studio gets it through vendor/ostimvn-core/lib/ and serves it as /dev/studio/js/pex-read.js. The Studio uses it for
   "Extend a mod" (docs/extend-a-mod.md in the Studio, "Their scene or yours"):
   does a quest stage of another mod start its own sex scene? A stage's fragment (js/plugin-read.js: the quest's
   VMAD) names a script and a function; this follows its calls through the mod's scripts until one starts an OStim
   or SexLab scene. Read only. Plain JS, shared by the Studio (browser: window.PexRead) and node (require: the tests).

   PexRead.parse(bytes) -> { name, parent, vars: { lower name: type }, functions: { lower name: fn } } or throws;
     fn = { name, returns, native, types: { lower local or param: type }, calls: [{ op: "method"|"static"|"parent", name, obj, cls }],
            strings: [string literals] }
   await PexRead.findScene(getScript, script, fn) -> { kind: "OStim"|"SexLab"|"OStim VN", via: ["Script.Function", ...],
     strings: [string literals on the way, e.g. a sequence tag] } or null.
     getScript(name) -> Promise<Uint8Array | null> (the loose Scripts/<name>.pex, GET /api/studio/script). */
(function (root, factory) {
  if (typeof module === "object" && module.exports) module.exports = factory();
  else root.PexRead = factory();
})(typeof self !== "undefined" ? self : this, function () {
  "use strict";
  // the instructions' fixed argument counts (Skyrim's opcodes 0-35); callmethod / callparent / callstatic add a count
  // and that many arguments
  const ARGS = [0, 3, 3, 3, 3, 3, 3, 3, 3, 3, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 1, 2, 2, 3, 2, 3, 1, 3, 3, 3, 2, 2, 3, 3, 4, 4];
  const CALL_METHOD = 23, CALL_PARENT = 24, CALL_STATIC = 25;

  function parse(bytes) {
    const u = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes);
    const v = new DataView(u.buffer, u.byteOffset, u.byteLength);
    let o = 0;
    const need = (n) => { if (o + n > u.length) throw new Error("the script ends early"); };
    const u8 = () => { need(1); return u[o++]; };
    const u16 = () => { need(2); const x = v.getUint16(o, false); o += 2; return x; };
    const u32 = () => { need(4); const x = v.getUint32(o, false); o += 4; return x; };
    const wstr = () => { const n = u16(); need(n); let s = ""; for (let i = 0; i < n; i++) s += String.fromCharCode(u[o + i]); o += n; return s; };
    if (u32() !== 0xfa57c0de) throw new Error("not a Skyrim .pex (wrong magic)");
    u8(); u8(); u16(); o += 8;   // version, game, compile time
    wstr(); wstr(); wstr();      // source, user, machine
    const strings = [];
    for (let n = u16(); n > 0; n--) strings.push(wstr());
    const str = (i) => (i < strings.length ? strings[i] : "");
    if (u8()) {   // debug info
      o += 8;
      for (let n = u16(); n > 0; n--) { u16(); u16(); u16(); u8(); const c = u16(); o += 2 * c; }
    }
    for (let n = u16(); n > 0; n--) { u16(); u8(); }   // user flags
    // a variable's data: [kind, value]; kind 1 identifier, 2 string (string table), 3 int, 4 float, 5 bool
    const data = () => {
      const k = u8();
      if (k === 0) return [0, null];
      if (k === 1 || k === 2) return [k, str(u16())];
      if (k === 3) { need(4); const x = v.getInt32(o, false); o += 4; return [k, x]; }
      if (k === 4) { need(4); const x = v.getFloat32(o, false); o += 4; return [k, x]; }
      if (k === 5) return [k, u8()];
      throw new Error("unknown variable kind " + k);
    };
    const func = (name) => {
      const returns = str(u16());
      u16(); u32();   // doc, user flags
      const native = !!(u8() & 2);
      const f = { name, returns, native, types: {}, calls: [], strings: [] };
      for (let n = u16(); n > 0; n--) { const a = str(u16()); f.types[a.toLowerCase()] = str(u16()); }   // params
      for (let n = u16(); n > 0; n--) { const a = str(u16()); f.types[a.toLowerCase()] = str(u16()); }   // locals
      for (let n = u16(); n > 0; n--) {
        const op = u8();
        if (op >= ARGS.length) throw new Error("unknown instruction " + op);
        const args = [];
        for (let i = 0; i < ARGS[op]; i++) args.push(data());
        if (op === CALL_METHOD || op === CALL_PARENT || op === CALL_STATIC) {
          const c = data();
          for (let i = 0; i < (c[0] === 3 ? c[1] : 0); i++) args.push(data());
        }
        for (const a of args) if (a[0] === 2 && a[1]) f.strings.push(a[1]);
        if (op === CALL_METHOD) f.calls.push({ op: "method", name: String(args[0][1]), obj: String(args[1][1]) });
        else if (op === CALL_STATIC) f.calls.push({ op: "static", cls: String(args[0][1]), name: String(args[1][1]) });
        else if (op === CALL_PARENT) f.calls.push({ op: "parent", name: String(args[0][1]) });
      }
      return f;
    };
    const out = { name: "", parent: "", vars: {}, functions: {} };
    for (let n = u16(); n > 0; n--) {
      const name = str(u16());
      u32();   // size
      const parent = str(u16());
      u16(); u32(); u16();   // doc, user flags, auto state
      if (!out.name) { out.name = name; out.parent = parent; }
      for (let k = u16(); k > 0; k--) { const a = str(u16()); const t = str(u16()); u32(); data(); out.vars[a.toLowerCase()] = t; }
      for (let k = u16(); k > 0; k--) {
        const a = str(u16()); const t = str(u16()); u16(); u32(); const fl = u8();
        out.vars[a.toLowerCase()] = t;
        if (fl & 4) u16();
        else { if (fl & 1) func(a + ".get"); if (fl & 2) func(a + ".set"); }
      }
      for (let k = u16(); k > 0; k--) {
        u16();   // state name
        for (let m = u16(); m > 0; m--) { const fname = str(u16()); const f = func(fname); if (!out.functions[fname.toLowerCase()]) out.functions[fname.toLowerCase()] = f; }
      }
    }
    return out;
  }

  // the calls that start a scene: [lower class or "*", lower function name or a prefix with "*", what]
  const STARTS = [
    ["othread", "quickstart", "OStim"], ["othread", "playsequence", "OStim"], ["othreadbuilder", "start", "OStim"],
    ["osexintegrationmain", "startscene", "OStim"], ["osexintegrationmain", "startthread*", "OStim"],
    ["sexlabframework", "startsex", "SexLab"], ["sexlabframework", "quickstart", "SexLab"], ["sslthreadmodel", "startthread", "SexLab"],
    ["ostimvn", "startscript*", "OStim VN"], ["ostimvn", "start", "OStim VN"]];
  function starts(cls, name) {
    const c = String(cls).toLowerCase(), n = String(name).toLowerCase();
    for (const [sc, sn, what] of STARTS) if (sc === c && (sn.endsWith("*") ? n.startsWith(sn.slice(0, -1)) : n === sn)) return what;
    return "";
  }

  async function findScene(getScript, script, fn, opts) {
    opts = opts || {};
    const maxDepth = opts.depth || 6;
    const cache = opts.cache || new Map();   // lower script name -> Promise<parsed | null>
    const load = (name) => {
      const k = String(name).toLowerCase();
      if (!cache.has(k)) cache.set(k, (async () => { try { const b = await getScript(name); return b ? parse(b) : null; } catch (e) { return null; } })());
      return cache.get(k);
    };
    const seen = new Set();
    // the function in the script or its parents: [script, fn] or null
    const lookup = async (name, fname, hops) => {
      const p = await load(name);
      if (!p) return null;
      const f = p.functions[String(fname).toLowerCase()];
      if (f) return [p, f];
      return p.parent && hops < 4 ? lookup(p.parent, fname, hops + 1) : null;
    };
    const walk = async (name, fname, via, strs, depth) => {
      const key = (name + "." + fname).toLowerCase();
      if (seen.has(key) || depth > maxDepth) return null;
      seen.add(key);
      const hit = await lookup(name, fname, 0);
      if (!hit) return null;
      const [p, f] = hit;
      const here = via.concat(p.name + "." + f.name), s2 = strs.concat(f.strings);
      for (const c of f.calls) {
        let cls = "";
        if (c.op === "static") cls = c.cls;
        else if (c.op === "parent") cls = p.parent;
        else {
          const ob = c.obj.toLowerCase();
          cls = ob === "self" ? p.name : f.types[ob] || p.vars[ob] || "";
        }
        if (!cls) continue;
        const what = starts(cls, c.name);
        if (what) return { kind: what, via: here.concat(cls + "." + c.name), strings: s2 };
        const r = await walk(cls, c.name, here, s2, depth + 1);
        if (r) return r;
      }
      return null;
    };
    return walk(script, fn, [], [], 0);
  }

  return { parse, findScene, starts };
});
