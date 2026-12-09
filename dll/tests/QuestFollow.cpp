#include "StoryFail.h"
#include "QuestCast.h"
#include "QuestFollow.h"

using namespace OSV::Follow;
using namespace std::chrono_literals;

static_assert(OffersChoice(true, true, true));
static_assert(!OffersChoice(true, false, true));
static_assert(!OffersChoice(false, true, true));
static_assert(!OffersChoice(true, true, false));
static_assert(Choice(0) == Action::start && Choice(1) == Action::follow && Choice(-1) == Action::cancel);
static_assert(Topic(0) == Action::start && Topic(1) == Action::further && Topic(2) == Action::cancel);
static_assert(MenuChoice(0) == Action::start && MenuChoice(1) == Action::further);
static_assert(MenuChoice(2) == Action::cancel && MenuChoice(3) == Action::talk);
static_assert(MenuChoice(4) == Action::further && MenuChoice(255) == Action::further);
static_assert(!LongRest(10.0, 10.04) && LongRest(10.0, 10.0 + 2.0 / 24.0));

int main()
{
	Progress follow{ 10.0 };
	const Progress::Time now{};
	if (follow.Expired(10.999) || !follow.Expired(11.0)) return 1;
	if (follow.Separated(true, now) || follow.Separated(true, now + 19s) || !follow.Separated(true, now + 20s)) return 2;
	if (follow.Separated(false, now + 21s) || follow.Separated(true, now + 22s) ||
		!follow.Separated(true, now + 42s)) return 3;

	struct Actor { float distance; };
	Actor lydia{50.0f}, aela{2500.0f};
	auto story = nlohmann::json::parse(R"({
		"cast": {"lydia": {"id": "Lydia"}, "aela": {"id": "Aela"}},
		"requires": {"nearby": {"aela": 3000}}
	})");
	const auto cast = [&]() {
		return OSV::ResolveQuestCast(story, &lydia, "Lydia", [&](const std::string& id, float radius) -> Actor* {
			return id == "Aela" && aela.distance <= radius ? &aela : nullptr;
		});
	};
	if (cast() != std::vector{ &lydia, &aela }) return 4;
	aela.distance = 3001.0f;
	if (cast() != std::vector{ &lydia }) return 5;
	aela.distance = 2500.0f;
	story.erase("requires");
	if (cast() != std::vector{ &lydia }) return 6;

	// A story version with its own cast (the F variant: Onmund and J'zargo) collects that cast, not the main story's
	const auto variant = nlohmann::json::parse(R"({"cast": {"onmund": {"id": "Onmund"}, "jzargo": {"id": "J'zargo"}}})");
	Actor onmund{40.0f}, jzargo{70.0f}, brelyna{30.0f};
	const auto find = [&](const std::string& id, float) -> Actor* {
		return id == "Onmund" ? &onmund : id == "J'zargo" ? &jzargo : id == "Brelyna" ? &brelyna : nullptr;
	};
	if (OSV::ResolveQuestCast(variant, &onmund, "Onmund", find) != std::vector{ &onmund, &jzargo }) return 12;
	const auto mainStory = nlohmann::json::parse(R"({"cast": {"brelyna": {"id": "Brelyna"}}})");
	if (OSV::ResolveQuestCast(mainStory, &onmund, "Onmund", find) != std::vector{ &onmund, &brelyna }) return 13;

	// A direct topic can start a story while an escort is active. A solo story still has a speaker.
	constexpr int mirabelle = 1, faralda = 2, other = 3;
	const std::array escorts{ mirabelle, faralda };
	if (!StoryUsesEscort<int>(mirabelle, escorts, mirabelle, {})) return 7;
	const std::array sharedCast{ other, faralda };
	if (!StoryUsesEscort<int>(mirabelle, escorts, other, sharedCast)) return 8;
	const std::array unrelatedCast{ other };
	if (StoryUsesEscort<int>(mirabelle, escorts, other, unrelatedCast)) return 9;
	const std::array speakerOnly{ mirabelle };
	if (!StoryUsesEscort<int>(mirabelle, {}, 0, speakerOnly)) return 10;
	if (StoryUsesEscort<int>(0, {}, 0, {})) return 11;
}
