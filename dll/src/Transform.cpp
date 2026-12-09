// A quest start's Transform effect (docs/quests.md, "Transform"): an actor turns into another form (Farkas into a
// werewolf) with a race change on the same actor, the way vanilla Proving Honor does it (C01QuestScript
// ObserverDoTransform / ObserverTurnBack):
//   - turn: check the gate (the start's requires, the actor not in another quest's running scene, not in an OStim
//     scene), remember the original race and the worn gear in the co-save, take the gear off, cast the vanilla
//     transformation visual (SPEL WerewolfChangeFX) and switch the race (RE::Actor::SwitchRace on the game thread).
//     TESSwitchRaceCompleteEvent says it is done; when it doesn't come, a 3D reset makes the model follow;
//   - turn back: after the actor's next story ends (when the effect says so), on a "Turn back" effect, or on load when
//     the save was made while that story played: the original race, the outfit and the gear back on, the
//     transition skin taken off.
// The forms are looked up by editor id first (they keep it when another plugin such as po3's Tweaks keeps editor ids),
// else by their Skyrim.esm form ids, read from Skyrim.esm (WerewolfBeastRace 0CDD84, WerewolfChangeFX 0F8208,
// IdleWerewolfTransformation 02A59D, ArmorFXWerewolfTransitionSkin 0F6002).
// Game thread, except Save / Load / Revert (the SKSE serialization callbacks).
#include "Scene.h"
#include "Transform.h"
#include "GameFormRef.h"
#include "TransformWork.h"

namespace OSV::Transform
{
	namespace
	{
		struct Known
		{
			const char*   type;      // the form's OStim type in quests.json
			const char*   editorId;  // the race
			RE::FormID    local;     // its Skyrim.esm form id
		};
		constexpr Known kForms[] = { { "werewolf", "WerewolfBeastRace", 0x0CDD84 } };

		struct Turned
		{
			RE::FormID              actor = 0;
			RE::FormID              race = 0;       // the original race
			bool                    back = false;   // turn back after the actor's next story
			bool                    inStory = false;   // that story runs now (a load in between turns back)
			bool                    pending = false;   // the visual began but the delayed race switch hasn't run
			std::vector<RE::FormID> gear;           // worn when the actor turned
		};

		std::mutex                       g_lock;
		std::map<RE::FormID, Turned>     g_turned;   // by the actor's form id
		std::set<RE::FormID>             g_waiting;  // a race switch waits for its complete event
		TransformWork                   g_delayedTurns;

		bool CurrentRequest(RE::FormID a_actor, std::uint64_t a_request)
		{
			std::scoped_lock l(g_lock);
			return g_delayedTurns.Current(a_actor, a_request);
		}

		template <class T>
		T* Find(const char* a_editorId, RE::FormID a_local)
		{
			if (const auto f = RE::TESForm::LookupByEditorID<T>(a_editorId)) return f;
			const auto dh = RE::TESDataHandler::GetSingleton();
			return dh ? dh->LookupForm<T>(a_local, "Skyrim.esm") : nullptr;
		}

		RE::TESRace* RaceOf(const std::string& a_into)
		{
			auto low = a_into;
			std::ranges::transform(low, low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			for (const auto& k : kForms)
				if (low == k.type) return Find<RE::TESRace>(k.editorId, k.local);
			// "<plugin>|<6 hex>": a race of any plugin
			return LookupFormRef<RE::TESRace>(a_into);
		}

		// "Skyrim.esm|06E803" -> the form
		RE::TESForm* FormOf(const std::string& a_id) { return LookupFormRef(a_id); }

		bool Compare(double a_v, const json& a_cond)
		{
			std::string s = a_cond.is_string() ? a_cond.get<std::string>() : a_cond.is_number() ? std::to_string(a_cond.get<std::int64_t>()) : std::string();
			std::erase_if(s, [](unsigned char c) { return std::isspace(c); });
			std::string op = "==";
			for (const char* o : { ">=", "<=", "==", "!=", ">", "<" })
				if (s.rfind(o, 0) == 0) {
					op = o;
					s = s.substr(std::string_view(o).size());
					break;
				}
			double n = 0;
			try {
				n = std::stod(s);
			} catch (...) {
				return false;
			}
			if (op == ">=") return a_v >= n;
			if (op == "<=") return a_v <= n;
			if (op == ">") return a_v > n;
			if (op == "<") return a_v < n;
			if (op == "!=") return a_v != n;
			return a_v == n;
		}

		// a Papyrus script's property on a form (CompanionsHousekeepingScript.FarkasHasBeastBlood on C00): read from
		// the VM's bound object, no Papyrus call needed. nullopt when the script or the property isn't there.
		std::optional<RE::BSScript::Variable> Property(RE::TESForm* a_form, const std::string& a_script, const std::string& a_name)
		{
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm || !a_form) return std::nullopt;
			const auto policy = vm->GetObjectHandlePolicy();
			if (!policy) return std::nullopt;
			const auto handle = policy->GetHandleForObject(a_form->GetFormType(), a_form);
			RE::BSTSmartPointer<RE::BSScript::Object> obj;
			if (!vm->FindBoundObject(handle, a_script.c_str(), obj) || !obj) return std::nullopt;
			const auto v = obj->GetProperty(RE::BSFixedString(a_name));
			if (!v) return std::nullopt;
			return *v;
		}

