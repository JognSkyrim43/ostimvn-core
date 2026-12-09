#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <set>

namespace OSV
{
	// A quest's stage event arrives while the stage is still being applied (the engine sends it with the request, before
	// the stage item runs; Papyrus SetStage from a story end or a flag change can finish later). The objectives and the
	// "starts after" checks read the stage, so they look again after these delays. The work is idempotent.
	inline constexpr std::array<std::chrono::milliseconds, 2> kResyncDelays{ std::chrono::milliseconds(500), std::chrono::milliseconds(2000) };

	// quest form id that stands for "every pack quest" (a flag changed: a story end sets flags and stages together)
	inline constexpr std::uint32_t kResyncAll = 0;

	// the quests with a look-again burst under way: a second event for the same quest joins the burst
	class ResyncSet
	{
	public:
		bool Reserve(std::uint32_t a_quest)
		{
			std::scoped_lock l(_lock);
			return _pending.insert(a_quest).second;
		}
		void Release(std::uint32_t a_quest)
		{
			std::scoped_lock l(_lock);
			_pending.erase(a_quest);
		}
		void Clear()
		{
			std::scoped_lock l(_lock);
			_pending.clear();
		}
		std::size_t Size()
		{
			std::scoped_lock l(_lock);
			return _pending.size();
		}

	private:
		std::mutex           _lock;
		std::set<std::uint32_t> _pending;
	};
}
