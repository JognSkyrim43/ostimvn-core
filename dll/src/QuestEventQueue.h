#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <set>
#include <utility>

namespace OSV
{
	// Engine events (arrive, wake, hour) are looked at a few seconds after they come. Each kind has its own delayed slot,
	// so a wake-up and the arrival that follows it can't drop each other. A second event of a kind whose slot is already
	// waiting merges its due starts into that slot. Other work only captures the current save (its load generation).
	class QuestEventQueue
	{
	public:
		enum Kind : std::size_t { kArrive, kWake, kHour, kKinds };

		// the starts a slot fires: all of its kind, or only these (an "hour" batch)
		struct Due
		{
			bool all = false;
			std::set<std::uint32_t> only;
		};

		std::optional<std::uint64_t> Capture()
		{
			std::scoped_lock l(_lock);
			if (_loading) return std::nullopt;
			return _generation;
		}

		bool Accept(std::uint64_t a_generation)
		{
			std::scoped_lock l(_lock);
			return !_loading && _generation == a_generation;
		}

		// The generation when this call opened the kind's slot (the caller starts the delay), nullopt while loading or
		// when the slot was waiting already (a_due is merged into it and fires with it).
		std::optional<std::uint64_t> Reserve(Kind a_kind, const Due& a_due)
		{
			std::scoped_lock l(_lock);
			if (_loading || a_kind >= kKinds) return std::nullopt;
			auto& slot = _slots[a_kind];
			const bool opened = !slot;
			if (opened) slot = Due{};
			slot->all = slot->all || a_due.all;
			if (slot->all) slot->only.clear();
			else slot->only.insert(a_due.only.begin(), a_due.only.end());
			return opened ? std::optional<std::uint64_t>(_generation) : std::nullopt;
		}

		// The kind's delay is over: what its slot fires, and the slot is free again. nullopt when the slot belongs to
		// another save (a load came in between) or is not reserved.
		std::optional<Due> Take(Kind a_kind, std::uint64_t a_generation)
		{
			std::scoped_lock l(_lock);
			if (_loading || a_kind >= kKinds || _generation != a_generation || !_slots[a_kind]) return std::nullopt;
			return std::exchange(_slots[a_kind], std::nullopt);
		}

		// Run on the game thread after any delay. This does not consume a delayed slot.
		template <class Task>
		auto Guard(std::uint64_t a_generation, Task a_task)
		{
			return [this, a_generation, task = std::move(a_task)]() mutable {
				if (Accept(a_generation)) task();
			};
		}

		void SetLoading(bool a_loading)
		{
			std::scoped_lock l(_lock);
			if (a_loading) {
				++_generation;
				_slots = {};
			}
			_loading = a_loading;
		}

	private:
		std::mutex _lock;
		std::uint64_t _generation = 0;
		bool _loading = true;
		std::array<std::optional<Due>, kKinds> _slots{};
	};
}
