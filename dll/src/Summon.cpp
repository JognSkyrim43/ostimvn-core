#include "QuestsInternal.h"
#include "Common.h"
#include "GameFormRef.h"
#include "SummonSpec.h"
#include <cstring>
#include <ranges>

namespace OSV::Summon
{
	namespace
	{
		using Clock = std::chrono::steady_clock;
		using namespace std::chrono_literals;

		enum class State { loading, ready, parked, claimed, retiring, kept };
		struct Ref
		{
			std::string pack, key;
			bool fx, dismiss;
			State state = State::loading;
		};
		std::mutex g_lock;
		std::map<RE::FormID, Ref> g_refs;
		Refs g_loaded;
		std::map<std::string, Refs> g_joined;  // pending or bound watch joins; their references still live in g_refs

		void Later(std::chrono::milliseconds a_delay, std::function<void()> a_task)
		{
			std::thread([a_delay, task = std::move(a_task), generation = LoadGeneration()]() {
				std::this_thread::sleep_for(a_delay);
				if (const auto tasks = SKSE::GetTaskInterface())
					tasks->AddTask([task, generation]() {
						if (LoadGeneration() == generation) task();
					});
			}).detach();
		}

		RE::NiPoint3 Position(RE::Actor* a_anchor, std::size_t a_index)
		{
			const auto origin = a_anchor->GetPosition();
			const auto angle = a_anchor->GetAngleZ();
			const RE::NiPoint3 forward{ std::sin(angle), std::cos(angle), 0.0f };
			const RE::NiPoint3 right{ forward.y, -forward.x, 0.0f };
			constexpr std::array offsets{ 0.0f, -80.0f, 80.0f, 160.0f };
			const auto side = offsets[a_index];
			const auto nextTo = origin + right * (side < 0.0f ? side : side + 74.0f);
			const auto cell = a_anchor->GetParentCell();
			if (const auto pos = OnNavmesh(cell, origin + forward * 176.0f + right * side)) return *pos;
			return OnNavmesh(cell, nextTo).value_or(nextTo);
		}

		bool PlayFx(RE::Actor* a_actor, bool a_arriving)
		{
			if (!a_actor || a_actor->IsDisabled() || !a_actor->Is3DLoaded() || !RE::ProcessLists::GetSingleton()) return false;
			bool played = false;
			// Skyrim.esm: SummonTargetFX and AtronachUnsummonDeathFXS (visual only).
			if (a_arriving) {
				if (const auto art = RE::TESForm::LookupByID<RE::BGSArtObject>(0x03F811))
					played = a_actor->ApplyArtObject(art, 1.25f) != nullptr;
			} else if (const auto shader = RE::TESForm::LookupByID<RE::TESEffectShader>(0x0EA8FF))
				played = a_actor->ApplyEffectShader(shader, 0.65f) != nullptr;
			const auto sound = RE::TESForm::LookupByID<RE::BGSSoundDescriptorForm>(a_arriving ? 0x04E792 : 0x086EFE);
			RE::BSSoundHandle handle;
			if (const auto audio = RE::BSAudioManager::GetSingleton(); audio && sound && audio->GetSoundHandle(handle, sound)) {
				handle.SetPosition(a_actor->GetPosition());
				handle.Play();
			}
			return played;
		}

		// Disable now, delete only once the disable has gone through. Disable queues the actor's unload (3D, AI
		// process, movement controller) for later frames; a reference marked deleted in the same frame leaves its
		// cell first, and the queued movement update then reads the gone actor (guild 07b's werewolf crashed at
		// SkyrimSE+0783642 in MovementControllerNPC ~1 s after the dismissal). Papyrus's Disable() waits for the
		// same thing before a script's Delete(). The reference stays in g_refs (retiring) until it is deleted, so
		// a save in between keeps it and the next load removes it.
		constexpr auto kUnloadWait = 2s;
		constexpr int kMaxWaits = 10;

		void RemoveRef(RE::FormID a_id, std::string a_what, int a_wait = 0)
		{
			const auto forget = [a_id]() {
				std::scoped_lock lock(g_lock);
				g_refs.erase(a_id);
			};
			const auto actor = RE::TESForm::LookupByID<RE::Actor>(a_id);
			if (!actor || actor->IsDeleted()) return forget();
			// A timeout can leave a reference without 3D or an AI process: there is no loaded actor to disable.
			const bool loaded = actor->Is3DLoaded() && actor->GetActorRuntimeData().currentProcess;
			if (!actor->IsDisabled() && loaded) {
				if (a_wait >= kMaxWaits) {
					logger::warn("summon: {:08X} does not disable; it is left for the next load to remove", a_id);
					return;
				}
				if (actor->GetActorRuntimeData().combatController) actor->StopCombat();
				actor->Disable();
			} else if (!actor->IsDisabled() || !actor->Is3DLoaded() || a_wait >= kMaxWaits) {
				actor->SetDelete(true);
				logger::info("summon: {} {:08X}", a_what, a_id);
				return forget();
			}
			Later(kUnloadWait, [a_id, a_what = std::move(a_what), a_wait]() { RemoveRef(a_id, a_what, a_wait + 1); });
		}

