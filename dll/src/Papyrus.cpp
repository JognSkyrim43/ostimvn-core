// Papyrus natives of script OStimVN (dll/papyrus/OStimVN.psc). The non-native functions there (Start, StartScript,
// CheckScript, FindBed, ...) build on these and on OStim's own OThreadBuilder / OFurniture.
#include "Scene.h"
#include "Scripts.h"
#include "Quests.h"
#include "Papyrus.h"
#include "Characters.h"
#include "Scenes.h"
#include "IdIndex.h"
#include "RunResult.h"

#include <format>

namespace OSV::Papyrus
{
	namespace
	{
		using Tag = RE::StaticFunctionTag;

		std::vector<RE::Actor*> Clean(const std::vector<RE::Actor*>& a_actors)
		{
			std::vector<RE::Actor*> out;
			for (const auto a : a_actors)
				if (a && std::ranges::find(out, a) == out.end()) out.push_back(a);
			return out;
		}

		// a native never lets an exception reach the VM (a pack field of an unexpected type, a JSON error): logged, the default returned
		template <class T, class F>
		T Safe(const char* a_name, T a_default, F&& a_fn)
		{
			try {
				return a_fn();
			} catch (const std::exception& e) {
				logger::error("papyrus: {}: {}", a_name, e.what());
				return a_default;
			}
		}

		bool HasScript(Tag*, RE::BSFixedString a_id) { return Scripts::Get(a_id.c_str()).is_object(); }
		RE::BSFixedString ScriptStatus(Tag*, RE::BSFixedString a_id)
		{
			return Safe("ScriptStatus", RE::BSFixedString("invalid"), [&]() { return Scripts::Status(a_id.c_str()); });
		}

		// OStimVN.Start is about to start a thread: only a fallback, the thread metadata (osv:script=<id>) is what counts (Scene.cpp)
		bool RememberQuestVersion(Tag*, RE::BSFixedString a_run, RE::BSFixedString a_version)
		{
			return Quests::SelectRunScript(a_run.c_str(), Scripts::CanonicalId(a_version.c_str()));
		}

		RE::BSFixedString SetPendingScript(Tag*, RE::BSFixedString a_id, RE::BSFixedString a_run)
		{
			return Safe("SetPendingScript", RE::BSFixedString(""), [&]() -> RE::BSFixedString {
				return Scene::SetPendingScript(a_id.c_str(), a_run.c_str());
			});
		}
		// fails closed: an error is a reason not to start ("" would mean ready); OStimVN.psc polls again and refuses after ~10 s
		RE::BSFixedString StartBlocker(Tag*, RE::BSFixedString a_id)
		{
			return Safe("StartBlocker", RE::BSFixedString("error"),[&]() -> RE::BSFixedString { return Scene::StartBlocker(a_id.c_str()).c_str(); });
		}
		void StartRefused(Tag*, RE::BSFixedString a_id, RE::BSFixedString a_run, RE::BSFixedString a_why)
		{
			Safe("StartRefused", 0, [&] { Scene::StartRefused(a_id.c_str(), a_run.c_str(), a_why.c_str()); return 0; });
		}
		void DestinationRefused(Tag*, RE::BSFixedString a_id, RE::BSFixedString a_run, RE::BSFixedString a_why)
		{
			Safe("DestinationRefused", 0, [&] { Scene::DestinationRefused(a_id.c_str(), a_run.c_str(), a_why.c_str()); return 0; });
		}
		void ClearPendingScript(Tag*, RE::BSFixedString a_run) { Scene::ClearPendingScript(a_run.c_str()); }
		std::int32_t ThreadState(Tag*, std::int32_t a_thread)
		{
			return Safe("ThreadState", -1, [&] { return Scene::ThreadState(a_thread); });
		}

		void Log(Tag*, RE::BSFixedString a_msg) { logger::info("papyrus: {}", std::string_view(a_msg.c_str()).substr(0, 2000)); }

		// a_id: a watch story's thread holds only the NPCs (the player watches), so the player is not added
		std::vector<RE::Actor*> WithPlayer(const std::vector<RE::Actor*>& a_actors, bool a_includePlayer, const char* a_id = nullptr)
		{
			if (a_id && Scripts::IsWatch(a_id)) a_includePlayer = false;
			auto actors = Clean(a_actors);
			if (const auto pc = RE::PlayerCharacter::GetSingleton(); a_includePlayer && pc && std::ranges::find(actors, pc) == actors.end())
				actors.insert(actors.begin(), pc);
			return actors;
		}

