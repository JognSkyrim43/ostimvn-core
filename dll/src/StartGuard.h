#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace OSV::StartGuard
{
	// A story or scene must not start while the player is loading into a cell (loading screen or fade up, actors without
	// 3D): OStim moves everyone into a half-loaded world (green void screen) or the game hangs. OStimVN.psc polls the
	// instant native StartBlocker every 0.1 s (Utility.Wait, never blocking the game) up to this long, then refuses.
	constexpr int kWaitMs = 10000;
	constexpr int kStepMs = 100;
	static_assert(kWaitMs / kStepMs == 100);   // the `ticks < 100` loop in OStimVN.StartManaged

	// A snapshot older than this is not trusted (the world may have started a load since). Polls come every ~0.1 s and
	// each one asks for a new snapshot, so a live game thread keeps it well inside this window.
	constexpr int kFreshMs = 500;
	// A refresh request that never ran (task queue dropped it, game quit) is posted again after this long.
	constexpr int kRetryMs = 1000;
	// StartBlocker's answer while no fresh snapshot for this cast exists yet: the Papyrus loop retries 0.1 s later.
	inline constexpr const char* kPending = "pending";

	using Clock = std::chrono::steady_clock;
	using Cast = std::vector<std::uint32_t>;   // form ids

	// StartBlocker is a Papyrus native: the VM runs it on its own worker threads, while the game thread waits on the VM
	// within a frame. A native that waits for the game thread therefore stalls that frame (and every poll did, ~12 fps for
	// 10 s, then refused). So it never waits: the menus, cells and 3D are read only on the game thread (an SKSE task, or
	// directly when the native happens to run there), which publishes a snapshot here; the VM thread reads the latest
	// snapshot under a short lock, asks for a refresh and returns at once. Normal flow: poll 1 "pending" + refresh queued,
	// the next frame publishes, poll 2 (0.1 s later) gets the real answer.
	// Every snapshot and refresh carries the load generation it was made in (OSV::LoadGeneration): a snapshot of the game
	// that was left never answers for the loaded one, and a refresh queued before a load does not count as in flight.
	class Readiness
	{
	public:
		static Cast Key(Cast a_cast)
		{
			std::ranges::sort(a_cast);
			a_cast.erase(std::unique(a_cast.begin(), a_cast.end()), a_cast.end());
			return a_cast;
		}

		// Any thread, never waits. The fresh snapshot's answer for this cast in this load generation ("" = ready), else
		// kPending. Calls a_post(key) (which must only queue work, e.g. SKSE AddTask) when no refresh for this cast is in
		// flight, so every poll leads to a newer snapshot.
		template <class Post>
		std::string Query(const Cast& a_cast, std::uint64_t a_generation, Clock::time_point a_now, Post&& a_post)
		{
			const auto key = Key(a_cast);
			std::string answer = kPending;
			bool post = false;
			{
				std::scoped_lock lock(_lock);
				if (_have && _key == key && _generation == a_generation && a_now - _at <= std::chrono::milliseconds(kFreshMs)) answer = _answer;
				if (!_inFlight || _requestedKey != key || _requestedGeneration != a_generation ||
					a_now - _requested > std::chrono::milliseconds(kRetryMs)) {
					_inFlight = true;
					_requested = a_now;
					_requestedKey = key;
					_requestedGeneration = a_generation;
					post = true;
				}
			}
			if (post) a_post(key);
			return answer;
		}

		// Game thread: store what it just read for this cast in this load generation.
		void Publish(const Cast& a_cast, std::uint64_t a_generation, std::string a_answer, Clock::time_point a_now)
		{
			std::scoped_lock lock(_lock);
			_key = Key(a_cast);
			_generation = a_generation;
			_answer = std::move(a_answer);
			_at = a_now;
			_have = true;
			if (_key == _requestedKey && _generation == _requestedGeneration) _inFlight = false;
		}

	private:
		std::mutex _lock;
		Cast _key;
		Cast _requestedKey;
		std::uint64_t _generation = 0;
		std::uint64_t _requestedGeneration = 0;
		std::string _answer;
		Clock::time_point _at{};
		Clock::time_point _requested{};
		bool _have = false;
		bool _inFlight = false;
	};
}
