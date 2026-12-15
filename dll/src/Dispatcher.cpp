// Page calls, on the game thread: {"id": n, "op": "...", "args": {...}} -> osv_reply {id, ok, data | error}.
//   ready                     -> the state snapshot (the page asks once its scripts run)
//   state                     -> the state snapshot
//   navigate {sceneId}        -> OStim NavigateToScene
//   propFallback {script, beat, sceneEpoch} -> eligible prop fallback for the running thread
//   jump {sceneId}            -> OStim NavigateToSearchResult (straight to any scene; the Director's fallback)
//   speed {value}             -> OStim SetSpeed (clamped to the scene's speeds)
//   auto {on}                 -> OStim auto mode
//   clothes {list}            -> a beat's undress / dress: [{formId, dress, mask (0 = all)}] -> OStim's OActor functions
//   actors {list}             -> faces, excitement, climax, equip objects, moans: [{formId, act, value}] -> OStim's OActor functions
//   sequence {id}             -> OStim OThread.PlaySequence (a beat's `sequence`)
//   stopSequence              -> clear OStim's sequence before moving to the climax beat
//   stop                      -> OStim StopScene
//   leave {script, beat}      -> a watch story: the watcher walks away; the NPCs carry on (Scene::Leave, docs/api.md section 12)
//   join {script, beat}       -> a watch story's end beat with then.join: the player joins the NPCs' thread (Scene::Join)
//   seat {scene, speed, climax, undress, dress, beat} -> a seated watch: a beat's seat fields on the player's seat thread (Scene::Seat)
//   focus {to, by}            -> a seated watch: the camera shows "main" (the NPCs) or "seat" (the player); by "beat" or "player"
//   swap_check {script, beat} -> a seated watch's end beat with then.swap: can the player and the leaver swap places?
//                                "" or the reason (shown as a corner message); changes nothing (Scene::SwapCheck)
//   swap {script, beat}       -> ... after the page completed the story: the handoff runs (Scene::Swap)
//   cursor {on}               -> take / give back the cursor (off = the mouse turns the camera again)
//   open-characters           -> the Characters page in the default browser
//   ostimui {on}              -> the page switched to (on) or from OStim's own interface: Prism shows / steps aside
//   scripts                   -> every script pack's scripts, merged by id (Data/OStimVN/scripts)
//   play {script}             -> the running scene plays that script (the Play button; its requires are checked)
//   chain {script, beat}      -> the story ended on a beat with `then`: the thread moves to that furniture and plays the
//                                next story (Scene::Chain; docs/api.md section 5, "Then")
//   replay {script, sceneEpoch} -> rehearse the completed story in the same thread
//   requirements {script, list} -> one boolean per requires object, evaluated for the running story
//   sets {sets}               -> change OStim VN flags (saved in the SKSE co-save); returns {before: {key: old value}}.
//                                During a replay only effect arguments (ReplayRules.h); events become OSV_Replay* there too
//                                (the Director undoes a step with them on Back)
//   event {script, kind, beat, choice, completed, sceneEpoch} -> story lifetime and quest ModEvents (kind start / beat /
//                                choice / back / end / endbeat: a watch story is on an end beat, so its thread ending counts as completed)
//   frame {beat, why, visit, sceneEpoch} -> a choice prompt, the end panel, an effect beat or a transition clip is on the
//                                page: the view is checked a moment later; for one that shows none of the actors, Cinematic
//                                OStim Camera is asked for a new shot, or without it our story shot replaces it for this
//                                page; a transition is only logged (Framing.cpp)
//   log {level, msg}          -> one line in OStimVN.log
//   menu {token, story}       -> the story menu of a quest start (QuestStarts.cpp): the story the player picked, "" = closed
//   settings {set?}           -> the overlay's own settings (Settings.cpp PageSettings); with `set` (a partial object)
//                                they change first and are saved where the MCM reads them. An MCM change comes as
//                                osv_event {type: "settings", data}
#include "Settings.h"
#include "View.h"
#include "Scene.h"
#include "Pov.h"
#include "ReviewNotes.h"
#include "Scripts.h"
#include "ReplayRules.h"
#include "Quests.h"
#include "Web.h"
#include "Test.h"
#include "Dispatcher.h"
#include "Pov.h"
#include "Framing.h"

