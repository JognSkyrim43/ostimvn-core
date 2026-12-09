// The MCM's natives (script OStimVN, dll/papyrus/OStimVN.psc section "MCM"), called by OStimVN_MCM.psc
// (data/Source/Scripts, MCM Helper). Papyrus runs them on a VM thread: changes go to the game thread as a task.
#include "Common.h"
#include "Settings.h"
#include "Mcm.h"
#include "View.h"
#include "Scene.h"
#include "Scripts.h"
#include "Scenes.h"
#include "Web.h"

namespace OSV
{
	namespace Scripts
	{
		void Reload()
		{
			Load();
			ResolveFallbacks();
			// every story's first scene and dominant slots come from the scene files (the actor order at a start uses them)
			Scenes::Preload([]() {
				SKSE::GetTaskInterface()->AddTask([]() {
					if (CheckPairings() && View::Ready()) View::Send(R"({"type":"scripts"})");
				});
			});
			if (View::Ready()) View::Send(R"({"type":"scripts"})");   // the page takes the scripts again
		}
	}
}

namespace OSV::Mcm
{
	namespace
	{
		using Tag = RE::StaticFunctionTag;

		// one MCM value changed (OnSettingChange): "iTextSize:Overlay", "2" (toggles "1" / "0")
		void MCMSet(Tag*, RE::BSFixedString a_id, RE::BSFixedString a_value)
		{
			std::string id = a_id.c_str(), v = a_value.c_str();
			SKSE::GetTaskInterface()->AddTask([id, v]() { ApplyMcmSetting(id, v); });
		}

		// the MCM started or a game loaded: read OStimVN.ini and the MCM's files again
		void SettingsChanged(Tag*)
		{
			SKSE::GetTaskInterface()->AddTask([]() { ReloadSettings("MCM"); });
		}

		// "12 stories in 3 packs" (a story's pairing versions count once)
		RE::BSFixedString StoriesInfo(Tag*)
		{
			const auto  all = Scripts::All();
			std::size_t stories = 0, tests = 0;
			std::set<std::string> packs;
			for (auto& [id, sc] : all.items()) {
				if (!sc.is_object() || sc.contains("versionOf")) continue;
				if (Scripts::TestOnly(sc)) {
					++tests;
					continue;
				}
				++stories;
				packs.insert(sc.value("pack", std::string()));
			}
			auto s = std::to_string(stories) + (stories == 1 ? " story in " : " stories in ") + std::to_string(packs.size()) + (packs.size() == 1 ? " pack" : " packs");
			if (tests) s += " (+" + std::to_string(tests) + " dev tests)";
			if (const auto newer = Scripts::NewerApiPacks().size())
				s += ", " + std::to_string(newer) + (newer == 1 ? " pack needs" : " packs need") + " a newer OStim VN";
			return s;
		}

		RE::BSFixedString MissingAnimations(Tag*, RE::BSFixedString a_id)
		{
			std::set<std::string> names;
			const auto collect = [&](const json& a_script) {
				if (!a_script.is_object() || Scripts::TestOnly(a_script)) return;
				const auto it = a_script.find("missingAnimationPacks");
				if (it == a_script.end() || !it->is_array()) return;
				for (const auto& name : *it)
					if (name.is_string()) names.insert(name.get<std::string>());
			};
			if (*a_id.c_str()) collect(Scripts::Get(a_id.c_str()));
			else for (const auto& script : Scripts::All()) collect(script);
			std::string out;
			for (const auto& name : names) {
				if (!out.empty()) out += ", ";
				out += name;
			}
			return out;
		}

		// the title of the story that plays now (its English text), or ""
		RE::BSFixedString PlayingStory(Tag*)
		{
			if (!Scene::Active()) return "";
			const auto id = Scene::CurrentScript();
			if (id.empty()) return "";
			const auto sc = Scripts::Get(id);
			const auto t = sc.is_object() && sc.contains("title") ? sc["title"] : json();
			if (t.is_string()) return t.get<std::string>();
			if (t.is_object() && t.contains("en") && t["en"].is_string()) return t["en"].get<std::string>();
			if (t.is_object() && !t.empty() && t.begin()->is_string()) return t.begin()->get<std::string>();
			return id;
		}

		// the Characters page's address, or "" when the web server is off
		RE::BSFixedString CharactersUrl(Tag*)
		{
			const auto b = Web::Base();
			return b.empty() ? std::string() : b + "/characters.html";
		}

		// read the script packs again (Data/OStimVN/scripts); a story that plays keeps playing
		bool ReloadStories(Tag*)
		{
			SKSE::GetTaskInterface()->AddTask([]() {
				logger::info("MCM: reloading the script packs");
				Scripts::Reload();
			});
			return true;
		}

		RE::BSFixedString GetVersion(Tag*) { return OSV_VERSION_STRING; }
		std::int32_t      GetApiVersion(Tag*) { return kApiVersion; }

		bool RegisterFunctions(RE::BSScript::IVirtualMachine* a_vm)
		{
			constexpr auto c = "OStimVN";
			a_vm->RegisterFunction("MCMSet", c, MCMSet);
			a_vm->RegisterFunction("SettingsChanged", c, SettingsChanged);
			a_vm->RegisterFunction("StoriesInfo", c, StoriesInfo);
			a_vm->RegisterFunction("MissingAnimations", c, MissingAnimations);
			a_vm->RegisterFunction("PlayingStory", c, PlayingStory);
			a_vm->RegisterFunction("CharactersUrl", c, CharactersUrl);
			a_vm->RegisterFunction("ReloadStories", c, ReloadStories);
			a_vm->RegisterFunction("GetVersion", c, GetVersion);
			a_vm->RegisterFunction("GetApiVersion", c, GetApiVersion);
			logger::info("papyrus: OStimVN MCM natives registered");
			return true;
		}
	}

	void Register()
	{
		if (const auto p = SKSE::GetPapyrusInterface(); !p || !p->Register(RegisterFunctions)) logger::error("papyrus: could not register the MCM natives");
	}
}