		// the requirements the DLL checks (all but furniture, which OStimVN.psc checks with OFurniture)
		// trigger "test" scripts (the dev tests) start only from OSVCall / OSVTest: reason "test" otherwise
		RE::BSFixedString CheckScriptGame(Tag*, RE::BSFixedString a_id, std::vector<RE::Actor*> a_actors)
		{
			return Safe<RE::BSFixedString>("CheckScript", "invalid", [&]() -> RE::BSFixedString {
				const auto id = Scripts::CanonicalId(a_id.c_str());
				std::string       why;
				const auto        sc = Scripts::Get(id);
				if (sc.is_object() && Scripts::TestOnly(sc) && !Scripts::TestAllowed()) why = "test";
				else why = Scripts::Check(id, WithPlayer(a_actors, true, id.c_str()), true);
				if (!why.empty()) logger::info("papyrus: CheckScript {}: {}", id, why);
				return why;
			});
		}

		// the version of the story that plays with these actors (docs/versions.md), or "" when none can
		RE::BSFixedString PickVersion(Tag*, RE::BSFixedString a_id, std::vector<RE::Actor*> a_actors, bool a_includePlayer)
		{
			return Safe<RE::BSFixedString>("PickVersion", "", [&]() -> RE::BSFixedString { return Scripts::Choose(a_id.c_str(), WithPlayer(a_actors, a_includePlayer, a_id.c_str()), true).id; });
		}

		// PickVersion without the versions in a_except (comma separated): OStimVN.psc asks for the next version when the
		// picked one's required furniture is not near
		RE::BSFixedString PickVersionExcept(Tag*, RE::BSFixedString a_id, std::vector<RE::Actor*> a_actors, bool a_includePlayer, RE::BSFixedString a_except)
		{
			return Safe<RE::BSFixedString>("PickVersionExcept", "", [&]() -> RE::BSFixedString {
				std::set<std::string> except;
				const std::string     list = a_except.c_str() ? a_except.c_str() : "";
				for (std::size_t at = 0; at <= list.size();) {
					const auto end = std::min(list.find(',', at), list.size());
					auto       v = list.substr(at, end - at);
					v.erase(0, v.find_first_not_of(' '));
					if (const auto last = v.find_last_not_of(' '); last != std::string::npos) v.erase(last + 1);
					if (!v.empty()) except.insert(v);
					at = end + 1;
				}
				return Scripts::Choose(a_id.c_str(), WithPlayer(a_actors, a_includePlayer, a_id.c_str()), true, nullptr, &except).id;
			});
		}

		// the actors in OStim's slot order for that version (setup.positions, then reordered to fit its pairing when
		// positions doesn't pin them), the player added unless a_includePlayer is false. Empty when none fits.
		std::vector<RE::Actor*> OrderActors(Tag*, RE::BSFixedString a_id, std::vector<RE::Actor*> a_actors, bool a_includePlayer)
		{
			return Safe<std::vector<RE::Actor*>>("OrderActors", {}, [&] { return Scripts::Order(a_id.c_str(), WithPlayer(a_actors, a_includePlayer, a_id.c_str())); });
		}

		std::vector<RE::Actor*> DominantActors(Tag*, RE::BSFixedString a_id, std::vector<RE::Actor*> a_actors)
		{
			return Safe<std::vector<RE::Actor*>>("DominantActors", {}, [&] { return Scripts::Dominant(a_id.c_str(), Clean(a_actors)); });
		}

		RE::BSFixedString StartSceneOf(Tag*, RE::BSFixedString a_id) { return Scripts::StartScene(a_id.c_str()); }

		bool StartSceneFitsFurniture(Tag*, RE::BSFixedString a_scene, RE::BSFixedString a_type)
		{
			return Safe("StartSceneFitsFurniture", false, [&] {
				const auto on = Scenes::FurnitureOf(a_scene.c_str());
				return on && Scenes::FurnitureChildOf(a_type.c_str(), *on);
			});
		}

		// setup.furniture, the furniture the scene is placed on: "" = none (the default), else an OStim furniture type ("bed")
		RE::BSFixedString FurnitureType(Tag*, RE::BSFixedString a_id)
		{
			return Safe<RE::BSFixedString>("FurnitureType", "", [&]() -> RE::BSFixedString {
				const auto f = Scripts::Setup(a_id.c_str()).value("furniture", json(false));
				if (f.is_object()) return f.contains("type") && f["type"].is_string() ? f["type"].get<std::string>() : std::string();
				if (f.is_string()) return f.get<std::string>();
				return "";
			});
		}

