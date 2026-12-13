// The jump furniture rule (FurnitureFit.h) on OStim's stock bed types: singlebed and doublebed inherit bed, bed
// inherits none. In game a doublebed scene played on a singlebed thread because the standing scene's "none" stood in
// for the thread's type.
#include "FurnitureFit.h"

#include <map>
#include <string>

int main()
{
	const std::map<std::string, std::string> super{ { "bed", "none" }, { "singlebed", "bed" }, { "doublebed", "bed" }, { "bedroll", "bed" } };
	const OSV::FurnitureFit::ChildOf childOf = [&](const std::string& a_type, const std::string& a_of) {
		std::string t = a_type.empty() ? "none" : a_type;
		const std::string of = a_of.empty() ? "none" : a_of;
		for (int i = 0; i < 8; ++i) {
			if (t == of) return true;
			const auto it = super.find(t);
			if (it == super.end()) return false;
			t = it->second;
		}
		return false;
	};
	const auto fits = [&](const std::string& a_want, std::optional<std::string> a_thread, std::optional<std::string> a_running) {
		return OSV::FurnitureFit::Refusal(a_want, a_thread, a_running, childOf).empty();
	};
	int failed = 0;
	const auto expect = [&](bool a_ok) { failed += a_ok ? 0 : 1; };

	// the in-game bug: singlebed thread, standing scene running, doublebed destination
	expect(!fits("doublebed", "singlebed", "none"));
	expect(OSV::FurnitureFit::Refusal("doublebed", "singlebed", "none", childOf) == " is for a doublebed, the thread is on a singlebed");
	expect(!fits("singlebed", "doublebed", "none"));
	expect(!fits("doublebed", "bedroll", std::nullopt));
	// a thread on a bed takes its own type, "bed" and standing scenes
	expect(fits("doublebed", "doublebed", "none"));
	expect(fits("bed", "singlebed", "doublebed"));
	expect(fits("none", "singlebed", "singlebed"));
	expect(fits("", "doublebed", std::nullopt));
	// no furniture (an optional bed that wasn't free): no bed scene of any kind
	expect(OSV::FurnitureFit::Refusal("doublebed", "none", "none", childOf) == " is for a doublebed, the thread has no furniture");
	expect(!fits("bed", "", std::nullopt));
	expect(fits("none", "None", std::nullopt));
	// thread type unknown: the running scene stands in, loosely
	expect(fits("doublebed", std::nullopt, "bed"));
	expect(!fits("singlebed", std::nullopt, "doublebed"));
	expect(fits("doublebed", std::nullopt, std::nullopt));
	return failed;
}
