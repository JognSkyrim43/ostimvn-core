// OSV::Scene: what a beat does to the people in its scene (clothes and head gear, faces, excitement, equip objects,
// moans) through OStim's OActor, and the sex OStim fills slots by.
#include "SceneInternal.h"

namespace OSV::Scene
{
	namespace
	{
		void RestoreHeadGear(std::uint32_t a_actor, std::uint32_t a_mask);   // below, with Clothes
		// Head-slot items OStim VN took off itself (OStim's undressing slot mask leaves slots 31 and 42 out, so its own
		// OActor.Undress / UndressPartial keeps most helmets on; HeadGear.h). Put back on `dress` and at the scene's end.
		struct HeadItem { std::uint32_t actor, armor; };
		std::mutex            g_headLock;
		std::vector<HeadItem> g_headItems;
		std::atomic<std::uint64_t> g_headGen{ 0 };   // bumps on a game load: a delayed restore from before it is dropped

		void EquipHeadItems(const std::vector<HeadItem>& a_items)   // game thread
		{
			const auto mgr = RE::ActorEquipManager::GetSingleton();
			if (!mgr) return;
			for (const auto& h : a_items) {
				const auto actor = RE::TESForm::LookupByID<RE::Actor>(h.actor);
				const auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(h.armor);
				if (!actor || !armor || actor->IsDead() || !actor->Is3DLoaded()) continue;
				RE::ExtraDataList* extra = nullptr;
				const auto inv = actor->GetInventory([&](RE::TESBoundObject& a_o) { return &a_o == armor; });
				if (const auto e = inv.find(armor); e != inv.end() && e->second.second && e->second.second->extraLists && !e->second.second->extraLists->empty())
					extra = e->second.second->extraLists->front();
				mgr->EquipObject(actor, armor, extra, 1, nullptr, false, false, false, true);
				logger::info("clothes: head item {:08X} back on {}", h.armor, ActorName(h.actor));
			}
		}

		// the worn armor of a_actor that the request reaches, taken off now (game thread)
		void TakeHeadGear(RE::Actor* a_actor, std::uint32_t a_mask)
		{
			const auto mgr = RE::ActorEquipManager::GetSingleton();
			if (!a_actor || !mgr || !a_actor->Is3DLoaded()) return;
			const auto inv = a_actor->GetInventory([](RE::TESBoundObject& a_o) { return a_o.IsArmor(); });
			for (const auto& [obj, data] : inv) {
				const auto armor = obj ? obj->As<RE::TESObjectARMO>() : nullptr;
				if (!armor || !data.second || !data.second->IsWorn()) continue;
				if (!HeadGear::Takes(a_mask, static_cast<std::uint32_t>(armor->GetSlotMask().underlying()), armor->HasKeywordString("NoStrip"))) continue;
				RE::ExtraDataList* extra = data.second->extraLists && !data.second->extraLists->empty() ? data.second->extraLists->front() : nullptr;
				mgr->UnequipObject(a_actor, armor, extra, 1, nullptr, false, false, false, true);
				std::scoped_lock l(g_headLock);
				g_headItems.push_back({ a_actor->GetFormID(), armor->GetFormID() });
				logger::info("clothes: head item {:08X} taken off {} by OStim VN (OStim keeps it on)", armor->GetFormID(), ActorName(a_actor->GetFormID()));
			}
		}

		// a_actor 0 = everyone; a_mask 0 = every head item taken (game thread)
		void RestoreHeadGear(std::uint32_t a_actor, std::uint32_t a_mask)
		{
			std::vector<HeadItem> back;
			{
				std::scoped_lock l(g_headLock);
				for (auto it = g_headItems.begin(); it != g_headItems.end();) {
					const auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(it->armor);
					const bool mine = !a_actor || it->actor == a_actor;
					const bool reached = !a_mask || !armor || (static_cast<std::uint32_t>(armor->GetSlotMask().underlying()) & a_mask) != 0;
					if (mine && reached) {
						back.push_back(*it);
						it = g_headItems.erase(it);
					} else {
						++it;
					}
				}
			}
			if (back.empty()) return;
			SKSE::GetTaskInterface()->AddTask([back]() { EquipHeadItems(back); });
		}
	}