		// the furniture that must be near: requires.furniture, or setup.furniture with "required": true; "" = none
		RE::BSFixedString RequiredFurniture(Tag*, RE::BSFixedString a_id)
		{
			return Safe<RE::BSFixedString>("RequiredFurniture", "", [&]() -> RE::BSFixedString {
				return Scripts::RequiredFurniture(a_id.c_str());
			});
		}

		float FurnitureRadius(Tag*, RE::BSFixedString a_id)
		{
			return Safe("FurnitureRadius", 1500.0f, [&] {
				const auto f = Scripts::Setup(a_id.c_str()).value("furniture", json(false));
				return f.is_object() && f.contains("radius") && f["radius"].is_number() ? f["radius"].get<float>() : 1500.0f;
			});
		}

		// One ray from a_from to a_target, through actors (the cast). True when it reaches the furniture: nothing in the way,
		// a hit within 24 units of the target, on a_ref itself, or on a part of it placed as its own reference (bedding,
		// a canopy, curtains). The T playtest: the player's bed 00083183 was "out of sight" from a few steps away (one ray
		// from the partner's eyes to the bound's centre, any other reference in the way counted as a wall).
		bool RayReaches(RE::bhkWorld& a_world, RE::NiPoint3 a_from, const RE::NiPoint3& a_target, RE::TESObjectREFR* a_ref,
			const RE::NiBound& a_bound, std::string& a_blocker)
		{
			const auto scale = RE::bhkWorld::GetWorldScale();
			const float body = std::max(a_bound.radius, 24.0f) + 16.0f;   // a part of the furniture is centred this near it
			for (int step = 0; step < 6; ++step) {
				const auto span = a_target - a_from;
				const auto length = span.Length();
				if (length < 24.0f) return true;
				RE::bhkPickData pick{};
				pick.rayInput.from = RE::hkVector4(a_from.x * scale, a_from.y * scale, a_from.z * scale, 0.0f);
				pick.rayInput.to = RE::hkVector4(a_target.x * scale, a_target.y * scale, a_target.z * scale, 0.0f);
				pick.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
				{
					RE::BSReadLockGuard lock(a_world.worldLock);
					a_world.PickObject(pick);
				}
				if (!pick.rayOutput.HasHit()) return true;
				const auto fraction = pick.rayOutput.hitFraction;
				if (length * (1.0f - fraction) <= 24.0f) return true;
				const auto hit = pick.rayOutput.rootCollidable ? RE::TESHavokUtilities::FindCollidableRef(*pick.rayOutput.rootCollidable) : nullptr;
				if (hit == a_ref) return true;
				if (hit && !hit->As<RE::Actor>()) {
					// a part of the bed placed as its own reference (bedding, a canopy, curtains): a small thing centred on the
					// bed. A wall is big and centred elsewhere, so a bed against the next room's wall stays out of sight.
					if (const auto r3d = hit->Get3D(); r3d && r3d->worldBound.center.GetDistance(a_bound.center) <= body &&
						r3d->worldBound.radius <= std::max(a_bound.radius, 24.0f) * 1.5f) return true;
				}
				if (!hit || !hit->As<RE::Actor>()) {
					if (a_blocker.empty())
						a_blocker = hit ? std::format("{:08X} at {:.0f}", hit->GetFormID(), length * fraction) : std::format("collision at {:.0f}", length * fraction);
					return false;
				}
				a_from = a_from + span * (fraction + 40.0f / length);   // on past the actor
			}
			if (a_blocker.empty()) a_blocker = "actors";
			return false;
		}

		// A clear line to a_ref's 3D from any of a_eyes (the search centre's eyes and waist, the player's eyes): to the
		// middle of its bound, to the top of it (a mattress seen over a footboard or a low wall) and to just above its
		// origin. A havok ray on the line-of-sight layer: walls, doors and other statics block it; an actor on the way
		// (the cast) doesn't count.
		bool InSight(RE::bhkWorld& a_world, const std::vector<RE::NiPoint3>& a_eyes, RE::TESObjectREFR* a_ref, std::string& a_blocker)
		{
			const auto root = a_ref->Get3D();
			if (!root) {
				a_blocker = "not loaded";
				return false;
			}
			const auto& bound = root->worldBound;
			auto top = bound.center;
			top.z += std::min(bound.radius * 0.5f, 40.0f);
			auto base = a_ref->GetPosition();
			base.z += 30.0f;
			for (const auto& eye : a_eyes)
				for (const auto& target : { bound.center, top, base })
					if (RayReaches(a_world, eye, target, a_ref, bound, a_blocker)) return true;
			return false;
		}

