#include "SceneFallback.h"

#include <array>
#include <string_view>
#include <vector>

using namespace std::literals;

int main()
{
	const std::array choices{ "OStimBench2PBothSittingFF"sv, "DeniedActorRequirements"sv, "DisabledProp"sv,
		"OStim2PStandingCloseFF"sv, "AnotherStandingScene"sv };
	std::vector<std::string_view> checkedProps;
	const auto chosen = OSV::SceneFallback::FirstPlayable(choices,
		[&](auto scene) { return scene != choices[0] && scene != choices[1]; },
		[&](auto scene) {
			checkedProps.push_back(scene);
			return scene != choices[2];
		});
	if (chosen != choices.begin() + 3 || checkedProps != std::vector{ choices[2], choices[3] }) return 1;

	const auto missing = OSV::SceneFallback::FirstPlayable(choices, [](auto) { return false; }, [](auto) { return true; });
	return missing == choices.end() ? 0 : 1;
}
