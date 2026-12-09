#!/usr/bin/env node
// SFW check: the repo itself stays safe for work. Adult content belongs on the user's PC (the git-ignored local data,
// the local style addendum, the local bench, generated portraits), never in tracked files. This only looks at what git
// tracks; it filters nothing the tools make or read.
//
//   node tools/sfw-check.js            every tracked file of the git work tree
//   node tools/sfw-check.js <dir>...   only tracked files under these folders
//
// What it reports:
//   - explicit words in text files (the list is below, ROT13 so this file doesn't spell them); a word inside an OStim
//     codeword ("vaginalsex", "end-on-orgasm") is one token with it and is fine when the token is allowed, and a token
//     with an underscore or a digit (a scene id such as "OARE_FKneeling_..._1") is an identifier, never prose
//   - tracked files that hold third-party scene words or other local-only data (LOCAL_ONLY)
//   - tracked images nobody has looked at: every image must be listed in .sfw-allow after a look
// `.sfw-allow` (tracked, at the repo root): one entry per line, # comments:
//   <token>             allowed everywhere: OStim codewords (action, requirement, furniture, equip ids, expression
//                       keys) that contain or are a listed word
//   <glob>: <token>     allowed only in files matching the glob (a word used as a format key in that file)
//   image: <path>       an image that was looked at and is clean
// Exit code 1 when anything is found.
"use strict";
const fs = require("fs"), path = require("path");
const { execFileSync } = require("child_process");

const rot13 = (s) => s.replace(/[a-z]/g, (c) => String.fromCharCode(((c.charCodeAt(0) - 97 + 13) % 26) + 97));
const WORDS = new Set(rot13(
  "pbpx pbpxf qvpx qvpxf chffl chffvrf phag phagf pyvg pyvgf pyvgbevf phz phzf phzzvat phzzrq phzfubg frzra fcrez wvmm " +
  "betnfz betnfzf betnfzrq betnfzvat rwnphyngr rwnphyngrf rwnphyngvat rwnphyngvba rerpgvba obare ubeal yrjq fyhg fyhgf " +
  "fyhggl juber juberf gvgf gvggvrf gvggl obbo obbof avccyr avccyrf nff nffrf nffubyr nefr nany nahf cravf cravfrf intvan " +
  "intvanf ihyin ihyinf grfgvpyrf shpx shpxf shpxrq shpxvat shpxre oybjwbo oybjwbof unaqwbo unaqwbof sbbgwbo evzwbo " +
  "obbowbo gvgwbo qrrcguebng qrrcguebngvat phaavyvathf sryyngvb navyvathf znfgheongr znfgheongrf znfgheongvat " +
  "znfgheongvba anxrq ahqr ahqrf ahqvgl nebhfrq nebhfny nebhfvat rebgvp rebgvpn fcvpl fcvpr qvyqb qvyqbf fgencba oqfz " +
  "obaqntr xvaxl xvax xvaxf srgvfu yvatrevr cnagvrf oerrqvat frkl guehfg guehfgf guehfgvat fdhveg fdhvegf " +
  "nurtnb fdhvegvat pernzcvr ohxxnxr tnatonat guerrfbzr sbercynl fhpx fhpxf fhpxvat fhpxrq zbnavat").split(" "));