	namespace detail
	{
		// At the scene's end (game thread): OStim's loop thread is still closing the thread when the end event comes
		// (SceneEnd.h), and its redress is queued to Papyrus. The head items go back on a moment later, on the game
		// thread; an actor who is in a scene again by then keeps the record for that scene's end.
		void RestoreHeadGearAfterEnd()
		{
			std::vector<HeadItem> all;
			{
				std::scoped_lock l(g_headLock);
				all = std::exchange(g_headItems, {});
			}
			if (all.empty()) return;
			std::thread([all = std::move(all), gen = g_headGen.load()]() mutable {
				std::this_thread::sleep_for(std::chrono::milliseconds(SceneEnd::kHeadGearSettleMs));
				SKSE::GetTaskInterface()->AddTask([all = std::move(all), gen]() mutable {
					if (g_headGen.load() != gen) return;   // a game was loaded meanwhile
					auto [now, keep] = SceneEnd::SettleHeadItems(std::move(all), [](const HeadItem& h) {
						return InAnyThread(RE::TESForm::LookupByID<RE::Actor>(h.actor));
					});
					if (!keep.empty()) {
						std::scoped_lock l(g_headLock);
						g_headItems.insert(g_headItems.end(), keep.begin(), keep.end());
						logger::info("clothes: {} head item(s) stay off: the actor is in a scene again", keep.size());
					}
					EquipHeadItems(now);
				});
			}).detach();
		}

		void ForgetHeadGear()   // a game is loading: what was taken belongs to the old session
		{
			++g_headGen;
			std::scoped_lock l(g_headLock);
			g_headItems.clear();
		}
	}

