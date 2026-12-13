// OSV::Scene: moving the running thread to a scene (navigation, a straight jump, the prop fallbacks of a beat) and
// replaying a finished story in it.
#include "SceneInternal.h"

namespace OSV::Scene
{
	// The scene on screen can be generic (for example "bed") while the
	// thread's furniture has a specific type (singlebed or doublebed).
	static std::optional<std::string> RunningFurniture()
	{
		const auto thread = g_threads ? g_threads->getThread(static_cast<std::int32_t>(g_threadId.load())) : nullptr;
		const auto type = thread ? thread->getFurnitureType() : nullptr;
		return type ? std::optional<std::string>(Str(type->getID())) : std::nullopt;
	}

	void AnnotatePropFallbacks(json& a_scripts)
	{
		for (auto& script : a_scripts) {
			if (!script.is_object()) continue;
			const auto beats = script.find("beats");
			if (beats == script.end() || !beats->is_object()) continue;
			for (auto& beat : *beats) {
				if (!beat.is_object()) continue;
				beat.erase("scenePropMissing");
				const auto scene = beat.find("scene");
				const auto fallback = beat.find("fallback");
				if (scene == beat.end() || !scene->is_string() || fallback == beat.end()) continue;
				if ((!fallback->is_string() && !fallback->is_array()) || fallback->empty()) continue;
				if (const auto plugin = MissingPropPlugin(scene->get_ref<const std::string&>()); !plugin.empty())
					beat["scenePropMissing"] = plugin;
			}
		}
	}

	bool PickPropFallback(const std::string& a_script, const std::string& a_beat, std::uint64_t a_epoch,
		std::string& a_target, std::string& a_err)
	{
		if (!Ready(a_err)) return false;
		if (a_epoch != g_epoch.load() || g_script.empty() || Scripts::CanonicalId(a_script) != g_script) {
			a_err = "prop fallback needs the active story and thread";
			return false;
		}
		const auto script = Scripts::Get(g_script);
		const auto beats = script.find("beats");
		const auto key = Scripts::CanonicalBeat(g_script, a_beat);
		if (beats == script.end() || !beats->contains(key) || !(*beats)[key].is_object()) {
			a_err = "this beat has no deferred prop fallback";
			return false;
		}
		const auto& beat = (*beats)[key];
		const auto scene = beat.value("scene", std::string());
		const auto plugin = MissingPropPlugin(scene);
		if (plugin.empty() || !beat.contains("fallback")) {
			a_err = "this beat has no deferred prop fallback";
			return false;
		}
		const auto id = g_threadId.load();
		const auto current = CurrentScene(id);
		auto furniture = RunningFurniture();
		if (!furniture) furniture = Scenes::FurnitureOf(current);
		const auto actors = Actors();
		const auto unrestricted = g_thread->IsUnrestrictedNavigation();
		TA::NavigationData options[64]{};
		const auto count = g_thread->GetNavigationOptions(id, options, 64);
		const auto eligible = [&](const std::string& candidate) {
			if (candidate.empty() || !SceneExists(candidate)) return false;
			if (candidate == current) return true;
			for (std::uint32_t i = 0; i < count; ++i) {
				const auto destination = Str(options[i].destinationId);
				if (candidate == (destination.empty() ? Str(options[i].sceneId) : destination)) return true;
			}
			const auto needs = Scenes::FurnitureOf(candidate);
			return needs && furniture && Scenes::FurnitureChildOf(*furniture, *needs) &&
			       Scenes::FitsSceneActors(candidate, actors, !unrestricted && IntendedSexOnly(), !unrestricted);
		};
		auto fallbacks = beat.value("fallback", json::array());
		if (fallbacks.is_string()) fallbacks = json::array({ fallbacks });
		if (fallbacks.is_array()) {
			const auto chosen = SceneFallback::FirstPlayable(fallbacks,
				[&](const json& value) { return value.is_string() && eligible(value.get_ref<const std::string&>()); },
				[](const json& value) { return MissingPropPlugin(value.get_ref<const std::string&>()).empty(); });
			if (chosen != fallbacks.end()) {
				a_target = chosen->get<std::string>();
				logger::warn("script {}: beat {}: {} needs unloaded prop plugin {}; using fallback {}", g_script, key, scene, plugin, a_target);
				return true;
			}
		}

		if (!scene.empty() && eligible(scene)) a_target = scene;
		logger::warn("script {}: beat {}: {} needs unloaded prop plugin {}; no playable prop fallback ({})",
			g_script, key, scene, plugin, a_target.empty() ? "keeping the current scene" : "the prop may be invisible");
		return true;
	}