		void Dismiss(RE::FormID a_id, bool a_fx, bool a_waitForScene)
		{
			const auto actor = RE::TESForm::LookupByID<RE::Actor>(a_id);
			if (actor && a_waitForScene && Scene::InAnyThread(actor)) {
				Later(1s, [=]() { Dismiss(a_id, a_fx, true); });
				return;
			}
			const auto erase = [a_id, a_fx, a_waitForScene]() {
				// the exit effect takes 650 ms: a scene that took the actor meanwhile keeps them
				if (a_waitForScene)
					if (const auto again = RE::TESForm::LookupByID<RE::Actor>(a_id); again && Scene::InAnyThread(again)) {
						logger::info("summon: {:08X} is in a scene again; the removal waits", a_id);
						Later(1s, [=]() { Dismiss(a_id, a_fx, true); });
						return;
					}
				RemoveRef(a_id, "dismissed");
			};
			if (actor && a_fx && PlayFx(actor, false)) Later(650ms, erase);
			else erase();
		}

		struct Work
		{
			std::string start;
			Refs refs;
			Clock::time_point deadline = Clock::now() + 4s;
			Done done;
		};

		void Fail(Work& a_work, const std::string& a_why)
		{
			logger::warn("summon: start '{}': {}", a_work.start, a_why);
			Finish(a_work.refs, false);
			a_work.done({}, a_why);
		}

		RE::ActorValueOwner* ReadyValueOwner(RE::Actor* a_actor)
		{
			if (!a_actor->Is3DLoaded() || !a_actor->GetParentCell() || !a_actor->GetActorBase() ||
				!a_actor->GetHighProcess() || !a_actor->GetMiddleHighProcess()) return nullptr;

			// ActorValueOwner is a secondary base whose offset moved in AE. Calling these
			// virtuals on Actor* directly uses the C++ layout, not the game's runtime layout.
			const auto values = a_actor->AsActorValueOwner();
			if (!values) return nullptr;
			std::uintptr_t vtable = 0;
			std::memcpy(&vtable, values, sizeof(vtable));
			return vtable ? values : nullptr;
		}

