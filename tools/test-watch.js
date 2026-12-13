// Watch stories (docs/api.md section 12): static checks that the page, the
// DLL and the Papyrus API are wired for them. No game needed. (The Studio's checker rules for them: ostimvn-studio's tools/test-watch-checker.js.)
// usage: node tools/test-watch.js   (exit code 1 on a failure)
// F09: each check that greps C++ source carries a "C++ regex ->" line naming what would replace it: a case of the
// offline core harness (dll/tests/CoreCli.cpp, osv-core-cli) or an in-game check where the code is not separable.
// The harness has load, gate and spec (Phase 3, trimmed); the regexes those cover are gone. The ones marked seat,
// startflow, cosave or settings have no harness case (the trim left those out) and stay.
"use strict";
const fs = require("fs"), path = require("path");
const root = path.join(__dirname, "..");
const read = (f) => fs.readFileSync(path.join(root, f), "utf8").replace(/\r\n/g, "\n");

let failed = 0, passed = 0;
function ok(name, cond) { if (cond) { passed++; return; } failed++; console.log(`FAIL ${name}`); }

// the wiring
const psc = read("dll/papyrus/OStimVN.psc");
ok("Papyrus: StartWatch and StartWatchNearby exist", /Function StartWatch\(/.test(psc) && /Function StartWatchNearby\(/.test(psc));
ok("Papyrus: includePlayer = false only for watch stories", /if !includePlayer && !IsWatchScript\(scriptId\)/.test(psc));
ok("Papyrus: a watch thread gets a long duration and is handed to the DLL", /SetDuration\(b, WatchMinutes\(version\) \* 60\.0\)/.test(psc) && /BindWatch\(threadId, runId\)/.test(psc));
ok("Papyrus: watch marker uses thread-local string metadata, outside the migrated CSV tags",
  /OThread\.SetMetaString\(threadId, "osv:watch", "true"\)/.test(psc) && !/meta \+= ",osv:watch"/.test(psc));
ok("Papyrus: the watch cast excludes the player", /OrderActors\(version, actors, !watch\)/.test(psc));
// OSV::Scene: its five files, then its internal header (the API is Scene.h)
const scene = ["Scene.cpp", "SceneActors.cpp", "SceneNavigate.cpp", "SceneStart.cpp", "SceneWatch.cpp", "SceneInternal.h"]
  .map((f) => read(`dll/src/${f}`)).join("\n");
// C++ regex -> in game: watch smoke (OStim mod events, not separable)
ok("DLL: watch threads are followed by mod events", /ostim_thread_scenechanged/.test(scene) && /ostim_thread_end/.test(scene));
// C++ regex -> in game: watch smoke (Camera, not separable)
ok("DLL: the watch camera starts and ends with the watch", /Camera::WatchBegin\(a_id\)/.test(scene) && /Camera::WatchEnd\(a_why,/.test(scene) && /Camera::WatchEnd\("load"\)/.test(scene));
// C++ regex -> in game: watch join (Camera, not separable)
ok("DLL: a join hands the camera over", /Camera::WatchEnd\("join", Camera::WatchExit::Join\)/.test(scene) && /Camera::AfterJoin\(partner\)/.test(scene));
const camera = read("dll/src/Camera.cpp");
const watchEnd = camera.slice(camera.indexOf("void WatchEnd("), camera.indexOf("void AfterJoin("));
// C++ regex -> harness: startflow watch-abandoned-by-player-scene; in game: camera kept
ok("DLL: a player scene abandons the watch before metadata lookup and keeps its camera",
  /if \(g_watch && !seat\) AbandonWatch[^;]+;\s*const auto seq = \+\+g_startSeq/.test(scene) &&
  /if \(seat && g_watch\) AbandonWatch/.test(scene) &&
  /playerScene \? Camera::WatchExit::PlayerScene : Camera::WatchExit::Restore/.test(scene) &&
  /if \(a_exit == WatchExit::PlayerScene\) \{[\s\S]*?g_watchChanges = \{\};[\s\S]*?return;\s*\}\s*RestoreWatchView\(\)/.test(watchEnd));
const handedOffSettings = watchEnd.slice(watchEnd.indexOf("if (a_exit == WatchExit::PlayerScene)"), watchEnd.indexOf("RestoreWatchView();"));
// C++ regex -> in game: watch then player scene: FOV and free-camera speed (Camera)
ok("DLL: watch handoff retains the pre-watch FOV and free-camera speed without applying them",
  /g_handedOffSettings.fovBefore = g_watchChanges.settings.fovBefore/.test(handedOffSettings) &&
  /g_handedOffSettings.freeSpeedBefore = g_watchChanges.settings.freeSpeedBefore/.test(handedOffSettings) &&
  !/RestoreSettings\(/.test(handedOffSettings));
// C++ regex -> in game: watch then a non-VN player scene ends: camera settings restored
ok("DLL: an unowned player thread can restore the saved camera settings after its end",
  /case TA::ThreadEvent::ThreadEnded:[\s\S]*?Camera::RestoreAfterPlayerScene\(\[a_id, climaxThread\]\(\) \{\s*return Climax::CurrentThread\(climaxThread\) && !g_thread->IsThreadValid\(a_id\);[\s\S]*?OnEnd/.test(scene) &&
  /void RestoreHandedOffSettings\(\)\s*\{\s*const auto settings = std::exchange\(g_handedOffSettings, \{\}\);[\s\S]*?RestoreSettings\(settings\)/.test(camera));
// C++ regex -> in game: player thread replaced mid-watch (Camera)
ok("DLL: a player-thread replacement leaves pre-watch settings pending",
  /void RestoreAfterPlayerScene\([\s\S]*?After\(migrationGraceMs,[\s\S]*?if \(isStillIdle\(\)\) RestoreHandedOffSettings\(\)/.test(camera));
const capture = scene.slice(scene.indexOf("CaptureWatchPoses(RE::FormID"), scene.indexOf("void ReportFailedStart("));
// C++ regex -> harness: startflow watch-poses-live-cast + cosave roundtrip (kWatchPoses)
ok("DLL: a builder watch captures local poses regardless of earlier picks and keeps only the live cast",
  /cell->ForEachReference/.test(capture) && /Is3DLoaded\(\)/.test(capture) && !/g_request|Scripts::LastPick/.test(capture) &&
  /erase_if\(g_watchPoses,[\s\S]*?none_of\(actors,[\s\S]*?actor->GetFormID\(\) == pose.actor/.test(scene));
// C++ regex -> harness: startflow watch-overlay-off
ok("DLL: a watch with a disabled or unavailable overlay reports a failed run before binding the quest",
  /if \(watch && !g_script.empty\(\) && \(!GetSettings\(\)\.enabled \|\| !View::Ready\(\)\)\) \{[\s\S]*?ReportFailedStart\(g_script, g_scriptRun, questRun\);\s*SelectStory\(\{\}\);\s*\}\s*if \(!g_script.empty\(\) && !questRun.empty\(\) && Quests::BindRun/.test(scene) &&
  /a_questRun.empty\(\)\) Scripts::SendRunEnd\(a_script, a_run, -1.0f\)/.test(scene));
// C++ regex -> harness: seat join-versions
ok("DLL: every attempted join version is arranged and sorted before it can migrate",
  /ArrangeJoin\(a_check->story, cast, a_check->watchRoles, a_check->tried\)/.test(scene) &&
  /tried\.insert\(arrangement\.id\)/.test(scene) &&
  /transform\(arrangement\.actors, std::back_inserter\(ids\)/.test(scene) &&
  /MakeFunctionArguments\(std::move\(arrangement\.actors\)/.test(scene) &&
  /if \(!pick\.why\.empty\(\)\) \{\s*check->refusal = pick\.why;\s*TryJoinVersion\(check\);/.test(scene) &&
  /MigrateWatch\(check->beat, ids, pick\)/.test(scene));
const scripts = read("dll/src/Seating.cpp");
// C++ regex -> harness: seat join-version-roles
ok("DLL: the same version and role bindings are checked before and after migration",
  /CheckJoinVersion\(id, sorted, &roles\)/.test(scene) && /req\.script = a_pick\.id/.test(scene) &&
  /CheckJoinVersion\(g_script, actors, roles\)/.test(scene) &&
  /ChooseFor\(a_version, a_actors, CastUse::Joined, a_roles, nullptr, true\)/.test(scripts) &&
  /!a_exactVersion && !sc->contains\("versionOf"\)/.test(scripts));
// C++ regex -> in game: watch smoke: no climax, auto mode off (Climax hook)
ok("DLL: a watch thread stalls the climax and turns auto mode off", /SetAutoMode\(kPlugin, a_id, false\)/.test(scene) && /"stall"/.test(scene));
// C++ regex -> in game: watch smoke: climax guard (Climax hook)
ok("DLL: the watch enables and clears the thread-specific climax guard", /Climax::SetWatchThread\(a_id\)/.test(scene) &&
  /void ClearWatch\(\)\s*\{\s*Climax::SetWatchThread\(0\)/.test(scene));
// C++ regex -> harness: startflow watch-cell-exit
ok("DLL: a cell exit is handled before a disappeared thread in the watch poll",
  /void WatchTick\(\)\s*\{\s*if \(WatchCellChanged\(\)\) return WatchLostSight/.test(scene));
// C++ regex -> in game: watch leave (Climax hook)
ok("DLL: leaving releases the climax and turns auto mode back on", /"permit"/.test(scene) && /SetAutoMode\(kPlugin, id, true\)/.test(scene));
const disp = read("dll/src/Dispatcher.cpp");
// C++ regex -> harness: startflow watch-ops (the dispatcher's op handling moves to core); in game: watch join / leave
ok("Dispatcher: leave, join and endbeat", /op == "leave"/.test(disp) && /op == "join"/.test(disp) && /kind == "endbeat"/.test(disp));
const joinDispatch = disp.slice(disp.indexOf('op == "join"'), disp.indexOf('op == "cursor"'));
// C++ regex -> harness: startflow watch-join-refused (reply carries the error)
ok("Dispatcher captures whether a join succeeded before transferring the error text",
  /const bool (\w+) = a_err\.empty\(\);\s*View::Reply\(id, \1, \1 \? json::object\(\) : json\(std::move\(a_err\)\)\)/.test(joinDispatch));
const dir = read("overlay/js/director.js");
ok("Director: leave / join / endbeat", /"leave"/.test(dir) && /"join"/.test(dir) && /endbeat/.test(dir));
const set = read("dll/src/Settings.cpp");
// C++ regex -> harness: settings defaults (a new command, not in section 6)
ok("Settings: WatchCamera and WatchDistance are read", /watchcamera/i.test(set) && /watchdistance/i.test(set));
// C++ regex -> harness: settings defaults (a new command): MCM 4 = use the INI
ok("Settings: a shipped MCM camera default defers to the INI and the live MCM supports switching back",
  /i == 1 && Lower\(k\) == "iwatchcamera"\) continue/.test(set) && /kWatchUseIni\) return set\(s.watchCamera, g_iniWatchCamera\)/.test(set) &&
  /iWatchCamera = 4/.test(read("data/MCM/Config/OStimVN/settings.ini")));
ok("MCM: the watch camera menu", /iWatchCamera/.test(read("data/MCM/Config/OStimVN/config.json")) && /iWatchCamera/.test(read("data/MCM/Config/OStimVN/settings.ini")));
const API = require("../spec/api-version.json").api;
// spec/ against the DLL's own constants (kApiVersion, the places, the inherited fields): the harness's ctest core-spec
// (dll/tests/CoreCli.cpp, osv-core-cli spec) compares them; what versions inherit (watch, public...): its core-load golden file
ok("spec/ has API 3 or later (watch packs need it)", API >= 3);

// the player docs name OCreatures (the creature stories' optional animations) with its link
for (const f of ["README.md", "docs/player-guide.md"]) ok(`${f} lists OCreatures as optional, with its link`,
  read(f).includes("OCreatures") && read(f).includes("https://www.loverslab.com/files/file/49059-ocreatures/"));

console.log(`${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
