#pragma once

#include <string>
#include <vector>

// The kind of pose a scene films as, from its actors' tags in OStim's scene files (Scenes.cpp): what a camera has to
// frame differently. The order is the camera's: one actor lying makes the shot look down at a lying body, whatever the
// others do; then kneeling, sitting and all fours (a low shot); then standing or lifted. Cinematic OStim Camera reads the
// same tags in the same order (COC_KeyAlias.Pose). Pure: no game calls (dll/tests/PoseClass.cpp).
namespace OSV::PoseClass
{
	enum class Pose { Unknown = 0, Standing, Low, Lying };

	inline const char* Name(Pose a_p)
	{
		switch (a_p) {
		case Pose::Standing: return "standing";
		case Pose::Low: return "kneeling / sitting";
		case Pose::Lying: return "lying";
		default: return "unknown";
		}
	}

	// a_actorTags: each actor's tags, lower case
	inline Pose Of(const std::vector<std::vector<std::string>>& a_actorTags)
	{
		const auto any = [&](std::initializer_list<const char*> a_names) {
			for (const auto& tags : a_actorTags)
				for (const auto& t : tags)
					for (const auto n : a_names)
						if (t == n) return true;
			return false;
		};
		if (any({ "lyingback", "lyingfront", "lyingside" })) return Pose::Lying;
		if (any({ "kneeling", "squatting", "sitting", "allfours", "bendover" })) return Pose::Low;
		if (any({ "standing", "suspended" })) return Pose::Standing;
		return Pose::Unknown;
	}
}