		// the start's requires: { quests: { id: cmp }, globals: { id: cmp }, property: { quest, script, name, value } }.
		// "" when they pass, else what failed
		std::string Failed(const json& a_req)
		{
			if (!a_req.is_object()) return "";
			if (a_req.contains("quests") && a_req["quests"].is_object())
				for (const auto& [k, v] : a_req["quests"].items()) {
					const auto q = FormOf(k) ? FormOf(k)->As<RE::TESQuest>() : nullptr;
					const double stage = q ? q->GetCurrentStageID() : 0;
					for (const auto& c : v.is_array() ? v : json::array({ v }))
						if (!Compare(stage, c)) return "quest " + k + " is at stage " + std::to_string(static_cast<int>(stage));
				}
			if (a_req.contains("globals") && a_req["globals"].is_object())
				for (const auto& [k, v] : a_req["globals"].items()) {
					const auto g = FormOf(k) ? FormOf(k)->As<RE::TESGlobal>() : nullptr;
					const double value = g ? g->value : 0;
					for (const auto& c : v.is_array() ? v : json::array({ v }))
						if (!Compare(value, c)) return "global " + k + " is " + std::to_string(value);
				}
			if (a_req.contains("property") && a_req["property"].is_object()) {
				const auto& p = a_req["property"];
				const auto script = p.value("script", std::string()), name = p.value("name", std::string());
				const auto v = Property(FormOf(p.value("quest", std::string())), script, name);
				if (!v) return script + "." + name + " can't be read (is the script on that quest?)";
				const auto want = p.contains("value") ? p["value"] : json(true);
				const bool ok = want.is_boolean() ? (v->IsBool() && v->GetBool() == want.get<bool>()) :
				                want.is_number() ? (v->IsInt() ? v->GetSInt() == want.get<double>() : v->IsFloat() && v->GetFloat() == want.get<double>()) : false;
				if (!ok) return script + "." + name + " is not " + want.dump();
			}
			return "";
		}

		void Notify(const std::string& a_msg)
		{
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm) return;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			const auto args = RE::MakeFunctionArguments(RE::BSFixedString(a_msg));
			vm->DispatchStaticCall("Debug", "Notification", args, none);
		}

		// after a race switch: a model that didn't follow gets its 3D rebuilt (vanilla: a werewolf body with a human
		// voice until a cell change)
		void ResetLater(RE::FormID a_actor, std::uint64_t a_request)
		{
			std::thread([a_actor, a_request]() {
				std::this_thread::sleep_for(std::chrono::seconds(3));
				SKSE::GetTaskInterface()->AddTask([a_actor, a_request]() {
					bool waiting = false;
					{
						std::scoped_lock l(g_lock);
						waiting = g_delayedTurns.Current(a_actor, a_request) && g_waiting.erase(a_actor) > 0;
					}
					if (!waiting) return;
					if (const auto a = RE::TESForm::LookupByID<RE::Actor>(a_actor)) {
						logger::warn("transform: {}: no race switch event: resetting the 3D", a->GetDisplayFullName());
						a->DoReset3D(false);
					}
				});
			}).detach();
		}

		void Switch(RE::Actor* a_actor, RE::TESRace* a_race)
		{
			if (!a_actor || !a_race || a_actor->GetRace() == a_race) return;
			std::uint64_t request;
			{
				std::scoped_lock l(g_lock);
				g_waiting.insert(a_actor->GetFormID());
				request = g_delayedTurns.Capture(a_actor->GetFormID());
			}
			a_actor->SwitchRace(a_race, false);
			ResetLater(a_actor->GetFormID(), request);
		}