// files that only the user's PC may hold (tools/ostimnet-data.js, tools/lib/snapshot.js, the local addenda)
const LOCAL_ONLY = [/(^|\/)data\/local\//, /(^|\/)ostimnet-scenes\.json$/, /(^|\/)scene-tables\.json$/, /(^|\/)ostimnet\.json$/,
  /(^|\/)local\/style\.md$/, /(^|\/)local\/bench\//, /(^|\/)local\/portrait-prompts\.json$/];
const IMAGE = /\.(png|jpe?g|webp|gif|bmp|tga|dds|ico|icns|svg)$/i;
const BINARY = /\.(dll|pdb|pex|esp|esm|esl|exe|bin|hkx|nif|bsa|7z|zip|woff2?|ttf|otf|wasm|lib|obj)$/i;

const root = (() => {
  try { return execFileSync("git", ["rev-parse", "--show-toplevel"], { cwd: __dirname, encoding: "utf8", stdio: ["ignore", "pipe", "ignore"] }).trim(); }
  catch { return path.resolve(__dirname, ".."); }
})();
const HALF = path.resolve(__dirname, "..");

function readAllow() {
  const allow = { any: new Set(), byGlob: [], images: new Set() };
  let text = "";
  try { text = fs.readFileSync(path.join(HALF, ".sfw-allow"), "utf8"); } catch { return allow; }
  for (let line of text.split(/\r?\n/)) {
    line = line.replace(/#.*/, "").trim();
    if (!line) continue;
    let m;
    if ((m = /^image:\s*(.+)$/.exec(line))) allow.images.add(m[1].trim());
    else if ((m = /^(\S+):\s+(\S+)$/.exec(line))) allow.byGlob.push([globRe(m[1]), m[2].toLowerCase()]);
    else allow.any.add(line.toLowerCase());
  }
  return allow;
}
function globRe(g) {
  return new RegExp("(^|/)" + g.replace(/[.+^${}()|[\]\\]/g, "\\$&").replace(/\*\*\/?/g, "\0").replace(/\*/g, "[^/]*").replace(/\0/g, ".*") + "$");
}

/** findings of one text: [line, token, word] for every listed word not inside an allowed token */
function scanText(text, allowed) {
  const out = [];
  text.split(/\r?\n/).forEach((line, i) => {
    for (const m of line.matchAll(/[A-Za-z0-9_^-]+/g)) {
      const token = m[0].toLowerCase();
      // an identifier (an underscore or a digit in it: OStim scene, action and object ids, data keys) is a codeword
      if (allowed(token) || /[_0-9]/.test(token)) continue;
      for (const w of token.split(/[^a-z]+/)) if (WORDS.has(w) && !allowed(w)) { out.push([i + 1, m[0], w]); break; }
    }
  });
  return out;
}

function main() {
  const dirs = process.argv.slice(2).map((d) => path.relative(root, path.resolve(d)).replace(/\\/g, "/"));
  let files = execFileSync("git", ["-C", root, "ls-files", "-z"], { encoding: "utf8", maxBuffer: 1 << 28 }).split("\0").filter(Boolean);
  if (dirs.length) files = files.filter((f) => dirs.some((d) => !d || f === d || f.startsWith(d + "/")));
  const allow = readAllow(), problems = [];
  let scanned = 0;
  for (const f of files) {
    if (LOCAL_ONLY.some((re) => re.test(f))) { problems.push(`${f}: local-only data is tracked (git rm --cached it)`); continue; }
    if (IMAGE.test(f)) { if (!allow.images.has(f)) problems.push(`${f}: an image not looked at (add "image: ${f}" to .sfw-allow after a look)`); continue; }
    if (BINARY.test(f) || path.basename(f) === ".sfw-allow") continue;
    let buf;
    try { buf = fs.readFileSync(path.join(root, f)); } catch { continue; }
    if (buf.includes(0)) continue;
    scanned++;
    const local = allow.byGlob.filter(([re]) => re.test(f)).map(([, t]) => t);
    const allowed = (t) => allow.any.has(t) || local.includes(t);
    for (const [line, token, w] of scanText(buf.toString("utf8"), allowed))
      problems.push(`${f}:${line}: "${token}"` + (token.toLowerCase() !== w ? ` (${w})` : ""));
  }
  for (const p of problems) console.log(p);
  console.log(problems.length ? `SFW check: ${problems.length} finding(s) in ${files.length} tracked files` : `SFW check: clean (${scanned} text files, ${files.length} tracked files)`);
  process.exit(problems.length ? 1 : 0);
}

if (require.main === module) main();
module.exports = { scanText, WORDS };
