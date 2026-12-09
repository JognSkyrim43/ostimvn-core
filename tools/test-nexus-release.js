"use strict";

const assert = require("node:assert/strict");
const { existsSync, mkdirSync, mkdtempSync, rmSync, writeFileSync } = require("node:fs");
const { tmpdir } = require("node:os");
const { join } = require("node:path");
const { test } = require("node:test");
const { main, changelogLines } = require("./nexus-release");
const page = require("./nexus-page");

test("a tagged dry run reads all file groups and only plans selected missing versions", async (t) => {
  const dir = mkdtempSync(join(tmpdir(), "osv-nexus-"));
  const cwd = process.cwd();
  const env = process.env;
  t.after(() => {
    process.chdir(cwd);
    process.env = env;
    rmSync(dir, { recursive: true, force: true });
  });
  process.chdir(dir);
  process.env = {
    NEXUS_RELEASE_TAG: "v0.10.1",
    NEXUS_DRY_RUN: "true",
    NEXUS_UPLOAD_JENASSA: "false",
    NEXUS_GAME_DOMAIN: "skyrimspecialedition",
    NEXUS_MOD_ID: "201738",
    NEXUS_PLAYER_FILE_ID: "11",
    NEXUS_STUDIO_FILE_ID: "12",
    NEXUS_JENASSA_FILE_ID: "13",
    NEXUS_API_KEY: "fixture-key",
    GITHUB_OUTPUT: join(dir, "output"),
  };
  mkdirSync("release");
  writeFileSync("VERSION", "0.11.0\n");
  writeFileSync("CHANGELOG.md", "## 0.10.1\nWorking tree notes.\n");
  writeFileSync("release/CHANGELOG.md", "## 0.11.0\nOther notes.\n\n## 0.10.1\nTagged notes.\n");
  writeFileSync("release/OStimVN-0.10.1.7z", "");
  writeFileSync("release/OStimVN-Studio-0.10.1.zip", "");

  const current = { version: "0.10.0", category: "main", uploaded_at: "2025-01-01T00:00:00Z" };
  const archived = { version: "0.10.1", category: "archived", uploaded_at: "2025-01-02T00:00:00Z" };
  const responses = new Map([
    ["/games/skyrimspecialedition/mods/201738", { id: "99" }],
    ["/mods/99/files", { mod_files: [{ id: "11" }, { id: "12" }, { id: "13" }] }],
    ["/mods/99/changelogs", [{ version: "0.10.0", entries: ["a", "b"] }]],
    ["/mod-files/11/versions", { versions: [archived, current] }],
    ["/mod-files/12/versions", { versions: [current] }],
    ["/mod-files/13/versions", { versions: [] }],
  ]);
  const calls = [];
  t.mock.method(globalThis, "fetch", async (url, options) => {
    assert.equal(new URL(url).origin, "https://api.nexusmods.com");
    assert.equal(options.method, "GET");
    assert.equal(options.headers.apikey, "fixture-key");
    const path = new URL(url).pathname.slice("/v3".length);
    assert.ok(responses.has(path), path);
    calls.push(path);
    return Response.json({ data: responses.get(path) });
  });
  const logger = t.mock.method(console, "log", () => {});

  await main();

  assert.deepEqual(calls, Array.from(responses.keys()));
  const log = logger.mock.calls.map(({ arguments: args }) => args.join(" ")).join("\n");
  assert.match(log, /OStimVN \(group 11\) current: "0\.10\.0".*0\.10\.1: already exists/);
  assert.match(log, /OStimVN-Jenassa \(group 13\) current: "none".*0\.10\.1: missing/);
  assert.match(log, /Would upload release\/OStimVN-Studio-0\.10\.1\.zip/);
  assert.match(log, /POST https:\/\/api\.nexusmods\.com\/v3\/mod-files\/12\/versions/);
  assert.match(log, /Changelogs on Nexus: 0\.10\.0 \(2 lines\)/);
  assert.match(log, /Tagged notes/);
  assert.doesNotMatch(log, /Would upload release\/OStimVN-(0|Jenassa)|POST [^\n]*changelogs|fixture-key|Working tree notes/);
  assert.equal(existsSync(process.env.GITHUB_OUTPUT), false);

  process.env.NEXUS_JENASSA_FILE_ID = "14";
  calls.length = 0;
  await assert.rejects(main, /NEXUS_JENASSA_FILE_ID does not identify a file group/);
  assert.deepEqual(calls, ["/games/skyrimspecialedition/mods/201738", "/mods/99/files"]);
});

