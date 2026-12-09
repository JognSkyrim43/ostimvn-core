#!/usr/bin/env node
/* Every test suite of OStim VN core (the DLL, its Papyrus API, the overlay page, the release tools), one after the
   other, with one summary at the end. CI and people call this, so "core's suite" is this list. Each suite is its own
   process (its output goes to out/test-logs/<name>.log); the summary shows its pass count as the suite prints it.
   The Studio (the ostimvn-studio repo) has its own list.
   usage: node tools/run-tests.js [--native] [--only a,b] [--skip a,b] [--list]
     --native   also the DLL's native unit tests (tools/build.ps1 -Tests: dll/tests on its own, then ctest)
   Exit code 0 when every suite passed. tools/run-tests.ps1 is the same for PowerShell. */
"use strict";
const fs = require("fs"), path = require("path");
const { spawnSync } = require("child_process");
const ROOT = path.join(__dirname, "..");

const node = (...args) => [process.execPath, ...args];
const SUITES = [
  ["starts", node("tools/test-starts.js")],
  ["watch", node("tools/test-watch.js")],
  ["director", node("tools/test-director.js")],
  ["portraits", node("tools/test-portraits.js")],
  ["nexus-release", node("--test", "tools/test-nexus-release.js")],
  ["i18n", node("--test", "tools/test-i18n.js")],
  ["pex-scrub", node("tools/pex-scrub.js", "--check", "dll/papyrus/OStimVN.pex", "data/Scripts/OStimVN_MCM.pex")],
  ["privacy", node("tools/privacy-check.js")],
  // nothing adult in what git tracks (AGENTS.md, "No NSFW in the repo")
  ["sfw", node("tools/sfw-check.js")],
];
// the DLL's unit tests on their own (dll/tests, no CommonLib): built in out/build-tests, then ctest
const NATIVE = () => [["native", ["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", path.join(ROOT, "tools", "build.ps1"), "-Tests"]]];

/** the pass/fail counts a suite printed: node:test's "ℹ pass N", "N passed, M failed", "OK (N passed)", ctest, cargo */
function counts(text) {
  let m = text.match(/^ℹ pass (\d+)\s*\n^ℹ fail (\d+)/m);
  if (m) return { pass: +m[1], fail: +m[2] };
  const cargo = [...text.matchAll(/^test result: \w+\. (\d+) passed; (\d+) failed/gm)];
  if (cargo.length) return cargo.reduce((a, c) => ({ pass: a.pass + +c[1], fail: a.fail + +c[2] }), { pass: 0, fail: 0 });
  m = text.match(/tests passed, (\d+) tests failed out of (\d+)/);
  if (m) return { pass: +m[2] - +m[1], fail: +m[1] };
  const all = [...text.matchAll(/(\d+) passed(?:, (\d+) failed)?/g)];
  if (all.length) { const last = all[all.length - 1]; return { pass: +last[1], fail: +(last[2] || 0) }; }
  return null;
}

function main() {
  const argv = process.argv.slice(2);
  const opt = (name) => { const i = argv.indexOf(name); return i < 0 ? null : (argv[i + 1] || "").split(",").filter(Boolean); };
  let suites = SUITES.map(([name, cmd, cwd]) => ({ name, cmd, cwd }));
  if (argv.includes("--native")) suites.push(...NATIVE().map(([name, cmd]) => ({ name, cmd })));
  const only = opt("--only"), skip = opt("--skip");
  for (const n of [...(only || []), ...(skip || [])]) {
    if (!suites.some((s) => s.name === n)) { console.error(`unknown suite '${n}' (--list shows them)`); process.exit(2); }
  }
  if (only) suites = suites.filter((s) => only.includes(s.name));
  if (skip) suites = suites.filter((s) => !skip.includes(s.name));
  if (argv.includes("--list")) { for (const s of suites) console.log(s.name.padEnd(14), s.cmd.join(" ").replace(process.execPath, "node")); return; }

  const logs = path.join(ROOT, "out", "test-logs");
  fs.mkdirSync(logs, { recursive: true });
  const rows = [];
  for (const s of suites) {
    const t0 = Date.now();
    process.stdout.write(`${s.name} ... `);
    const r = spawnSync(s.cmd[0], s.cmd.slice(1), { cwd: path.join(ROOT, s.cwd || ""), encoding: "utf8", maxBuffer: 64 << 20 });
    const text = (r.stdout || "") + (r.stderr || "") + (r.error ? "\n" + r.error.message : "");
    fs.writeFileSync(path.join(logs, s.name + ".log"), text);
    const c = counts(text), ok = r.status === 0 && (!c || c.fail === 0);
    const secs = ((Date.now() - t0) / 1000).toFixed(1);
    rows.push({ name: s.name, ok, c, secs });
    console.log(`${ok ? "ok" : "FAILED"}${c ? ` (${c.pass} passed, ${c.fail} failed)` : ""} ${secs}s`);
    if (!ok) console.log(text.trim().split(/\r?\n/).slice(-15).map((l) => "    " + l).join("\n"));
  }
  const failed = rows.filter((r) => !r.ok);
  const total = rows.reduce((a, r) => a + (r.c ? r.c.pass : 0), 0);
  console.log(`\n${rows.length - failed.length}/${rows.length} suites passed, ${total} counted checks` +
    (failed.length ? `; FAILED: ${failed.map((r) => r.name).join(", ")}` : "") + ` (logs: ${path.relative(ROOT, logs)})`);
  process.exit(failed.length ? 1 : 0);
}

if (require.main === module) main();
module.exports = { counts };