	// A beat's clothes (docs/reference.md section 9, `undress` / `dress`): OStim's own OActor.Undress / UndressPartial /
	// Redress / RedressPartial (Papyrus), so OStim keeps track of what it took off and puts it back on when the scene
	// ends. a_list: [{ formId, dress: bool, mask: biped slot mask, 0 = everything }]. Only actors of the running scene.
	// OStim does nothing while the thread has its "no undressing" flag (setup.undress false, OThreadBuilder.NoUndressing).
	bool Clothes(const json& a_list, std::string& a_err)
	{
		if (!Ready(a_err)) return false;
		if (!a_list.is_array()) {
			a_err = "clothes: a list expected";
			return false;
		}
		const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		if (!vm) {
			a_err = "no Papyrus VM";
			return false;
		}
		const auto actors = StoryActors();   // the leaver on their seat too, after a swap
		for (const auto& e : a_list) {
			if (!e.is_object()) continue;
			const auto formId = e.value("formId", std::uint32_t{ 0 });
			const auto it = std::find_if(actors.begin(), actors.end(), [&](RE::Actor* a) { return a->GetFormID() == formId; });
			if (it == actors.end()) {
				logger::warn("clothes: {:08X} is not in the scene", formId);
				continue;
			}
			const bool dress = e.value("dress", false);
			const auto mask = static_cast<std::int32_t>(e.value("mask", std::uint32_t{ 0 }));
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			RE::Actor* actor = *it;
			bool sent;
			if (mask == 0) {
				const auto args = RE::MakeFunctionArguments(std::move(actor));
				sent = vm->DispatchStaticCall("OActor", dress ? "Redress" : "Undress", args, none);
				if (!dress) {
					// OActor.Undress leaves helmets and hoods on: "all" takes the head-slot items too (items only; never the
					// body or hair mesh). Slots 30, 31, 42, 43, 44, 55 (view/js/clothes.js PARTS.head)
					constexpr std::int32_t kHeadSlots = static_cast<std::int32_t>(HeadGear::kHeadSlots);
					RE::Actor* again = *it;
					const auto headArgs = RE::MakeFunctionArguments(std::move(again), std::int32_t{ kHeadSlots });
					vm->DispatchStaticCall("OActor", "UndressPartial", headArgs, none);
				}
			} else {
				const auto args = RE::MakeFunctionArguments(std::move(actor), std::int32_t{ mask });
				sent = vm->DispatchStaticCall("OActor", dress ? "RedressPartial" : "UndressPartial", args, none);
			}
			// OStim leaves what its own undressing mask skips (most helmets): OStim VN takes the head items itself, and puts
			// them back on `dress` and at the scene's end. Not in a dev test or a story whose setup says undress: false.
			const auto umask = static_cast<std::uint32_t>(mask);
			// Migration restores OStim's full undress flag only. Remember the latest partial change per slot.
			if (sent) {
				if (!umask) g_partialClothes.erase(formId);
				else {
					auto& change = g_partialClothes[formId];
					(dress ? change.on : change.off) |= umask;
					(dress ? change.off : change.on) &= ~umask;
				}
			}
			if (dress) {
				RestoreHeadGear(formId, umask);
			} else if (HeadGear::Reaches(umask) && g_test.empty()) {
				const auto setup = Scripts::Setup(g_script);
				const bool noUndress = setup.is_object() && setup.contains("undress") && setup["undress"].is_boolean() && !setup["undress"].get<bool>();
				if (!noUndress)
					SKSE::GetTaskInterface()->AddTask([formId, umask]() {
						if (const auto a = RE::TESForm::LookupByID<RE::Actor>(formId); a && InAnyThread(a)) TakeHeadGear(a, umask);
					});
			}
			logger::info("clothes: {} {} {}{}", dress ? "dress" : "undress", ActorName(formId), mask ? fmt::format("slots {:08X}", static_cast<std::uint32_t>(mask)) : std::string("all"),
				sent ? "" : " (OActor could not be called)");
		}
		return true;
	}

