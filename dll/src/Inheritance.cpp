// Pairing versions (docs/versions.md): a story is its main script plus the scripts whose `versionOf` names it; a
// version inherits the main script's fields it does not set itself (PackLoad.cpp fills them in at load).
#include "ScriptsInternal.h"

namespace OSV::Scripts
{
	std::string Story(const std::string& a_id) { return StoryOf(*State(), a_id); }

	std::vector<std::string> Versions(const std::string& a_id)
	{
		const auto st = State();
		const auto id = st->ids.Resolve(a_id);
		const auto v = st->versionOf.find(id);
		const auto it = st->groups.find(v == st->versionOf.end() ? id : v->second);
		return it == st->groups.end() ? std::vector<std::string>{} : it->second;
	}
}
