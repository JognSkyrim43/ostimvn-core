#!/usr/bin/env node
// Privacy check: finds personal or machine-local data before anything is published.
//
//   node tools/privacy-check.js                 tracked files + the commits not yet on origin/main (what a push adds)
//   node tools/privacy-check.js --range A..B    tracked files + the commits in A..B (the release run: since the last tag)
//   node tools/privacy-check.js --history all   tracked files + every commit (a fresh export before it goes public)
//   node tools/privacy-check.js --no-history    tracked files only
//   node tools/privacy-check.js --dir <folder>  also a built release folder (e.g. the staged mod)
//   node tools/privacy-check.js --no-tracked --dir <folder>   only the folder (tools/release.ps1)
//   node tools/privacy-check.js --vendor <folder>  inside a --dir: third-party files shipped unchanged; only the
//                                               personal strings are looked for there
//   node tools/privacy-check.js --local <file>  read the personal strings from <file> instead of .privacy.local
//                                               (to check an export that has no .privacy.local of its own)
//
// What it looks for:
//   - the strings in `.privacy.local` (one per line, # comments; git-ignored, so the list itself is never published):
//     your names, handles, e-mail addresses, Windows account, real folders
//   - home folders: C:\Users\<name>, /Users/<name>, /home/<name>
//   - e-mail addresses (GitHub noreply and example.com addresses are fine)
//   - in binaries only: any absolute drive path, because compilers write the build folder into .pex and .pdb files.
//     Text files are not checked for drive paths: docs and code name C:\ paths on purpose, and the home-folder rule
//     already catches the ones that identify someone.
// Only new commits are checked by default: a leak that is already published can't be fixed by failing every later
// run; rewriting published history is a deliberate step of its own.
// `.privacy-allow` (tracked): text that is fine wherever it appears, one entry per line, # comments.
// Binaries (.dll, .pdb, .pex, .esp, ...) are searched as bytes, in ASCII and UTF-16LE. Exit code 1 when anything is found.
"use strict";
const fs = require("fs");
const path = require("path");
const { execFileSync } = require("child_process");
// the Studio's game snapshot format (tools/lib/snapshot.js), where this copy has it: core's copy has no snapshots to
// recognise and checks the generic patterns only (the same file is in ostimvn-core and ostimvn-studio)
const snapshot = (() => { try { return require("./lib/snapshot.js"); } catch { return null; } })();
const { FORMAT: SNAPSHOT_FORMAT, fileNames, isSnapshotFile } = snapshot || { FORMAT: "\0no snapshots\0", fileNames: [], isSnapshotFile: () => false };

// the git work tree this copy is in (its tracked files, .privacy.local, .privacy-allow): the whole repo, also while core/
// and studio/ share one
const root = (() => {
  try { return execFileSync("git", ["rev-parse", "--show-toplevel"], { cwd: __dirname, encoding: "utf8", stdio: ["ignore", "pipe", "ignore"] }).trim(); }
  catch { return path.resolve(__dirname, ".."); }
})();
const args = process.argv.slice(2);
const argOf = (name) => { const i = args.indexOf(name); return i >= 0 && args[i + 1] ? args[i + 1] : null; };
const dirs = [];
// --vendor <folder>: third-party files shipped unchanged (the Studio's embeddable Python): their build paths and
// maintainer addresses are not ours, so only the personal strings are looked for there
const vendor = [];
for (let i = 0; i < args.length; i++) {
  if (args[i] === "--dir" && args[i + 1]) dirs.push(path.resolve(args[++i]));
  else if (args[i] === "--vendor" && args[i + 1]) vendor.push(path.resolve(args[++i]));
}
const isVendor = (abs) => vendor.some((v) => abs === v || abs.startsWith(v + path.sep));
const tracked = !args.includes("--no-tracked");
const historyMode = !tracked || args.includes("--no-history") ? "none"
  : argOf("--range") ? "range"
  : argOf("--history") === "all" ? "all"
  : "new";

const localFile = argOf("--local") ? path.resolve(argOf("--local")) : path.join(root, ".privacy.local");
const readList = (file) => fs.existsSync(file)
  ? fs.readFileSync(file, "utf8").split(/\r?\n/).map((s) => s.trim()).filter((s) => s && !s.startsWith("#"))
  : [];
const personal = readList(localFile);
if (!personal.length) console.warn("note: .privacy.local is missing or empty: only the generic patterns are checked");
const allowList = readList(path.join(root, ".privacy-allow")).map((s) => s.toLowerCase());