		class Sink : public RE::BSTEventSink<RE::TESSwitchRaceCompleteEvent>
		{
		public:
			static Sink* Get()
			{
				static Sink s;
				return &s;
			}
			RE::BSEventNotifyControl ProcessEvent(const RE::TESSwitchRaceCompleteEvent* a_e, RE::BSTEventSource<RE::TESSwitchRaceCompleteEvent>*) override
			{
				if (!a_e || !a_e->subject) return RE::BSEventNotifyControl::kContinue;
				const auto id = a_e->subject->GetFormID();
				std::scoped_lock l(g_lock);
				if (g_waiting.erase(id)) logger::info("transform: {:08X}: the race switch is done", id);
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		void GiveBack(RE::Actor* a_actor, const Turned& a_t)
		{
			const auto eq = RE::ActorEquipManager::GetSingleton();
			// the vanilla transition skin (ArmorFXWerewolfTransitionSkin) the visual may have put on
			if (const auto skin = Find<RE::TESObjectARMO>("ArmorFXWerewolfTransitionSkin", 0x0F6002)) {
				const auto inv = a_actor->GetInventory([skin](RE::TESBoundObject& o) { return &o == skin; });
				for (const auto& [obj, data] : inv)
					if (data.first > 0) a_actor->RemoveItem(obj, data.first, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			}
			if (const auto npc = a_actor->GetActorBase(); npc && npc->defaultOutfit) a_actor->AddWornOutfit(npc->defaultOutfit, true);
			if (!eq) return;
			for (const auto id : a_t.gear)
				if (const auto obj = RE::TESForm::LookupByID<RE::TESBoundObject>(id)) eq->EquipObject(a_actor, obj);
		}
	}

	bool Turn(RE::Actor* a_actor, const std::string& a_into, bool a_back, const json& a_requires, std::string& a_why)
	{
		if (!a_actor) {
			a_why = "the actor is not loaded";
			return false;
		}
		const auto name = std::string(a_actor->GetDisplayFullName());
		const auto race = RaceOf(a_into);
		if (!race) {
			a_why = "no race for '" + a_into + "'";
			return false;
		}
		if (a_actor->IsDead() || a_actor->IsInCombat()) {
			a_why = "dead or fighting";
			return false;
		}
		if (Scene::InAnyThread(a_actor)) {
			a_why = "in an OStim scene";
			return false;
		}
		// another quest's scene holds the actor (Proving Honor's own transformation, The Silver Hand, Glory of the
		// Dead): never take them out of it
		if (const auto sc = a_actor->GetCurrentScene()) {
			a_why = std::string("in a scene of ") + (sc->parentQuest ? sc->parentQuest->GetFormEditorID() : "another quest");
			return false;
		}
		if (auto f = Failed(a_requires); !f.empty()) {
			a_why = f;
			return false;
		}
		Turned t;
		{
			std::scoped_lock l(g_lock);
			if (const auto it = g_turned.find(a_actor->GetFormID()); it != g_turned.end()) t = it->second;
		}
		if (!t.actor) {
			t.actor = a_actor->GetFormID();
			t.race = a_actor->GetRace() ? a_actor->GetRace()->GetFormID() : 0;
			// the worn gear comes off, as vanilla ObserverDoTransform does; it goes back on when they turn back
			const auto eq = RE::ActorEquipManager::GetSingleton();
			for (const auto& [obj, data] : a_actor->GetInventory()) {
				if (!obj || !data.second || !data.second->IsWorn()) continue;
				if (!obj->Is(RE::FormType::Armor) && !obj->Is(RE::FormType::Weapon) && !obj->Is(RE::FormType::Ammo)) continue;
				t.gear.push_back(obj->GetFormID());
				if (eq) eq->UnequipObject(a_actor, obj);
			}
		}
		t.back = a_back;
		t.inStory = false;
		t.pending = true;
		std::uint64_t ticket;
		{
			std::scoped_lock l(g_lock);
			g_turned[t.actor] = t;
			ticket = g_delayedTurns.ScheduleSwitch(t.actor);
		}
		logger::info("transform: {} turns into {} ({}), {} piece(s) of gear off{}", name, a_into, race->GetFormEditorID(), t.gear.size(), a_back ? ", back after the next story" : "");
		// the vanilla visual (its effect plays IdleWerewolfTransformation with its sound); the race switch follows
		// once it has played, and happens anyway when the visual isn't there
		const auto fx = Find<RE::SpellItem>("WerewolfChangeFX", 0x0F8208);
		const bool werewolf = race == Find<RE::TESRace>("WerewolfBeastRace", 0x0CDD84);
		if (fx && werewolf) {
			if (const auto caster = a_actor->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant))
				caster->CastSpellImmediate(fx, false, a_actor, 1.0f, false, 0.0f, a_actor);
		} else if (const auto idle = werewolf ? Find<RE::TESIdleForm>("IdleWerewolfTransformation", 0x02A59D) : nullptr) {
			if (const auto proc = a_actor->GetActorRuntimeData().currentProcess) proc->PlayIdle(a_actor, idle, nullptr);
		}
		const auto h = a_actor->GetHandle();
		std::thread([h, actor = t.actor, raceId = race->GetFormID(), ticket]() {
			std::this_thread::sleep_for(std::chrono::milliseconds(2500));
			SKSE::GetTaskInterface()->AddTask([h, actor, raceId, ticket]() {
				const auto current = h.get();
				const auto target = RE::TESForm::LookupByID<RE::TESRace>(raceId);
				if (!current || !target) return;
				{
					std::scoped_lock l(g_lock);
					const auto saved = g_turned.find(actor);
					if (saved == g_turned.end() || !g_delayedTurns.ConsumeSwitch(actor, ticket)) return;
					saved->second.pending = false;
				}
				Switch(current.get(), target);
			});
		}).detach();
		return true;
	}

