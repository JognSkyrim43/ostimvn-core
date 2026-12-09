#!/usr/bin/env node
"use strict";

const { execFileSync } = require("node:child_process");
const { createHash, randomUUID } = require("node:crypto");
const { appendFileSync, createReadStream, readFileSync, readdirSync, writeFileSync } = require("node:fs");

const apiBase = "https://api.nexusmods.com/v3";
const files = [
  { key: "player", stem: "OStimVN", category: "main", variable: "NEXUS_PLAYER_FILE_ID" },
  { key: "studio", stem: "OStimVN-Studio", category: "miscellaneous", variable: "NEXUS_STUDIO_FILE_ID" },
  { key: "jenassa", stem: "OStimVN-Jenassa", category: "optional", variable: "NEXUS_JENASSA_FILE_ID",
    description: "A short quest in the Drunken Huntsman, female player. Talk to Jenassa, come back after dark. Needs OStim VN." },
];
const activeCategories = new Set(["main", "update", "optional", "miscellaneous"]);

function releaseVersion(tag) {
  if (tag && !tag.startsWith("v")) throw new Error("Use a release tag such as v0.10.1");
  const version = tag ? tag.slice(1) : readFileSync("VERSION", "utf8").trim();
  if (!/^\d+\.\d+\.\d+(-[0-9A-Za-z.-]+)?$/.test(version) || version.length > 50) {
    throw new Error("Expected a release version such as 0.10.1, up to 50 characters");
  }
  return version;
}

