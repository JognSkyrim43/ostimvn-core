// Story-giver markers (QuestGiverMarkers): a small marker floats above each NPC near the player whose dialogue would
// show a [VN] start line now (a Talk to start of a quests.json whose quest runs and whose line's conditions pass:
// Quests::OffersTalkStart, the same test the start itself makes). Checked every 1.5 s on the game thread, for actors
// in high process within kRange of the player.
//
// The marker is a model attached to the actor's own 3D (a child of its root node, raised to just above the head), so
// it moves with them and leaves with their 3D; nothing is placed in the world and nothing is saved. The model is
// QuestGiverMarkerModel (a path under meshes; OStim VN's heart when its files are installed), else a soft vanilla
// glow. It is scaled to kSize whatever its own size. Hidden during the player's OStim scenes and for actors in any
// OStim scene.
#include "Settings.h"
#include "GiverMarkers.h"
#include "Quests.h"
#include "Scene.h"

namespace OSV::GiverMarkers
{
	namespace
	{
		constexpr const char* kNode = "OSVGiverMarker";
		constexpr const char* kFallback = "effects\\ambient\\fxglowfillroundmid.nif";
		constexpr float       kRange = 3000.0f;   // game units from the player
		constexpr float       kSize = 6.0f;       // the marker's bounding radius, game units
		constexpr float       kAboveHead = 22.0f;

		std::vector<RE::ActorHandle> g_marked;     // game thread
		RE::NiPointer<RE::NiNode>    g_model;      // the loaded model, cloned per actor
		std::string                  g_modelPath;  // what g_model was loaded from

		RE::NiNode* Root(RE::Actor* a_actor)
		{
			const auto obj = a_actor ? a_actor->Get3D(false) : nullptr;
			return obj ? obj->AsNode() : nullptr;
		}

		RE::NiPointer<RE::NiNode> Load(const std::string& a_path)
		{
			RE::NiPointer<RE::NiNode> out;
			const RE::BSModelDB::DBTraits::ArgsType args{};
			if (RE::BSModelDB::Demand(a_path.c_str(), out, args) != RE::BSResource::ErrorCode::kNone) out.reset();
			return out;
		}

		RE::NiNode* Model()
		{
			const auto& want = GetSettings().questGiverMarkerModel;
			if (g_model && g_modelPath == want) return g_model.get();
			g_modelPath = want;
			g_model = want.empty() ? nullptr : Load(want);
			if (g_model) logger::info("giver markers: model {}", want);
			else {
				g_model = Load(kFallback);
				logger::info("giver markers: {} is not installed; a vanilla glow ({}) instead{}", want.empty() ? "(no model set)" : want, kFallback,
					g_model ? "" : ", which did not load either: no markers");
			}
			return g_model.get();
		}

		float HeadHeight(RE::Actor* a_actor, RE::NiNode* a_root)
		{
			if (const auto head = a_root->GetObjectByName("NPC Head [Head]"))
				return head->world.translate.z - a_root->world.translate.z + kAboveHead;
			return a_actor->GetHeight() + kAboveHead * 0.5f;
		}

		void Remove(RE::Actor* a_actor)
		{
			if (const auto root = Root(a_actor))
				if (const auto node = root->GetObjectByName(kNode)) root->DetachChild(node);
		}

		void Place(RE::Actor* a_actor)
		{
			const auto root = Root(a_actor);
			if (!root) return;
			auto       marker = root->GetObjectByName(kNode);
			if (!marker) {
				const auto model = Model();
				const auto clone = model ? model->Clone() : nullptr;
				const auto node = clone ? clone->AsNode() : nullptr;
				if (!node) return;
				node->name = kNode;
				node->local = {};
				RE::NiUpdateData ud;
				node->Update(ud);
				const float radius = node->worldBound.radius;
				node->local.scale = radius > 0.01f ? std::clamp(kSize / radius, 0.01f, 10.0f) : 1.0f;
				root->AttachChild(node, true);
				marker = node;
			}
			// the root may be scaled (the actor's size): the offset is in its space
			const float scale = root->world.scale > 0.01f ? root->world.scale : 1.0f;
			marker->local.translate = { 0.0f, 0.0f, HeadHeight(a_actor, root) / scale };
			RE::NiUpdateData ud;
			marker->Update(ud);
		}

		bool Wanted(RE::Actor* a_actor, const RE::NiPoint3& a_player)
		{
			return a_actor && !a_actor->IsPlayerRef() && a_actor->Is3DLoaded() && !a_actor->IsDisabled() && !a_actor->IsDead() &&
				a_actor->GetPosition().GetDistance(a_player) <= kRange && !Scene::InAnyThread(a_actor) && Quests::OffersTalkStart(a_actor);
		}

		void Update()
		{
			const auto pc = RE::PlayerCharacter::GetSingleton();
			const auto lists = RE::ProcessLists::GetSingleton();
			std::vector<RE::ActorHandle> want;
			const bool on = GetSettings().questGiverMarkers, ready = pc && pc->Is3DLoaded() && lists, scene = Scene::PlayerThreadRunning();
			std::size_t seen = 0;
			if (on && ready && !scene) {
				const auto at = pc->GetPosition();
				for (auto& h : lists->highActorHandles)
					if (const auto a = h.get(); a) {
						++seen;
						if (Wanted(a.get(), at)) want.push_back(h);
					}
			}
			static std::string s_last;
			const auto state = fmt::format("on {}, world {}, scene {}, {} high-process actors, {} offer", on, static_cast<bool>(ready), scene, seen, want.size());
			if (state != s_last) logger::info("giver markers: {}", state);
			s_last = state;
			for (const auto& h : g_marked)
				if (std::ranges::find(want, h) == want.end())
					if (const auto a = h.get()) Remove(a.get());
			for (const auto& h : want)
				if (const auto a = h.get()) Place(a.get());
			if (want.size() != g_marked.size()) logger::info("giver markers: {} marked", want.size());
			g_marked = std::move(want);
		}
	}

	void Start()
	{
		static std::atomic<bool> started{ false };
		if (started.exchange(true)) return;
		logger::info("giver markers: checking every 1.5 s");
		std::thread([]() {
			for (;;) {
				std::this_thread::sleep_for(std::chrono::milliseconds(1500));
				SKSE::GetTaskInterface()->AddTask([]() { Update(); });
			}
		}).detach();
	}

	void Reset()
	{
		g_marked.clear();   // a load: the actors' 3D (and the markers in it) is new
	}
}
