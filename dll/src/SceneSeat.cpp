// OSV::Scene: the player's seat in a watch story (docs/api.md section 12, "Seat and focus").
//
// A watch story with `setup.seat` (who: "player") seats the player near the NPC thread once the watch has bound: the
// player alone in their own OStim thread (0), on a chair (then a bench) found near the cast, started with OStim's C++
// ThreadBuilder (no auto mode, no undressing, metadata osv:seat:<run>). Both threads run side by side.
//  - The seat's start event is classified before the watch is abandoned (Scene.cpp OnStart): a start while a seat is
//    pending is read by its metadata; osv:seat:<run> is ours (SeatStarted binds it), anything else is another mod's
//    player scene and ends the watch as before. The player climax guard follows the seat's thread generation from the
//    start event on (OStim would end the seat ~4 s after the player's climax), as it follows a player story's.
//  - The seat's node changes only refresh the page (no chain step); its end is ours (no player scene end).
//  - Every watch ending (leave, the end, lost sight, a fight, a join, a load) stops the seat first (SeatTeardown).
//  - Without a free chair or bench the player stands and watches (`required: true`: the watch ends instead). A seat
//    that doesn't start within 5 s: the same.
// Deadlock rule: nothing here runs inside an OStim callback; OStim's events reach it through the SKSE task queue.
#include "SceneInternal.h"

namespace OSV::Scene
{
	namespace
	{
		using Clock = std::chrono::steady_clock;
		using Var = RE::BSScript::Variable;
		constexpr int         kSeatBindMs = 5000;
		constexpr int         kLateMs = 10000;
		constexpr float       kSeatRadius = 1500.0f;
		constexpr float       kWiderSearch = 1.5f;   // setup.seat.summon: the radius of the last look for a chair
		constexpr const char* kMetaSeat = "osv:seat:";
		constexpr std::uint32_t kTopMask = 0x00000004 | 0x00010000 | 0x00020000 | 0x04000000 | 0x08000000;   // overlay/js/clothes.js PARTS.top
		constexpr std::uint32_t kBottomMask = 0x00080000 | 0x00400000 | 0x00800000 | 0x01000000;             // ... PARTS.bottom

		std::uint64_t g_seatSeq = 0;

		class VarCallback : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit VarCallback(std::function<void(Var)> a_then) :
				_then(std::move(a_then)) {}
			void operator()(Var a_result) override
			{
				SKSE::GetTaskInterface()->AddTask([then = _then, r = std::move(a_result)]() { then(r); });
			}
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::function<void(Var)> _then;
		};

