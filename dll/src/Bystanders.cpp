// The only persistent state is Skyrim's own quest and aliases. Stopping the quest removes its AI orders
// even when an affected NPC unloaded or the loaded save has no SKSE co-save. We never edit the NPC.
#include "Settings.h"
#include "Bystanders.h"
#include "Scene.h"
#include "Scripts.h"
#include "Characters.h"
#include "BystanderPolicy.h"
#include "IdIndex.h"

namespace OSV::Bystanders
{
	namespace
	{
		constexpr RE::FormID kQuest = 0x80C;  // OSV_PrivacyQuest in OStimVN.esp (tools/build-follow-plugin.js)
		Session g_session;
		std::string g_story;
		RE::FormID g_lastCell = 0;
		std::vector<RE::ActorHandle> g_cast;
		std::set<std::string> g_namedCast;

		RE::TESQuest* Quest()
		{
			const auto data = RE::TESDataHandler::GetSingleton();
			return data ? data->LookupForm<RE::TESQuest>(kQuest, "OStimVN.esp") : nullptr;
		}

		bool True(const json& a_story, const char* a_key)
		{
			const auto value = a_story.find(a_key);
			return value != a_story.end() && value->is_boolean() && value->get<bool>();
		}

		bool Public(const json& a_story)
		{
			if (True(a_story, "public") || True(a_story, "watch")) return true;
			const auto cast = a_story.find("cast");
			return cast != a_story.end() && cast->is_object() &&
				std::ranges::any_of(cast->items(), [](const auto& role) { return AudienceRole(FoldId(role.key())); });
		}

		bool OtherQuestAlias(RE::Actor* a_actor, const RE::TESQuest* a_ours)
		{
			const auto aliases = a_actor->extraList.GetByType<RE::ExtraAliasInstanceArray>();
			if (!aliases) return false;
			const RE::BSReadLockGuard lock(aliases->lock);
			return std::ranges::any_of(aliases->aliases, [&](const auto* entry) {
				return entry && entry->quest && entry->quest != a_ours;
			});
		}

		bool Threat(RE::Actor* a_actor, RE::Actor* a_player)
		{
			return !a_actor->IsDead() && !a_actor->IsDisabled() &&
				(a_actor->IsInCombat() || a_actor->IsHostileToActor(a_player));
		}

		bool OStimNetSpectator(RE::Actor* a_actor, const RE::TESPackage* a_package)
		{
			// The plugin is optional. These are the factions and overrides set by TTON_Spectators.psc.
			static const auto data = RE::TESDataHandler::GetSingleton();
			constexpr auto plugin = "TT_OStimNet.esp";
			static const auto spectator = data ? data->LookupForm<RE::TESFaction>(0x8, plugin) : nullptr;
			static const auto fleeing = data ? data->LookupForm<RE::TESFaction>(0x2, plugin) : nullptr;
			static const std::array packages{
				data ? data->LookupForm<RE::TESPackage>(0x7, plugin) : nullptr,
				data ? data->LookupForm<RE::TESPackage>(0x5, plugin) : nullptr,
				data ? data->LookupForm<RE::TESPackage>(0x3, plugin) : nullptr,
			};
			return (spectator && a_actor->IsInFaction(spectator)) ||
				(fleeing && a_actor->IsInFaction(fleeing)) ||
				(a_package && std::ranges::find(packages, a_package) != packages.end());
		}

		Protection Protect(RE::Actor* a_actor, RE::PlayerCharacter* a_player, const RE::TESQuest* a_ours)
		{
			const auto race = a_actor->GetRace();
			const auto npc = RE::TESForm::LookupByID<RE::BGSKeyword>(0x13794);  // ActorTypeNPC
			const auto package = a_actor->GetCurrentPackage();
			const auto proc = package ? package->procedureType.get() : RE::PACKAGE_PROCEDURE_TYPE::kNone;
			const auto topics = RE::MenuTopicManager::GetSingleton();
			return {
				.cast = a_actor == a_player || std::ranges::find(g_cast, a_actor->GetHandle()) != g_cast.end() ||
					(!g_namedCast.empty() && g_namedCast.contains(FoldId(Characters::IdOf(a_actor)))) || Scene::InAnyThread(a_actor),
				.follower = Scripts::IsFollower(a_actor) || a_actor->IsSummoned() || (package && package->packData.packType.get() == RE::PACKAGE_TYPE::kFollow) ||
					proc == RE::PACKAGE_PROCEDURE_TYPE::kFollowWithEscort || proc == RE::PACKAGE_PROCEDURE_TYPE::kFollowWithoutEscort,
				.spectator = OStimNetSpectator(a_actor, package),
				.currentSpeaker = topics && topics->IsCurrentSpeaker(a_actor->GetHandle()),
				.sceneOrAlias = a_actor->GetCurrentScene() || a_actor->IsTalking() || proc == RE::PACKAGE_PROCEDURE_TYPE::kGreet ||
					a_actor->GetActorRuntimeData().boolBits.any(RE::Actor::BOOL_BITS::kForceGreetingPlayer) || OtherQuestAlias(a_actor, a_ours),
				.essentialOrProtected = a_actor->IsEssential() || a_actor->IsProtected(),
				.child = a_actor->IsChild(),
				.guard = a_actor->IsGuard(),
				.horseOrCreature = a_actor->IsHorse() || !npc || !race || !race->HasKeyword(npc),
				.combatOrHostile = Threat(a_actor, a_player),
			};
		}

		std::array<RE::ObjectRefHandle, kSlots> Occupants(const RE::TESQuest* a_quest)
		{
			std::array<RE::ObjectRefHandle, kSlots> occupants;
			for (std::uint32_t i = 0; i < occupants.size(); ++i) occupants[i] = a_quest->GetAliasedRef(i);
			return occupants;
		}

