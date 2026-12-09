#!/usr/bin/env node
// Scrub compiled Papyrus scripts (.pex, Skyrim): the header records the compiling user's account name and the machine
// name. This rewrites those two strings to fixed neutral values and leaves everything else byte for byte.
//
//   node tools/pex-scrub.js <file.pex> [...]            scrub in place
//   node tools/pex-scrub.js <in.pex> --out <out.pex>    write the scrubbed copy elsewhere
//   node tools/pex-scrub.js --check <file.pex> [...]    exit 1 when a file is not scrubbed (CI)
//
// Skyrim .pex header (big-endian; strings are a u16 length followed by that many bytes, no terminator):
//   u32 magic 0xFA57C0DE, u8 major, u8 minor, u16 game id, u64 compilation time,
//   string source file name, string user name, string machine name,
//   then the string table, debug info, user flags and objects.
// Nothing after the header holds an absolute file offset (every section is read in sequence), so changing the
// lengths of the two strings keeps the file valid. The result is parsed again (header and string table) to check it.
"use strict";
const fs = require("fs");

const USER = "user";
const MACHINE = "build";
const MAGIC = 0xfa57c0de;

function readStr(buf, off) {
  if (off + 2 > buf.length) throw new Error("truncated string at " + off);
  const len = buf.readUInt16BE(off);
  if (off + 2 + len > buf.length) throw new Error("truncated string at " + off);
  return { value: buf.toString("latin1", off + 2, off + 2 + len), end: off + 2 + len, start: off };
}
function writeStr(s) {
  const b = Buffer.from(s, "latin1");
  const out = Buffer.alloc(2 + b.length);
  out.writeUInt16BE(b.length, 0);
  b.copy(out, 2);
  return out;
}

/** the header fields and where the user and machine strings sit; throws on anything that isn't a Skyrim .pex */
function parse(buf) {
  if (buf.length < 18 || buf.readUInt32BE(0) !== MAGIC) throw new Error("not a Skyrim .pex (magic)");
  const major = buf[4], minor = buf[5];
  if (major !== 3) throw new Error(`unsupported .pex version ${major}.${minor}`);
  let off = 16;
  const source = readStr(buf, off); off = source.end;
  const user = readStr(buf, off); off = user.end;
  const machine = readStr(buf, off); off = machine.end;
  // the string table follows: u16 count, then the strings; reading it proves the header ended where we think
  const count = buf.readUInt16BE(off); off += 2;
  for (let i = 0; i < count; i++) off = readStr(buf, off).end;
  return { major, minor, source, user, machine, tableEnd: off };
}

function scrub(buf) {
  const h = parse(buf);
  const out = Buffer.concat([
    buf.subarray(0, h.user.start),
    writeStr(USER),
    writeStr(MACHINE),
    buf.subarray(h.machine.end),
  ]);
  const c = parse(out);   // valid again, same source name and same string table length
  if (c.source.value !== h.source.value || c.tableEnd - c.machine.end !== h.tableEnd - h.machine.end) throw new Error("scrub check failed");
  if (out.length - c.tableEnd !== buf.length - h.tableEnd) throw new Error("scrub check failed (tail)");
  return { out, before: h, changed: h.user.value !== USER || h.machine.value !== MACHINE };
}

const args = process.argv.slice(2);
const check = args.includes("--check");
const oi = args.indexOf("--out");
const outPath = oi >= 0 ? args[oi + 1] : null;
const files = args.filter((a, i) => !a.startsWith("--") && !(oi >= 0 && i === oi + 1));
if (!files.length) { console.error("usage: node tools/pex-scrub.js [--check] <file.pex> [...] | <in.pex> --out <out.pex>"); process.exit(2); }
if (outPath && files.length !== 1) { console.error("--out takes one input file"); process.exit(2); }

let bad = 0;
for (const f of files) {
  try {
    const buf = fs.readFileSync(f);
    const { out, changed } = scrub(buf);
    if (check) {
      if (changed) { bad++; console.log(`NOT SCRUBBED ${f} (run node tools/pex-scrub.js on it)`); }
      else console.log(`ok ${f}`);
      continue;
    }
    const dst = outPath || f;
    if (changed || dst !== f) fs.writeFileSync(dst, out);
    console.log(`${changed ? "scrubbed" : "already scrubbed"} ${f}${dst !== f ? " -> " + dst : ""}`);
  } catch (e) {
    bad++;
    console.error(`ERROR ${f}: ${e.message}`);
  }
}
process.exit(bad ? 1 : 0);
