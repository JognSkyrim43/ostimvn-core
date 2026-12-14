#pragma once

namespace OSV
{
	// Quests made in the Studio's quest editor (QuestLoad, QuestStarts and QuestState.cpp, docs/quests.md): a pack's
	// quests.json and the light plugin exported from it. The plugin's dialogue lines start stories, story ends set quest
	// stages and flags, objectives follow the stages, and flag conditions reach the dialogue through a global per start.
	// No Papyrus of the story mod's own.
	namespace Quests
	{
		void Load();                                                        // at the end of Scripts::Load: every pack's quests.json
		void Register();                                                    // kDataLoaded: the dialogue, magic effect (prompts), quest stage and quest start events
		void OnPreLoad();                                                   // invalidate event requests before changing saves
		void OnGameLoaded();                                                // kPostLoadGame / kNewGame: the quests' perks, gates and objectives in step
		void FlagsChanged();                                                // any thread: the gates follow the flags (a task)
		std::string ResolveNearbyId(const std::string& a_id);                // Papyrus: expand a "pack:npc" key to its base ID
		bool FireQuestEvent(const std::string& a_pack, const std::string& a_event);   // queue a named Papyrus event
		bool BindRun(const std::string& a_run, std::uint64_t a_epoch, const std::string& a_script,
			const std::vector<RE::ActorHandle>& a_cast);
		void StopStoryEscort();
		// a Talk to start's [VN] line would show in this actor's dialogue now (its quest runs, its conditions pass). Game thread
		bool OffersTalkStart(RE::Actor* a_actor);
		void ReleaseStoryEscort(const std::vector<RE::ActorHandle>& a_cast, const RE::ActorHandle& a_speaker = {});
		bool SelectRunScript(const std::string& a_run, const std::string& a_script);
		bool CanStartRun(const std::string& a_run, const std::string& a_script);
		void FailRun(const std::string& a_run, const std::string& a_known = {});
		// StartAtDestination refused a quest run after its travel (a_why: CheckScript's key, e.g. "no-chair"). A story routed
		// to a destination logs it and notifies once, then backs off like a broken controller. Game thread
		void RefusedAtDestination(const std::string& a_run, const std::string& a_script, const std::string& a_why, const std::string& a_notice);
		void AbortBoundRun(std::uint64_t a_epoch);
		void EndRun(std::uint64_t a_epoch, const std::string& a_run, const std::string& a_script, const std::string& a_beat, bool a_completed, bool a_joining = false);
		void OnMenu(std::uint64_t a_token, const std::string& a_story);    // the page's story menu: the player picked a story ("" = closed). Game thread
		void CancelMenu(const char* a_why);                                 // UI mode ended under an open story menu: close it, nothing plays. Game thread
		bool QueueTestRefusal(std::string a_text);                          // dev console only, through the regular refusal queue
		// dev console (OSVCall setup): the hour, quest stages, flags, place and cast a story's gate needs, then the story
		// through the quest start that plays it. Reports each step and every refusal through a_say. Game thread
		void Setup(const std::string& a_story, std::function<void(const std::string&)> a_say);
	}
}