test("changelog text becomes one plain line per change", () => {
  const notes = "### OStim VN\n\nAdded\n- First change that wraps\n  over two lines.\n- Second.\n\nFixed\n- Third.\n\n### Studio\n\nChanged\n- Fourth.";
  assert.equal(changelogLines(notes), [
    "Added: First change that wraps over two lines.",
    "Added: Second.",
    "Fixed: Third.",
    "Changed: Fourth.",
  ].join("\n"));
});

function pageFixture(t, live) {
  const dir = mkdtempSync(join(tmpdir(), "osv-page-"));
  const cwd = process.cwd();
  const env = process.env;
  t.after(() => {
    process.chdir(cwd);
    process.env = env;
    rmSync(dir, { recursive: true, force: true });
  });
  process.chdir(dir);
  process.env = {
    NEXUS_API_KEY: "fixture-key",
    NEXUS_GAME_DOMAIN: "skyrimspecialedition",
    NEXUS_MOD_ID: "201738",
    NEXUS_RELEASE_TAG: "v0.12.0",
    NEXUS_DRY_RUN: "true",
  };
  mkdirSync("docs/release", { recursive: true });
  writeFileSync("docs/release/nexus-description.bbcode",
    "[b]Title[/b]\n\nSource: [url=https://example.test/tree/{{TAG}}]GitHub[/url]\n");
  const state = { description: live, calls: [] };
  t.mock.method(globalThis, "fetch", async (url, options) => {
    const path = new URL(url).pathname.slice("/v3".length);
    state.calls.push(options.method + " " + path);
    assert.equal(options.headers.apikey, "fixture-key");
    if (options.method === "GET") {
      return Response.json({ data: { id: "99", name: "Mod", description: state.description } });
    }
    state.patch = JSON.parse(options.body);
    if (state.fail) {
      return new Response(JSON.stringify({ title: "Unprocessable", detail: "bad bbcode" }),
        { status: 422, headers: { "Content-Type": "application/problem+json" } });
    }
    state.description = state.patch.description.replace(/\n/g, "\n<br />");
    return new Response(null, { status: 204 });
  });
  const logger = t.mock.method(console, "log", () => {});
  state.log = () => logger.mock.calls.map(({ arguments: args }) => args.join(" ")).join("\n");
  return state;
}

test("page dry run prints the diff, backs up the live text and never writes", async (t) => {
  const state = pageFixture(t, "[b]Old[/b]\n<br />\n<br />Source: [url=https://example.test/tree/v0.9.0]GitHub[/url]\n<br />");
  await page.main();
  assert.deepEqual(state.calls, ["GET /games/skyrimspecialedition/mods/201738"]);
  assert.match(state.log(), /-\[b\]Old\[\/b\]/);
  assert.match(state.log(), /\+\[b\]Title\[\/b\]/);
  assert.match(state.log(), /\+Source: \[url=https:\/\/example\.test\/tree\/v0\.12\.0\]/);
  assert.match(state.log(), /Summary: unchanged/);
  assert.equal(existsSync("out/nexus-page/live-description.bbcode"), true);
});

test("page update sends only the description and verifies the stored text", async (t) => {
  const state = pageFixture(t, "old");
  process.env.NEXUS_DRY_RUN = "false";
  await page.main();
  assert.deepEqual(state.calls, ["GET /games/skyrimspecialedition/mods/201738", "PATCH /mods/99", "GET /mods/99"]);
  assert.deepEqual(Object.keys(state.patch), ["description"]);
  assert.match(state.patch.description, /tree\/v0\.12\.0/);
  assert.match(state.log(), /Verified: the stored description matches/);
});

test("page update reports the problem body of a 4xx", async (t) => {
  const state = pageFixture(t, "old");
  state.fail = true;
  process.env.NEXUS_DRY_RUN = "false";
  await assert.rejects(page.main, /PATCH \/mods\/99 returned HTTP 422: .*bad bbcode/);
});

test("page refuses an unknown placeholder", async (t) => {
  pageFixture(t, "old");
  writeFileSync("docs/release/nexus-description.bbcode", "{{NOPE}}");
  await assert.rejects(page.main, /Unknown placeholder \{\{NOPE\}\}/);
});