		// Furniture a_center can see (OStimVN.psc FindFurnitureNearOnFloor, the optional bed search): references whose
		// base is furniture within a_radius and, with a_sameFloor > 0, within that height of a_center, nearest first, each
		// with a clear line from a_center's (or the player's) eyes (InSight). A radius alone reaches through walls into the
		// next room. The script then checks OStim's furniture type and that it is free.
		std::vector<RE::TESObjectREFR*> FurnitureInSight(Tag*, RE::Actor* a_center, float a_radius, float a_sameFloor)
		{
			return Safe<std::vector<RE::TESObjectREFR*>>("FurnitureInSight", {}, [&] {
				std::vector<RE::TESObjectREFR*> out;
				const auto tes = RE::TES::GetSingleton();
				const auto cell = a_center ? a_center->GetParentCell() : nullptr;
				const auto world = cell ? cell->GetbhkWorld() : nullptr;
				if (!tes || !world || a_radius <= 0.0f) return out;
				const auto origin = a_center->GetPosition();
				std::vector<RE::NiPoint3> eyes;
				const auto addEyes = [&](RE::Actor* a_actor) {
					const auto at = a_actor->GetPosition();
					const auto height = a_actor->GetHeight();
					const float h = height > 0.0f ? height : 120.0f;
					eyes.push_back({ at.x, at.y, at.z + h * 0.9f });
					eyes.push_back({ at.x, at.y, at.z + h * 0.5f });
				};
				addEyes(a_center);
				if (const auto pc = RE::PlayerCharacter::GetSingleton(); pc && pc != a_center && pc->GetParentCell() == cell &&
					pc->GetPosition().GetDistance(origin) < 1000.0f && std::fabs(pc->GetPosition().z - origin.z) < 96.0f) addEyes(pc);
				std::vector<std::pair<float, RE::TESObjectREFR*>> seen;
				tes->ForEachReferenceInRange(a_center, a_radius, [&](RE::TESObjectREFR* a_ref) {
					const auto base = a_ref ? a_ref->GetBaseObject() : nullptr;
					if (!base || !base->Is(RE::FormType::Furniture) || a_ref->IsDisabled() || a_ref->IsDeleted()) return RE::BSContainer::ForEachResult::kContinue;
					const auto pos = a_ref->GetPosition();
					if (a_sameFloor > 0.0f && std::fabs(pos.z - origin.z) > a_sameFloor) {
						if (origin.GetDistance(pos) < 600.0f)
							logger::info("furniture search: {:08X} at {:.0f} is on another floor ({:.0f} units of height from {:08X})", a_ref->GetFormID(),
								origin.GetDistance(pos), pos.z - origin.z, a_center->GetFormID());
						return RE::BSContainer::ForEachResult::kContinue;
					}
					std::string blocker;
					if (InSight(*world, eyes, a_ref, blocker)) seen.emplace_back(origin.GetSquaredDistance(pos), a_ref);
					else logger::info("furniture search: {:08X} at {:.0f} out of sight of {:08X} ({})", a_ref->GetFormID(), origin.GetDistance(pos), a_center->GetFormID(), blocker);
					return RE::BSContainer::ForEachResult::kContinue;
				});
				std::ranges::sort(seen, {}, &std::pair<float, RE::TESObjectREFR*>::first);
				for (const auto& [_, ref] : seen) out.push_back(ref);
				return out;
			});
		}

		// SetNextFurniture / TakeNextFurniture: the caller's furniture for the next story start (OStimVN.psc StartAtDestination)
		std::mutex          g_nextFurnitureLock;
		RE::ObjectRefHandle g_nextFurniture;
		void SetNextFurniture(Tag*, RE::TESObjectREFR* a_ref)
		{
			std::scoped_lock l(g_nextFurnitureLock);
			g_nextFurniture = a_ref ? a_ref->CreateRefHandle() : RE::ObjectRefHandle();
			if (a_ref) logger::info("furniture: the next story start uses {:08X} when it fits", a_ref->GetFormID());
		}
		RE::TESObjectREFR* TakeNextFurniture(Tag*)
		{
			std::scoped_lock l(g_nextFurnitureLock);
			const auto ref = std::exchange(g_nextFurniture, RE::ObjectRefHandle()).get();
			return ref.get();
		}

