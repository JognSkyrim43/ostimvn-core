#!/usr/bin/env node
// Preview the Nexus page draft: takes the BBCode block of docs/release/nexus-page.md and writes an HTML page that looks
// roughly like a Nexus mod description (dark theme). The real check is the Preview button in Nexus's own editor.
//   node tools/nexus-preview.js [draft.bbcode|draft.md] [out.html]      default: docs/release/nexus-description.bbcode -> out/nexus-preview.html
"use strict";
const fs = require("fs"), path = require("path");
const root = path.resolve(__dirname, "..");
const src = path.resolve(process.argv[2] || path.join(root, "docs", "release", "nexus-description.bbcode"));
const out = path.resolve(process.argv[3] || path.join(root, "out", "nexus-preview.html"));

const md = fs.readFileSync(src, "utf8");
const m = src.endsWith(".md") ? /```\r?\n([\s\S]*?)\r?\n```/.exec(md) : [null, md];
if (!m) { console.error("no ``` block with the BBCode in " + src); process.exit(1); }
const esc = (s) => s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");

let h = esc(m[1]);
const sizes = { 1: "10px", 2: "12px", 3: "14px", 4: "17px", 5: "21px", 6: "28px" };
// lists first: [*] items up to the next item or the end of the list
h = h.replace(/\[list(=1)?\]([\s\S]*?)\[\/list\]/g, (_, ol, body) => {
  const items = body.split("[*]").slice(1).map((s) => `<li>${s.trim()}</li>`).join("");
  return ol ? `<ol>${items}</ol>` : `<ul>${items}</ul>`;
});
h = h
  .replace(/\[b\]([\s\S]*?)\[\/b\]/g, "<b>$1</b>")
  .replace(/\[i\]([\s\S]*?)\[\/i\]/g, "<i>$1</i>")
  .replace(/\[u\]([\s\S]*?)\[\/u\]/g, "<u>$1</u>")
  .replace(/\[center\]([\s\S]*?)\[\/center\]/g, '<div class="center">$1</div>')
  .replace(/\[size=(\d)\]([\s\S]*?)\[\/size\]/g, (_, n, t) => `<span style="font-size:${sizes[n] || "14px"}">${t}</span>`)
  .replace(/\[url=([^\]]+)\]([\s\S]*?)\[\/url\]/g, '<a href="$1">$2</a>')
  .replace(/\[img\]([\s\S]*?)\[\/img\]/g, '<img src="$1" alt="">')
  .replace(/&lt;([^&]{2,60})&gt;/g, '<span class="todo">&lt;$1&gt;</span>')   // the <...> placeholders
  .replace(/\r?\n/g, "<br>")
  .replace(/(<\/(ul|ol|div)>)<br>/g, "$1")
  .replace(/<br>(<(ul|ol))/g, "$1");

const page = `<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Nexus page preview</title><style>
:root { --bg: #101014; --panel: #1c1c22; --text: #d8d8dc; --muted: #8a8a94; --link: #d98f40; --todo: #e05d5d; }
body { margin: 0; background: var(--bg); color: var(--text); font: 14px/1.6 "Segoe UI", Roboto, Arial, sans-serif; }
main { max-width: 900px; margin: 24px auto; padding: 24px 28px; background: var(--panel); border-radius: 6px; }
@media (max-width: 640px) { main { margin: 0; padding: 16px; border-radius: 0; } }
.center { text-align: center; } a { color: var(--link); } ul, ol { margin: 4px 0 12px; padding-left: 22px; } li { margin: 2px 0; }
.todo { color: var(--todo); font-weight: 600; } .note { color: var(--muted); font-size: 12px; margin-bottom: 16px; }
</style></head><body><main><div class="note">Preview of ${esc(path.relative(root, src))} (an approximation of Nexus's look; red = a placeholder to fill)</div>${h}</main></body></html>`;
fs.mkdirSync(path.dirname(out), { recursive: true });
fs.writeFileSync(out, page);
console.log("wrote " + out);
