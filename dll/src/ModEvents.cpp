// The SKSE ModEvents mods listen to (OSV_ScriptStart / OSV_ScriptEnd and the run-aware OSV_ScriptRun*), and run ids.
#include "ScriptsInternal.h"

namespace OSV::Scripts
{
	namespace
	{
		RunResult::DroppedRuns g_droppedRuns;          // survives co-save revert, on the game thread
	}

	void SendEvent(const std::string& a_name, const std::string& a_str, float a_num)
	{
		const auto src = SKSE::GetModCallbackEventSource();
		if (!src) return;
		SKSE::ModCallbackEvent ev{ RE::BSFixedString(a_name), RE::BSFixedString(a_str), a_num, nullptr };
		src->SendEvent(&ev);
		logger::info("ModEvent {} ({}, {})", a_name, a_str, a_num);
	}

	std::string NewRunId()
	{
		// A co-save can roll back across game processes. Give each process its own prefix, and
		// keep the counter's high-water mark across loads within the process.
		static const auto session = [] {
			std::random_device entropy;
			return fmt::format("{:08x}{:08x}{:08x}{:08x}", entropy(), entropy(), entropy(), entropy());
		}();
		std::scoped_lock l(g_lock);
		return g_runSequence.Next(session);
	}

	void SendRunStart(const std::string& a_script, const std::string& a_run)
	{
		SendEvent("OSV_ScriptStart", a_script, 0.0f);
		SendEvent("OSV_ScriptRunStart", RunResult::Identity(a_run, a_script).dump(), 0.0f);
	}

	void SendRunEnd(const std::string& a_script, const std::string& a_run, float a_num, bool a_legacy)
	{
		if (a_legacy) SendEvent("OSV_ScriptEnd", a_script, a_num);
		SendEvent("OSV_ScriptRunEnd", RunResult::Identity(a_run, a_script).dump(), a_num);
	}

	void CaptureDroppedRun(const std::string& a_script, const std::string& a_run)
	{
		g_droppedRuns.Capture(a_run, a_script);
	}

	void FlushDroppedRuns(bool a_notify)
	{
		const auto dropped = g_droppedRuns.Take();
		if (a_notify)
			for (const auto& [run, script] : dropped) SendRunEnd(script, run, -2.0f, false);
	}
}
