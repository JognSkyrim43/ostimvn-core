// osv-core-cli: the offline core harness. It runs the DLL's own pack loading (src/PackLoad.cpp) and `requires` gates
// (src/Requires.cpp) without Skyrim and prints the result as JSON; ctest compares that with the golden files in
// spec/fixtures/harness/expected/ (CMakeLists.txt). The Studio's checker reads the same fixtures through its vendor/
// copy (ostimvn-studio's tools/test-core-fixtures.js), so both sides of the shared format are tested from one set of files.
//   osv-core-cli load <scripts folder> [--expect <golden.json> | --write <golden.json>]
//   osv-core-cli gate <cases.json>     [--expect <golden.json> | --write <golden.json>]
//   osv-core-cli spec <spec folder>    the DLL's API version, places and inherited fields against spec/ (exit 1 on a difference)
// --write rewrites a golden file: do it only when the change in behaviour is intended, and say so in the commit.
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>

#include "Common.h"
#include "PackLoad.h"
#include "Requires.h"

namespace
{
	using namespace OSV::Scripts::detail;
	namespace fs = std::filesystem;

	json ReadJson(const fs::path& a_file)
	{
		std::ifstream in(a_file, std::ios::binary);
		if (!in) throw std::runtime_error("cannot read " + a_file.string());
		return json::parse(in);
	}

	// a log line with the fixture folder as <root> and forward slashes, so the golden file holds no machine path
	std::string Portable(std::string a_text, const fs::path& a_root)
	{
		for (const auto& root : { a_root.string(), a_root.generic_string() }) {
			for (std::size_t at; !root.empty() && (at = a_text.find(root)) != std::string::npos;) {
				auto end = at + root.size();
				std::string rest = a_text.substr(end);
				const auto stop = rest.find(' ');
				std::ranges::replace(rest.begin(), stop == std::string::npos ? rest.end() : rest.begin() + static_cast<std::ptrdiff_t>(stop), '\\', '/');
				a_text = a_text.substr(0, at) + "<root>" + rest;
			}
		}
		return a_text;
	}

	// a "<file> does not load" line keeps the file and the level but not the JSON library's own wording (it changes
	// between nlohmann_json versions: vcpkg's and FetchContent's): "[json.exception.parse_error.101] parse error at
	// line 2, ..." becomes "parse error in <file>", the rest of the line stays as the DLL logs it
	std::string LibraryNeutral(std::string a_text)
	{
		constexpr std::string_view mark = "[json.exception.parse_error.";
		const auto at = a_text.find(mark);
		const auto verb = a_text.find(" does not load");
		if (at == std::string::npos || verb == std::string::npos || verb > at) return a_text;
		const auto fileAt = a_text.rfind(' ', verb - 1);
		const auto file = a_text.substr(fileAt == std::string::npos ? 0 : fileAt + 1, verb - (fileAt == std::string::npos ? 0 : fileAt + 1));
		// the library text runs to the end of the line, or to the DLL's own "); ..." after it (pack.json)
		const auto close = a_text.find("); ", at);
		return a_text.substr(0, at) + "parse error in " + file + (close == std::string::npos ? "" : a_text.substr(close));
	}

	json Load(const fs::path& a_root)
	{
		const auto r = LoadPacks(a_root, OSV::kApiVersion);
		const auto& st = *r.state;
		json out = json::object();
		out["scripts"] = st.all;
		out["off"] = st.off;
		out["groups"] = st.groups;
		out["versionOf"] = st.versionOf;
		out["beatOrder"] = st.beatOrder;
		out["castOrder"] = st.castOrder;
		out["newerApi"] = st.newerApi;
		out["newerApiScripts"] = st.newerApiScripts;
		out["animationRequirements"] = st.animationRequirements;
		out["portraitStories"] = st.portraitStories;
		auto log = json::array();
		for (const auto& l : r.log) log.push_back(std::string(1, l.level) + " " + LibraryNeutral(Portable(l.text, a_root)));
		out["log"] = log;
		return out;
	}

	template <class T>
	void Fill(const json& a_j, const char* a_key, std::map<std::string, T>& a_out)
	{
		if (a_j.contains(a_key))
			for (const auto& [k, v] : a_j[a_key].items()) a_out[k] = v.get<T>();
	}
	void Fill(const json& a_j, const char* a_key, std::set<std::string>& a_out)
	{
		if (a_j.contains(a_key))
			for (const auto& v : a_j[a_key]) a_out.insert(v.get<std::string>());
	}

	// facts.json -> GateFacts (Requires.h): the same names, "bound" for boundRoles
	GateFacts FactsOf(const json& a_j)
	{
		GateFacts f;
		f.player = a_j.value("player", true);
		Fill(a_j, "quest", f.questStage);
		Fill(a_j, "global", f.global);
		Fill(a_j, "bound", f.boundRoles);
		Fill(a_j, "followers", f.followers);
		Fill(a_j, "rank", f.rank);
		Fill(a_j, "items", f.items);
		f.hour = a_j.value("hour", 12.0f);
		Fill(a_j, "flags", f.flags);
		Fill(a_j, "roleDistance", f.roleDistance);
		Fill(a_j, "idDistance", f.idDistance);
		f.condition = a_j.value("condition", false);
		f.where.player = f.player;
		if (a_j.contains("where")) {
			const auto& w = a_j["where"];
			Fill(w, "places", f.where.placesHere);
			f.where.indoors = w.value("indoors", false);
			f.where.sneaking = w.value("sneaking", false);
			f.where.riding = w.value("riding", false);
			f.where.fighting = w.value("fighting", false);
			Fill(w, "weather", f.where.weather);
		}
		return f;
	}