	// What a beat does to the people in it (docs/reference.md section 9d, view/js/actions.js): OStim's own OActor
	// functions (Papyrus). a_list: [{ formId, act, value }], act: expression (value: an expression event, "none" clears),
	// excitement (0-100), stall, permit, climax (ignores a stall), equip / unequip (value: an equip object type), mute,
	// unmute. Only actors of the running scene. OStim takes equip objects off and unmutes at the scene's end, and takes
	// equip objects off in a positions migration too: the story's are put back on after it (g_equips).
	bool ActorOps(const json& a_list, std::string& a_err)
	{
		if (!Ready(a_err)) return false;
		if (!a_list.is_array()) {
			a_err = "actors: a list expected";
			return false;
		}
		const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		if (!vm) {
			a_err = "no Papyrus VM";
			return false;
		}
		const auto actors = StoryActors();   // the leaver on their seat too, after a swap
		for (const auto& e : a_list) {
			if (!e.is_object()) continue;
			const auto formId = e.value("formId", std::uint32_t{ 0 });
			const auto act = e.value("act", std::string());
			const auto it = std::find_if(actors.begin(), actors.end(), [&](RE::Actor* a) { return a->GetFormID() == formId; });
			if (it == actors.end()) {
				logger::warn("actors: {:08X} is not in the scene ({})", formId, act);
				continue;
			}
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			RE::Actor*  actor = *it;
			std::string text = e.contains("value") && e["value"].is_string() ? e["value"].get<std::string>() : std::string();
			bool        sent = false, known = true;
			// G2 diagnostics (ActorCallLog): number the call, log where OStim is, and log its return
			const auto traced = [&](const char* a_fn) {
				const auto seq = ++g_actorCallSeq;
				const auto thread = g_threadId.load();
				logger::info("actors: #{} OActor.{} {} dispatched (OStim thread {}, node {})", seq, a_fn, ActorName(formId), thread, CurrentScene(thread));
				return RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor>{ new ActorCallLog(seq, fmt::format("OActor.{} {}", a_fn, ActorName(formId))) };
			};
			if (act == "expression") {
				if (text.empty() || text == "none") {
					auto args = RE::MakeFunctionArguments(std::move(actor));
					auto cb = traced("ClearExpression");
					sent = vm->DispatchStaticCall("OActor", "ClearExpression", args, cb);
				} else {
					auto args = RE::MakeFunctionArguments(std::move(actor), RE::BSFixedString(text));
					auto cb = traced("PlayExpression");
					sent = vm->DispatchStaticCall("OActor", "PlayExpression", args, cb);
				}
			} else if (act == "excitement") {
				const auto v = e.contains("value") && e["value"].is_number() ? std::clamp(e["value"].get<float>(), 0.0f, 100.0f) : 0.0f;
				text = fmt::format("{}", v);
				auto args = RE::MakeFunctionArguments(std::move(actor), float{ v });
				sent = vm->DispatchStaticCall("OActor", "SetExcitement", args, none);
			} else if (act == "stall" || act == "permit" || act == "mute" || act == "unmute") {
				const char* fn = act == "stall" ? "StallClimax" : act == "permit" ? "PermitClimax" : act == "mute" ? "Mute" : "Unmute";
				auto        args = RE::MakeFunctionArguments(std::move(actor));
				sent = vm->DispatchStaticCall("OActor", fn, args, none);
			} else if (act == "climax") {
				auto args = RE::MakeFunctionArguments(std::move(actor), bool{ true });
				auto cb = traced("Climax");
				sent = vm->DispatchStaticCall("OActor", "Climax", args, cb);
				if (sent && g_watch) g_watchClimaxAt = std::chrono::steady_clock::now();
				if (sent && g_watch && !g_watchEndBeat.empty() && !Climax::WatchSupported()) {
					g_watchFinale = State();
					g_watchFinale.update({ { "active", true }, { "finaleReading", true }, { "camera", "none" },
						{ "auto", false }, { "sequence", false }, { "speed", 0 }, { "maxSpeed", 0 } });
				}
			} else if ((act == "equip" || act == "unequip") && !text.empty()) {
				auto args = RE::MakeFunctionArguments(std::move(actor), RE::BSFixedString(text));
				sent = vm->DispatchStaticCall("OActor", act == "equip" ? "EquipObject" : "UnequipObject", args, none);
				// a positions migration drops OStim's equip objects: remember the story's, by actor (Scene::Positions)
				if (sent) {
					if (act == "equip") g_equips.Equip(formId, text);
					else g_equips.Unequip(formId, text);
				}
			} else {
				known = false;
			}
			if (sent && (act == "expression" || act == "stall" || act == "permit" || act == "mute" || act == "unmute")) {
				const auto key = std::make_pair(formId, act == "permit" ? std::string("stall") : act == "unmute" ? std::string("mute") : act);
				if (act == "permit" || act == "unmute" || (act == "expression" && (text.empty() || text == "none")))
					g_overrides.erase(key);
				else g_overrides[key] = e;
			}
			if (!known) logger::warn("actors: unknown act '{}'", act);
			else logger::info("actors: {} {}{}{}", act, ActorName(formId), text.empty() ? "" : " " + text, sent ? "" : " (OActor could not be called)");
		}
		return true;
	}

