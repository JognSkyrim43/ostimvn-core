#!/usr/bin/env node
"use strict";

// Update the Nexus mod page description from docs/release/nexus-description.bbcode.
/// Run by hand only (the nexus workflow, update_page), at the repo root. Dry run is the default: it only reads.
//   NEXUS_API_KEY, NEXUS_GAME_DOMAIN, NEXUS_MOD_ID, NEXUS_RELEASE_TAG (placeholder {{TAG}}; default v + VERSION),
//   NEXUS_DRY_RUN (anything but "false" is a dry run), NEXUS_PAGE_BACKUP_DIR (default out/nexus-page)

const { existsSync, mkdirSync, readFileSync, writeFileSync } = require("node:fs");
const { join } = require("node:path");

const apiBase = "https://api.nexusmods.com/v3";
const descriptionPath = "docs/release/nexus-description.bbcode";
const summaryPath = "docs/release/nexus-summary.txt";

// Nexus stores a description with "<br />" after every newline and writes a backslash as "&#92;"; compare without them.
function normalize(text) {
  return String(text ?? "").replace(/\r\n?/g, "\n").replace(/\n<br \/>/g, "\n")
    .replace(/&#(\d+);/g, (_, code) => String.fromCodePoint(Number(code))).replace(/[ \t]+$/gm, "").trim();
}

function fillPlaceholders(text, values) {
  const filled = text.replace(/\{\{(\w+)\}\}/g, (match, name) => {
    if (!(name in values)) throw new Error("Unknown placeholder " + match + " in " + descriptionPath);
    return values[name];
  });
  return filled;
}

// Plain line diff (LCS), printed in unified format with 2 lines of context.
function unifiedDiff(a, b, nameA, nameB) {
  const x = a.split("\n"), y = b.split("\n");
  const n = x.length, m = y.length;
  const table = Array.from({ length: n + 1 }, () => new Uint32Array(m + 1));
  for (let i = n - 1; i >= 0; i--) {
    for (let j = m - 1; j >= 0; j--) {
      table[i][j] = x[i] === y[j] ? table[i + 1][j + 1] + 1 : Math.max(table[i + 1][j], table[i][j + 1]);
    }
  }
  const ops = [];
  let i = 0, j = 0;
  while (i < n || j < m) {
    if (i < n && j < m && x[i] === y[j]) { ops.push([" ", x[i]]); i++; j++; }
    else if (j < m && (i >= n || table[i][j + 1] >= table[i + 1][j])) { ops.push(["+", y[j]]); j++; }
    else { ops.push(["-", x[i]]); i++; }
  }
  if (!ops.some(([kind]) => kind !== " ")) return "";
  const keep = new Array(ops.length).fill(false);
  ops.forEach(([kind], index) => {
    if (kind !== " ") for (let k = Math.max(0, index - 2); k <= Math.min(ops.length - 1, index + 2); k++) keep[k] = true;
  });
  const out = ["--- " + nameA, "+++ " + nameB];
  let index = 0;
  while (index < ops.length) {
    if (!keep[index]) { index++; continue; }
    let end = index;
    while (end < ops.length && keep[end]) end++;
    const slice = ops.slice(index, end);
    const before = ops.slice(0, index).filter(([kind]) => kind !== "+").length;
    const after = ops.slice(0, index).filter(([kind]) => kind !== "-").length;
    out.push("@@ -" + (before + 1) + "," + slice.filter(([kind]) => kind !== "+").length +
      " +" + (after + 1) + "," + slice.filter(([kind]) => kind !== "-").length + " @@");
    for (const [kind, line] of slice) out.push(kind + line);
    index = end;
  }
  return out.join("\n");
}

async function request(apiKey, method, endpoint, body) {
  const response = await fetch(apiBase + endpoint, {
    method,
    headers: {
      apikey: apiKey,
      "User-Agent": "OStimVN release workflow",
      ...(body ? { "Content-Type": "application/json" } : {}),
    },
    body: body ? JSON.stringify(body) : undefined,
    redirect: "error",
    signal: AbortSignal.timeout(30000),
  });
  if (!response.ok) {
    const text = await response.text();
    let detail = text.slice(0, 2000);
    try {
      const problem = JSON.parse(text);
      detail = JSON.stringify(problem);
    } catch { /* keep the raw text */ }
    throw new Error("Nexus " + method + " " + endpoint + " returned HTTP " + response.status + ": " + detail);
  }
  if (response.status === 204) return undefined;
  return (await response.json()).data;
}

async function main() {
  const env = process.env;
  const apiKey = env.NEXUS_API_KEY?.trim();
  const domain = env.NEXUS_GAME_DOMAIN?.trim();
  const modNumber = env.NEXUS_MOD_ID?.trim();
  const dryRun = env.NEXUS_DRY_RUN !== "false";
  const missing = [["NEXUS_API_KEY", apiKey], ["NEXUS_GAME_DOMAIN", domain], ["NEXUS_MOD_ID", modNumber]]
    .filter(([, value]) => !value).map(([name]) => name);
  if (missing.length) throw new Error("Missing Nexus configuration: " + missing.join(", "));
  if (!/^[a-z0-9-]+$/.test(domain)) throw new Error("NEXUS_GAME_DOMAIN must be a Nexus game domain");
  if (!/^[1-9]\d*$/.test(modNumber)) throw new Error("NEXUS_MOD_ID must be a positive Nexus ID");

  const tag = env.NEXUS_RELEASE_TAG?.trim() || "v" + readFileSync(existsSync("VERSION") ? "VERSION" : "../VERSION", "utf8").trim();
  if (!/^v\d+\.\d+\.\d+(-[0-9A-Za-z.-]+)?$/.test(tag)) throw new Error("Use a release tag such as v0.12.0");
  const description = fillPlaceholders(readFileSync(descriptionPath, "utf8"), { TAG: tag, VERSION: tag.slice(1) })
    .replace(/\r\n?/g, "\n").trim();
  if (!description) throw new Error(descriptionPath + " is empty");
  const summary = existsSync(summaryPath) ? readFileSync(summaryPath, "utf8").replace(/\s+/g, " ").trim() : "";
  if (summary.length > 350) throw new Error(summaryPath + " is over 350 characters");

  const live = await request(apiKey, "GET", "/games/" + domain + "/mods/" + modNumber);
  if (!/^[1-9]\d*$/.test(live?.id ?? "")) throw new Error("Nexus did not return a v3 mod ID");
  console.log("Resolved Nexus mod", domain + "/" + modNumber, "to v3 ID", live.id, "(" + live.name + ")");

  const backupDir = env.NEXUS_PAGE_BACKUP_DIR || join("out", "nexus-page");
  mkdirSync(backupDir, { recursive: true });
  writeFileSync(join(backupDir, "live-description.bbcode"), live.description ?? "", "utf8");
  writeFileSync(join(backupDir, "live-description.normalized.bbcode"), normalize(live.description) + "\n", "utf8");
  console.log("Saved the live description to", backupDir);

  const diff = unifiedDiff(normalize(live.description), normalize(description), "live", "new");
  console.log(diff ? "\n" + diff + "\n" : "No difference between the live description and " + descriptionPath);
  console.log("Summary:", summary ? "will be set from " + summaryPath : "unchanged");

  if (dryRun) {
    console.log("Dry run: would PATCH", apiBase + "/mods/" + live.id, "with",
      summary ? "description and summary." : "description only.", "Nothing was changed.");
    return;
  }
  if (!diff && !summary) { console.log("Nothing to update."); return; }
  const body = { description, ...(summary ? { summary } : {}) };
  await request(apiKey, "PATCH", "/mods/" + live.id, body);
  console.log("PATCH /mods/" + live.id + " accepted");
  const stored = await request(apiKey, "GET", "/mods/" + live.id);
  const leftover = unifiedDiff(normalize(description), normalize(stored.description), "sent", "stored");
  if (leftover) throw new Error("The stored description differs from the one sent:\n" + leftover);
  console.log("Verified: the stored description matches.");
}

if (require.main === module) {
  main().catch((error) => {
    console.error(error.message);
    process.exitCode = 1;
  });
}

module.exports = { main, normalize, unifiedDiff, fillPlaceholders };
