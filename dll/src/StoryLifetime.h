#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <utility>

namespace OSV
{
	struct QuestLaunch
	{
		std::string run, story, selected;
		std::uint64_t sceneEpoch = 0;

		bool WaitingFor(const std::string& a_run) const { return !a_run.empty() && run == a_run && !sceneEpoch; }

		bool Select(const std::string& a_run, const std::string& a_script)
		{
			if (!WaitingFor(a_run) || !selected.empty() || a_script.empty()) return false;
			selected = a_script;
			return true;
		}

		bool CanStart(const std::string& a_run, const std::string& a_script) const
		{
			return WaitingFor(a_run) && !selected.empty() && selected == a_script;
		}

		std::string FailureScript(const std::string& a_known) const
		{
			if (!a_known.empty()) return a_known;
			return selected.empty() ? story : selected;
		}
	};

	// Shared with the Climax guard's atomic bit. A callback-side boundary invalidates the page claim immediately.
	inline std::uint64_t AdvanceThreadBoundary(std::atomic<std::uint64_t>& a_state)
	{
		auto old = a_state.load();
		while (!a_state.compare_exchange_weak(old, (old | 1u) + 1u)) {}
		return (old | 1u) + 1u;
	}

	inline bool SetThreadPlaying(std::atomic<std::uint64_t>& a_state, std::uint64_t a_generation, bool a_playing)
	{
		auto expected = a_generation | (a_playing ? 0u : 1u);
		return a_state.compare_exchange_strong(expected, a_generation | (a_playing ? 1u : 0u));
	}

	class StoryLifetime
	{
	public:
		template <class Claim>
		bool Begin(std::uint64_t a_epoch, const std::string& a_script, Claim a_claim)
		{
			if ((_epoch == a_epoch && _script == a_script) || !a_claim()) return false;
			_epoch = a_epoch;
			_script = a_script;
			_playing = true;
			return true;
		}

		template <class Claim>
		bool EndFromPage(std::uint64_t a_epoch, const std::string& a_script, Claim a_claim)
		{
			if (Playing(a_epoch) != a_script || a_script.empty() || !a_claim()) return false;
			_playing = false;
			return true;
		}

		std::string EndFromThread(std::uint64_t a_epoch)
		{
			if (!_playing || _epoch != a_epoch) return {};
			_playing = false;
			return _script;
		}

		std::string Playing(std::uint64_t a_epoch) const { return _playing && _epoch == a_epoch ? _script : std::string(); }

	private:
		std::string _script;
		std::uint64_t _epoch = 0;
		bool _playing = false;
	};
}
