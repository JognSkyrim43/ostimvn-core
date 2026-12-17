#pragma once

namespace OSV
{
	// OStim NG mod API (Thread + Scene interfaces). Game thread only, except Init.
	namespace Scene
	{
		void Init();                       // kPostLoad: request the APIs, register the event callback
		bool Available();
		bool Active();                     // the player's thread runs
		std::uint64_t Epoch();             // identity of the current scene for queued page requests
		json State();                      // the page's snapshot (see view/js/app.js)
		void Push(const char* a_why, bool a_force);
		void Positions(const json& a_ids, std::uint64_t a_epoch, const std::string& a_beat, std::function<void(bool)> a_done);
		bool Navigate(const std::string& a_sceneId, std::string& a_err);
		bool Jump(const std::string& a_sceneId, std::string& a_err, bool a_propFallback = false);      // straight to any scene (no transition)
		void AnnotatePropFallbacks(json& a_scripts);   // overlay copy only; script selection never sees prop flags
		bool PickPropFallback(const std::string& a_script, const std::string& a_beat, std::uint64_t a_epoch,
			std::string& a_target, std::string& a_err);
		bool SetSpeed(std::int32_t a_speed, std::string& a_err);
		bool SetAuto(bool a_on, std::string& a_err);
		bool Clothes(const json& a_list, std::string& a_err);   // a beat's undress / dress: [{ formId, dress, mask }] (OActor)
		bool ActorOps(const json& a_list, std::string& a_err);  // faces, excitement, climax, equip objects, moans: [{ formId, act, value }] (OActor)
		bool PlaySequence(const std::string& a_id, std::string& a_err);   // a beat's sequence (OThread.PlaySequence)
		bool StopSequence(std::function<void()> a_done, std::string& a_err);
		bool Stop(std::string& a_err);
		void OnPreLoad();
		void SaveWatchPoses(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type);
		void LoadWatchPoses(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length);
		void RevertWatchPoses();
		// a conjured seat chair in a save (SeatChair.cpp): deleted when that save loads
		void SaveSeatChair(SKSE::SerializationInterface* a_save, std::uint32_t a_type);
		void LoadSeatChair(SKSE::SerializationInterface* a_save, std::uint32_t a_version, std::uint32_t a_length);
		void RevertSeatChair();
		void SeatChairLoaded();
		void RestoreWatchPoses();
		bool UnrestrictedNavigation();                    // OStim's MCM setting: only the actor types limit scenes
		bool IntendedSexOnly();                           // OStim's MCM setting: actors only take slots of their own sex
		// the actor's sex as OStim fills slots (Trait/Condition.cpp ActorCondition::create): 'M', 'F', or 'B' (both: a
		// female with a schlong while OStim's "futa uses male role" is on). In the running player thread from OStim's own
		// ActorData (hasSchlong), else mirrored from OStim's settings and factions (SoS / TNG). Game thread.
		char SlotSex(RE::Actor* a_actor);
		bool SceneExists(const std::string& a_sceneId);   // OStim knows that scene (its pack is installed); true without OStim
		std::string SceneSpelling(const std::string& a_sceneId);   // OStim's own spelling of a scene id it knows (any case asked), else ""
		// OStim's own answer (its plugin interface: ThreadBuilder::setStartingNodeSafe, Node::fulfilledBy): do these actors,
		// in this order, fulfil the scene (types, sexes as its settings say, actor requirements)? nullopt when OStim can't be
		// asked (interface older than 7.5.1, unknown scene, an actor not eligible). OStim drops a start scene that fails it.
		std::optional<bool> FulfilsStart(const std::vector<RE::Actor*>& a_actors, const std::string& a_sceneId);
		std::string SceneName(const std::string& a_sceneId);   // OStim's localized scene name; "" when unknown or without OStim (any thread)
		bool InAnyThread(RE::Actor* a_actor);             // the actor is in an OStim thread (any, not only the player's)
		bool PlayerThreadRunning();                       // OStim runs a player thread (ours or not)
		std::vector<RE::Actor*> Actors();                 // the running thread's actors, in OStim's position order
		std::string CurrentScript();
		std::string CurrentSceneId();                     // the running player scene's scene id ("" without one)
		bool Replay(const std::string& a_script, std::uint64_t a_epoch,
			std::function<void(bool, const json&)> a_done, std::string& a_err);
		bool Replaying();                        // a replay sends only presentation events (ReplayRules.h)
		// a page event during a replay: OSV_ReplayBeat / OSV_ReplayBack / OSV_ReplayEnd (a_completed) or nothing (ReplayRules.h)
		void ReplayEvent(const std::string& a_script, std::uint64_t a_epoch, const std::string& a_kind, const std::string& a_beat, bool a_completed);
		// a replay's beat or choice sets: effect arguments to the saved flags, the rest to the replay's own flags; {key: old}
		json ReplaySets(const json& a_sets);
		std::string PlayingScript();                // Director has started and has not ended it (game thread)
		void StoryStarted(const std::string& a_script, std::uint64_t a_epoch);
		void StoryEnded(const std::string& a_script, std::uint64_t a_epoch, const std::string& a_beat, bool a_completed, bool a_failed = false);
		bool CheckRequirements(const std::string& a_script, const json& a_list, json& a_result, std::string& a_err);
		// The returned run ID travels with the OStim builder and identifies this pending request.
		// "" when the player and the script's cast are in an attached cell with 3D loaded and no loading screen or fade, else why
		// not. Never waits: the game thread publishes a snapshot (StartGuard::Readiness), a VM thread returns the latest fresh one or "pending" and queues a refresh; OStimVN.psc polls it (Utility.Wait) before a start. StartRefused logs, fails a quest run, notifies.
		std::string StartBlocker(const std::string& a_script);
		void StartRefused(const std::string& a_script, const std::string& a_questRun, const std::string& a_why);
		// OStimVN.StartAtDestination: the story can't play after its travel (CheckScript's key). Quests::RefusedAtDestination
		void DestinationRefused(const std::string& a_script, const std::string& a_questRun, const std::string& a_why);
		std::string SetPendingScript(const std::string& a_script, const std::string& a_questRun);
		void ClearPendingScript(const std::string& a_run);
		// OStimVN.ThreadState: 1 OStim runs the thread, 0 OStim VN's start of it still waits for OStim, -1 ended (DestinationRoute.h)
		int ThreadState(std::int32_t a_thread);
		bool Play(const std::string& a_script, std::string& a_err);      // the running thread plays it (the page's Play button)
		// a story reached an end beat with `then` (docs/api.md section 5, "Then"): the same thread moves to that furniture
		// (OStim's ChangeFurniture, via Papyrus OStimVN.ChainMove) and plays the next story, else its fallback, else stops
		bool Chain(const std::string& a_script, const std::string& a_beat, std::string& a_err);

