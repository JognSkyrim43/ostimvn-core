// Quests (QuestsInternal.h has the whole picture): reading every pack's quests.json and finding its records in the
// exported light plugin (starts, quests, objectives, affection, event starts).
#include "QuestsInternal.h"

namespace OSV::Quests
{
	namespace
	{
		std::mutex                  g_lock;
		std::shared_ptr<const Data> g_data = std::make_shared<Data>();
	}

	namespace detail
	{
		std::shared_ptr<const Data> Snapshot()
		{
			std::scoped_lock l(g_lock);
			return g_data;
		}

		std::string StrOf(const json& a_j, const char* a_k)
		{
			return a_j.is_object() && a_j.contains(a_k) && a_j[a_k].is_string() ? a_j[a_k].get<std::string>() : std::string();
		}

		// "000800" -> the runtime form id in that plugin, or 0
		RE::FormID Resolve(const std::string& a_hex, const std::string& a_plugin)
		{
			if (a_hex.empty()) return 0;
			try {
				const auto local = static_cast<RE::FormID>(std::stoul(a_hex, nullptr, 16));
				const auto dh = RE::TESDataHandler::GetSingleton();
				const auto f = dh ? dh->LookupForm(local, a_plugin) : nullptr;
				return f ? f->GetFormID() : 0;
			} catch (...) {
				return 0;
			}
		}

		// "000803" -> the runtime form id that local id has in that plugin, whether the form is loaded now or not: the game
		// loads a quest's INFOs only while the quest runs, so the line of a quest that starts later (startsAfter) is not
		// there at kDataLoaded; its id is fixed all the same (the plugin's load index and the local id). 0: no such plugin
		RE::FormID RuntimeId(const std::string& a_hex, const std::string& a_plugin)
		{
			if (a_hex.empty()) return 0;
			try {
				const auto local = static_cast<RE::FormID>(std::stoul(a_hex, nullptr, 16));
				const auto dh = RE::TESDataHandler::GetSingleton();
				const auto file = dh ? dh->LookupModByName(a_plugin) : nullptr;
				if (!file || file->compileIndex == 0xFF) return 0;
				if (file->IsLight()) return 0xFE000000u | (static_cast<RE::FormID>(file->smallFileCompileIndex) << 12) | (local & 0xFFFu);
				return (static_cast<RE::FormID>(file->compileIndex) << 24) | (local & 0xFFFFFFu);
			} catch (...) {
				return 0;
			}
		}

		// a comparison as the checker writes it: ">=20", "<3", "==1", "!=0", or a bare number (==)
		bool Compare(std::int32_t a_v, const json& a_cond)
		{
			std::string s = a_cond.is_string() ? a_cond.get<std::string>() : a_cond.is_number() ? std::to_string(a_cond.get<std::int64_t>()) : std::string();
			std::erase_if(s, [](unsigned char c) { return std::isspace(c); });
			std::string op = "==";
			for (const char* o : { ">=", "<=", "==", "!=", ">", "<" })
				if (s.rfind(o, 0) == 0) {
					op = o;
					s = s.substr(std::string_view(o).size());
					break;
				}
			std::int32_t n = 0;
			try {
				n = std::stoi(s);
			} catch (...) {
				return false;
			}
			if (op == ">=") return a_v >= n;
			if (op == "<=") return a_v <= n;
			if (op == ">") return a_v > n;
			if (op == "<") return a_v < n;
			if (op == "!=") return a_v != n;
			return a_v == n;
		}
	}

	namespace
	{
		// npcs[k].affection (ranks, lower, quiet) and npcs[k].fids.affection (the faction the export wrote)
		void LoadAffection(std::map<std::string, AffectionDef>& a_out, const std::string& a_pack, const std::string& a_plugin, const std::string& a_key, const json& a_npc)
		{
			if (!a_npc.is_object() || !a_npc.contains("fids") || !a_npc["fids"].is_object()) return;
			const auto fid = Resolve(StrOf(a_npc["fids"], "affection"), a_plugin);
			if (!fid) return;
			AffectionDef def;
			def.faction = fid;
			def.name = StrOf(a_npc, "name").empty() ? a_key : StrOf(a_npc, "name");
			const auto cfg = a_npc.value("affection", json::object());
			if (cfg.is_object()) {
				def.lower = cfg.value("lower", false);
				def.quiet = cfg.value("quiet", false);
				static const std::pair<const char*, std::int32_t> kRanks[] = { { "friend", 1 }, { "confidant", 2 }, { "ally", 3 }, { "lover", 4 } };
				if (cfg.contains("ranks") && cfg["ranks"].is_object())
					for (const auto& [name, rank] : kRanks)
						if (cfg["ranks"].contains(name) && cfg["ranks"][name].is_number_integer()) def.ranks.emplace_back(cfg["ranks"][name].get<std::int32_t>(), rank);
				std::ranges::sort(def.ranks);
			}
			a_out[a_pack + "|" + a_key] = std::move(def);
		}
	}