		bool SetupFlag(Tag*, RE::BSFixedString a_id, RE::BSFixedString a_key, bool a_default)
		{
			return Safe("SetupFlag", a_default, [&] {
				const auto s = Scripts::Setup(a_id.c_str());
				IdIndex keys;
				for (const auto& [key, _] : s.items()) keys.Add(key);
				const auto flag = s.find(keys.Resolve(a_key.c_str()));
				return flag != s.end() && flag->is_boolean() ? flag->get<bool>() : a_default;
			});
		}

		// the character ids of the cast roles that must be present (not optional, not the player)
		std::vector<RE::BSFixedString> CastIds(Tag*, RE::BSFixedString a_id)
		{
			return Safe<std::vector<RE::BSFixedString>>("CastIds", {}, [&] {
				std::vector<RE::BSFixedString> out;
				const auto sc = Scripts::Get(a_id.c_str());
				if (!sc.is_object() || !sc.contains("cast") || !sc["cast"].is_object()) return out;
				for (auto& [role, c] : sc["cast"].items()) {
					if (!c.is_object() || role == "player" || (c.contains("optional") && c["optional"].is_boolean() && c["optional"].get<bool>())) continue;
					const auto id = c.contains("id") && c["id"].is_string() ? c["id"].get<std::string>() : std::string();
					if (!id.empty() && id != "player") out.emplace_back(id);
				}
				return out;
			});
		}

		std::vector<RE::Actor*> NearbyCharacters(Tag*, std::vector<RE::BSFixedString> a_ids, float a_radius)
		{
			std::vector<std::string> ids;
			for (const auto& s : a_ids)
				if (auto id = Quests::ResolveNearbyId(s.c_str()); !id.empty()) ids.push_back(std::move(id));
			return Scripts::NearbyCharacters(ids, a_radius > 0 ? a_radius : 2000.0f);
		}

		RE::BSFixedString CharacterId(Tag*, RE::Actor* a_actor) { return Characters::IdOf(a_actor); }

			// a watch story ("watch": true): the NPC thread started without the player (OStimVN.StartWatch)
			bool IsWatchScript(Tag*, RE::BSFixedString a_id) { return Scripts::IsWatch(a_id.c_str()); }
			// OThreadBuilder.Start answered this thread id for the run: the DLL follows the thread (SceneWatch.cpp BindWatch)
			void BindWatch(Tag*, std::int32_t a_thread, RE::BSFixedString a_run)
			{
				if (a_thread > 0) Scene::BindWatch(static_cast<std::uint32_t>(a_thread), a_run.c_str());
			}
			// the watch story's thread duration in minutes (setup.duration, default 120): OStim's NPC timer would end it at 5
			float WatchMinutes(Tag*, RE::BSFixedString a_id)
			{
				return Safe("WatchMinutes", 120.0f, [&] {
					const auto d = Scripts::Setup(a_id.c_str()).value("duration", json(120));
					return d.is_number() ? std::clamp(d.get<float>(), 1.0f, 600.0f) : 120.0f;
				});
			}

		bool FireQuestEvent(Tag*, RE::BSFixedString a_pack, RE::BSFixedString a_event)
		{
			return Quests::FireQuestEvent(a_pack.c_str(), a_event.c_str());
		}

		std::int32_t GetFlag(Tag*, RE::BSFixedString a_key) { return Scripts::GetFlag(a_key.c_str()); }
		void         SetFlag(Tag*, RE::BSFixedString a_key, std::int32_t a_value) { Scripts::SetFlag(a_key.c_str(), a_value); }

		std::int32_t GetRunResultFlag(Tag*, RE::BSFixedString a_payload, RE::BSFixedString a_key, std::int32_t a_fallback)
		{
			return Safe("GetRunResultFlag", a_fallback, [&] { return RunResult::ReadFlag(a_payload.c_str(), a_key.c_str(), a_fallback); });
		}

