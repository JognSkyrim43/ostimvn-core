// Static checks on how OStim VN starts its threads (dll/papyrus/OStimVN.psc, dll/src/*.cpp): every start gives OStim a
// starting scene (else OStim asks "add actors?" and may bring a third actor into a two-person story), turns furniture on
// or off (no "use bed?"), and no start touches another mod's settings (no GlobalVariable writes, no OStimNet claim).
// usage: node tools/test-starts.js   (exit code 1 on a failure)
// F09: each check that greps C++ source carries a "C++ regex ->" line naming what would replace it: a case of the
// offline core harness (dll/tests/CoreCli.cpp, osv-core-cli) or an in-game check where the code is not separable.
// The harness has load, gate and spec (Phase 3, trimmed); the regexes those cover are gone. The ones marked seat,
// startflow, cosave or settings have no harness case (the trim left those out) and stay; so do the three marked gate,
// which check quest and replay wiring around the gates (Quests, Scene), not the `requires` judgement the harness runs.
"use strict";
const fs = require("fs"), path = require("path");
const { execFileSync } = require("child_process");
const root = path.join(__dirname, "..");
const read = (f) => fs.readFileSync(path.join(root, f), "utf8").replace(/\r\n/g, "\n");

let failed = 0, passed = 0;
function ok(name, cond) {
  if (cond) { passed++; return; }
  failed++;
  console.log(`FAIL ${name}`);
}

// the body of one Papyrus function, comments dropped
function papyrusFn(src, name) {
  const m = src.match(new RegExp(`^[^\\n;]*Function ${name}\\([^\\n]*\\n([\\s\\S]*?)^EndFunction`, "mi"));
  return m ? m[1].split("\n").map((l) => l.replace(/;.*$/, "")).join("\n") : null;
}

