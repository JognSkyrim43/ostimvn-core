#pragma once

namespace OSV
{
	// Script packs, cast binding, `requires`, `setup`, flags in the SKSE co-save, ModEvents (PackLoader, Inheritance,
	// Gates, Seating, CoSave and ModEvents.cpp; docs/api.md).
	namespace Scripts
	{
		void        Load();                         // kDataLoaded: Data/OStimVN/scripts/<pack>/*.json
		// Canonical pack spelling, or the original input if no loaded id matches.
		std::string CanonicalId(const std::string& a_id);
		std::string CanonicalBeat(const std::string& a_script, const std::string& a_beat);
		json        All();                          // { id: script (+ "pack") }
		json        PortraitStories();              // { portrait pack id: first linking story pack's name }
		std::vector<std::string> NewerApiPacks();   // packs left out: their pack.json "api" is above kApiVersion
		// a_readFlag: how a flag condition reads its flag (a replay's own flags, ReplayRules.h); empty: the saved flags
		json        CheckRequirements(const std::string& a_script, const json& a_list, const std::map<std::string, RE::Actor*>& a_roles,
			const std::function<std::int32_t(const std::string&)>& a_readFlag = {});
		bool        IsFollower(RE::Actor* a_actor);
		bool        LocationIs(const RE::BGSLocation* a_loc, const std::string& a_place);   // a requires.where place: a kind ("inn") or a location id (or its children)
		bool        PlayerWherePasses(const json& a_where);   // the player is where requires.where says
		json        Get(const std::string& a_id);   // null when unknown
		std::string Status(const std::string& a_id);   // exact script's actor-independent animation status
		void        Reload();                       // Load again (the MCM's "Reload stories"), then fallbacks, pairings, the page. Game thread
		bool        ResolveFallbacks();             // first game load: beats with a missing scene take their `fallback`; true when done now
		bool        CheckPairings();                // the pairing slot check, once Scenes::Ready() and a game has loaded; true when done now
		bool        HasPairings();                  // a script has a `pairing` (the scene files are needed)
		// the scene a script's thread starts in (Papyrus StartScript sets it): its start beat's scene; when that beat has
		// none, the story's first scene (the beat with the first scene file, else the first beat in file order with a scene)
		std::string StartScene(const std::string& a_id);
		std::string RequiredFurniture(const std::string& a_id);
		std::vector<std::string> Triggers(const json& a_script);   // default ["manual"]
		bool        Bind(const json& a_script, const std::vector<RE::Actor*>& a_actors, std::map<std::string, RE::Actor*>& a_out);
		std::vector<std::string> CastOrder(const std::string& a_id);

