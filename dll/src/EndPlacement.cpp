// Where the player is left after a story scene: see Framing.h (EndPlacement). The pure parts are FrameCheck.h.
#include "Framing.h"
#include "FrameCheck.h"
#include "Ray.h"

namespace OSV::EndPlacement
{
	namespace
	{
		constexpr int   kFirstMs = 1500;      // after OStim's end: its own repositioning and redress are done
		constexpr int   kStepMs = 1000;
		constexpr int   kWindowMs = 30000;    // a destination's return trip comes within this
		constexpr float kStepUp = 32.0f;      // a spot's floor this much above or below the player's: not the same floor

		std::uint64_t g_seq = 0;

		using FrameCheck::Vec;
		Vec          V(const RE::NiPoint3& a) { return { a.x, a.y, a.z }; }
		RE::NiPoint3 P(const Vec& a) { return { a.x, a.y, a.z }; }

		void After(int a_ms, std::function<void()> a_fn)
		{
			std::thread([a_ms, fn = std::move(a_fn)]() {
				std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
				SKSE::GetTaskInterface()->AddTask(fn);
			}).detach();
		}

		bool Busy()
		{
			const auto ui = RE::UI::GetSingleton();
			return !ui || ui->GameIsPaused() || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME) || ui->IsMenuOpen(RE::FaderMenu::MENU_NAME);
		}

		std::vector<RE::Actor*> NearActors(RE::Actor* a_player)
		{
			std::vector<RE::Actor*> out;
			const auto lists = RE::ProcessLists::GetSingleton();
			if (!lists) return out;
			for (const auto& h : lists->highActorHandles) {
				const auto a = h.get();
				if (a && a.get() != a_player && a->Is3DLoaded() && !a->IsDisabled() && a->GetParentCell() == a_player->GetParentCell())
					out.push_back(a.get());
			}
			return out;
		}

		std::string Name(RE::Actor* a_actor)
		{
			const char* n = a_actor ? a_actor->GetDisplayFullName() : nullptr;
			return n && *n ? n : "an actor";
		}

		struct Tri
		{
			Vec a, b, c;
		};

		// the walkable triangles of the player's cell (none: an exterior seam, a cell without a navmesh)
		std::vector<Tri> Navmesh(RE::TESObjectCELL* a_cell)
		{
			std::vector<Tri> out;
			const auto meshes = a_cell ? a_cell->GetRuntimeData().navMeshes : nullptr;
			if (!meshes) return out;
			using Flag = RE::BSNavmeshTriangle::TriangleFlag;
			for (const auto& mesh : meshes->navMeshes) {
				if (!mesh) continue;
				const auto& verts = mesh->vertices;
				for (const auto& t : mesh->triangles) {
					if (t.triangleFlags.any(Flag::kDeleted, Flag::kWater)) continue;
					if (t.vertices[0] >= verts.size() || t.vertices[1] >= verts.size() || t.vertices[2] >= verts.size()) continue;
					out.push_back({ V(verts[t.vertices[0]].location), V(verts[t.vertices[1]].location), V(verts[t.vertices[2]].location) });
				}
			}
			return out;
		}

		std::optional<float> NavmeshZ(const std::vector<Tri>& a_tris, const Vec& a_at)
		{
			std::optional<float> best;
			for (const auto& t : a_tris) {
				const auto z = FrameCheck::TriangleZ(a_at, t.a, t.b, t.c);
				if (z && std::abs(*z - a_at.z) <= kStepUp && (!best || std::abs(*z - a_at.z) < std::abs(*best - a_at.z))) best = z;
			}
			return best;
		}

		bool IsFurniture(RE::TESObjectREFR* a_ref)
		{
			const auto base = a_ref ? a_ref->GetBaseObject() : nullptr;
			return base && base->Is(RE::FormType::Furniture);
		}

		enum class Fixed { kMoved, kFree, kLeft, kNotNow };