		RE::BSFixedString GetRunResultInfo(Tag*, RE::BSFixedString a_payload, RE::BSFixedString a_field)
		{
			return Safe("GetRunResultInfo", RE::BSFixedString(""), [&]() -> RE::BSFixedString {
				return RunResult::ReadInfo(a_payload.c_str(), a_field.c_str());
			});
		}
		RE::BSFixedString GetLastChoice(Tag*, RE::BSFixedString a_id) { return Scripts::LastChoice(a_id.c_str()); }
		RE::BSFixedString GetPlayingScript(Tag*) { return Scene::Active() ? Scene::CurrentScript() : std::string(); }
		// the version of this story (its main id or any version's id) that plays now, or ""
		RE::BSFixedString GetScriptVersion(Tag*, RE::BSFixedString a_id)
		{
			const auto cur = Scene::Active() ? Scene::CurrentScript() : std::string();
			return !cur.empty() && Scripts::Story(cur) == Scripts::Story(a_id.c_str()) ? cur : std::string();
		}
		RE::BSFixedString GetScriptStory(Tag*, RE::BSFixedString a_id) { return Scripts::Get(a_id.c_str()).is_object() ? Scripts::Story(a_id.c_str()) : std::string(); }

		bool RegisterFunctions(RE::BSScript::IVirtualMachine* a_vm)
		{
			constexpr auto c = "OStimVN";
			a_vm->RegisterFunction("HasScript", c, HasScript);
			a_vm->RegisterFunction("ScriptStatus", c, ScriptStatus);
			a_vm->RegisterFunction("RememberQuestVersion", c, RememberQuestVersion);
			a_vm->RegisterFunction("SetPendingScript", c, SetPendingScript);
			a_vm->RegisterFunction("StartBlocker", c, StartBlocker);
			a_vm->RegisterFunction("StartRefused", c, StartRefused);
			a_vm->RegisterFunction("DestinationRefused", c, DestinationRefused);
			a_vm->RegisterFunction("ClearPendingScript", c, ClearPendingScript);
			a_vm->RegisterFunction("ThreadState", c, ThreadState);
			a_vm->RegisterFunction("Log", c, Log);
			a_vm->RegisterFunction("PickVersion", c, PickVersion);
			a_vm->RegisterFunction("PickVersionExcept", c, PickVersionExcept);
			a_vm->RegisterFunction("GetScriptVersion", c, GetScriptVersion);
			a_vm->RegisterFunction("GetScriptStory", c, GetScriptStory);
			a_vm->RegisterFunction("CheckScriptGame", c, CheckScriptGame);
			a_vm->RegisterFunction("OrderActors", c, OrderActors);
			a_vm->RegisterFunction("DominantActors", c, DominantActors);
			a_vm->RegisterFunction("StartSceneOf", c, StartSceneOf);
			a_vm->RegisterFunction("StartSceneFitsFurniture", c, StartSceneFitsFurniture);
			a_vm->RegisterFunction("FurnitureType", c, FurnitureType);
			a_vm->RegisterFunction("FurnitureRadius", c, FurnitureRadius);
			a_vm->RegisterFunction("FurnitureInSight", c, FurnitureInSight);
			a_vm->RegisterFunction("SetNextFurniture", c, SetNextFurniture);
			a_vm->RegisterFunction("TakeNextFurniture", c, TakeNextFurniture);
			a_vm->RegisterFunction("RequiredFurniture", c, RequiredFurniture);
			a_vm->RegisterFunction("SetupFlag", c, SetupFlag);
			a_vm->RegisterFunction("CastIds", c, CastIds);
			a_vm->RegisterFunction("NearbyCharacters", c, NearbyCharacters);
			a_vm->RegisterFunction("CharacterId", c, CharacterId);
				a_vm->RegisterFunction("IsWatchScript", c, IsWatchScript);
				a_vm->RegisterFunction("BindWatch", c, BindWatch);
				a_vm->RegisterFunction("WatchMinutes", c, WatchMinutes);
			a_vm->RegisterFunction("FireQuestEvent", c, FireQuestEvent);
			a_vm->RegisterFunction("GetFlag", c, GetFlag);
			a_vm->RegisterFunction("SetFlag", c, SetFlag);
			a_vm->RegisterFunction("GetRunResultFlag", c, GetRunResultFlag);
			a_vm->RegisterFunction("GetRunResultInfo", c, GetRunResultInfo);
			a_vm->RegisterFunction("GetLastChoice", c, GetLastChoice);
			a_vm->RegisterFunction("GetPlayingScript", c, GetPlayingScript);
			logger::info("papyrus: OStimVN natives registered");
			return true;
		}
	}

	void Register()
	{
		if (const auto p = SKSE::GetPapyrusInterface(); !p || !p->Register(RegisterFunctions)) logger::error("papyrus: could not register OStimVN natives");
	}
}
