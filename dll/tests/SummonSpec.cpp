#include "SummonSpec.h"

#include <iostream>

int main()
{
	using OSV::Summon::Parse;
	using OSV::Summon::Effect;
	using json = nlohmann::json;
	const json first = { { "base", "Skyrim.esm|0204C0" }, { "as", "flame" } };
	const json second = {
		{ "base", "Skyrim.esm|023ABA" }, { "as", "troll" }, { "at", "flame" },
		{ "fx", "none" }, { "dismiss", "never" }
	};
	std::vector<Effect> effects;
	if (!Parse(json::array({ first, second }), effects).empty() || effects.size() != 2 ||
		effects[0].at != "player" || !effects[0].fx || !effects[0].dismiss ||
		effects[1].at != "flame" || effects[1].fx || effects[1].dismiss) {
		std::cerr << "summon defaults or ordered batch were lost\n";
		return 1;
	}
	for (const auto& invalid : {
			json::array({ first, first }),
			json::array({ first, nullptr }),
			json::array({ first, second, first, second, first }),
			json{ { "base", "Skyrim.esm|0204C0-extra" }, { "as", "flame" } },
			json{ { "base", "Skyrim.esm|0204C0" }, { "as", "player" } },
			json{ { "base", "Skyrim.esm|0204C0" }, { "as", "flame" }, { "dismiss", false } } }) {
		if (Parse(invalid, effects).empty() || effects.size() != 2 || effects[1].key != "troll") {
			std::cerr << "invalid summon replaced a valid batch: " << invalid.dump() << '\n';
			return 1;
		}
	}
}