	// Straight to any scene, as OStim's scene search does (NavigateToSearchResult: ChangeNode, no transition, no actor
	// condition check). Used by the Director when the current scene has no move that lands in a script beat's scene.
	// OStim's jump checks nothing (ChangeNode): a scene with another actor count is refused here (the extra actor would
	// keep its old animation, or a slot would stay empty), and so is one whose slot types (npc, a creature type) don't
	// match the actors' (once the scene files are read), or that needs other furniture than the running scene. Pairing versions are checked against the scenes at load.
	static bool JumpToNode(const std::string& a_sceneId, std::string& a_err,
		const std::optional<std::string>& a_liveFurniture = std::nullopt, const std::optional<std::string>& a_threadFurniture = std::nullopt)
	{
		if (!Ready(a_err)) return false;
		// the actor count from the scene files (Scenes.cpp); OStim's GetSceneInfo leaves Node::numActors unset (0) in
		// OStim NG's source, so its count is used only when it says something
		std::uint32_t want = 0;
		if (const auto types = Scenes::SlotTypes(a_sceneId)) want = static_cast<std::uint32_t>(types->size());
		else if (TA::SceneSearchResult info{}; g_thread->GetSceneInfo(a_sceneId.c_str(), &info)) want = info.actorCount;
		if (want > 0) {
			const auto have = g_thread->GetActorCount(g_threadId.load());
			if (want != have) {
				a_err = "scene " + a_sceneId + " has " + std::to_string(want) + " actors, the running scene has " + std::to_string(have);
				logger::warn("jump -> {} refused: {}", a_sceneId, a_err);
				return false;
			}
		}
		if (const auto types = Scenes::SlotTypes(a_sceneId)) {
			const auto actors = Actors();
			for (std::size_t i = 0; i < actors.size() && i < types->size(); ++i) {
				const auto t = Scenes::ActorType(actors[i]);
				if (t == (*types)[i]) continue;
				a_err = "scene " + a_sceneId + " slot " + std::to_string(i + 1) + " is for '" + (*types)[i] + "', the actor there is '" + t + "'";
				logger::warn("jump -> {} refused: {}", a_sceneId, a_err);
				return false;
			}
		}
		// furniture, as OStim offers moves (GetNavigationOptions): the thread's furniture type must be the scene's type or
		// a subtype of it ("doublebed" takes "bed" and standing ("none") scenes; no furniture takes no bed scene). The
		// running scene's type stands in when the thread's own type is unknown: refused only when neither type is a child
		// of the other (a doublebed thread in a "bed" scene may still jump to a "doublebed" one). A thread known to have
		// no furniture (an optional bed that wasn't free at the start) takes no scene on furniture, whatever plays now.
		if (const auto want = Scenes::FurnitureOf(a_sceneId)) {
			const auto cur = CurrentScene(g_threadId.load());
			const auto have = a_liveFurniture ? a_liveFurniture : Scenes::FurnitureOf(cur);
			const auto none = [](const std::string& a_type) { return a_type.empty() || Lower(a_type) == "none"; };
			if (a_threadFurniture && none(*a_threadFurniture) && !none(*want)) {
				a_err = "scene " + a_sceneId + " is for a " + *want + ", the thread has no furniture";
				logger::warn("jump -> {} refused: {}", a_sceneId, a_err);
				return false;
			}
			if (have && !Scenes::FurnitureChildOf(*have, *want) && !Scenes::FurnitureChildOf(*want, *have)) {
				a_err = "scene " + a_sceneId + (want->empty() ? " is for no furniture" : " is for a " + *want) + ", the running scene " +
				        (have->empty() ? "has no furniture" : "is on a " + *have);
				logger::warn("jump -> {} refused: {}", a_sceneId, a_err);
				return false;
			}
		}
		const auto r = g_thread->NavigateToSearchResult(g_threadId.load(), a_sceneId.c_str());
		if (r != TA::APIResult::OK) {
			a_err = r == TA::APIResult::Failed ? "OStim has no scene '" + a_sceneId + "'" : "OStim refused the jump";
			return false;
		}
		logger::info("jump -> {}", a_sceneId);
		return true;
	}

	bool Jump(const std::string& a_sceneId, std::string& a_err, bool a_propFallback)
	{
		// the thread's live furniture: a story that snapped to a bed and one that started on the floor play the same
		// standing scenes, so the running scene can't tell them apart (it decides the rest, as before)
		const auto live = RunningFurniture();
		return JumpToNode(a_sceneId, a_err, a_propFallback ? live : std::nullopt, live);
	}

	bool Replaying() { return g_replaying; }