	// { case: "" or the failing key }; a malformed requires block answers "invalid: <why>" (CheckRequirements: fails)
	json Gate(const fs::path& a_cases)
	{
		const auto cases = ReadJson(a_cases).at("cases");
		json out = json::object();
		for (const auto& [name, c] : cases.items()) {
			const auto rq = c.value("requires", json());
			if (const auto bad = BadRequirements(rq); !bad.empty()) {
				out[name] = "invalid: " + bad;
				continue;
			}
			out[name] = RequiresWhy(rq, c.value("cast", json::object()), FactsOf(c.value("facts", json::object())));
		}
		return out;
	}

	int Spec(const fs::path& a_spec)
	{
		std::vector<std::string> diffs;
		const auto api = ReadJson(a_spec / "api-version.json").at("api").get<int>();
		if (api != OSV::kApiVersion) diffs.push_back("API version: spec/api-version.json " + std::to_string(api) + ", the DLL " + std::to_string(OSV::kApiVersion));
		std::map<std::string, std::uint32_t> places;
		for (const auto& [name, p] : ReadJson(a_spec / "places.json").at("places").items()) {
			const auto kw = p.at("keyword").get<std::string>();
			const auto bar = kw.find('|');
			places[name] = bar == std::string::npos || kw.substr(0, bar) != "Skyrim.esm" ? 0xFFFFFFFF : static_cast<std::uint32_t>(std::stoul(kw.substr(bar + 1), nullptr, 16));
		}
		if (places != PlaceKeywords()) {
			std::ostringstream s;
			s << "places: spec/places.json and the DLL's PlaceKeywords differ:";
			for (const auto& [k, v] : places)
				if (!PlaceKeywords().contains(k) || PlaceKeywords().at(k) != v) s << " " << k << " (spec " << std::hex << v << ")";
			for (const auto& [k, v] : PlaceKeywords())
				if (!places.contains(k)) s << " " << k << " (only in the DLL)";
			diffs.push_back(s.str());
		}
		const auto inherited = ReadJson(a_spec / "script.schema.json").at("x-inherited").at("fields").get<std::vector<std::string>>();
		if (inherited != InheritedFields()) diffs.push_back("inherited fields: spec/script.schema.json x-inherited " + json(inherited).dump() + ", the DLL " + json(InheritedFields()).dump());
		for (const auto& d : diffs) std::cout << "SPEC MISMATCH " << d << "\n";
		if (diffs.empty()) std::cout << "spec/ and the DLL agree: API " << api << ", " << places.size() << " places, " << inherited.size() << " inherited fields\n";
		return diffs.empty() ? 0 : 1;
	}

	// compare with a golden file: 0 when equal, else the differing top-level keys and 1
	int Expect(const json& a_out, const fs::path& a_golden)
	{
		const auto want = ReadJson(a_golden);
		if (want == a_out) {
			std::cout << "matches " << a_golden.filename().string() << "\n";
			return 0;
		}
		std::cout << "DIFFERS from " << a_golden.string() << "\n";
		const auto show = [](const json& j) { auto s = j.dump(); return s.size() > 400 ? s.substr(0, 400) + "..." : s; };
		for (const auto& [k, v] : want.items())
			if (!a_out.contains(k) || a_out[k] != v) {
				if (v.is_object() && a_out.contains(k) && a_out[k].is_object()) {
					for (const auto& [k2, v2] : v.items())
						if (!a_out[k].contains(k2) || a_out[k][k2] != v2) std::cout << "  " << k << "." << k2 << ": want " << show(v2) << "\n    got " << (a_out[k].contains(k2) ? show(a_out[k][k2]) : "(none)") << "\n";
					for (const auto& [k2, v2] : a_out[k].items())
						if (!v.contains(k2)) std::cout << "  " << k << "." << k2 << ": not in the golden file, got " << show(v2) << "\n";
				} else std::cout << "  " << k << ": want " << show(v) << "\n    got " << (a_out.contains(k) ? show(a_out[k]) : "(none)") << "\n";
			}
		for (const auto& [k, v] : a_out.items())
			if (!want.contains(k)) std::cout << "  " << k << ": not in the golden file\n";
		return 1;
	}
}

int main(int argc, char** argv)
{
	try {
		if (argc < 3) throw std::runtime_error("usage: osv-core-cli load|gate|spec <path> [--expect <golden> | --write <golden>]");
		const std::string cmd = argv[1];
		const fs::path    arg = argv[2];
		if (cmd == "spec") return Spec(arg);
		json out;
		if (cmd == "load") out = Load(arg);
		else if (cmd == "gate") out = Gate(arg);
		else throw std::runtime_error("unknown command " + cmd);
		if (argc >= 5 && std::string(argv[3]) == "--expect") return Expect(out, argv[4]);
		if (argc >= 5 && std::string(argv[3]) == "--write") {
			std::ofstream(argv[4], std::ios::binary) << out.dump(2) << "\n";
			std::cout << "wrote " << argv[4] << "\n";
			return 0;
		}
		std::cout << out.dump(2) << "\n";
		return 0;
	} catch (const std::exception& e) {
		std::cerr << "osv-core-cli: " << e.what() << "\n";
		return 2;
	}
}