const esc = (s) => s.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
const HINT = {
  "personal string": "remove it (it is listed in .privacy.local)",
  "home folder": "use a placeholder (<you>, %USERPROFILE%, ~) or a key in local.config.json",
  "e-mail address": "use your GitHub noreply address or name@example.com",
  "absolute drive path": "a build path inside a binary: node tools/pex-scrub.js for .pex, path remapping for compilers",
  "game snapshot": "remove this private game data from Git and release folders",
};
const textRules = [
  ...personal.map((s) => ({ name: "personal string", re: new RegExp(esc(s), "gi") })),
  { name: "home folder", re: /[A-Za-z]:[\\/]+Users[\\/]+[^\\/\s"'<>`]+|(?<![\w.~])\/(?:Users|home)\/[^/\s"'<>`)]+/gi },
  { name: "e-mail address", re: /[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}/g },
];
const binaryRules = [
  ...textRules,
  // a drive, a folder and a name of 3+ characters: compressed bytes (images embedded in an exe) often read as a
  // drive letter, a colon and a short run, but a build folder always has a real folder and file name after the drive
  { name: "absolute drive path", re: /(?<![A-Za-z0-9])[A-Za-z]:[\\/]{1,2}(?!Users[\\/])[A-Za-z0-9_][A-Za-z0-9_ .-]*[\\/][A-Za-z0-9_.-]{3,}/g },
];
// the folder names after Users/ or home/ that are placeholders or shared accounts, not a person
const PLACEHOLDER = /^(<|\$|%|\{|\*|\.\.\.|you\b|your|name\b|user\b|username|me\b|runner\b|dev\b|shared\b|public\b|default\b|example)/i;
const allowed = (m) =>
  /@users\.noreply\.github\.com$|^noreply@github\.com$|@example\.(com|org)$|@anthropic\.com$/i.test(m) ||
  /^[A-Za-z]:[\\/]+(path|your|<)/i.test(m) ||
  PLACEHOLDER.test(m.replace(/^(?:[A-Za-z]:[\\/]+Users[\\/]+|\/(?:Users|home)\/)/i, "")) ||
  allowList.some((a) => m.toLowerCase().includes(a));

const BIN = /\.(dll|pdb|pex|esp|esm|esl|exe|lib|obj|bsa|png|jpg|jpeg|dds|webp|hkx|7z|zip|ico|ttf|woff2?)$/i;
let hits = 0;
const report = (where, rule, text) => {
  hits++;
  console.log(`${where}  [${rule}]  ${text.length > 120 ? text.slice(0, 120) + "..." : text}\n    fix: ${HINT[rule]}`);
};

function scan(label, text, rules) {
  for (const r of rules) {
    r.re.lastIndex = 0;
    let m;
    while ((m = r.re.exec(text))) if (!allowed(m[0])) report(label, r.name, m[0]);
  }
}
const scanText = (label, text) => text.split(/\r?\n/).forEach((line, i) => scan(`${label}:${i + 1}`, line, textRules));

// the personal strings anywhere in the bytes, one-byte or UTF-16LE (a .pex header holds the compiling user's name)
function scanPersonal(label, buf) {
  const low = buf.toString("latin1").toLowerCase();
  for (const s of personal) {
    const a = s.toLowerCase(), w = a.split("").join("\x00");
    if (low.includes(a) || low.includes(w)) report(`${label} (binary)`, "personal string", s);
  }
}

function scanBinary(label, buf) {
  scanPersonal(label, buf);
  // images: compressed pixels make random byte runs that look like drive paths; only their text metadata can hold real data
  if (/\.(png|jpe?g|webp|dds)$/i.test(label)) {
    if (buf.readUInt32BE(0) === 0x89504e47) {
      for (let p = 8; p + 8 <= buf.length; ) {
        const len = buf.readUInt32BE(p), type = buf.toString("latin1", p + 4, p + 8);
        if (/^(tEXt|iTXt|zTXt|eXIf)$/.test(type)) scanText(`${label} (${type})`, buf.toString("latin1", p + 8, p + 8 + len).replace(/\x00/g, " "));
        if (type === "IEND") break;
        p += 12 + len;
      }
    }
    return;
  }
  // the printable runs of the file, in one-byte and in UTF-16LE text
  const latin = buf.toString("latin1");
  const runs = [
    ...(latin.match(/[\x20-\x7e]{6,}/g) || []),
    ...(latin.match(/(?:[\x20-\x7e]\x00){6,}/g) || []).map((s) => s.replace(/\x00/g, "")),
  ];
  for (const run of runs) scan(`${label} (binary)`, run, binaryRules);
}

const snapshotCandidate = (name) => /\.(?:json|zip)$/i.test(name);
function scanSnapshot(label, buf) {
  const name = path.basename(label).toLowerCase();
  if (/\.zip$/i.test(name) || name === "game-dialogue.json") {
    if (name === "game-dialogue.json" || buf.includes("game-dialogue.json"))
      report(label, "game snapshot", "private game data");
    return;
  }
  if (!buf.includes(SNAPSHOT_FORMAT) && !fileNames.includes(name)) return;
  let value;
  try { value = JSON.parse(buf.toString("utf8").replace(/^\uFEFF/, "")); } catch { return; }
  if (isSnapshotFile(name, value)) report(label, "game snapshot", "private game data");
}

function scanFile(abs, label) {
  let buf;
  try { buf = fs.readFileSync(abs); } catch { return; }
  if (snapshotCandidate(label)) scanSnapshot(label, buf);
  if (isVendor(abs)) return scanPersonal(label, buf);
  if (BIN.test(abs) || buf.includes(0)) scanBinary(label, buf);
  else scanText(label, buf.toString("utf8"));
}

const gitBytes = (...a) => execFileSync("git", a, { cwd: root, maxBuffer: 1 << 28, stdio: ["ignore", "pipe", "ignore"] });
const git = (...a) => gitBytes(...a).toString("utf8");
const isCommit = (ref) => { try { git("rev-parse", "--verify", "--quiet", ref + "^{commit}"); return true; } catch { return false; } };

// 1. tracked files
if (tracked) {
  const seen = new Set();
  for (const entry of git("ls-files", "--stage", "-z").split("\0").filter(Boolean)) {
    const tab = entry.indexOf("\t"), f = entry.slice(tab + 1);
    const [, oid] = entry.slice(0, tab).split(" ");
    if (!seen.has(f)) scanFile(path.join(root, f), f);
    if (snapshotCandidate(f)) scanSnapshot(`index/${f}`, gitBytes("cat-file", "blob", oid));
    seen.add(f);
  }
}

// 2. a release folder
const walk = (d) => fs.readdirSync(d, { withFileTypes: true }).flatMap((e) => (e.isDirectory() ? walk(path.join(d, e.name)) : [path.join(d, e.name)]));
for (const d of dirs) for (const f of walk(d)) scanFile(f, path.relative(process.cwd(), f));

// 3. git history: authors, committers and messages of the commits this run is about
let revs = null;
if (historyMode === "all") revs = ["--all"];
else if (historyMode === "range") {
  const range = argOf("--range"), [from, to] = range.split("..");
  // a new branch or a force-push has no usable "before" commit: check what the branch adds over main instead
  revs = from && !/^0+$/.test(from) && isCommit(from) ? [range]
    : isCommit("origin/main") ? ["origin/main.." + (to || "HEAD")]
    : [to || "HEAD", "-1"];
} else if (historyMode === "new") {
  revs = isCommit("origin/main") ? ["origin/main..HEAD"] : ["--all"];   // no upstream (a fresh export): every commit is new
}
if (revs) {
  let n = 0;
  for (const entry of git("log", ...revs, "--format=%H%x09%an <%ae>%x09%cn <%ce>%x09%B%x1e").split("\x1e")) {
    const [hash, author, committer, ...msg] = entry.trim().split("\t");
    if (!hash) continue;
    n++;
    scanText(`commit ${hash.slice(0, 7)} author`, author || "");
    scanText(`commit ${hash.slice(0, 7)} committer`, committer || "");
    scanText(`commit ${hash.slice(0, 7)} message`, msg.join("\t"));
    const changed = git("diff-tree", "--root", "-m", "-r", "--diff-filter=ACMRT", "--no-commit-id", "--name-only", "-z", hash);
    for (const f of new Set(changed.split("\0").filter(snapshotCandidate)))
      scanSnapshot(`commit ${hash.slice(0, 7)}/${f}`, gitBytes("show", `${hash}:${f}`));
  }
  console.log(`history: ${n} commit(s) checked (${revs.join(" ")})`);
}

console.log(hits
  ? `\n${hits} finding(s). In a commit's author or message: fix it before pushing (git commit --amend --reset-author, or a rebase). Text that is fine: add it to .privacy-allow`
  : "privacy check: clean");
process.exit(hits ? 1 : 0);