	static bool ReplayCastPresent(const std::vector<RE::Actor*>& a_actors)
	{
		RE::Actor* player = RE::PlayerCharacter::GetSingleton();
		return !g_replayCast.empty() && ActorHandles(a_actors) == g_replayCast &&
			std::ranges::all_of(a_actors, [&](RE::Actor* a) { return ReplayActorPresent(a, player); });
	}

	bool Replay(const std::string& a_script, std::uint64_t a_epoch, std::function<void(bool, const json&)> a_done,
		std::string& a_err)
	{
		a_err = "unavailable";
		std::string why;
		if (a_epoch != g_epoch.load() || a_script.empty() || a_script != g_script ||
			g_replayCast.empty() || !PageSettings().value("offerReplay", true) || !Ready(why)) return false;
		const auto state = State();
		if (!state.value("active", false) || state.value("transition", false) || state.value("locked", false) ||
			state.value("auto", false) || state.value("sequence", false)) return false;

		const auto actors = Actors();
		if (!ReplayCastPresent(actors)) {
			a_err = "cast";
			return false;
		}
		std::map<std::string, RE::Actor*> roles;
		for (const auto& [r, f] : g_roles) roles[r] = RE::TESForm::LookupByID<RE::Actor>(f);
		if (auto reason = Scripts::CheckReplay(g_script, actors, roles); !reason.empty()) {
			a_err = std::move(reason);
			return false;
		}

		const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		if (!vm) return false;
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
		RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new FurnitureCallback(
			[a_script, a_epoch, deadline, done = std::move(a_done)](bool a_ok, const std::string& a_have) {
				std::string why;
				if (std::chrono::steady_clock::now() >= deadline || a_epoch != g_epoch.load() ||
					a_script != g_script || g_replaying || !Ready(why)) return done(false, "unavailable");
				if (!a_ok) return done(false, "furniture");
				if (!ReplayCastPresent(Actors())) return done(false, "cast");
				const auto current = State();
				if (!current.value("active", false) || current.value("transition", false) || current.value("locked", false) ||
					current.value("auto", false) || current.value("sequence", false)) return done(false, "unavailable");

				// A standing node can run on a bed. Read the thread's actual furniture from OThread.
				const auto opening = Scripts::StartScene(g_script);
				const auto want = Scenes::FurnitureOf(opening);
				const auto f = Scripts::Setup(g_script).value("furniture", json());
				const auto required = Scripts::RequiredFurniture(g_script);
				const auto fits = [&](const std::string& a_type) { return Scenes::FurnitureChildOf(a_have, a_type); };
				if ((!opening.empty() && (!want || !fits(*want))) || (f == false && !a_have.empty() && a_have != "none") ||
					(!required.empty() && !fits(required))) return done(false, "furniture");

				const auto confirm = [a_script, a_epoch, deadline, opening, done]() {
					std::string err;
					if (std::chrono::steady_clock::now() >= deadline || a_epoch != g_epoch.load() ||
						a_script != g_script || g_replaying || !Ready(err)) return done(false, "unavailable");
					if (!ReplayCastPresent(Actors())) return done(false, "cast");
					auto landed = State();
					if (!opening.empty() && (Lower(landed.value("sceneId", std::string())) != Lower(opening) ||
						landed.value("transition", false))) return done(false, "placement");
					if (!Climax::StoryPlaying(g_climaxThread, true)) return done(false, "unavailable");
					Quests::StopStoryEscort();
					g_replaying = true;
					g_replayCast.clear();
					Bystanders::Tick(g_script);
					landed["replaying"] = true;
					landed["opening"] = opening;
					logger::info("replay: {} (thread {})", g_script, g_threadId.load());
					done(true, landed);
				};
				if (opening.empty() || Lower(current.value("sceneId", std::string())) == Lower(opening)) return confirm();
				if (!JumpToNode(opening, why, a_have, a_have)) return done(false, "placement");
				// OStim queued the node change on the SKSE task queue. Confirm after it runs.
				SKSE::GetTaskInterface()->AddTask(confirm);
			}) };
		const auto args = RE::MakeFunctionArguments(static_cast<std::int32_t>(g_threadId.load()));
		return vm->DispatchStaticCall("OThread", "GetFurniture", args, cb);
	}

	bool CheckRequirements(const std::string& a_script, const json& a_list, json& a_result, std::string& a_err)
	{
		if (g_script.empty() || Scripts::CanonicalId(a_script) != g_script || !a_list.is_array()) {
			a_err = "requirements need the active story and a list";
			return false;
		}
		std::map<std::string, RE::Actor*> roles;
		for (const auto& [r, f] : g_roles) roles[r] = RE::TESForm::LookupByID<RE::Actor>(f);
		a_result = Scripts::CheckRequirements(a_script, a_list, roles);
		return true;
	}
}