		template <class... Args>
		bool CallPapyrus(const char* a_cls, const char* a_fn, std::function<void(Var)> a_then, Args... a_args)
		{
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!a_then) a_then = [](Var) {};
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new VarCallback(std::move(a_then)) };
			const auto args = RE::MakeFunctionArguments(std::move(a_args)...);
			return vm && vm->DispatchStaticCall(a_cls, a_fn, args, cb);
		}

		RE::TESObjectREFR* RefOf(const Var& a_v)
		{
			if (a_v.IsNoneObject() || !a_v.IsObject() || !a_v.GetObject()) return nullptr;
			return a_v.Unpack<RE::TESObjectREFR*>();
		}

		bool Current(std::uint64_t a_seq) { return g_seat.seq == a_seq && g_watch && g_active.load() && g_epoch.load() == g_seat.epoch; }

		long long SinceStart() { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - g_seat.startAt).count(); }

		// "M" or "F": the player's slot as OStim fills it (a female with a schlong in the male role counts as M)
		char PlayerSex()
		{
			const auto pc = RE::PlayerCharacter::GetSingleton();
			return pc && SlotSex(pc) == 'F' ? 'F' : 'M';
		}

		std::string PickScene(const json& a_scene) { return PickSeatScene(a_scene, PlayerSex()); }

		// undress / dress: true or "all" (everything), "top", "bottom", or a list of those -> OActor's mask (0 = all)
		std::optional<std::uint32_t> ClothesMask(const json& a_v)
		{
			if (a_v.is_boolean()) return a_v.get<bool>() ? std::optional<std::uint32_t>(0) : std::nullopt;
			const auto part = [](const std::string& a_p) -> std::optional<std::uint32_t> {
				if (a_p == "all") return 0u;
				if (a_p == "top") return kTopMask;
				if (a_p == "bottom") return kBottomMask;
				return std::nullopt;
			};
			if (a_v.is_string()) return part(a_v.get<std::string>());
			if (!a_v.is_array()) return std::nullopt;
			std::uint32_t mask = 0;
			for (const auto& p : a_v) {
				const auto m = p.is_string() ? part(p.get<std::string>()) : std::nullopt;
				if (!m) return std::nullopt;
				if (*m == 0) return 0u;
				mask |= *m;
			}
			return mask ? std::optional<std::uint32_t>(mask) : std::nullopt;
		}

		bool PlayerClothes(const json& a_value, bool a_dress) { return SeatClothes(RE::PlayerCharacter::GetSingleton(), a_value, a_dress); }

		// the seat's camera: what the beat or the player chose (the NPCs by default)
		void ApplyFocus()
		{
			Camera::SeatFocus(g_seat.watchThread, g_seat.focus == "seat", g_seat.scene);
		}

		// no seat: the player stands and watches (the plain watch camera), or with required: true the watch ends
		void NoSeat(const char* a_why, bool a_tell)
		{
			const bool required = g_seat.setup.value("required", false);
			const auto watch = g_seat.watchThread;
			g_seat.phase = SeatPhase::None;
			++g_seat.seq;
			Camera::SeatEnd(true);
			ReleaseSeatChair();
			if (required) {
				logger::warn("seat: {}; the story needs the seat (setup.seat.required): the watch ends", a_why);
				Notify("There's no free seat to watch from.");
				TeardownWatch("no seat (setup.seat.required)", false, true, false);
				return;
			}
			logger::info("seat: {}; you stand and watch", a_why);
			if (a_tell) Notify("You stay standing.");
			Camera::WatchBegin(watch);
			Push("seat none", true);
		}

		void Start(std::uint64_t a_seq, RE::TESObjectREFR* a_chair, const std::string& a_type)
		{
			const auto pc = RE::PlayerCharacter::GetSingleton();
			if (!Current(a_seq) || !pc || !g_thread) return;
			if (g_thread->IsThreadValid(0) || InAnyThread(pc)) return NoSeat("the player is in another scene", true);
			const auto scene = PickScene(g_seat.setup.contains("scene") ? g_seat.setup["scene"] : json());
			std::vector<void*> list{ pc };
			const auto b = g_threads->createThreadBuilder(1, list.data());
			if (!b) return NoSeat("OStim refused the player for a seat (createThreadBuilder)", true);
			b->setFurniture(a_chair);
			if (!scene.empty()) {
				const auto spelled = SceneSpelling(scene);
				if (spelled.empty() || !b->setStartingNodeSafe(spelled.c_str())) {
					b->cancel();
					return NoSeat(spelled.empty() ? ("OStim doesn't know the seat scene " + scene).c_str()
						: ("the seat scene " + scene + " doesn't fit the player on a " + a_type).c_str(), true);
				}
			}
			b->noAutoMode();
			b->noUndressing();
			b->setMetadataCSV((std::string(kMetaSeat) + g_seat.run + ",ostimnet:ignore").c_str());
			g_seat.phase = SeatPhase::Pending;
			g_seat.furniture = a_type;
			g_seat.chair = a_chair->CreateRefHandle();
			g_seat.startAt = Clock::now();
			const auto id = b->start();   // the thread goes live (its start event) about 0.7 s later
			const auto from = Actors();
			logger::info("seat: start: the player on {} {:08X} ({:.0f} units from the scene), scene {} -> thread {}", a_type, a_chair->GetFormID(),
				from.empty() ? -1.0f : from.front()->GetPosition().GetDistance(a_chair->GetPosition()), scene.empty() ? "(OStim's pick)" : scene, id);
			if (id < 0) return NoSeat("OStim could not start the seat", true);
			std::thread([a_seq]() {
				std::this_thread::sleep_for(std::chrono::milliseconds(kSeatBindMs));
				SKSE::GetTaskInterface()->AddTask([a_seq]() {
					if (g_seat.seq != a_seq || g_seat.phase != SeatPhase::Pending) return;
					g_seat.lateUntil = Clock::now() + std::chrono::milliseconds(kLateMs);
					if (Current(a_seq)) NoSeat("no seat within 5 s", true);
					else g_seat.phase = SeatPhase::None;
				});
			}).detach();
		}

		void Claim(std::uint64_t a_seq, RE::TESObjectREFR* a_chair, const std::string& a_type)
		{
			g_seat.phase = SeatPhase::Claim;
			const auto handle = a_chair->CreateRefHandle();
			Camera::SeatClaim([a_seq, handle, a_type](bool) {
				const auto chair = handle.get();
				if (!Current(a_seq)) return Camera::SeatEnd(true);
				if (!chair) return NoSeat("the seat is gone", true);
				Start(a_seq, chair.get(), a_type);
			});
		}

		// chair, then bench (OStim's "chair" search never yields a bench); the main scene's own furniture is skipped.
		// With setup.seat.summon, a chair a little past the radius is looked for once more before one is conjured: the U
		// playtest's 07b placed its chair 345 units from its marker and searched 400, but OStim set the scene 118 units off
		// the marker, the chair was 458 away and a chair was conjured inside the candle circle.
		void Search(std::uint64_t a_seq, std::vector<std::string> a_types, std::size_t a_i, RE::FormID a_mainFurniture, bool a_wide = false)
		{
			if (!Current(a_seq)) return;
			const auto cast = Actors();
			RE::TESObjectREFR* center = cast.empty() ? static_cast<RE::TESObjectREFR*>(RE::PlayerCharacter::GetSingleton()) : cast.front();
			const float maxRadius = static_cast<float>(GetSettings().watchDistance);
			const float setRadius = std::min(static_cast<float>(g_seat.setup.value("radius", static_cast<double>(kSeatRadius))), maxRadius);
			const float radius = a_wide ? std::min(setRadius * kWiderSearch, maxRadius) : setRadius;
			if (a_i >= a_types.size()) {
				const bool summon = g_seat.setup.value("summon", false);
				if (summon && !a_wide && radius < maxRadius) {
					logger::info("seat: no free seat within {:.0f} units; a chair within {:.0f} before one is conjured", radius,
						std::min(setRadius * kWiderSearch, maxRadius));
					return Search(a_seq, { "chair" }, 0, a_mainFurniture, true);
				}
				// setup.seat.summon: no free seat near, a chair is conjured for the player
				if (summon) {
					if (const auto chair = SummonSeatChair(center)) return Claim(a_seq, chair, "chair");
					logger::warn("seat: a chair could not be conjured");
				}
				return NoSeat("no free seat nearby", true);
			}
			const auto type = a_types[a_i];
			const auto found = [a_seq, a_types, a_i, a_mainFurniture, type, a_wide](Var a_r) {
				if (!Current(a_seq)) return;
				const auto ref = RefOf(a_r);
				if (!ref || ref->GetFormID() == a_mainFurniture) {
					logger::info("seat: no free {} found{}{}", type, a_wide ? " in the wider search" : "", ref ? " (only the scene's own)" : "");
					return Search(a_seq, a_types, a_i + 1, a_mainFurniture, a_wide);
				}
				logger::info("seat: found {} {:08X}{}", type, ref->GetFormID(), a_wide ? " (the wider search)" : "");
				Claim(a_seq, ref, type);
			};
			if (!CallPapyrus("OFurniture", "FindFurnitureOfType", found, RE::BSFixedString(type), static_cast<RE::TESObjectREFR*>(center), float{ radius }, float{ 0.0f }))
				NoSeat("OFurniture.FindFurnitureOfType could not be called", true);
		}

		// a seat speed: OStim's speeds are indices into the scene's list (0 = the first); past the last one OStim refuses it,
		// so the last one is set and the log says so
		std::string SetSeatSpeed(int a_want)
		{
			const int max = std::max(0, g_thread->GetMaxSpeed(0));
			const int speed = std::clamp(a_want, 0, max);
			if (g_thread->SetSpeed(0, speed) != TA::APIResult::OK) return "speed " + std::to_string(a_want) + " refused by OStim";
			if (speed == a_want) return "speed " + std::to_string(speed);
			return fmt::format("speed {} is past the last speed of {} ({}): {}", a_want, Str(g_thread->GetCurrentSceneID(0)), max, speed);
		}

		void Bound(std::uint32_t a_id)
		{
			g_seat.phase = SeatPhase::Bound;
			g_seat.lateUntil.reset();
			g_seat.scene = Str(g_thread->GetCurrentSceneID(a_id));
			const auto chair = g_seat.chair.get();
			logger::info("seat: bound: thread {}, the player on {} {:08X}, scene {} ({} ms after the start)", a_id, g_seat.furniture,
				chair ? chair->GetFormID() : 0, g_seat.scene, SinceStart());
			if (const auto it = g_seat.setup.find("undress"); it != g_seat.setup.end() && !(it->is_boolean() && !it->get<bool>()))
				PlayerClothes(*it, false);
			ApplyFocus();
			Push("seat bound", true);
		}
	}

	namespace detail
	{
		// a scene id, or { "M": id, "F": id }: the sex picks (the other one when that is missing)
		std::string PickSeatScene(const json& a_scene, char a_sex)
		{
			if (a_scene.is_string()) return a_scene.get<std::string>();
			if (!a_scene.is_object()) return {};
			const std::string mine(1, a_sex == 'F' ? 'F' : 'M'), other = mine == "F" ? "M" : "F";
			if (const auto it = a_scene.find(mine); it != a_scene.end() && it->is_string()) return it->get<std::string>();
			if (const auto it = a_scene.find(other); it != a_scene.end() && it->is_string()) return it->get<std::string>();
			return {};
		}

		bool SeatClothes(RE::Actor* a_actor, const json& a_value, bool a_dress)
		{
			const auto mask = ClothesMask(a_value);
			const auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			RE::Actor* actor = a_actor;
			if (!mask || !vm || !actor) return false;
			const auto name = actor->IsPlayerRef() ? std::string("the player") : Str(actor->GetDisplayFullName());
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			bool sent;
			if (*mask == 0) {
				const auto args = RE::MakeFunctionArguments(std::move(actor));
				sent = vm->DispatchStaticCall("OActor", a_dress ? "Redress" : "Undress", args, none);
			} else {
				const auto args = RE::MakeFunctionArguments(std::move(actor), static_cast<std::int32_t>(*mask));
				sent = vm->DispatchStaticCall("OActor", a_dress ? "RedressPartial" : "UndressPartial", args, none);
			}
			logger::info("seat: {} {} ({}){}", a_dress ? "dress" : "undress", name, a_value.dump(), sent ? "" : ": OActor could not be called");
			return sent;
		}

		bool SeatBegin(std::uint32_t a_watchThread)
		{
			const auto sc = Scripts::Get(g_script);
			const auto setup = sc.is_object() && sc.contains("setup") && sc["setup"].is_object() ? sc["setup"] : json();
			const auto seat = setup.is_object() && setup.contains("seat") && setup["seat"].is_object() ? setup["seat"] : json();
			if (!seat.is_object() || seat.value("who", std::string("player")) != "player") return false;
			g_seat = {};
			g_seat.seq = ++g_seatSeq;
			g_seat.epoch = g_epoch.load();
			g_seat.watchThread = a_watchThread;
			g_seat.run = g_watchRun;
			g_seat.setup = seat;
			const auto furniture = seat.value("furniture", std::string("chair"));
			std::vector<std::string> types;
			if (furniture == "chair") types = { "chair", "bench" };
			else if (furniture == "bench") types = { "bench" };
			if (types.empty()) {
				logger::info("seat: {}: furniture {}: the player stands and watches", g_script, furniture);
				return false;
			}
			if (!g_threads) {
				logger::warn("seat: {}: OStim's plugin interface Threads (OStim 7.5.1+) is missing; the player stands and watches", g_script);
				if (seat.value("required", false)) NoSeat("no seat can start", true);
				return seat.value("required", false);
			}
			g_seat.phase = SeatPhase::Search;
			const auto seq = g_seat.seq;
			// the scene's own furniture is never the seat
			const auto withFurniture = [seq, types](Var a_r) {
				const auto ref = RefOf(a_r);
				Search(seq, types, 0, ref ? ref->GetFormID() : 0);
			};
			if (!CallPapyrus("OThread", "GetFurniture", withFurniture, static_cast<std::int32_t>(a_watchThread))) Search(seq, types, 0, 0);
			return true;
		}

		bool SeatExpects(std::uint32_t a_id)
		{
			if (a_id != 0) return false;
			return g_seat.phase == SeatPhase::Pending || (g_seat.lateUntil && Clock::now() < *g_seat.lateUntil);
		}

		void SeatStarting(std::uint64_t a_boundary)
		{
			// read before the generation moves (PlayingScript checks it): a playing story guards the seat from its start
			const bool playing = g_active.load() && !g_script.empty() && (g_replaying || g_storyLifetime.Playing(g_epoch.load()) == g_script);
			g_climaxThread = a_boundary;
			if (playing && Climax::StoryPlaying(a_boundary, true)) logger::info("seat: the climax guard follows the seat's start (generation {})", a_boundary);
		}

		bool SeatStarted(std::uint32_t a_id, bool a_metaOk, const std::vector<std::string>& a_meta)
		{
			bool ours = false, mine = false;
			for (const auto& m : a_meta) {
				const auto key = FoldId(m);
				if (!key.starts_with(kMetaSeat)) continue;
				ours = true;
				mine = mine || key == FoldId(std::string(kMetaSeat) + g_seat.run);
			}
			if (!a_metaOk || !ours) {
				if (g_seat.phase == SeatPhase::Pending) {
					logger::warn("seat: another player scene started while the seat was starting (metadata {}); the watch ends", a_metaOk ? "without osv:seat" : "unreadable");
					++g_seat.seq;
					g_seat.phase = SeatPhase::None;
					g_seat.lateUntil.reset();
					Camera::SeatEnd(true);
				}
				Climax::StoryPlaying(g_climaxThread, false);   // not ours: no guard on it
				return false;
			}
			TA::ActorData ad[8]{};
			const auto n = g_thread ? g_thread->GetActors(a_id, ad, 8) : 0;
			const auto pc = RE::PlayerCharacter::GetSingleton();
			const bool alone = n == 1 && pc && ad[0].formID == pc->GetFormID();
			if (mine && alone && g_seat.phase == SeatPhase::Pending && Current(g_seat.seq)) {
				Bound(a_id);
				return true;
			}
			// one of ours that is no longer wanted (the watch ended or it came too late): stopped, never a foreign scene
			logger::warn("seat: a seat thread started {} ({} actor(s)); it is stopped", mine ? "after the watch gave up on it" : "for another watch", n);
			if (g_scene) g_scene->StopScene(kPlugin, a_id);
			Climax::StoryPlaying(g_climaxThread, false);
			if (mine && g_seat.phase == SeatPhase::Pending) g_seat.phase = SeatPhase::None;
			return true;
		}

		bool SeatEnded(std::uint32_t a_id, std::uint64_t a_boundary)
		{
			if (a_id != 0 || (g_seat.phase != SeatPhase::Bound && g_seat.phase != SeatPhase::Closing)) return false;
			g_climaxThread = a_boundary;   // the watch's PlayingScript follows the generation
			const bool closing = g_seat.phase == SeatPhase::Closing;
			g_seat.phase = SeatPhase::None;
			++g_seat.seq;
			ReleaseSeatChair();
			if (closing) {
				logger::info("seat: ended ({})", g_seat.closeWhy);
				return true;
			}
			Camera::SeatEnd(true);
			if (const auto pc = RE::PlayerCharacter::GetSingleton(); pc && pc->IsInCombat() && Watching()) {
				// OStim ends the player's scene in a fight before our poll sees it: the watch ends as for any fight
				logger::info("seat: the seat scene ended in a fight (scene {})", g_seat.scene);
				Notify("A fight breaks out. You stop watching.");
				TeardownWatch("a fight started", false, true, false);
				return true;
			}
			logger::warn("seat: the seat scene ended while the watch runs (scene {}); you stand and watch on", g_seat.scene);
			if (Watching()) {
				Camera::WatchBegin(g_seat.watchThread);
				Push("seat ended", true);
			}
			return true;
		}

		bool SeatNode(std::uint32_t a_id)
		{
			if (a_id != 0 || g_seat.phase == SeatPhase::None) return false;
			if (g_seat.phase == SeatPhase::Bound && g_thread) {
				const auto scene = Str(g_thread->GetCurrentSceneID(a_id));
				if (!scene.empty() && scene != g_seat.scene) {
					g_seat.scene = scene;
					logger::info("seat: scene -> {}", scene);
				}
				// the beat's speed, now that a scene runs again (a navigation can pass through a transition first)
				if (g_seat.pendingSpeed && !g_thread->IsTransition(a_id))
					logger::info("seat: {}", SetSeatSpeed(*std::exchange(g_seat.pendingSpeed, std::nullopt)));
				Push("seat node", true);
			}
			return true;
		}

		bool SeatHolds(std::uint32_t a_id)
		{
			return a_id == 0 && (g_seat.phase == SeatPhase::Pending || g_seat.phase == SeatPhase::Bound || g_seat.phase == SeatPhase::Closing);
		}

		bool SeatTeardown(const char* a_why)
		{
			ReleaseSeatChair();   // it waits until nobody sits on it
			switch (g_seat.phase) {
			case SeatPhase::None:
			case SeatPhase::Closing:
				return g_seat.phase == SeatPhase::Closing;
			case SeatPhase::Search:
			case SeatPhase::Claim:
				++g_seat.seq;
				g_seat.phase = SeatPhase::None;
				Camera::SeatEnd(true);
				return false;
			case SeatPhase::Pending:
				// OStim may still start it: that start is ours and is stopped (SeatStarted)
				++g_seat.seq;
				g_seat.phase = SeatPhase::None;
				g_seat.lateUntil = Clock::now() + std::chrono::milliseconds(kLateMs);
				Camera::SeatEnd(true);
				logger::info("seat: cancelled while starting ({})", a_why);
				return g_thread && g_thread->IsThreadValid(0);
			case SeatPhase::Bound:
				break;
			}
			g_seat.phase = SeatPhase::Closing;
			g_seat.closeWhy = a_why;
			Camera::SeatEnd(true);
			const auto r = g_scene ? g_scene->StopScene(kPlugin, 0) : SA::APIResult::Failed;
			logger::info("seat: the player gets up ({}){}", a_why, r == SA::APIResult::OK ? "" : ": OStim refused StopScene(0)");
			return true;
		}

		void SeatStand(const char* a_why, std::function<void(bool)> a_then)
		{
			const bool seated = g_seat.phase == SeatPhase::Bound || g_seat.phase == SeatPhase::Closing;
			if (g_seat.phase != SeatPhase::Closing) SeatTeardown(a_why);
			if (!seated) return a_then(true);
			// OStim stops the player's thread after its fade; the player is free once thread 0 is gone
			auto poll = std::make_shared<std::function<void(int)>>();
			*poll = [poll, then = std::move(a_then)](int a_tries) {
				const auto pc = RE::PlayerCharacter::GetSingleton();
				const bool free = g_thread && !g_thread->IsThreadValid(0) && pc && !InAnyThread(pc);
				if (free || a_tries >= 50) {
					if (!free) logger::warn("seat: the player is still in a scene 5 s after getting up");
					else if (g_seat.phase == SeatPhase::Closing) {
						g_seat.phase = SeatPhase::None;   // thread 0 is gone: the join may start the player's scene
						++g_seat.seq;
						logger::info("seat: ended ({})", g_seat.closeWhy);
					}
					SKSE::GetTaskInterface()->AddTask([then, free, poll]() { then(free); *poll = nullptr; });
					return;
				}
				std::thread([poll, a_tries]() {
					std::this_thread::sleep_for(std::chrono::milliseconds(100));
					SKSE::GetTaskInterface()->AddTask([poll, a_tries]() { if (*poll) (*poll)(a_tries + 1); });
				}).detach();
			};
			(*poll)(0);
		}

		void SeatTick()
		{
			// every watch, whatever the seat's phase: OStim may have ended the seat for the fight already (SeatEnded)
			const auto pc = RE::PlayerCharacter::GetSingleton();
			if (pc && pc->IsInCombat()) {
				Notify("A fight breaks out. You stop watching.");
				TeardownWatch("a fight started", false, true, false);
			}
		}

		void SeatReset()
		{
			if (g_seat.phase != SeatPhase::None) logger::info("seat: a game loads; OStim closes the seat");
			g_seat = {};
			g_seat.seq = ++g_seatSeq;
			Camera::SeatEnd(false);
		}

		json SeatJson()
		{
			json s = json::object();
			const char* phase = "none";
			switch (g_seat.phase) {
			case SeatPhase::Search:
			case SeatPhase::Claim: phase = "searching"; break;
			case SeatPhase::Pending: phase = "starting"; break;
			case SeatPhase::Bound: phase = "seated"; break;
			case SeatPhase::Closing: phase = "closing"; break;
			default: break;
			}
			s["phase"] = phase;
			s["bound"] = g_seat.phase == SeatPhase::Bound;
			s["focus"] = g_seat.focus;
			s["sex"] = std::string(1, PlayerSex());
			if (g_seat.phase != SeatPhase::Bound || !g_thread || !g_thread->IsThreadValid(0)) return s;
			s["furniture"] = g_seat.furniture;
			s["scene"] = g_seat.scene;
			s["name"] = Str(g_thread->GetCurrentNodeName(0));
			s["speed"] = g_thread->GetCurrentSpeed(0);
			s["maxSpeed"] = g_thread->GetMaxSpeed(0);
			TA::ActorData ad[1]{};
			if (g_thread->GetActors(0, ad, 1) == 1) {
				s["excitement"] = static_cast<int>(ad[0].excitement + 0.5f);
				s["climaxes"] = ad[0].timesClimaxed;
			}
			return s;
		}
	}

	// page op "seat": a beat's seat fields { scene (an id or {M, F}), speed, climax: "now", undress, dress }
	bool Seat(const json& a_args, std::string& a_err)
	{
		if (!Watching() && NpcSeatActor()) return NpcSeatOp(a_args, a_err);   // the swap's story: the leaver's seat
		if (!Watching() || g_seat.phase != SeatPhase::Bound || !g_thread || !g_thread->IsThreadValid(0)) {
			a_err = "no seat";
			return false;
		}
		std::vector<std::string> done;
		if (a_args.contains("scene")) {
			const auto scene = PickScene(a_args["scene"]);
			const auto spelled = SceneSpelling(scene);
			if (spelled.empty()) {
				a_err = "OStim has no scene '" + scene + "'";
				return false;
			}
			if (const auto types = Scenes::SlotTypes(spelled); types && types->size() != 1) {
				a_err = "seat scene " + spelled + " is not for one actor";
				return false;
			}
			if (Lower(spelled) != Lower(g_seat.scene)) {
				// OStim's own move when the seat's scene has one; else straight there
				const bool nav = g_thread->NavigateToScene(0, spelled.c_str()) == TA::APIResult::OK;
				if (!nav && g_thread->NavigateToSearchResult(0, spelled.c_str()) != TA::APIResult::OK) {
					a_err = "OStim refused the seat scene " + spelled;
					return false;
				}
				done.push_back(std::string(nav ? "navigate " : "jump ") + spelled);
			}
		}
		g_seat.pendingSpeed.reset();
		if (const auto it = a_args.find("speed"); it != a_args.end() && it->is_number_integer()) {
			// the speeds are read from the scene running now: after a scene change in the same beat, the speed waits for
			// the seat's next node (SeatNode)
			if (!done.empty()) {
				g_seat.pendingSpeed = it->get<int>();
				done.push_back("speed " + std::to_string(it->get<int>()) + " once the new scene runs");
			} else {
				done.push_back(SetSeatSpeed(it->get<int>()));
			}
		}
		if (a_args.value("climax", std::string()) == "now") {
			RE::Actor* pc = RE::PlayerCharacter::GetSingleton();
			if (CallPapyrus("OActor", "Climax", nullptr, std::move(pc), bool{ true })) done.push_back("climax now");
		}
		if (const auto it = a_args.find("undress"); it != a_args.end() && PlayerClothes(*it, false)) done.push_back("undress");
		if (const auto it = a_args.find("dress"); it != a_args.end() && PlayerClothes(*it, true)) done.push_back("dress");
		std::string list;
		for (const auto& d : done) list += (list.empty() ? "" : ", ") + d;
		logger::info("seat: beat {}: {}", a_args.value("beat", std::string("?")), list.empty() ? "nothing to change" : list);
		return true;
	}

	// page op "focus": what the camera shows in a seated watch, "main" (the NPCs) or "seat" (the player)
	bool Focus(const std::string& a_to, const std::string& a_by, std::string& a_err)
	{
		if (a_to != "main" && a_to != "seat") {
			a_err = "focus is main or seat";
			return false;
		}
		if (!Watching() || g_seat.phase != SeatPhase::Bound) {
			a_err = "no seat";
			return false;
		}
		if (a_to == g_seat.focus) return true;
		g_seat.focus = a_to;
		logger::info("focus: {} (by the {})", a_to, a_by == "player" ? "player" : "story");
		ApplyFocus();
		Push("focus", true);
		return true;
	}
}