		// the player stands in another actor or faces a wall: moved to a free spot facing the partner. kNotNow: the
		// player can't be checked yet (sitting, lying, getting up); the next step tries again.
		Fixed Fix(const std::vector<RE::ActorHandle>& a_partners, bool a_logWait)
		{
			const auto pc = RE::PlayerCharacter::GetSingleton();
			if (!pc) return Fixed::kLeft;
			if (pc->IsInCombat() || pc->IsOnMount()) {
				logger::info("placement: the player is {}; not moved", pc->IsInCombat() ? "in combat" : "on a mount");
				return Fixed::kLeft;
			}
			if (!pc->Is3DLoaded() || pc->AsActorState()->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) {
				if (a_logWait)
					logger::info("placement: the player is not standing yet ({}); checked again in a second",
						!pc->Is3DLoaded() ? "not loaded" : fmt::format("sit/sleep state {}", static_cast<int>(pc->AsActorState()->GetSitSleepState())));
				return Fixed::kNotNow;
			}
			const auto at = pc->GetPosition();
			const float height = std::max(pc->GetHeight(), 100.0f);
			const auto actors = NearActors(pc);
			RE::Actor* inside = nullptr;
			for (const auto a : actors)
				if (FrameCheck::Overlaps(V(at), V(a->GetPosition()))) inside = a;
			const float yaw = pc->GetAngleZ();
			const RE::NiPoint3 ahead{ std::sin(yaw), std::cos(yaw), 0.0f };
			const RE::NiPoint3 chest{ at.x, at.y, at.z + height * 0.75f };
			const auto wall = Ray::ClearTo(chest, chest + ahead * FrameCheck::kWallAhead, nullptr, {});
			const bool facingWall = wall && !*wall;
			if (!inside && !facingWall) {
				logger::info("placement: after the story the player stands free ({} actors near); nothing to do", actors.size());
				return Fixed::kFree;
			}
			RE::Actor* partner = nullptr;
			float      nearest = 1e9f;
			for (const auto& h : a_partners)
				if (const auto a = h.get(); a && a->Is3DLoaded() && a->GetParentCell() == pc->GetParentCell() && a->GetPosition().GetDistance(at) < nearest) {
					nearest = a->GetPosition().GetDistance(at);
					partner = a.get();
				}
			if (!partner) partner = inside;
			Vec prefer{};
			if (inside) {
				auto away = at - inside->GetPosition();
				away.z = 0.0f;
				if (away.Length() > 0.5f) prefer = V(away / away.Length());
			} else {
				prefer = V(ahead * -1.0f);
			}
			const auto tris = Navmesh(pc->GetParentCell());
			std::optional<RE::NiPoint3> spot;
			for (const auto& c : FrameCheck::Candidates(V(at), prefer)) {
				RE::NiPoint3 to = P(c);
				if (!tris.empty()) {
					const auto z = NavmeshZ(tris, c);
					if (!z) continue;
					to.z = *z;
				} else {
					const auto ground = Ray::Cast(to + RE::NiPoint3{ 0, 0, 80.0f }, to - RE::NiPoint3{ 0, 0, 150.0f });
					if (!ground.known || !ground.hit || (ground.ref && ground.ref->As<RE::Actor>()) || std::abs(ground.at.z - at.z) > kStepUp) continue;
					to.z = ground.at.z;
				}
				// nothing to stand on but furniture (a bed, a table), nothing over the head (under a table, a shelf)
				const auto floor = Ray::Cast(to + RE::NiPoint3{ 0, 0, 40.0f }, to - RE::NiPoint3{ 0, 0, 20.0f });
				if (floor.hit && IsFurniture(floor.ref)) continue;
				if (!Ray::ClearTo(to + RE::NiPoint3{ 0, 0, 15.0f }, to + RE::NiPoint3{ 0, 0, height }, nullptr, {}).value_or(false)) continue;
				// no wall between: the player isn't put on the other side of one
				const RE::NiPoint3 lift{ 0, 0, height * 0.6f };
				if (!Ray::ClearTo(at + lift, to + lift, nullptr, {}).value_or(false)) continue;
				bool taken = false;
				for (const auto a : actors) taken = taken || FrameCheck::Overlaps(V(to), V(a->GetPosition()));
				if (taken) continue;
				// facing the partner from there, no wall right in front
				if (partner) {
					auto face = partner->GetPosition() - to;
					face.z = 0.0f;
					if (face.Length() > 1.0f) {
						const RE::NiPoint3 eye = to + RE::NiPoint3{ 0, 0, height * 0.75f };
						const auto dir = face / face.Length();
						if (!Ray::ClearTo(eye, eye + dir * std::min(FrameCheck::kWallAhead, face.Length()), partner, {}).value_or(true)) continue;
					}
				}
				spot = to;
				break;
			}
			const std::string why = inside ? fmt::format("stood inside {} ({:.0f} units)", Name(inside), inside->GetPosition().GetDistance(at)) : std::string("faced a wall");
			if (!spot) {
				logger::warn("placement: after the story the player {}; no free spot within {} units ({}), left as is", why, 185, tris.empty() ? "no navmesh here" : "navmesh");
				return Fixed::kLeft;
			}
			float face = yaw;
			if (partner) {
				const auto d = partner->GetPosition() - *spot;
				if (std::hypot(d.x, d.y) > 1.0f) face = std::atan2(d.x, d.y);
			}
			pc->SetPosition(*spot, true);
			pc->SetAngle({ pc->GetAngleX(), pc->GetAngleY(), face });
			logger::info("placement: after the story the player {}; moved {:.0f} units to a free spot ({}){}", why, spot->GetDistance(at),
				tris.empty() ? "floor found by rays" : "on the navmesh", partner ? fmt::format(", facing {}", Name(partner)) : std::string());
			return Fixed::kMoved;
		}