		void StopQuest(RE::TESQuest* a_quest, const std::array<RE::ObjectRefHandle, kSlots>& a_occupants)
		{
			a_quest->Stop();
			for (const auto& handle : a_occupants) {
				const auto ref = handle.get();
				const auto actor = ref ? ref->As<RE::Actor>() : nullptr;
				if (actor && actor->Is3DLoaded()) actor->EvaluatePackage();
			}
		}

		void StopOrders()
		{
			g_session.End();
			const auto quest = Quest();
			if (quest && quest->IsEnabled()) StopQuest(quest, Occupants(quest));
		}

		void Begin(const std::string& a_story)
		{
			const auto story = Scripts::Get(a_story);
			g_story = a_story;
			g_session.Start(GetSettings().privateBystanders, !story.is_object() || Public(story));
			if (!g_session.Active()) return;
			for (const auto actor : Scene::Actors()) g_cast.push_back(actor->GetHandle());
			if (const auto cast = story.find("cast"); cast != story.end() && cast->is_object()) {
				for (const auto& role : *cast) {
					if (!role.is_object()) continue;
					if (const auto id = role.find("id"); id != role.end() && id->is_string())
						g_namedCast.insert(FoldId(id->get_ref<const std::string&>()));
				}
			}
		}
	}

	void Tick(const std::string& a_playingStory)
	{
		// PlayingScript covers a normal run and a replay. A release after combat keeps g_story
		// until that run ends, so the next poll cannot start the same orders again.
		if (a_playingStory != g_story) {
			Release();
			if (!a_playingStory.empty()) Begin(a_playingStory);
		}
		if (!g_session.Active()) return;
		const auto quest = Quest();
		const auto player = RE::PlayerCharacter::GetSingleton();
		const auto processes = RE::ProcessLists::GetSingleton();
		const auto cell = player ? player->GetParentCell() : nullptr;
		if (!GetSettings().privateBystanders || !quest || !processes || !cell || player->IsDead()) {
			StopOrders();
			return;
		}
		if (quest->IsStopping()) return;

		const auto world = player->GetWorldspace();
		const auto radius = static_cast<float>(GetSettings().bystanderRadius);
		const auto sameArea = [world, cell](const RE::TESObjectREFR* a_ref) {
			return a_ref->GetWorldspace() == world && (world || a_ref->GetParentCell() == cell);
		};
		const auto distanceToPlayer = [player](const RE::TESObjectREFR* a_ref) {
			return a_ref->GetPosition().GetDistance(player->GetPosition());
		};

		const auto previousCell = std::exchange(g_lastCell, cell->GetFormID());
		const bool changedCell = previousCell && previousCell != g_lastCell;
		auto occupants = quest->IsEnabled() ? Occupants(quest) : decltype(Occupants(quest)){};
		const bool hasFreeSlot = std::ranges::find(occupants, RE::ObjectRefHandle{}) != occupants.end();
		std::vector<std::pair<float, RE::ActorHandle>> nearby;
		bool threat = player->IsInCombat();
		processes->ForEachHighActor([&](RE::Actor* actor) {
			using Result = RE::BSContainer::ForEachResult;
			if (!actor || actor == player || actor->IsDead() || actor->IsDisabled() ||
				!sameArea(actor)) return Result::kContinue;
			const auto distance = distanceToPlayer(actor);
			if (distance > radius) return Result::kContinue;
			threat = threat || Threat(actor, player);
			if (threat) return Result::kStop;
			if (hasFreeSlot) nearby.emplace_back(distance, actor->GetHandle());
			return Result::kContinue;
		});

		const bool protectedOccupant = std::ranges::any_of(occupants, [&](const auto& handle) {
			const auto ref = handle.get();
			const auto actor = ref ? ref->As<RE::Actor>() : nullptr;
			return actor && !Protect(actor, player, quest).Eligible();
		});
		if (!g_session.Continue(true, threat, protectedOccupant)) {
			logger::info("privacy: released bystanders ({})", threat ? "nearby threat" : "actor became protected");
			StopOrders();
			return;
		}

		if (changedCell && std::ranges::any_of(occupants, [&](const auto& handle) {
				if (!handle) return false;
				const auto ref = handle.get();
				return !ref || !sameArea(ref.get()) || distanceToPlayer(ref.get()) > radius;
			})) {
			// Let Skyrim clear all aliases together. The next poll fills them with nearby actors
			// once the quest has stopped, without altering any other quest's aliases or AI.
			StopQuest(quest, occupants);
			return;
		}
		if (nearby.empty()) return;
		std::ranges::sort(nearby, {}, &decltype(nearby)::value_type::first);
		for (const auto& [_, handle] : nearby) {
			const auto slot = std::ranges::find(occupants, RE::ObjectRefHandle{});
			if (slot == occupants.end()) break;
			const RE::ObjectRefHandle refHandle(handle);
			if (std::ranges::find(occupants, refHandle) != occupants.end()) continue;
			const auto actor = handle.get();
			if (!actor || !actor->Is3DLoaded() || !Protect(actor.get(), player, quest).Eligible()) continue;
			if (!quest->IsEnabled() && !quest->Start()) {
				StopOrders();
				break;
			}
			if (!quest->IsEnabled() || quest->IsStarting()) break;
			const auto index = static_cast<std::uint32_t>(slot - occupants.begin());
			quest->ForceRefIntoAlias(index, actor.get());
			*slot = quest->GetAliasedRef(index);
			if (*slot == refHandle) actor->EvaluatePackage(true);
		}
	}

	void Release()
	{
		StopOrders();
		g_story.clear();
		g_lastCell = 0;
		g_cast.clear();
		g_namedCast.clear();
	}
}