	void TurnSoon(RE::ActorHandle a_actor, const std::string& a_into, bool a_back, const json& a_requires)
	{
		const auto actor = a_actor.get();
		if (!actor) return;
		const auto id = actor->GetFormID();
		std::uint64_t request;
		{
			std::scoped_lock l(g_lock);
			request = g_delayedTurns.Capture(id);
		}
		// up to 30 tries, half a second apart
		auto attempt = std::make_shared<std::function<void(int)>>();
		*attempt = [a_actor, a_into, a_back, a_requires, id, request, attempt](int a_left) {
			const auto a = a_actor.get();
			if (!a || !CurrentRequest(id, request)) {
				SKSE::GetTaskInterface()->AddTask([attempt]() { *attempt = nullptr; });
				return;
			}
			if (Scene::InAnyThread(a.get()) && a_left > 0) {
				std::thread([attempt, a_left]() {
					std::this_thread::sleep_for(std::chrono::milliseconds(500));
					SKSE::GetTaskInterface()->AddTask([attempt, a_left]() { (*attempt)(a_left - 1); });
				}).detach();
				return;
			}
			std::string why;
			if (!Turn(a.get(), a_into, a_back, a_requires, why)) {
				logger::info("transform: {} doesn't turn: {}", a->GetDisplayFullName(), why);
				Notify(std::string(a->GetDisplayFullName()) + " doesn't turn now.");
			}
			// the last try: the closure lets go of itself on a later task
			SKSE::GetTaskInterface()->AddTask([attempt]() { *attempt = nullptr; });
		};
		(*attempt)(30);
	}

	bool TurnBack(RE::Actor* a_actor, const char* a_why)
	{
		if (!a_actor) return false;
		Turned t;
		{
			std::scoped_lock l(g_lock);
			const auto id = a_actor->GetFormID();
			g_delayedTurns.Cancel(id);
			g_waiting.erase(id);
			const auto it = g_turned.find(id);
			if (it == g_turned.end()) return false;
			t = it->second;
			g_turned.erase(it);
		}
		const auto race = RE::TESForm::LookupByID<RE::TESRace>(t.race);
		logger::info("transform: {} turns back ({}){}", a_actor->GetDisplayFullName(), a_why, race ? "" : ": the original race is gone");
		if (race) Switch(a_actor, race);
		GiveBack(a_actor, t);
		return true;
	}

	void StoryStarted(RE::Actor* a_actor)
	{
		if (!a_actor) return;
		std::scoped_lock l(g_lock);
		if (const auto it = g_turned.find(a_actor->GetFormID()); it != g_turned.end() && it->second.back) it->second.inStory = true;
	}

	void StoryEnded(RE::Actor* a_actor)
	{
		if (!a_actor) return;
		const auto id = a_actor->GetFormID();
		std::uint64_t request;
		{
			std::scoped_lock l(g_lock);
			const auto it = g_turned.find(id);
			if (it == g_turned.end() || !it->second.back || !it->second.inStory) return;
			request = g_delayedTurns.Capture(id);
		}
		// after the scene has let go of the actor (the end comes while it closes): up to 15 s
		auto attempt = std::make_shared<std::function<void(int)>>();
		*attempt = [h = a_actor->GetHandle(), id, request, attempt](int a_left) {
			const auto a = h.get();
			const bool current = a && CurrentRequest(id, request);
			if (current && Scene::InAnyThread(a.get()) && a_left > 0) {
				std::thread([attempt, a_left]() {
					std::this_thread::sleep_for(std::chrono::milliseconds(500));
					SKSE::GetTaskInterface()->AddTask([attempt, a_left]() { (*attempt)(a_left - 1); });
				}).detach();
				return;
			}
			if (current) TurnBack(a.get(), "after the story");
			SKSE::GetTaskInterface()->AddTask([attempt]() { *attempt = nullptr; });
		};
		(*attempt)(30);
	}