const psc = read("dll/papyrus/OStimVN.psc");
const code = psc.split("\n").map((l) => l.replace(/;.*$/, "")).join("\n");
const startScript = papyrusFn(psc, "StartAtDestination");
ok("StartScript delegates with its public signature intact", /return StartQuestScript\(scriptId, actors, ""\)/.test(papyrusFn(psc, "StartScript") || ""));
if (startScript) {
  ok("StartScript sets a starting animation", /OThreadBuilder\.SetStartingAnimation\(b, startScene\)/.test(startScript));
  ok("StartScript falls back to OStim's own pick when the story names no start scene",
    /if startScene == "" \|\| !StartSceneFitsFurniture\(startScene, actualType\)\s+startScene = FallbackStartScene\(ordered, furnitureRef\)/.test(startScript));
  ok("StartScript sets furniture or turns it off", /SetFurniture\(/.test(startScript) && /NoFurniture\(/.test(startScript));
  ok("StartScript starts through Start and returns its thread ID",
    /return StartManaged\(b, version, "", questRun\)/.test(startScript));
  const noOpening = startScript.match(/if startScene == "" \|\| \(useType != "" && furnitureRequired && !furnitureRef\)([\s\S]*?)return -1\s+endif/);
  ok("StartScript cancels before starting if the ordered cast has no opening or its required furniture was lost",
    !!noOpening && /OThreadBuilder\.Cancel\(b\)/.test(noOpening[1]) &&
    noOpening.index < startScript.indexOf("OThreadBuilder.SetStartingAnimation") &&
    noOpening.index < startScript.indexOf("return StartManaged(b, version"));
  ok("StartScript names unavailable animations when the opening lookup is empty",
    !!noOpening && /string missing = MissingAnimations\(version\)/.test(noOpening[1]) &&
    /Debug\.Notification\("No starting animation\. Check " \+ missing/.test(noOpening[1]));
}
const fallback = papyrusFn(psc, "FallbackStartScene");
ok("FallbackStartScene asks OStim's library for an intro, then an idle scene",
  !!fallback && /"intro"/.test(fallback) && /"idle"/.test(fallback) && /OLibrary\.GetRandomFurnitureSceneWithSceneTag/.test(fallback));
for (const fn of ["StartScriptWith", "StartScriptNearby"]) {
  const body = papyrusFn(psc, fn);
  ok(`${fn} goes through StartScript`, !!body && /return StartScript\(/.test(body) && !/OThreadBuilder\.Start\(/.test(body));
}
const managed = papyrusFn(psc, "StartManaged") || "";
ok("only StartManaged calls OThreadBuilder.Start", (code.match(/OThreadBuilder\.Start\(/g) || []).length === 1 &&
  /OThreadBuilder\.Start\(/.test(managed) && /return StartManaged\(builderID, scriptId, extraMetadata, ""\)/.test(papyrusFn(psc, "Start") || ""));
ok("StartManaged tags every thread ostimnet:ignore and uses the registered request ID for metadata and cancellation",
  /meta \+= ",ostimnet:ignore"/.test(managed) && /string runId = SetPendingScript\(scriptId, questRun\)/.test(managed) &&
  /SetMetadataCSV\(builderID, meta \+ ",osv:run=" \+ runId\)/.test(managed) && /ClearPendingScript\(runId\)/.test(managed));
const test = read("dll/src/Test.cpp");
// C++ regex -> harness: startflow osvtest-pending-run
ok("OSVTest registers a pending run and tags its own builder with that ID",
  /Scene::SetPendingScript\(name, \{\}\)/.test(test) && /"[^"\n]*osv:test,ostimnet:ignore,osv:run=" \+ run/.test(test));
ok("OStimVN.psc changes no GlobalVariable", !/\.(SetValue|SetValueInt|Mod)\(/i.test(code) && !/GlobalVariable/i.test(code));
ok("OStimVN.psc does not claim threads for OStimNet", !/OStimNet\./.test(code));

// C++: the quest/menu/spell starts call StartScript; the dev test sets a starting animation and checks it is fulfilled
// a module split into files: its .cpp files in this order, then its internal header (the API is <module>.h)
const sources = (files, header) => [...files.map((f) => `dll/src/${f}.cpp`), `dll/src/${header}`];
const quests = sources(["QuestLoad", "QuestStarts", "QuestState"], "QuestsInternal.h").map(read).join("\n");
const freeForEvent = quests.match(/bool FreeForEvent\(\)\s*\{([\s\S]*?)\n\s*\}/)?.[1] || "";
const playerThread = read("dll/src/Scene.cpp").match(/bool PlayerThreadRunning\(\)[^\n]*/)?.[0] || "";
// C++ regex -> harness: gate busy-player-thread (overlay inactive, player thread valid)
ok("quest events check OStim's player thread even when its overlay is inactive",
  /Scene::PlayerThreadRunning\(\)/.test(freeForEvent) && /IsThreadValid\(g_thread->GetPlayerThreadID\(\)\)/.test(playerThread));
// C++ regex -> harness: startflow quest-start (the start goes out as StartAtDestination with the quest token, or as the
// story's destination controller's TravelAndStart, found by its attached script and not by a Papyrus cast)
ok("OSV::Quests starts stories through the shared OStimVN builder or the destination controller with its quest token",
  /CallStatic\("OStimVN", "StartAtDestination"/.test(quests) && /CallObject\(controller, "TravelAndStart"/.test(quests) &&
  /ExtendsScript\(chain, "OStimVN_Destination"\)/.test(quests));
// C++ regex -> harness: startflow quest-start (no builder calls in the recorded output)
ok("OSV::Quests builds no thread of its own", !/OThreadBuilder|"Create"|createThreadBuilder/.test(quests));
// OSV::Scene (Scene.cpp and its split files), the thread's start and end, comes first
const scene = sources(["Scene", "SceneActors", "SceneNavigate", "SceneStart", "SceneWatch"], "SceneInternal.h").map(read).join("\n");
// C++ regex -> harness: startflow replace-run
ok("direct starts allocate a fresh ID and end the replaced run by its own ID",
  /req.run = a_questRun.empty\(\) \? Scripts::NewRunId\(\) : a_questRun/.test(scene) &&
  /old = std::exchange\(g_request, std::move\(req\)\);[\s\S]*?SendRunEnd\(old.script, old.run, -1.0f,[^\n]*\);/.test(scene));
// C++ regex -> harness: startflow stale-builder-failure
ok("a stale builder failure cannot clear a newer request for the same script",
  /if \(a_run.empty\(\) \|\| a_run != g_request.run\) return/.test(scene));
const startThread = scene.slice(scene.indexOf("void OnStart("), scene.indexOf("void Decide(", scene.indexOf("void OnStart(")));
const decide = scene.slice(scene.indexOf("void Decide(", scene.indexOf("void OnStart(")), scene.indexOf("void FinishStory("));
const endThread = scene.slice(scene.indexOf("void OnEnd("), scene.indexOf("class WatchSink"));
// C++ regex -> harness: startflow stale-metadata
ok("failed metadata from an older builder cannot claim the replacement pending run",
  !/g_request/.test(startThread) &&
  /if \(a_metaOk\) \{[\s\S]*?request = key.substr\(std::strlen\(kMetaRun\)\);\s*\}\s*\}[\s\S]*?if \(!request.empty\(\)\) \{\s*std::scoped_lock l\(g_requestLock\);\s*apiStart = request == g_request.run && g_request.generation == LoadGeneration\(\);/.test(decide) &&
  /g_owned = apiStart;/.test(decide));
// C++ regex -> harness: startflow unrelated-thread-empty-metadata
ok("empty metadata from an unrelated thread cannot cancel a request registered during lookup",
  /if \(apiStart\) req = std::exchange\(g_request, \{\}\);/.test(decide) &&
  (decide.match(/std::exchange\(g_request/g) || []).length === 1 && !/ClearPendingScript\(/.test(decide) &&
  !/(?:SendRunEnd|FailRun)\([^;]*g_request/.test(decide));
// C++ regex -> harness: startflow stale-thread-end
ok("a stale thread ending before its metadata arrives cannot retire a pending quest",
  /g_startSeq != seq/.test(startThread) && /\+\+g_startSeq/.test(endThread) &&
  /g_threadId.load\(\) != a_id/.test(endThread) &&
  !/(?:g_pending|FailRun|ClearPendingScript|g_startQuestRun)/.test(endThread));
const scriptsFiles = sources(["PackLoader", "Inheritance", "Gates", "Seating", "CoSave", "ModEvents"], "ScriptsInternal.h");
// with the parts of OSV::Scripts that run without the game (pack loading, requires), so a check that a name is absent sees them
const scripts = [...scriptsFiles, "dll/src/PackLoad.cpp", "dll/src/PackLoad.h", "dll/src/Requires.cpp", "dll/src/Requires.h"].map(read).join("\n");
// C++ regex -> harness: seat prop-fallbacks-ignored (same seating with and without scene-assets.json)
ok("prop flags reach only the overlay copy, outside new-thread placement and seating",
  !/scenePropMissing|MissingPropPlugin|scene-assets\.json|AnnotatePropFallbacks/.test(scripts) &&
  /data = Scripts::All\(\);\s*Scene::AnnotatePropFallbacks\(data\);/.test(read("dll/src/Dispatcher.cpp")));
const compareAt = process.argv.indexOf("--compare-start-base");
if (compareAt >= 0) {
  const base = process.argv[compareAt + 1];
  if (!base) throw new Error("--compare-start-base needs a Git ref");
  for (const file of [...scriptsFiles, "dll/src/Papyrus.cpp", "dll/papyrus/OStimVN.psc", "dll/papyrus/OStimVN.pex"]) {
    const baseline = execFileSync("git", ["show", base + ":" + file], { cwd: root });
    // C++ byte compare (not a regex) -> harness: the same startflow and load outputs at both refs
    ok(file + " matches the ordinary start path at " + base, fs.readFileSync(path.join(root, file)).equals(baseline));
  }
}
// C++ regex -> harness: startflow load-drops-runs
ok("load drops notify only listeners of the run-aware event",
  /if \(a_legacy\) SendEvent\("OSV_ScriptEnd"/.test(scripts) &&
  /SendRunEnd\(script, run, -2.0f, false\)/.test(scripts));
// C++ regex -> harness: startflow refused-quest-version
ok("a refused quest scene reports its metadata version, preserving the run token",
  /ReportFailedStart\(g_script, g_scriptRun, questRun\)/.test(scene) &&
  /Quests::FailRun\(a_questRun, a_script\)/.test(scene) && /CanStartRun\(a_questRun, script\)/.test(scene));
const selected = startScript?.indexOf("FurnishedVersion(scriptId, actors)") ?? -1;
const remembered = startScript?.indexOf("RememberQuestVersion(questRun, version)") ?? -1;
// C++ regex -> harness: startflow quest-version-before-cast (the Papyrus.cpp part; the .psc order stays here)
ok("a quest records a selected version before cast, builder or opening preparation can fail",
  selected >= 0 && selected < remembered && remembered < startScript.indexOf("OrderActors(") &&
  remembered < startScript.indexOf("OThreadBuilder.Create(") && remembered < startScript.indexOf("StartSceneOf(") &&
  /SelectRunScript\(a_run\.c_str\(\), Scripts::CanonicalId\(a_version\.c_str\(\)\)\)/.test(read("dll/src/Papyrus.cpp")));
const checks = quests.slice(quests.indexOf("void TryNextStory("), quests.indexOf("if (t.versions.empty())"));
// C++ regex -> harness: startflow queued-start-old-generation
ok("queued dialogue and effect starts carry their original save generation",
  /Guard\(\*generation, \[start, h, generation = \*generation\]/.test(quests) &&
  /Guard\(\*generation, \[start, h, player, generation = \*generation\]/.test(quests));
const topic = quests.slice(quests.indexOf("ProcessEvent(const RE::TESTopicInfoEvent*"), quests.indexOf("ProcessEvent(const RE::TESMagicEffectApplyEvent*"));
// C++ regex -> harness: startflow topic-flags-at-begin
ok("storyless dialogue applies flags and refreshes gates at INFO begin in the captured save",
  /flagsAtTopicBegin = def\.stories\.empty\(\)/.test(topic) &&
  /kTopicBegin && flagsAtTopicBegin[\s\S]*Guard\(\*generation,[\s\S]*ApplySets\(sets, false\)\.empty\(\)\) RefreshGates\(\)/.test(topic) &&
  /threadID == GetCurrentThreadId\(\)\) apply\(\);\s*else .*AddTask\(std::move\(apply\)\)/.test(topic));
// C++ regex -> harness: startflow topic-end-no-double-flags
ok("INFO end queues the remaining effects without applying relative flags twice",
  /kTopicEnd[\s\S]*if \(flagsAtTopicBegin\) start\.onEnd\.erase\("flags"\)[\s\S]*AddTask\(g_events\.Guard\(\*generation,[\s\S]*OnStart\(start, h\.get\(\)\.get\(\), generation\)/.test(topic));
// C++ regex -> harness: startflow preflight-old-generation
ok("preflight validates that generation before opening a menu or allocating a run",
  /g_events\.Accept\(t\.generation\)[\s\S]*ShowMenu\([^;]*t\.generation[\s\S]*PlayOption\([^;]*t\.generation/.test(checks) &&
  /g_events\.Accept\(g_menu->generation\)/.test(quests) && /PlayOption\([^;]*m\.generation, launch/.test(quests));
const meetingCast = quests.slice(quests.indexOf(" MeetingActors(const Meeting&"), quests.indexOf("void BeginFollowing("));
const locationChoice = quests.slice(quests.indexOf("void ShowWhere()"), quests.indexOf("void PlayOrOfferFollow("));
const placeChoice = quests.slice(quests.indexOf("void TryPlace()"), quests.indexOf("void CheckFollowing()"));
// C++ regex -> harness: gate meeting-recheck-cast
ok("Here, Follow me and Start the scene here use normal quest cast resolution to recheck the remembered actors",
  /CastWith\(a_meeting\.story, speaker\.get\(\)\)/.test(meetingCast) &&
  /find\(available, actor\.get\(\)\)/.test(meetingCast) &&
  /const auto actors = MeetingActors\(meeting\)/.test(locationChoice) &&
  /BeginFollowing\(meeting, \*actors\)/.test(locationChoice) &&
  (placeChoice.match(/MeetingActors\(meeting\)/g) || []).length === 2);
const followMenu = quests.slice(quests.indexOf("bool NpcActivate::Thunk("), quests.indexOf("void CheckFollowing()"));
// C++ regex -> in game: follow menu opens only for the VN speaker (activation hook, not separable)
ok("only player activation of the active VN speaker can open the follow menu outside combat and dialogue scenes",
  /a_activator == player/.test(followMenu) && /g_escort->meeting.speaker == actor->GetHandle\(\)/.test(followMenu) &&
  /Running\(FollowForm<RE::TESQuest>\(kFollowQuest\)\)/.test(followMenu) && /!actor->IsInCombat\(\)/.test(followMenu) &&
  /!InDialogueScene\(player\) && !InDialogueScene\(actor\)/.test(followMenu) && /!MeetingBusy\(\)/.test(followMenu) &&
  /kForceGreetingPlayer/.test(quests) && /return original\(a_npc, a_target, a_activator, a_activation, a_object, a_count\)/.test(followMenu));
// C++ regex -> in game: follow menu Talk / Place here (hook + message box, not separable)
ok("native and fallback follow actions use the same location checks and Talk resumes the original activation",
  /FollowAction\(reply.token, reply.action\)/.test(placeChoice) &&
  /FollowAction\(token, Follow::Topic\(i\)\)/.test(topic) &&
  /placeRequested = true;\s*TryPlace\(\)/.test(placeChoice) &&
  /IsMenuOpen\(RE::MessageBoxMenu::MENU_NAME\)[\s\S]*NpcActivate::original\(npc, actor.get\(\), player/.test(placeChoice) &&
  /RefusePlace\(meeting, reason, picked\);\s*return;\s*\}\s*Play\(/.test(placeChoice));
const bindQuestRun = quests.slice(quests.indexOf("bool BindRun("), quests.indexOf("bool SelectRunScript("));
const releaseEscort = quests.slice(quests.indexOf("void ReleaseStoryEscort("), quests.indexOf("bool BindRun("));
// C++ regex -> harness: startflow escort-released-on-start
ok("a direct topic that starts a story with an escorted actor stops the follow quest",
  /Quests::BindRun\(questRun, epoch, g_script, ActorHandles\(actors\)\)/.test(decide) &&
  /g_pending->playing = a_script;\s*ReleaseStoryEscort\(a_cast, g_pending->actor\)/.test(bindQuestRun) &&
  /Follow::StoryUsesEscort[^\n]*\n\s*StopFollowing\(\)/.test(releaseEscort) &&
  /if \(Running\(q\)\) q->Stop\(\)/.test(quests));
// C++ regex -> harness: startflow escort-released-on-end
ok("the ending story checks its remembered cast and quest speaker for an escort",
  /cast = std::exchange\(g_playingCast, \{\}\);[\s\S]*?Quests::ReleaseStoryEscort\(cast\)/.test(scene) &&
  /ReleaseStoryEscort\(\{\}, p.actor\)/.test(quests));
const replay = scene.slice(scene.indexOf("static bool ReplayCastPresent("), scene.indexOf("bool CheckRequirements("));
// C++ regex -> harness: gate replay-required-furniture
ok("replay and normal starts share the required furniture rule, independent of optional placement",
  /Scripts::RequiredFurniture\(g_script\)/.test(replay) && /!required.empty\(\) && !fits\(required\)/.test(replay) &&
  /return Scripts::RequiredFurniture\(a_id.c_str\(\)\);/.test(read("dll/src/Papyrus.cpp")));
const dispatcher = fs.readFileSync(path.join(root, "dll/src/Dispatcher.cpp"), "utf8");
// C++ regex -> harness: startflow replay-admission
ok("replay checks the original cast and placement before stopping the VN follow quest",
  /ActorHandles\(a_actors\) == g_replayCast/.test(replay) && /ReplayActorPresent\(a, player\)/.test(replay) &&
  /Scripts::CheckReplay/.test(replay) &&
  /return done\(false, "furniture"\);[\s\S]*Quests::StopStoryEscort\(\);\s*g_replaying = true;/.test(replay) &&
  /void StopStoryEscort\(\) \{ StopFollowing\(\); \}/.test(quests));
// C++ regex -> harness: seat replay-slot-order; in game: replay rehearsal (the opening warp)
ok("replay checks the live slot order and confirms the opening warp before admitting the rehearsal",
  /OpeningCandidateFits\(a_inCurrentThread, c.actors == a_actors/.test(scripts) &&
  /StartSceneOf\(\*st, a_id\), who, true, false, true\)/.test(scripts) &&
  /if \(!JumpToNode\(opening, why, a_have\)\)/.test(replay) && /AddTask\(confirm\)/.test(replay) &&
  /Lower\(landed.value\("sceneId", std::string\(\)\)\) != Lower\(opening\)[\s\S]*done\(false, "placement"\)[\s\S]*g_replaying = true/.test(replay));
// C++ regex -> in game: replay on furniture (OStim calls, not separable)
ok("replay resolves the live furniture reference and forwards its type through the warp guard",
  /DispatchStaticCall\("OThread", "GetFurniture", args, cb\)/.test(replay) &&
  /DispatchStaticCall\("OFurniture", "GetFurnitureType", args, cb\)/.test(scene) &&
  /JumpToNode\(opening, why, a_have\)/.test(replay) &&
  /FurnitureFit::Refusal\(\*want, a_threadFurniture, running,/.test(scene));
// C++ regex -> in game: replay with privacy on (Bystanders, not separable)
ok("replay reacquires eligible bystander privacy only after admission and releases it on thread end",
  /g_replaying = true;\s*g_replayEndSent = false;\s*g_replayCast.clear\(\);\s*Bystanders::Tick\(g_script\)/.test(replay) &&
  /if \(g_replaying\) return g_script/.test(scene) &&
  /void OnEnd[^}]*?Bystanders::Release\(\)/.test(scene));
// C++ regex -> harness: startflow replay-bridge-rejects-effects (the dispatcher's op gate moves to core). The rule itself
// (which events and flags) is the native test replay-rules
ok("the replay bridge refuses play and chain, applies only effect flags and sends only replay events, before any story side effect",
  /Scene::Replaying\(\) && \(op == "play" \|\| op == "chain"\)/.test(dispatcher) &&
  /Scene::Replaying\(\) && op == "sets"\)[\s\S]*?ReplayRules::EffectArguments\(all\)[\s\S]*?Scripts::ApplySets\(fx\)/.test(dispatcher) &&
  /Scene::Replaying\(\) && op == "event"\)[\s\S]*?Scene::ReplayEvent\(/.test(dispatcher) &&
  dispatcher.indexOf("Scene::Replaying()") < dispatcher.indexOf("Scripts::ApplySets") &&
  dispatcher.indexOf("Scene::Replaying() && op == \"event\"") < dispatcher.indexOf("Scripts::SendEvent(\"OSV_Beat\""));
const bystanders = read("dll/src/Bystanders.cpp");
const load = read("dll/src/main.cpp");
// C++ regex -> in game: privacy on: story end and thread interruption release it
ok("private orders follow the playing story and release on completion or thread interruption",
  /Bystanders::Tick\(PlayingScript\(\)\)/.test(scene) &&
  /void FinishStory[^\n]*\s*\{\s*Bystanders::Release\(\)/.test(scene) &&
  /void OnEnd[^}]*?Bystanders::Release\(\)/.test(scene));
// C++ regex -> in game: privacy on: load a save mid-scene
ok("loading stops the private quest in the outgoing game and again in the loaded save",
  /void OnPreLoad\(\)\s*\{(?:(?!\n\t\})[\s\S])*?Bystanders::Release\(\)/.test(scene) &&
  /kPreLoadGame:[\s\S]*?Scene::OnPreLoad\(\)/.test(load) &&
  /kPostLoadGame:[\s\S]*?Bystanders::Release\(\)/.test(load) &&
  /if \(quest && quest->IsEnabled\(\)\) StopQuest\(quest, Occupants\(quest\)\)/.test(bystanders) &&
  /void StopQuest[^{]*\{\s*a_quest->Stop\(\)/.test(bystanders));
// C++ regex -> in game: privacy on: quest start fills aliases
ok("bystander aliases are read and filled only once the privacy quest is enabled",
  /quest->IsEnabled\(\) \? Occupants\(quest\)/.test(bystanders) &&
  /if \(!quest->IsEnabled\(\) && !quest->Start\(\)\)/.test(bystanders) &&
  /if \(!quest->IsEnabled\(\) \|\| quest->IsStarting\(\)\) break;[\s\S]*?quest->ForceRefIntoAlias/.test(bystanders) &&
  !/quest->IsRunning/.test(bystanders));
// C++ regex -> dll/tests BystanderPolicy (the policy); in game: OStimNet spectator + speaker (the wiring)
ok("both current and prospective occupants check OStimNet ownership and the active dialogue speaker",
  /\.spectator = OStimNetSpectator\(a_actor, package\)/.test(bystanders) &&
  /\.currentSpeaker = topics && topics->IsCurrentSpeaker\(a_actor->GetHandle\(\)\)/.test(bystanders) &&
  (bystanders.match(/!Protect\(actor(?:\.get\(\))?, player, quest\)\.Eligible\(\)/g) || []).length === 2);
// C++ regex -> in game: privacy on: change cells
ok("cell changes recycle distant occupants and a full quest still scans for threats",
  /if \(hasFreeSlot\) nearby\.emplace_back/.test(bystanders) &&
  /if \(changedCell[\s\S]*?distanceToPlayer\(ref\.get\(\)\) > radius[\s\S]*?StopQuest\(quest, occupants\)/.test(bystanders) &&
  /if \(nearby\.empty\(\)\) return;\s*std::ranges::sort\(nearby/.test(bystanders));
// C++ regex -> harness: settings defaults (a new command, not in section 6: DLL defaults vs settings.ini)
ok("privacy defaults off in the DLL and MCM",
  /privateBystanders = false;/.test(read("dll/src/Settings.h")) &&
  /^bPrivateBystanders = 0$/m.test(read("data/MCM/Config/OStimVN/settings.ini")));
const compiled = require("./lib/pex-read.js").parse(fs.readFileSync(path.join(root, "dll/papyrus/OStimVN.pex")));
const compiledManaged = compiled.functions.startmanaged?.calls.map((call) => call.name) || [];
ok("the shipped PEX records the pending request before setting metadata and starting",
  compiledManaged.indexOf("SetPendingScript") >= 0 &&
  compiledManaged.indexOf("SetPendingScript") < compiledManaged.indexOf("SetMetadataCSV") &&
  compiledManaged.indexOf("SetMetadataCSV") < compiledManaged.indexOf("Start") &&
  compiledManaged.indexOf("ClearPendingScript") > compiledManaged.indexOf("Start"));
ok("the shipped PEX marks the live watch through string metadata before binding it",
  compiledManaged.indexOf("Start") < compiledManaged.indexOf("SetMetaString") &&
  compiledManaged.indexOf("SetMetaString") < compiledManaged.indexOf("BindWatch"));
const dispatch = compiled.functions.startquestscript.calls.map(call => call.name);
ok("the shipped StartQuestScript goes straight to the builder (destinations are routed by the DLL, no cast to OStimVN_Destination)",
  !dispatch.includes("TravelAndStart") && dispatch.includes("StartAtDestination"));
const travel = compiled.functions.travelcast.calls.map(call => call.name);
ok("the shipped travel API checks thread ownership before moving anyone and checks 3D after travel",
  travel.includes("IsInOStim") && travel.indexOf("IsInOStim") < travel.indexOf("MoveTo") &&
  travel.lastIndexOf("Is3DLoaded") > travel.indexOf("MoveTo"));
const compiledStart = compiled.functions.startatdestination?.calls.map((call) => call.name) || [];
const recordVersion = compiledStart.indexOf("RememberQuestVersion");
ok("the shipped PEX records the chosen version before builder creation and opening-scene lookup",
  compiledStart.indexOf("FurnishedVersion") >= 0 && compiledStart.indexOf("FurnishedVersion") < recordVersion &&
  compiledStart.indexOf("Create") > recordVersion && compiledStart.indexOf("StartSceneOf") > recordVersion);
for (const [name, returns, types] of [
  ["firequestevent", "Bool", ["String", "String"]],
  ["getrunresultflag", "Int", ["String", "String", "Int"]],
  ["getrunresultinfo", "String", ["String", "String"]],
  ["rememberquestversion", "Bool", ["String", "String"]],
  ["setpendingscript", "String", ["String", "String"]],
]) {
  const f = compiled.functions[name];
  ok(`the shipped PEX declares native ${name} with the expected signature`,
    f?.native && f.returns === returns && JSON.stringify(Object.values(f.types)) === JSON.stringify(types));
}
// C++ regex -> in game: OSVTest smoke (a dev console command)
ok("OSVTest sets a starting animation", /Builder\("SetStartingAnimation"/.test(test));
// C++ regex -> in game: OSVTest smoke (a dev console command)
ok("OSVTest refuses actors that don't fulfil the start scene", /FulfilsStart\(actors, start\)/.test(test));
// C++ regex -> in game: OSVCall start smoke (a dev console command)
ok("OSVCall start goes through StartScriptNearby / StartScriptWith",
  /CallPapyrus\("StartScriptWith"/.test(test) && /CallPapyrus\("StartScriptNearby"/.test(test));
for (const f of fs.readdirSync(path.join(root, "dll/src")).filter((f) => /\.(cpp|h)$/.test(f))) {
  const src = read(`dll/src/${f}`);
  // OStim's settings are globals in OStim.esp (OStimAddActorsAtStart is 0xE45): read them, never write them
  // C++ regex -> stays a source lint ("never writes" has no output to compare)
  ok(`${f} writes no OStim setting`, !/"OStim\.esp"\)[\s\S]{0,400}?->value\s*=[^=]/.test(src) && !/0x0*E45/i.test(src));
}

console.log(`${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
