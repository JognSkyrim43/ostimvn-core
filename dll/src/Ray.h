#pragma once
// One line through the loaded Havok world (COC's LOS filter, as Camera.cpp's ClearLine): what it hits first, and a line
// test toward an actor that looks past bystanders. Game thread.

namespace OSV::Ray
{
	struct Hit
	{
		bool                 known = false;   // false: no world, a failed pick
		bool                 hit = false;
		RE::NiPoint3         at;              // where it hit (the end when nothing was hit)
		RE::TESObjectREFR*   ref = nullptr;   // what it hit, when that is a reference
	};

	inline Hit Cast(const RE::NiPoint3& a_from, const RE::NiPoint3& a_to)
	{
		Hit out;
		out.at = a_to;
		const auto pc = RE::PlayerCharacter::GetSingleton();
		const auto cell = pc ? pc->GetParentCell() : nullptr;
		const auto world = cell ? cell->GetbhkWorld() : nullptr;
		const float scale = RE::bhkWorld::GetWorldScale();
		if (!world || !std::isfinite(scale) || scale <= 0.0f) return out;
		RE::bhkPickData pick{};
		pick.rayInput.from = RE::hkVector4{ a_from.x * scale, a_from.y * scale, a_from.z * scale, 0.0f };
		pick.rayInput.to = RE::hkVector4{ a_to.x * scale, a_to.y * scale, a_to.z * scale, 0.0f };
		pick.rayInput.filterInfo.filter = static_cast<std::uint32_t>(RE::COL_LAYER::kLOS) | (1u << 16);
		world->PickObject(pick);
		const float f = pick.rayOutput.hitFraction;
		if (pick.pickFailed || !std::isfinite(f) || f < 0.0f || f > 1.0f) return out;
		out.known = true;
		if (!pick.rayOutput.HasHit()) return out;
		out.hit = true;
		out.at = a_from + (a_to - a_from) * f;
		out.ref = pick.rayOutput.rootCollidable ? RE::TESHavokUtilities::FindCollidableRef(*pick.rayOutput.rootCollidable) : nullptr;
		return out;
	}

	// a line to a point on a_target: true when it gets there (a hit on a_target, or nothing in the way); false when a wall,
	// furniture or one of a_blockers is in the way. Any other actor is looked past. nullopt: no answer.
	inline std::optional<bool> ClearTo(const RE::NiPoint3& a_from, const RE::NiPoint3& a_to, const RE::Actor* a_target,
		const std::vector<RE::Actor*>& a_blockers)
	{
		const auto delta = a_to - a_from;
		const float full = delta.Length();
		if (!std::isfinite(full)) return std::nullopt;
		if (full < 1.0f) return true;
		const auto unit = delta / full;
		float travelled = 0.0f;
		for (int i = 0; i < 8; ++i) {
			if (travelled >= full) return true;
			const auto h = Cast(a_from + unit * travelled, a_to);
			if (!h.known) return std::nullopt;
			if (!h.hit) return true;
			const auto actor = h.ref ? h.ref->As<RE::Actor>() : nullptr;
			if (!actor) return false;   // a wall, a pillar, furniture
			if (actor == a_target) return true;
			if (std::find(a_blockers.begin(), a_blockers.end(), actor) != a_blockers.end()) return false;
			travelled = h.at.GetDistance(a_from) + 2.0f;   // past this actor, then on
		}
		return false;
	}

	inline RE::NiPoint3 Bone(RE::Actor* a_actor, const char* a_node, float a_heightShare)
	{
		const auto root = a_actor->Get3D();
		if (const auto node = root ? root->GetObjectByName(a_node) : nullptr) return node->world.translate;
		auto point = a_actor->GetPosition();
		point.z += a_actor->GetHeight() * a_heightShare;
		return point;
	}
}