		// ---- watch stories (docs/api.md section 12): the thread holds only NPCs and the player watches
		// OStimVN.StartScript built and started the NPC thread (OThreadBuilder.Start answers its id at once); OStim sends its ModAPI
		// events for player threads only, so the DLL binds the story here and follows the thread through OStim's mod events
		// (ostim_thread_scenechanged / ostim_thread_end) and the poll. Papyrus BindWatch. Any thread (queued onto the game thread).
		void BindWatch(std::uint32_t a_thread, const std::string& a_run);
		bool Watching();                                  // a watch story's thread is the running one
		void WatchEndBeat(const std::string& a_script, std::uint64_t a_epoch, const std::string& a_beat);   // the page is on an end beat
		// the watcher walks away (page op "leave"): the story is over, the overlay and camera go, the NPCs carry on
		bool Leave(std::string& a_err);
		// the watcher steps in (page op "join", after an end beat with then.join): the player is added to the thread (OStim's
		// MigrateThread), the next story binds on the new player thread
		void Join(const std::string& a_script, const std::string& a_beat, std::function<void(std::string)> a_done);
		// a seated watch (setup.seat, SceneSeat.cpp): page op "seat" (a beat's seat fields) and "focus" ("main" | "seat")
		bool Seat(const json& a_args, std::string& a_err);
		bool Focus(const std::string& a_to, const std::string& a_by, std::string& a_err);
		// a seated watch's end beat with then.swap (SceneSwap.cpp): page op "swap_check" (changes nothing; "" = the swap can
		// run, else the reason, shown as a corner message) before the page completes the story, then op "swap": the player
		// takes the leaver's place in the main scene, the leaver takes the seat, and then.story plays
		void SwapCheck(const std::string& a_script, const std::string& a_beat, std::function<void(std::string)> a_done);
		void Swap(const std::string& a_script, const std::string& a_beat, std::function<void(std::string)> a_done);
		void SwapForceFail(int a_step);   // dev (OSVCall swapfail <step>): the next swap fails at step 2, 4 or 6
	}
}