	char SlotSex(RE::Actor* a_actor)
	{
		const auto base = a_actor ? a_actor->GetActorBase() : nullptr;
		if (!base || base->GetSex() != RE::SEX::kFemale) return 'M';   // OStim: a male is male, whatever else
		// OStim's MCM globals in OStim.esp (MCM/MCMTable.h): 0xE04 use SoS sex, 0xECC use TNG sex, 0xE48 futa uses male role
		const auto dh = RE::TESDataHandler::GetSingleton();
		const auto global = [dh](RE::FormID a_id) {
			const auto g = dh ? dh->LookupForm<RE::TESGlobal>(a_id, "OStim.esp") : nullptr;
			return g && g->value != 0.0f;
		};
		const auto faction = [dh](const char* a_plugin, RE::FormID a_id) { return dh ? dh->LookupForm<RE::TESFaction>(a_id, a_plugin) : nullptr; };
		const auto sos = faction("Schlongs of Skyrim.esp", 0x00AFF8);
		const auto tngOn = faction("TheNewGentleman.esp", 0xE00);
		// futaUseMaleRole(): SoS or TNG installed, and both settings on (OStim checks the SoS one for TNG too)
		if (!(sos || tngOn) || !global(0xE04) || !global(0xE48)) return 'F';
		bool schlong = false;
		bool known = false;
		// the running player thread: OStim's own answer (Compatibility::CompatibilityTable::hasSchlong, actor properties included)
		if (g_thread && g_active.load()) {
			TA::ActorData actors[8]{};
			const auto    n = g_thread->GetActors(g_threadId.load(), actors, 8);
			for (std::uint32_t i = 0; i < n && !known; ++i)
				if (actors[i].formID == a_actor->GetFormID()) schlong = actors[i].hasSchlong, known = true;
		}
		if (!known) {
			// CompatibilityTable::hasSchlong, mirrored (without OStim's actor-property sex overrides)
			if (sos && global(0xE04)) {
				schlong = a_actor->IsInFaction(sos);
				static constexpr std::pair<const char*, RE::FormID> kNoSchlong[] = {
					{ "SOS - No Futanari Schlong - Addon.esp", 0xD63 }, { "SOS - No Futanari Schlong - Addon ESL.esp", 0x801 },
					{ "SOS - Pubic Hair for Females Addon.esp", 0x836 }, { "SOS - Pubic Hair for Females Addon.esp", 0x87D },
					{ "SOS - Pubic Hair for Females Addon.esp", 0x8C4 }, { "SOS - Pubic Hair for Females Addon.esp", 0x954 },
					{ "SOS - Pubic Hair for Females Addon.esp", 0x959 }, { "SOS - Pubic Hair for Females Addon.esp", 0x9A1 },
					{ "SOS - Pubic Hair for Females Addon.esp", 0x9EA }, { "SOS - Pubic Hair for Females Addon.esp", 0xA1F },
					{ "SOS - Pubic Hair for Females Addon.esp", 0xA20 }, { "SOS - Pubic Hair for Females Addon.esp", 0xA63 },
					{ "SOS - Pubic Hair for Females Addon.esp", 0xAA0 }, { "SOS - Pubic Hair for Females Addon.esp", 0xD63 },
					{ "SOS - Female Pubics.esp", 0x802 }, { "SOS - Female Pubics.esp", 0x849 }, { "SOS - Female Pubics.esp", 0x890 },
					{ "SOS - Female Pubics.esp", 0x8D7 }, { "SOS - Female Pubics.esp", 0x91E }, { "SOS - Female Pubics.esp", 0x965 },
					{ "SOS - Female Pubics.esp", 0x9AC }, { "SOS - Female Pubics.esp", 0x9F3 }, { "SOS - Female Pubics.esp", 0xA3A },
					{ "SOS - Female Pubics.esp", 0xA83 }, { "SOS - Female Pubics.esp", 0xB02 }, { "SOS - Female Pubics.esp", 0xD63 },
				};
				for (const auto& [plugin, id] : kNoSchlong)
					if (const auto f = faction(plugin, id); schlong && f && a_actor->IsInFaction(f)) schlong = false;
			} else if (tngOn && global(0xECC)) {
				schlong = a_actor->IsInFaction(tngOn);
			}
		}
		return schlong ? 'B' : 'F';
	}
}