		struct Watch
		{
			RE::NiPoint3       last;
			RE::TESObjectCELL* cell = nullptr;
			bool               primed = false;    // the first step only notes where OStim's end left the player
			bool               checked = false;   // the spot the player is at now was checked
			bool               busyLogged = false;
			bool               waitLogged = false;
			int                checks = 0;
		};

		// the player's own movement keys: a move with these held is the player walking, not a script moving them
		bool MovementKeys(RE::PlayerCharacter* a_pc)
		{
			const auto st = a_pc->AsActorState();
			return st && (st->actorState1.movingBack || st->actorState1.movingForward || st->actorState1.movingLeft || st->actorState1.movingRight);
		}

		void Step(std::uint64_t a_seq, std::vector<RE::ActorHandle> a_partners, std::function<bool()> a_idle, long long a_left, Watch a_w)
		{
			if (a_seq != g_seq) {
				logger::debug("placement: watch replaced (a newer scene end or a new scene)");
				return;
			}
			if (!a_idle()) {
				logger::info("placement: a new scene started; the after-story watch stops");
				return;
			}
			if (a_left <= 0) {
				logger::info("placement: the after-story watch is over ({} s, {} check(s))", kWindowMs / 1000, a_w.checks);
				return;
			}
			const auto pc = RE::PlayerCharacter::GetSingleton();
			if (!pc) return;
			if (Busy() || !pc->Is3DLoaded()) {
				if (!a_w.busyLogged) logger::info("placement: waiting: {}", !pc->Is3DLoaded() ? "the player is not loaded" : "the game is paused or loading");
				a_w.busyLogged = true;
			} else {
				a_w.busyLogged = false;
				const auto pos = pc->GetPosition();
				const auto cell = pc->GetParentCell();
				const float moved = pos.GetDistance(a_w.last);
				using S = FrameCheck::PlaceStep;
				switch (FrameCheck::NextPlaceStep(a_w.primed, a_w.checked, cell != a_w.cell, moved, MovementKeys(pc))) {
				case S::kPrime:
					a_w.primed = true;
					break;
				case S::kPlayerWalks:
					logger::info("placement: the player walks on their own ({:.0f} units); their spot is theirs, the watch stops", moved);
					return;
				case S::kSettling:
					logger::info("placement: the player was moved {} ({:.0f} units); checked once they stand still", cell != a_w.cell ? "to another cell" : "by a script", moved);
					a_w.checked = false;
					a_w.waitLogged = false;
					break;
				case S::kCheck:
					switch (Fix(a_partners, !a_w.waitLogged)) {
					case Fixed::kMoved:
						return;
					case Fixed::kNotNow:
						a_w.waitLogged = true;
						break;
					default:
						a_w.checked = true;
						++a_w.checks;
						break;
					}
					break;
				case S::kChecked:
					break;
				}
				a_w.last = pos;
				a_w.cell = cell;
			}
			After(kStepMs, [a_seq, partners = std::move(a_partners), idle = std::move(a_idle), left = a_left - kStepMs, w = a_w]() mutable {
				Step(a_seq, std::move(partners), std::move(idle), left, w);
			});
		}
	}

	void AfterScene(std::vector<RE::ActorHandle> a_partners, std::function<bool()> a_isStillIdle)
	{
		const auto seq = ++g_seq;
		const auto pc = RE::PlayerCharacter::GetSingleton();
		if (!pc || REL::Module::IsVR()) return;
		Watch w;
		w.last = pc->GetPosition();
		w.cell = pc->GetParentCell();
		logger::info("placement: the story scene ended; the player's spot is checked in {} ms ({} partner(s))", kFirstMs, a_partners.size());
		After(kFirstMs, [seq, partners = std::move(a_partners), idle = std::move(a_isStillIdle), w]() mutable {
			Step(seq, std::move(partners), std::move(idle), kWindowMs, w);
		});
	}

	void Cancel() { ++g_seq; }
}