		// Pairing versions (docs/versions.md): a story is its main script plus the scripts whose `versionOf` names it.
		std::string Story(const std::string& a_id);                  // the main script's id of a version (a_id itself otherwise)
		std::vector<std::string> Versions(const std::string& a_id);  // a story's scripts, main first, then file order
		struct Pick
		{
			std::string             id;       // the version that plays ("" when none can)
			std::vector<RE::Actor*> actors;   // the actors in OStim slot order for it
			std::string             why;      // "" or the reason key (CheckScript)
			std::map<std::string, RE::Actor*> roles;   // the cast bound to the actors (once, on the order they were given in)
		};
		// Choose the version of a story for these actors: the first version (main first, file order; each tried in full
		// before the next) whose cast binds, whose `pairing` and start scene the actors fit, and whose requirements pass.
		// a_newThread: the actors are about to start a new thread (Papyrus CheckScript / StartScript): "busy" applies, and
		// they are put in OStim VN's order (Arrange: dom seating, then positions, then the order given; OStim's own check
		// of the start scene). In a running scene the slot order is OStim's. A version id chooses only that version.
		// a_roles: a binding made before (StartScript's, carried to the thread start) instead of binding again.
		// a_except: versions left out (OStimVN.psc tries the next one when one's furniture is missing).
		Pick        Choose(const std::string& a_id, const std::vector<RE::Actor*>& a_actors, bool a_newThread,
				   const std::map<std::string, RE::Actor*>* a_roles = nullptr, const std::set<std::string>* a_except = nullptr);
		// Arrange the next candidate version's cast before OStim applies its migration sort.
		Pick ArrangeJoin(const std::string& a_id, const std::vector<RE::Actor*>& a_actors,
			const std::map<std::string, RE::Actor*>& a_roles, const std::set<std::string>& a_tried);
		// Check one candidate against OStim's predicted or actual slot order.
		Pick CheckJoinVersion(const std::string& a_version, const std::vector<RE::Actor*>& a_actors,
			const std::map<std::string, RE::Actor*>* a_roles = nullptr);
		// A swap's next story (SceneSwap.cpp): the version whose setup.seat.who role takes a_seated (bound by FormID, outside
		// the slots) while the rest of its cast binds to a_actors (the main scene after the swap; a_roles: the watch's
		// binding, preferred). a_arrange: a rebuilt thread, so OStim VN may order the actors; else they keep their slots.
		// a_exactVersion: only that version. why "seat": no version seats a cast role.
		Pick CheckSwap(const std::string& a_id, const std::vector<RE::Actor*>& a_actors, const std::map<std::string, RE::Actor*>& a_roles,
			RE::Actor* a_seated, bool a_arrange, bool a_exactVersion = false);
		// the last Choose for a new thread that picked this version (OrderActors): its actors and roles, or nullopt
		std::string CheckReplay(const std::string& a_id, const std::vector<RE::Actor*>& a_actors,
			const std::map<std::string, RE::Actor*>& a_roles);
		std::optional<Pick> LastPick(const std::string& a_version);
		// the cast bound to the actors in their order (a dev test, or a thread without a carried binding)
		std::map<std::string, RE::Actor*> Roles(const std::string& a_id, const std::vector<RE::Actor*>& a_actors);
		// A refused start's detail ("sexes" / "requirements" only): the last new-thread Choose for a_id that gave a_why noted which
		// slot of the start scene (or of the pairing) no actor can take and why. Taken once: logged (warn), printed to the
		// console when a_console. Returns the one-line reason for a notification, or "" when there is none for a_why.
		std::string ReportRefusal(const std::string& a_id, const std::string& a_why, bool a_console);
		// "" or the failing requirement's key (Choose(...).why)
		std::string Check(const std::string& a_id, const std::vector<RE::Actor*>& a_actors, bool a_newThread = false);
		std::string CheckVersion(const std::string& a_versionId, const std::vector<RE::Actor*>& a_actors);   // that version only, slots as they are
		Pick        AutoFor(const std::string& a_sceneId, const std::vector<RE::Actor*>& a_actors);   // best `trigger: scene` version (id "" = none)
		json        Offers(const std::vector<RE::Actor*>& a_actors);   // [{id, title}] of playable `trigger: manual` stories
		bool        TestOnly(const json& a_script);                     // trigger "test" only: OSVTest / OSVCall start it
		bool        IsWatch(const std::string& a_id);                   // "watch": true (a version has its main script's): the thread holds only NPCs
		void        AllowTest();                                        // OSVCall: the next few seconds may start `trigger: test` scripts
		bool        TestAllowed();
		std::vector<RE::Actor*> Order(const std::string& a_id, const std::vector<RE::Actor*>& a_actors);      // Choose(..., true).actors
		std::vector<RE::Actor*> Dominant(const std::string& a_id, const std::vector<RE::Actor*>& a_actors);   // setup.dominant
		json        Setup(const std::string& a_id);
		std::vector<RE::Actor*> NearbyCharacters(const std::vector<std::string>& a_ids, float a_radius);
		std::int32_t GetFlag(const std::string& a_key);
		void        SetFlag(const std::string& a_key, std::int32_t a_value);
		json        ApplySets(const json& a_sets, bool a_notifyQuests = true);   // returns { key: old }; false if the caller refreshes gates
		std::string LastChoice(const std::string& a_script);   // per story (a version's id counts as its story's)
		void        SetLastChoice(const std::string& a_script, const std::string& a_choice);
		void        SendEvent(const std::string& a_name, const std::string& a_str, float a_num);   // SKSE ModEvent
		std::string NewRunId();
		void        SendRunStart(const std::string& a_script, const std::string& a_run);
		void        SendRunEnd(const std::string& a_script, const std::string& a_run, float a_num, bool a_legacy = true);
		void        CaptureDroppedRun(const std::string& a_script, const std::string& a_run);
		void        FlushDroppedRuns(bool a_notify);
		void        RegisterSerialization();         // at plugin load
	}
}