		void WaitForActors(const std::shared_ptr<Work>& a_work)
		{
			struct Ready
			{
				RE::Actor* actor;
				RE::ActorValueOwner* values;
			};
			std::vector<Ready> ready;
			for (const auto id : a_work->refs) {
				const auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
				if (!actor || actor->IsDead() || actor->IsDisabled())
					return Fail(*a_work, fmt::format("placed actor {:08X} is unavailable", id));
				const auto values = ReadyValueOwner(actor);
				if (!values) {
					if (Clock::now() >= a_work->deadline)
						return Fail(*a_work, fmt::format("placed actor {:08X} did not initialise its 3D and AI within 4 seconds", id));
					return Later(100ms, [a_work]() { WaitForActors(a_work); });
				}
				ready.push_back({ actor, values });
			}

			const auto faction = RE::TESForm::LookupByID<RE::TESFaction>(0x00000DB1);  // Skyrim.esm PlayerFaction
			if (!faction) return Fail(*a_work, "PlayerFaction is unavailable");
			for (const auto& [actor, values] : ready) {
				if (!actor->IsInFaction(faction)) actor->AddToFaction(faction, 0);
				const auto aggression = values->GetActorValue(RE::ActorValue::kAggression);
				if (aggression != 0.0f)
					values->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kAggression, -aggression);
				if (actor->GetActorRuntimeData().combatController) actor->StopCombat();

				const auto id = actor->GetFormID();
				bool fx;
				{
					std::scoped_lock lock(g_lock);
					auto& ref = g_refs.at(id);
					ref.state = State::ready;
					fx = ref.fx;
				}
				if (fx) PlayFx(actor, true);
				logger::info("summon: actor {:08X} ready for cast lookup", id);
			}
			a_work->done(std::move(a_work->refs), {});
		}
	}

	// Project the desired XY onto a walkable triangle near the anchor's floor.
	std::optional<RE::NiPoint3> OnNavmesh(RE::TESObjectCELL* a_cell, RE::NiPoint3 a_pos)
	{
		if (!a_cell) return std::nullopt;
		const auto meshes = a_cell->GetRuntimeData().navMeshes;
		if (!meshes) return std::nullopt;
		std::optional<RE::NiPoint3> best;
		float height = 64.0f;
		using Flags = RE::BSNavmeshTriangle::TriangleFlag;
		for (const auto& mesh : meshes->navMeshes) {
			if (!mesh || mesh->IsDeleted()) continue;
			for (const auto& tri : mesh->triangles) {
				if (tri.triangleFlags.any(Flags::kDeleted, Flags::kWater) ||
					std::ranges::any_of(tri.vertices, [&](auto v) { return v >= mesh->vertices.size(); })) continue;
				const auto p = mesh->vertices[tri.vertices[0]].location;
				const auto u = mesh->vertices[tri.vertices[1]].location - p;
				const auto v = mesh->vertices[tri.vertices[2]].location - p;
				const auto q = a_pos - p;
				const auto det = u.x * v.y - u.y * v.x;
				if (std::abs(det) < 0.001f) continue;
				const auto s = (q.x * v.y - q.y * v.x) / det;
				const auto t = (u.x * q.y - u.y * q.x) / det;
				if (s < 0.0f || t < 0.0f || s + t > 1.0f) continue;
				const auto z = p.z + s * u.z + t * v.z;
				if (const auto dz = std::abs(z - a_pos.z); dz < height) {
					best = RE::NiPoint3{ a_pos.x, a_pos.y, z + 4.0f };
					height = dz;
				}
			}
		}
		return best;
	}

	void Spawn(const json& a_value, const std::string& a_pack, const std::string& a_start, Done a_done)
	{
		auto work = std::make_shared<Work>();
		work->start = a_start;
		work->done = std::move(a_done);
		std::vector<Effect> effects;
		if (const auto why = Parse(a_value, effects); !why.empty()) return Fail(*work, why);
		const auto data = RE::TESDataHandler::GetSingleton();
		if (!data || !SKSE::GetTaskInterface()) return Fail(*work, "actor placement is unavailable");
		std::map<std::string, RE::ActorHandle> placed;
		for (const auto& e : effects) {
			const auto base = LookupFormRef<RE::TESNPC>(e.base);
			if (!base) return Fail(*work, "summon.base '" + e.base + "' is missing or is not an NPC_ actor base");
			const auto earlier = placed.find(e.at);
			const auto earlierActor = earlier != placed.end() ? earlier->second.get() : RE::NiPointer<RE::Actor>{};
			const auto anchor = e.at == "player" ? RE::PlayerCharacter::GetSingleton() :
				earlier != placed.end() ? earlierActor.get() : Quests::ActorOf(a_pack, e.at);
			if (!anchor || !anchor->GetParentCell() || anchor->IsDead() || anchor->IsDisabled() ||
				(earlier == placed.end() && !anchor->Is3DLoaded()))
				return Fail(*work, "summon.at '" + e.at + "' is unavailable");
			const auto object = data->CreateReferenceAtLocation(base,
				Position(anchor, work->refs.size()), anchor->GetAngle(), anchor->GetParentCell(), anchor->GetWorldspace(),
				nullptr, nullptr, {}, false, true).get();
			const auto actor = object ? object->As<RE::Actor>() : nullptr;
			if (!actor) {
				if (object) object->SetDelete(true);
				return Fail(*work, "could not place '" + e.base + "'");
			}
			const auto id = actor->GetFormID();
			{
				std::scoped_lock lock(g_lock);
				g_refs.emplace(id, Ref{ a_pack, e.key, e.fx, e.dismiss });
			}
			work->refs.push_back(id);
			placed.emplace(e.key, actor->GetHandle());
			logger::info("summon: start '{}': placed {} as '{}' ({:08X})", a_start, e.base, e.key, id);
		}
		Later(100ms, [work]() { WaitForActors(work); });
	}

	RE::Actor* Named(const std::string& a_pack, const std::string& a_key, const Refs& a_preferred)
	{
		std::scoped_lock lock(g_lock);
		const auto find = [&](RE::FormID id, const Ref& ref) -> RE::Actor* {
			if (ref.pack != a_pack || ref.key != a_key || ref.state == State::loading || ref.state == State::retiring)
				return nullptr;
			const auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
			return actor && actor->Is3DLoaded() && !actor->IsDead() && !actor->IsDisabled() ? actor : nullptr;
		};
		for (const auto id : a_preferred)
			if (const auto it = g_refs.find(id); it != g_refs.end())
				if (auto* actor = find(id, it->second)) return actor;
		for (const auto& [id, ref] : g_refs | std::views::reverse)
			if (auto* actor = find(id, ref)) return actor;
		return nullptr;
	}

	bool Available(RE::FormID a_id)
	{
		std::scoped_lock lock(g_lock);
		const auto ref = g_refs.find(a_id);
		return ref == g_refs.end() || (ref->second.state != State::loading && ref->second.state != State::retiring);
	}

	bool HasNamed(const std::string& a_pack)
	{
		std::scoped_lock lock(g_lock);
		return std::ranges::any_of(g_refs, [&](const auto& entry) {
			return entry.second.pack == a_pack && (entry.second.state == State::parked || entry.second.state == State::kept);
		});
	}

	void Claim(Refs& a_refs, const std::vector<RE::Actor*>& a_cast)
	{
		std::scoped_lock lock(g_lock);
		for (const auto actor : a_cast) {
			if (!actor) continue;
			const auto it = g_refs.find(actor->GetFormID());
			if (it == g_refs.end() || it->second.state != State::parked) continue;
			it->second.state = State::claimed;
			a_refs.push_back(it->first);
		}
	}

	void Park(const Refs& a_refs)
	{
		Refs keep, replaced;
		{
			std::scoped_lock lock(g_lock);
			for (const auto id : a_refs) {
				auto& ref = g_refs.at(id);
				for (const auto& [oldId, old] : g_refs)
					if (oldId != id && old.state == State::parked && old.pack == ref.pack && old.key == ref.key)
						replaced.push_back(oldId);
				if (ref.dismiss) ref.state = State::parked;
				else keep.push_back(id);
			}
		}
		Finish(replaced, false, true);
		Finish(keep, true);
	}

	void Finish(const Refs& a_refs, bool a_keep, bool a_waitForScene)
	{
		for (const auto id : a_refs) {
			Ref ref;
			{
				std::scoped_lock lock(g_lock);
				const auto it = g_refs.find(id);
				if (it == g_refs.end() || it->second.state == State::retiring || it->second.state == State::kept) continue;
				ref = it->second;
				it->second.state = a_keep && !ref.dismiss ? State::kept : State::retiring;
			}
			if (a_keep && !ref.dismiss) continue;
			const bool fx = ref.fx && ref.state != State::loading;
			if (a_waitForScene) Later(1500ms, [=]() { Dismiss(id, fx, true); });
			else Dismiss(id, fx, false);
		}
	}

	void CarryToJoin(const std::string& a_watchRun, const Refs& a_refs)
	{
		std::scoped_lock lock(g_lock);
		if (!a_refs.empty()) g_joined.emplace(a_watchRun, a_refs);
	}

	void BindJoined(const std::string& a_watchRun, const std::string& a_playerRun)
	{
		std::scoped_lock lock(g_lock);
		auto refs = g_joined.extract(a_watchRun);
		if (refs.empty()) return;
		refs.key() = a_playerRun;
		g_joined.insert(std::move(refs));
	}

	void FinishJoined(const std::string& a_run, bool a_completed)
	{
		Refs refs;
		{
			std::scoped_lock lock(g_lock);
			auto entry = g_joined.extract(a_run);
			if (!entry.empty()) refs = std::move(entry.mapped());
		}
		Finish(refs, a_completed, true);
	}

	void Save(SKSE::SerializationInterface* a_save, std::uint32_t a_type)
	{
		std::scoped_lock lock(g_lock);
		Refs refs;
		for (const auto& [id, ref] : g_refs)
			if (ref.state != State::kept) refs.push_back(id);
		if (!refs.empty()) a_save->WriteRecord(a_type, 1, refs.data(), static_cast<std::uint32_t>(refs.size() * sizeof(RE::FormID)));
	}

	void Load(SKSE::SerializationInterface* a_save, std::uint32_t a_version, std::uint32_t a_length)
	{
		if (a_version != 1 || a_length % sizeof(RE::FormID)) return;
		std::scoped_lock lock(g_lock);
		for (std::size_t i = 0; i < a_length / sizeof(RE::FormID); ++i) {
			RE::FormID saved = 0, id = 0;
			if (a_save->ReadRecordData(saved) != sizeof(saved)) break;
			// Only dynamic references created by this effect can be deleted.
			if (a_save->ResolveFormID(saved, id) && (id >> 24) == 0xFF) g_loaded.push_back(id);
		}
	}

	void Revert()
	{
		std::scoped_lock lock(g_lock);
		g_refs.clear();
		g_loaded.clear();
		g_joined.clear();
	}

	void OnGameLoaded()
	{
		Refs refs;
		{
			std::scoped_lock lock(g_lock);
			refs.swap(g_loaded);
			// retiring until deleted, so a save in the few seconds the removal takes keeps them for the next load
			for (const auto id : refs) g_refs.emplace(id, Ref{ {}, {}, false, true, State::retiring });
		}
		if (refs.empty()) return;
		const auto generation = LoadGeneration();
		// Let OStim finish restoring and releasing the destination save's actors first.
		if (const auto tasks = SKSE::GetTaskInterface())
			tasks->AddTask([refs = std::move(refs), generation]() {
				if (generation != LoadGeneration()) return;
				for (const auto id : refs) RemoveRef(id, "removed unfinished reference from the loaded save:");
			});
	}
}
