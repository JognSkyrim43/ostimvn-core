#pragma once

namespace OSV
{
	// A handle can still resolve after the actor has left the scene. Check their live reference.
	template <class Actor>
	bool ReplayActorPresent(Actor* a_actor, Actor* a_player)
	{
		constexpr float kMaxDistance = 1500.0f;
		if (!a_actor || !a_player || !a_actor->Get3D() || a_actor->IsDisabled() || a_actor->IsDead() || a_actor->IsInCombat())
			return false;
		const auto playerCell = a_player->GetParentCell(), actorCell = a_actor->GetParentCell();
		const auto world = a_player->GetWorldspace();
		return playerCell && actorCell && a_actor->GetWorldspace() == world && (world || actorCell == playerCell) &&
			a_actor->GetDistance(a_player) <= kMaxDistance;
	}

	// Replay keeps the live slot order. OStim only creates test builders for actors outside a thread.
	template <class Probe>
	bool OpeningCandidateFits(bool a_inCurrentThread, bool a_sameOrder, Probe a_probe)
	{
		return a_inCurrentThread ? a_sameOrder : a_probe().value_or(true);
	}
}