function releaseNotes(version, path) {
  const lines = readFileSync(path, "utf8").split(/\r?\n/);
  const headings = lines.map((line) => line.match(/^## (?:\[v?([^\]]+)\]|v?([^\s]+))(?=\s|$)/));
  const start = headings.findIndex((heading) => (heading?.[1] ?? heading?.[2]) === version);
  const end = lines.findIndex((line, index) => index > start && /^##\s/.test(line));
  const notes = start < 0 ? "" : lines.slice(start + 1, end < 0 ? lines.length : end).join("\n").trim();
  if (!notes || Array.from(notes).length > 65535) {
    throw new Error("CHANGELOG.md needs a nonempty section for " + version + ", up to 65535 characters");
  }
  return notes;
}

// Nexus splits the posted changelog text into one entry per line, so send one plain line per change:
// no Markdown headings, wrapped lines joined, "- " bullets dropped, section labels as a prefix.
function changelogLines(notes) {
  const out = [];
  let label = "";
  let open = false;
  for (const raw of notes.split(/\r?\n/)) {
    const line = raw.trim();
    if (!line || /^#+\s/.test(line)) { open = false; continue; }
    const bullet = line.match(/^[-*]\s+(.*)$/);
    if (bullet) {
      out.push((label ? label + ": " : "") + bullet[1]);
      open = true;
    } else if (open) {
      out[out.length - 1] += " " + line;
    } else if (/^[A-Za-z][^.:]{0,40}$/.test(line)) {
      label = line;
    } else {
      out.push((label ? label + ": " : "") + line);
      open = true;
    }
  }
  return out.join("\n");
}

function archiveName(file, version, filenames) {
  const stem = file.stem + "-" + version;
  const matches = filenames.filter((name) => name === stem + ".7z" || name === stem + ".zip");
  if (matches.length !== 1) throw new Error("Expected one .7z or .zip archive for " + stem);
  return matches[0];
}

async function verifyChecksums(names) {
  const lines = readFileSync("release/SHA256SUMS.txt", "utf8").split(/\r?\n/);
  const entries = lines.map((line) => line.match(/^([0-9a-f]{64}) [ *](.+)$/i));
  for (const name of names) {
    const matches = entries.filter((entry) => entry?.[2] === name);
    if (matches.length !== 1) throw new Error("Expected one SHA256SUMS.txt entry for " + name);
    const hash = createHash("sha256");
    for await (const chunk of createReadStream("release/" + name)) hash.update(chunk);
    if (hash.digest("hex") !== matches[0][1].toLowerCase()) {
      throw new Error("SHA-256 mismatch for " + name);
    }
    console.log("Verified SHA-256 for", name);
  }
}

async function downloadRelease(tag, version, selected) {
  if (!tag) throw new Error("A published GitHub release tag is required");
  const repo = process.env.GITHUB_REPOSITORY;
  if (!repo) throw new Error("GITHUB_REPOSITORY is required to download release assets");
  const gh = (args) => execFileSync("gh", args, { stdio: ["ignore", "pipe", "inherit"] });
  const release = JSON.parse(gh(["release", "view", tag, "--repo", repo, "--json", "isDraft,tagName,assets"]));
  if (release.isDraft || release.tagName !== tag) throw new Error("Expected a published GitHub release for " + tag);
  const filenames = release.assets.map((asset) => asset.name);
  const names = selected.map((file) => archiveName(file, version, filenames));
  gh(["release", "download", tag, "--repo", repo, "--dir", "release",
    ...[...names, "SHA256SUMS.txt"].flatMap((name) => ["--pattern", name])]);
  await verifyChecksums(names);
  const changelog = gh(["api", "-H", "Accept: application/vnd.github.raw+json",
    "repos/" + repo + "/contents/CHANGELOG.md?ref=" + encodeURIComponent("refs/tags/" + tag)]);
  writeFileSync("release/CHANGELOG.md", changelog);
}

async function lookup(get, gamePath, groupsToCheck, version) {
  const { id: modId } = await get(gamePath);
  if (!/^[1-9]\d*$/.test(modId ?? "")) throw new Error("Nexus did not return a v3 mod ID");
  console.log("Resolved Nexus mod", gamePath, "to v3 ID", modId);
  const { mod_files: groups } = await get("/mods/" + modId + "/files");
  for (const file of groupsToCheck) {
    if (!groups.some((group) => group.id === file.id)) {
      throw new Error(file.variable + " does not identify a file group on the configured Nexus mod");
    }
  }

  const changelogs = await get("/mods/" + modId + "/changelogs");
  console.log("Changelogs on Nexus:", changelogs.length
    ? changelogs.map((entry) => entry.version + " (" + entry.entries.length + " lines)").join(", ") : "none");

  const versionsByFile = new Map();
  for (const file of groupsToCheck) {
    const { versions } = await get("/mod-files/" + file.id + "/versions");
    const current = versions.filter((entry) => activeCategories.has(entry.category))
      .sort((a, b) => Date.parse(b.uploaded_at) - Date.parse(a.uploaded_at))[0];
    const exists = versions.some((entry) => entry.version === version);
    console.log(file.stem, "(group " + file.id + ") current:", JSON.stringify(current?.version ?? "none"),
      "| target", version + ":", exists ? "already exists" : "missing");
    versionsByFile.set(file.key, exists);
  }
  return { modId, versionsByFile };
}

function printPlan(archives, version, description, modId) {
  for (const file of archives) {
    const versions = apiBase + "/mod-files/" + file.id + "/versions";
    console.log("\nWould upload", file.path, version, "(" + file.category + ")");
    console.log("  POST", apiBase + "/uploads/multipart");
    console.log("  PUT each presigned part URL, then POST the presigned completion URL");
    console.log("  POST", apiBase + "/uploads/{upload-id}/finalise");
    console.log("  GET", apiBase + "/uploads/{upload-id}", "(wait for available)");
    console.log("  POST", versions, "(archive the previous version)");
    console.log("  Description:", JSON.stringify(file.description || description));
    if (file.key === "player") {
      console.log("  Update the mod version and POST", apiBase + "/mods/" + modId + "/changelogs",
        "(CHANGELOG.md section, one plain line per change)");
    }
  }
  if (!archives.length) console.log("No Nexus uploads planned.");
}

async function main() {
  const tag = process.env.NEXUS_RELEASE_TAG;
  const version = releaseVersion(tag);
  const isSelected = (file) => process.env["NEXUS_UPLOAD_" + file.key.toUpperCase()] !== "false";
  if (process.argv.includes("--download")) return downloadRelease(tag, version, files.filter(isSelected));

  const dryRun = process.argv.includes("--dry-run") || process.env.NEXUS_DRY_RUN === "true";
  const variables = ["NEXUS_GAME_DOMAIN", "NEXUS_MOD_ID", ...files.map((file) => file.variable)];
  const config = Object.fromEntries(variables.map((name) => [name, process.env[name]?.trim()]));
  const apiKey = process.env.NEXUS_API_KEY?.trim();
  const missing = variables.filter((name) => !config[name]);
  if (!apiKey) missing.push("NEXUS_API_KEY");
  if (missing.length) {
    const message = "Missing Nexus configuration: " + missing.join(", ");
    if ((apiKey && dryRun) || (tag && !dryRun)) throw new Error(message);
    console.log("::notice::" + message);
    if (!dryRun) return;
  }

  const domain = config.NEXUS_GAME_DOMAIN || "{game-domain}";
  const modNumber = config.NEXUS_MOD_ID || "{site-mod-id}";
  if (config.NEXUS_GAME_DOMAIN && !/^[a-z0-9-]+$/.test(domain)) {
    throw new Error("NEXUS_GAME_DOMAIN must be a Nexus game domain");
  }
  for (const name of variables.slice(1)) {
    if (config[name] && !/^[1-9]\d*$/.test(config[name])) {
      throw new Error(name + " must be a positive Nexus ID");
    }
  }
  const groups = files.map((file) => ({ ...file, id: config[file.variable] || "{" + file.variable + "}" }));
  if (new Set(groups.map((file) => file.id)).size !== groups.length) {
    throw new Error("Configure a distinct Nexus file group for each archive");
  }
  const gamePath = "/games/" + domain + "/mods/" + modNumber;
  const changelog = releaseNotes(version, tag ? "release/CHANGELOG.md" : "CHANGELOG.md");
  // the file description is plain text: drop Markdown heading marks ("### OStim VN")
  const descriptionChars = Array.from(changelog.replace(/^#+\s*/gm, "").replace(/\s+/g, " "));
  const description = descriptionChars.length > 255
    ? descriptionChars.slice(0, 252).join("").replace(/\s+\S*$/, "") + "..."
    : descriptionChars.join("");
  const filenames = readdirSync("release", { withFileTypes: true })
    .filter((entry) => entry.isFile())
    .map((entry) => entry.name);
  let archives = groups.filter(isSelected)
    .map((file) => ({ ...file, path: "release/" + archiveName(file, version, filenames) }));

  let modId = "{mod-id}";
  if (apiKey) {
    if (dryRun) console.log("Nexus dry run. Checking file groups using read-only requests.");
    const get = async (endpoint) => {
      const response = await fetch(apiBase + endpoint, {
        method: "GET",
        headers: { apikey: apiKey, "User-Agent": "OStimVN release workflow" },
        redirect: "error",
        signal: AbortSignal.timeout(30000),
      });
      if (!response.ok) throw new Error("Nexus GET " + endpoint + " returned HTTP " + response.status);
      return (await response.json()).data;
    };
    const result = await lookup(get, gamePath, groups, version);
    modId = result.modId;
    archives = archives.filter((file) => !result.versionsByFile.get(file.key));
  } else {
    console.log("Nexus dry run without a key. Group membership and versions are unverified.");
  }

  if (dryRun) {
    printPlan(archives, version, description, modId);
    if (archives.some((file) => file.key === "player")) {
      console.log("\nChangelog lines to post under version " + version + ":\n" + changelogLines(changelog));
    }
    return;
  }

  const outputFile = process.env.GITHUB_OUTPUT;
  if (!outputFile) throw new Error("Run Nexus publishing through GitHub Actions or use --dry-run");
  const outputs = ["mod_id=" + modId, "description=" + description, "version=" + version];
  for (const file of archives) {
    outputs.push(file.key + "_archive=" + file.path);
    outputs.push(file.key + "_description=" + (file.description || description));
  }
  const delimiter = randomUUID();
  outputs.push("changelog<<" + delimiter, changelogLines(changelog), delimiter);
  appendFileSync(outputFile, outputs.join("\n") + "\n", "utf8");
}

if (require.main === module) {
  main().catch((error) => {
    console.error(error.message);
    process.exitCode = 1;
  });
}

module.exports = { main, changelogLines };