namespace OSV::Dispatcher
{
	void Handle(const std::string& a_text)
	{
		std::uint64_t id = 0;
		std::string   op;
		try {
			const auto j = json::parse(a_text);
			id = j.value("id", std::uint64_t{ 0 });
			op = j.value("op", std::string());
			const auto args = j.contains("args") && j["args"].is_object() ? j["args"] : json::object();
			std::string err;
			bool        ok = true;
			json        data = json::object();

			if (op == "ready" || op == "state") {
				if (op == "ready") logger::info("page ready");
				data = Scene::State();
			} else if (op == "positions") {
				Scene::Positions(args.at("ids"), args.at("sceneEpoch").get<std::uint64_t>(), args.at("beat").get<std::string>(),
					[id](bool changed) { View::Reply(id, true, json{ { "ok", changed } }); });
				return;
			} else if (op == "navigate") {
				ok = Scene::Navigate(args.value("sceneId", std::string()), err);
			} else if (op == "jump") {
				ok = Scene::Jump(args.value("sceneId", std::string()), err, args.value("propFallback", false));
			} else if (op == "propFallback") {
				std::string target;
				ok = Scene::PickPropFallback(args.value("script", std::string()), args.value("beat", std::string()),
					args.value("sceneEpoch", std::uint64_t{ 0 }), target, err);
				if (ok) data = { { "sceneId", target } };
			} else if (op == "speed") {
				ok = Scene::SetSpeed(args.value("value", 0), err);
			} else if (op == "auto") {
				ok = Scene::SetAuto(args.value("on", false), err);
			} else if (op == "clothes") {
				ok = Scene::Clothes(args.contains("list") ? args["list"] : json(), err);
			} else if (op == "actors") {
				ok = Scene::ActorOps(args.contains("list") ? args["list"] : json(), err);
			} else if (op == "sequence") {
				ok = Scene::PlaySequence(args.value("id", std::string()), err);
			} else if (op == "stopSequence") {
				ok = Scene::StopSequence([id]() {
					Scene::Push("stop sequence", true);
					View::Reply(id, true, json::object());
				}, err);
				if (ok) return;   // reply after Papyrus actually clears the sequence
			} else if (op == "stop") {
				ok = Scene::Stop(err);
			} else if (op == "leave") {
				ok = Scene::Leave(err);
			} else if (op == "seat") {
				ok = Scene::Seat(args, err);
			} else if (op == "focus") {
				ok = Scene::Focus(args.value("to", std::string()), args.value("by", std::string("beat")), err);
				data = { { "focus", args.value("to", std::string()) } };
			} else if (op == "view") {
				// the camera selector: "cinematic" or an actor's form id (Pov.cpp)
				ok = Pov::Set(args.value("to", std::string()), Scene::Actors(), err);
				if (!ok) logger::info("camera: pov: view {} refused: {}", args.value("to", std::string()), err);
				data = { { "view", Pov::Current() } };
			} else if (op == "join") {
				Scene::Join(Scripts::CanonicalId(args.value("script", std::string())), args.value("beat", std::string()), [id](std::string a_err) {
					const bool ok = a_err.empty();
					View::Reply(id, ok, ok ? json::object() : json(std::move(a_err)));
				});
				return;
			} else if (op == "swap_check" || op == "swap") {
				const auto script = Scripts::CanonicalId(args.value("script", std::string()));
				const auto beat = args.value("beat", std::string());
				auto reply = [id](std::string a_err) {
					const bool ok = a_err.empty();
					View::Reply(id, ok, ok ? json::object() : json(std::move(a_err)));
				};
				if (op == "swap") Scene::Swap(script, beat, std::move(reply));
				else Scene::SwapCheck(script, beat, std::move(reply));
				return;
			} else if (op == "cursor") {
				View::SetCursor(args.value("on", true), "page");
				data = { { "on", View::CursorOn() } };
			} else if (op == "open-characters") {
				// the Characters page opens in the player's browser (drag and drop works there), like SkyrimNet's dashboard
				ok = Web::OpenInBrowser("/characters.html");
				if (!ok) err = "the web server is off (WebPort in OStimVN.ini)";
				else View::SetCursor(false, "characters page opened");
			} else if (op == "ostimui") {
				// the page switched between itself and OStim's own interface: OStimVNMenu closes (Prism shows) or opens
				View::SetOStimUi(args.value("on", false), "page");
			} else if (op == "scripts") {
				data = Scripts::All();
				Scene::AnnotatePropFallbacks(data);
			} else if (Scene::Replaying() && (op == "play" || op == "chain")) {
				ok = false;
				err = "story effects are disabled during replay";
			} else if (Scene::Replaying() && op == "sets") {
				// a replay applies only effect arguments ("*.fx.*" flags, ReplayRules.h); story flags keep the first run's values
				const auto all = args.contains("sets") ? args["sets"] : json();
				const auto fx = ReplayRules::EffectArguments(all);
				if (all.is_object() && fx.size() != all.size()) logger::info("replay: {} story flag(s) left as they are", all.size() - fx.size());
				data = { { "before", Scripts::ApplySets(fx) } };
			} else if (Scene::Replaying() && op == "event") {
				// a replay sends presentation events only (OSV_ReplayBeat / Back / End), never OSV_Beat, OSV_Choice or OSV_ScriptEnd
				const auto script = Scripts::CanonicalId(args.value("script", std::string()));
				const auto kind = args.value("kind", std::string());
				const auto beat = Scripts::CanonicalBeat(script, args.value("beat", std::string()));
				if (kind == "beat" || kind == "choice" || kind == "back") Framing::Release(kind == "choice" ? "a choice was made" : "the next page");
				Scene::ReplayEvent(script, args.value("sceneEpoch", std::uint64_t{ 0 }), kind, beat, args.value("completed", false));
			} else if (op == "replay") {
				ok = Scene::Replay(args.value("script", std::string()), args.value("sceneEpoch", std::uint64_t{ 0 }),
					[id](bool a_ok, const json& a_data) {
						if (!a_ok) logger::warn("op replay failed: {}", a_data.dump());
						View::Reply(id, a_ok, a_data);
					}, err);
				if (ok) return;   // replay replies after confirming the opening node
			} else if (op == "play") {
				ok = Scene::Play(args.value("script", std::string()), err);
			} else if (op == "chain") {
				ok = Scene::Chain(args.value("script", std::string()), args.value("beat", std::string()), err);
			} else if (op == "requirements") {
				ok = Scene::CheckRequirements(args.value("script", std::string()), args.value("list", json()), data, err);
			} else if (op == "sets") {
				data = { { "before", Scripts::ApplySets(args.contains("sets") ? args["sets"] : json()) } };
			} else if (op == "event") {
				// the Director's progress -> ModEvents for quests (docs/api.md section 7)
				const auto script = Scripts::CanonicalId(args.value("script", std::string()));
				const auto kind = args.value("kind", std::string());
				const auto beat = Scripts::CanonicalBeat(script, args.value("beat", std::string()));
				if (kind == "beat" || kind == "choice" || kind == "back") Framing::Release(kind == "choice" ? "a choice was made" : "the next page");
				if (kind == "start") {
					Scene::StoryStarted(script, args.value("sceneEpoch", std::uint64_t{ 0 }));
				} else if (kind == "beat") {
					Scene::WatchEndBeat(script, args.value("sceneEpoch", std::uint64_t{ 0 }), {});   // off the end beat again
					Scripts::SendEvent("OSV_Beat", script + ":" + beat, 0.0f);
				} else if (kind == "choice") {
					const auto choice = args.value("choice", 0);
					Scripts::SetLastChoice(script, beat + ":" + std::to_string(choice));
					Scripts::SendEvent("OSV_Choice", script + ":" + beat + ":" + std::to_string(choice), static_cast<float>(choice));
				} else if (kind == "endbeat") {
					Scene::WatchEndBeat(script, args.value("sceneEpoch", std::uint64_t{ 0 }), beat);
				} else if (kind == "back") {
					Scene::WatchEndBeat(script, args.value("sceneEpoch", std::uint64_t{ 0 }), {});
					Scripts::SendEvent("OSV_Back", script + ":" + beat, 0.0f);   // the player went back to this beat
				} else if (kind == "end") {
					Scene::StoryEnded(script, args.value("sceneEpoch", std::uint64_t{ 0 }), beat, args.value("completed", false), args.value("failed", false));
				}
			} else if (op == "frame") {
				Framing::Page(args.value("sceneEpoch", std::uint64_t{ 0 }), args.value("visit", 0), args.value("beat", std::string()), args.value("why", std::string()));
			} else if (op == "settings") {
				if (args.contains("set")) ok = SetPageSettings(args["set"], err);
				data = PageSettings();
			} else if (op == "review-draft") {
				View::SetReviewDraft(args.value("on", false) && ReviewNotesEnabled());
			} else if (op == "review-list" || op == "review-visit" || op == "review-save") {
				ok = ReviewNotesCall(op, args, data, err);
			} else if (op == "menu") {
				Quests::OnMenu(args.value("token", std::uint64_t{ 0 }), args.value("story", std::string()));
			} else if (op == "vn-test-result" && GetSettings().devCommands) {
				Test::PageResult(args);
			} else if (op == "log") {
				const auto msg = args.value("msg", std::string()).substr(0, 2000);
				if (args.value("level", std::string()) == "error") logger::warn("page: {}", msg);
				else logger::info("page: {}", msg);
			} else {
				ok = false;
				err = "unknown op '" + op + "'";
			}

			if (ok && (op == "navigate" || op == "jump" || op == "speed" || op == "auto" || op == "actors" || op == "sequence" || op == "seat")) {
				// OStim applies these on its own task: refresh once it has
				SKSE::GetTaskInterface()->AddTask([]() { Scene::Push("after op", true); });
			}
			if (!ok) logger::warn("op {} failed: {}", op, err);
			View::Reply(id, ok, ok ? data : json(err));
		} catch (const std::exception& e) {
			logger::error("page call '{}' failed: {}", std::string_view(a_text).substr(0, 300), e.what());
			View::Reply(id, false, json(std::string("bad call: ") + e.what()));
		}
	}
}