	bool IsTurned(RE::Actor* a_actor)
	{
		std::scoped_lock l(g_lock);
		return a_actor && g_turned.contains(a_actor->GetFormID());
	}

	void Register()
	{
		if (const auto src = RE::ScriptEventSourceHolder::GetSingleton()) src->AddEventSink<RE::TESSwitchRaceCompleteEvent>(Sink::Get());
	}

	void OnPreLoad()
	{
		std::scoped_lock l(g_lock);
		g_delayedTurns.Clear();
		g_waiting.clear();
	}

	void OnGameLoaded()
	{
		// A load cancels an unfinished transformation or the story that would have restored the actor.
		std::vector<std::pair<RE::FormID, bool>> back;
		{
			std::scoped_lock l(g_lock);
			for (const auto& [id, t] : g_turned)
				if (t.pending || (t.back && t.inStory)) back.emplace_back(id, t.pending);
		}
		for (const auto& [id, pending] : back)
			if (const auto a = RE::TESForm::LookupByID<RE::Actor>(id))
				TurnBack(a, pending ? "the save was made before the race switch" : "the save was made during the story");
	}

	void Save(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version)
	{
		std::scoped_lock l(g_lock);
		if (!a_intfc->OpenRecord(a_type, a_version)) return;
		const auto n = static_cast<std::uint32_t>(g_turned.size());
		a_intfc->WriteRecordData(&n, sizeof(n));
		for (const auto& [_, t] : g_turned) {
			const std::uint8_t flags = (t.back ? 1 : 0) | (t.inStory ? 2 : 0) | (t.pending ? 4 : 0);
			const auto g = static_cast<std::uint32_t>(t.gear.size());
			a_intfc->WriteRecordData(&t.actor, sizeof(t.actor));
			a_intfc->WriteRecordData(&t.race, sizeof(t.race));
			a_intfc->WriteRecordData(&flags, sizeof(flags));
			a_intfc->WriteRecordData(&g, sizeof(g));
			for (const auto id : t.gear) a_intfc->WriteRecordData(&id, sizeof(id));
		}
	}

	void Load(SKSE::SerializationInterface* a_intfc)
	{
		std::scoped_lock l(g_lock);
		g_turned.clear();
		g_delayedTurns.Clear();
		g_waiting.clear();
		std::uint32_t n = 0;
		if (a_intfc->ReadRecordData(&n, sizeof(n)) != sizeof(n) || n > 4096) return;
		for (std::uint32_t i = 0; i < n; ++i) {
			Turned t;
			std::uint8_t flags = 0;
			std::uint32_t g = 0;
			if (a_intfc->ReadRecordData(&t.actor, sizeof(t.actor)) != sizeof(t.actor) || a_intfc->ReadRecordData(&t.race, sizeof(t.race)) != sizeof(t.race) ||
				a_intfc->ReadRecordData(&flags, sizeof(flags)) != sizeof(flags) || a_intfc->ReadRecordData(&g, sizeof(g)) != sizeof(g) || g > 512)
				return;
			for (std::uint32_t j = 0; j < g; ++j) {
				RE::FormID id = 0, now = 0;
				if (a_intfc->ReadRecordData(&id, sizeof(id)) != sizeof(id)) return;
				if (a_intfc->ResolveFormID(id, now)) t.gear.push_back(now);
			}
			t.back = flags & 1;
			t.inStory = flags & 2;
			t.pending = flags & 4;
			RE::FormID actor = 0, race = 0;
			if (!a_intfc->ResolveFormID(t.actor, actor) || !a_intfc->ResolveFormID(t.race, race)) continue;
			t.actor = actor;
			t.race = race;
			g_turned[actor] = std::move(t);
		}
		logger::info("transform: {} actor(s) in another form in this save", g_turned.size());
	}

	void Revert()
	{
		std::scoped_lock l(g_lock);
		g_turned.clear();
		g_waiting.clear();
		g_delayedTurns.Clear();
	}
}
