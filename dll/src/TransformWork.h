#pragma once

#include <cstdint>
#include <map>

namespace OSV
{
	// The caller guards these tokens with the same lock as the actor's saved transform state.
	class TransformWork
	{
	public:
		std::uint64_t Capture(std::uint32_t a_actor)
		{
			auto& ticket = _actors[a_actor].request;
			if (!ticket) ticket = ++_sequence;
			return ticket;
		}

		bool Current(std::uint32_t a_actor, std::uint64_t a_ticket) const
		{
			const auto i = _actors.find(a_actor);
			return a_ticket != 0 && i != _actors.end() && i->second.request == a_ticket;
		}

		std::uint64_t ScheduleSwitch(std::uint32_t a_actor)
		{
			return _actors[a_actor].switching = ++_sequence;
		}

		bool ConsumeSwitch(std::uint32_t a_actor, std::uint64_t a_ticket)
		{
			const auto i = _actors.find(a_actor);
			if (!a_ticket || i == _actors.end() || i->second.switching != a_ticket) return false;
			i->second.switching = 0;
			return true;
		}

		void Cancel(std::uint32_t a_actor) { _actors.erase(a_actor); }
		void Clear() { _actors.clear(); }

	private:
		struct Tickets
		{
			std::uint64_t request = 0;
			std::uint64_t switching = 0;
		};
		std::map<std::uint32_t, Tickets> _actors;
		std::uint64_t _sequence = 0;
	};
}