	void Load()
	{
		auto d = std::make_shared<Data>();
		const auto root = std::filesystem::path(GameRelative("Data/OStimVN/scripts"));
		const auto newer = Scripts::NewerApiPacks();
		const auto dh = RE::TESDataHandler::GetSingleton();
		std::error_code ec;
		std::vector<std::filesystem::path> files;
		if (std::filesystem::is_directory(root, ec))
			for (const auto& p : std::filesystem::directory_iterator(root, ec))
				if (p.is_directory(ec) && std::filesystem::exists(p.path() / "pack.json", ec) && std::filesystem::exists(p.path() / "quests.json", ec) &&
					std::ranges::find(newer, p.path().filename().string()) == newer.end())
					files.push_back(p.path() / "quests.json");
		std::ranges::sort(files);
		for (const auto& f : files) {
			const auto pack = f.parent_path().filename().string();
			json m;
			try {
				std::ifstream in(f, std::ios::binary);
				m = json::parse(in);
			} catch (const std::exception& e) {
				logger::error("quests: {} does not load: {}", f.string(), e.what());
				continue;
			}
			const auto plugin = StrOf(m, "plugin");
			if (plugin.empty() || !dh || (!dh->LookupLoadedModByName(plugin) && !dh->LookupLoadedLightModByName(plugin))) {
				logger::warn("quests: pack {}: the plugin '{}' is not enabled: its quests are off (enable it in the load order)", pack, plugin);
				continue;
			}
			if (!m.contains("quests") || !m["quests"].is_object()) continue;
			d->eventNames.AddPack(pack);
			if (m.contains("npcs") && m["npcs"].is_object())
				for (const auto& [k, n] : m["npcs"].items()) {
					if (const auto id = StrOf(n, "id"); !id.empty()) d->npcs.Add(pack + ":" + k, { id, StrOf(n, "ref") });
					LoadAffection(d->affection, pack, plugin, k, n);
				}
			std::size_t nq = 0, ns = 0;
			for (const auto& [qk, q] : m["quests"].items()) {
				if (!q.is_object()) continue;
				QuestDef qd;
				qd.pack = pack;
				qd.key = qk;
				qd.title = StrOf(q, "title");
				qd.startsWithGame = q.value("startsWithGame", true);
				if (q.contains("startsAfter") && q["startsAfter"].is_object()) {
					for (const auto& [id, c] : q["startsAfter"].items()) {
						const auto other = ResolveId(id);
						if (!other) logger::warn("quests: pack {}: quest '{}' starts after {}, which is not in the game (is that mod enabled?): it never starts", pack, qk, id);
						else qd.after.emplace_back(other, c);
					}
					// it starts when the other quests get there, not with the game; one missing: never
					qd.startsWithGame = false;
					if (qd.after.size() != q["startsAfter"].size()) qd.after.clear();
				}
				qd.form = Resolve(q.contains("fids") ? StrOf(q["fids"], "quest") : std::string(), plugin);
				if (!qd.form) {
					logger::warn("quests: pack {}: quest '{}' is not in {} (export the plugin again from the Studio)", pack, qk, plugin);
					continue;
				}
				for (const auto& s : q.value("stages", json::array())) {
					if (!s.is_object() || !s.contains("stage") || !s["stage"].is_number_integer()) continue;
					const auto n = static_cast<std::uint16_t>(s["stage"].get<int>());
					qd.stages.push_back(n);
					for (const auto& o : s.value("objectives", json::array()))
						if (o.is_object() && o.contains("index") && o["index"].is_number_integer()) qd.objectives.push_back({ static_cast<std::uint16_t>(o["index"].get<int>()), n });
				}
				std::ranges::sort(qd.stages);
				bool prompts = false;
				for (const auto& st : q.value("starts", json::array())) {
					if (!st.is_object() || !st.contains("fids")) continue;
					StartDef sd;
					sd.pack = pack;
					sd.quest = qk;
					sd.id = StrOf(st, "id");
					if (st.contains("stories") && st["stories"].is_array()) {
						for (const auto& x : st["stories"])
							if (x.is_string() && !x.get<std::string>().empty()) sd.stories.push_back(x.get<std::string>());
					} else if (const auto one = StrOf(st, "story"); !one.empty()) sd.stories.push_back(one);
					sd.menu = StrOf(st, "pick") == "menu";
					sd.follow = !st.contains("follow") || st["follow"] != false;
					sd.refuse = StrOf(st, "refuse");
					sd.dialogueRefusals = m.contains("dialogueRefusals") && m["dialogueRefusals"] == true;
					sd.npc = StrOf(st, "npc");
					sd.holdCast = st.contains("holdCast") && st["holdCast"] == true;
					// an Interact start has "interact" (the prompt's word); its trigger is its effect, not a dialogue INFO
					const bool spell = st.contains("spell") && !st.contains("interact");
					sd.interact = st.contains("interact") || spell;
					// an event start: its trigger is an event, its conditions sit on its effect
					if (!sd.interact && st.contains("on")) {
						sd.on = StrOf(st, "on");
						sd.parallelStages = st.contains("parallelStages") && st["parallelStages"] == true;
						sd.event = StrOf(st, "event");
						sd.at = st.contains("at") && st["at"].is_number_integer() ? st["at"].get<int>() : -1;
					}
					sd.info = Resolve(StrOf(st["fids"], sd.interact || !sd.on.empty() ? "effect" : "info"), plugin);
					// a Talk to start's INFO is loaded only while its quest runs: take its id from the plugin
					if (!sd.info && !sd.interact && sd.on.empty()) sd.info = RuntimeId(StrOf(st["fids"], "info"), plugin);
					if (sd.interact) sd.spell = Resolve(StrOf(st["fids"], "spell"), plugin);
					if (spell && sd.spell) qd.powers.push_back(sd.spell);
					if (!sd.info) {
						logger::warn("quests: pack {}: start '{}' of quest '{}' is not in {} (export the plugin again)", pack, sd.id, qk, plugin);
						continue;
					}
					const auto when = st.value("when", json::object());
					if (when.is_object()) sd.when = when;
					if (when.is_object() && when.contains("flags") && when["flags"].is_object() && !when["flags"].empty()) {
						sd.flags = when["flags"];
						sd.gate = Resolve(StrOf(st["fids"], "gate"), plugin);
					}
					if (st.contains("cooldown")) {
						const auto& c = st["cooldown"];
						const bool once = c.is_string() && c.get<std::string>() == "once";
						if (once || (c.is_number() && c.get<float>() > 0.0f)) {
							sd.cooldownHours = once ? -1.0f : c.get<float>();
							sd.cooldown = Resolve(StrOf(st["fids"], "cooldown"), plugin);
							if (!sd.cooldown) logger::warn("quests: pack {}: start '{}' has a cooldown but its global is not in {} (export the plugin again)", pack, sd.id, plugin);
						}
					}
					if (st.contains("summon")) sd.summon = st["summon"];
					sd.onEnd = st.value("onEnd", json::object());
					if (st.contains("endings") && st["endings"].is_object()) {
						sd.endings = st["endings"];
						for (const auto& [id, _] : sd.endings.items())
							if (const auto first = sd.endingIds.Add(id); !first.empty())
								logger::warn("quests: pack {}: start '{}': ending ids '{}' and '{}' differ only by case; non-exact spelling resolves to '{}'", pack, sd.id, first, id, first);
					}
					for (auto& sid : sd.stories) {
						sid = Scripts::CanonicalId(sid);
						if (!Scripts::Get(sid).is_object()) logger::warn("quests: pack {}: start '{}' plays story '{}', which no pack has", pack, sd.id, sid);
					}
					prompts = prompts || (sd.interact && !spell);
					d->starts[sd.info] = std::move(sd);
					++ns;
				}
				if (prompts) {
					qd.perk = Resolve(q.contains("fids") ? StrOf(q["fids"], "perk") : std::string(), plugin);
					if (!qd.perk) logger::warn("quests: pack {}: quest '{}' has prompts but its perk is not in {} (export the plugin again)", pack, qk, plugin);
				}
				for (const auto& [other, _] : qd.after) d->watch[other].push_back(qd.form);
				d->keys[pack + "|" + qk] = qd.form;
				d->quests[qd.form] = std::move(qd);
				++nq;
			}
			logger::info("quests: pack {}: {} quests, {} starts (plugin {})", pack, nq, ns, plugin);
		}
		for (const auto& [_, start] : d->starts)
			if (start.on == "script" && !start.event.empty()) d->eventNames.Add(start.pack, start.event);
		{
			std::scoped_lock l(g_lock);
			g_data = std::move(d);
		}
		// a reload while a game runs (the MCM's Reload stories) may bring a new quest's perk
		if (const auto t = SKSE::GetTaskInterface()) t->AddTask([]() { GrantPerks(); });
	}

	std::string ResolveNearbyId(const std::string& a_id)
	{
		return Snapshot()->npcs.ResolveNearbyId(a_id);
	}
}
