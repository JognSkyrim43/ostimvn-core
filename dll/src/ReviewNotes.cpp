#include "ReviewNotes.h"
#include "Scripts.h"

namespace OSV
{
	namespace
	{
		namespace fs = std::filesystem;

		bool SafePack(std::string_view a_pack)
		{
			return !a_pack.empty() && a_pack.back() != '.' && a_pack.back() != ' ' &&
			       std::ranges::none_of(a_pack, [](unsigned char c) {
				       return c < 32 || std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos;
			       });
		}

		// Read the complete records, including when a crash left an incomplete final write.
		template <class Fn>
		void Read(const fs::path& a_file, Fn a_record)
		{
			if (!fs::exists(a_file)) return;
			std::ifstream in(a_file, std::ios::binary);
			if (!in) throw std::runtime_error("could not read review file");
			for (std::string line; std::getline(in, line);) {
				const auto record = json::parse(line, nullptr, false);
				if (record.is_object()) a_record(record);
			}
			if (!in.eof()) throw std::runtime_error("could not read review file");
		}

		void Append(const fs::path& a_file, const json& a_record)
		{
			const auto body = a_record.dump(-1, ' ', false, json::error_handler_t::replace);
			if (body.size() > 1024 * 1024) throw std::runtime_error("review record is too large");
			fs::create_directories(a_file.parent_path());
			std::string line;
			if (fs::exists(a_file) && fs::file_size(a_file) > 0) {
				std::ifstream in(a_file, std::ios::binary);
				in.seekg(-1, std::ios::end);
				if (in.get() != '\n') line += '\n';
			}
			line += body;
			line += '\n';
			// A single append also keeps the report tool's resolution records from interleaving with game writes.
			const auto file = CreateFileW(a_file.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
				nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("could not open review file for writing");
			DWORD written = 0;
			const auto ok = WriteFile(file, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
			CloseHandle(file);
			if (!ok || written != line.size()) throw std::runtime_error("could not write review file");
		}

		std::string Timestamp()
		{
			SYSTEMTIME t{};
			GetSystemTime(&t);
			return std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}.{:03}Z", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
		}

		std::map<std::string, json> Notes(const fs::path& a_file, const std::string& a_version)
		{
			std::map<std::string, json> notes;
			Read(a_file, [&](const json& r) {
				if (r.contains("id") && r["id"].is_string() && r.value("version", "") == a_version) {
					const auto id = r["id"].get<std::string>();
					if (r.value("status", "") == "resolved") {
						const auto prior = notes.find(id);
						if (prior == notes.end() || prior->second.value("revision", "") != r.value("previousRevision", "")) return;
					}
					notes[id] = r;
				}
			});
			return notes;
		}

		bool Covered(const fs::path& a_file, const json& a_visit)
		{
			bool found = false;
			Read(a_file, [&](const json& r) {
				if (r.value("version", "") == a_visit.at("version").get_ref<const std::string&>() && r.value("beat", "") == a_visit.at("beat").get_ref<const std::string&>() &&
				    r.value("choiceKey", "") == a_visit.at("choiceKey").get_ref<const std::string&>() && r.value("nextBeat", "") == a_visit.at("nextBeat").get_ref<const std::string&>()) found = true;
			});
			return found;
		}

		bool ValidId(std::string_view a_id)
		{
			return !a_id.empty() && a_id.size() <= 80 && std::ranges::all_of(a_id, [](unsigned char c) {
				return std::isalnum(c) || c == '-';
			});
		}
	}

	bool ReviewNotesCall(const std::string& a_op, const json& a_args, json& a_data, std::string& a_err)
	{
		if (!ReviewNotesEnabled()) {
			a_err = "Review notes are off";
			return false;
		}
		try {
			const auto version = a_args.value("version", "");
			const bool triggers = version == "@triggers";
			const auto script = triggers ? json() : Scripts::Get(version);
			const auto pack = triggers ? std::string("@triggers") : script.is_object() ? script.value("pack", "") : "";
			if (!SafePack(pack)) throw std::runtime_error("unknown review pack");
			const auto story = triggers ? version : Scripts::Story(version);
			const auto log = logger::log_directory();
			if (!log) throw std::runtime_error("could not find Skyrim's documents folder");
			const auto root = log->parent_path() / "OStimVN" / "notes";
			const auto filename = pack + ".jsonl";
			const auto file = triggers ? root / "built-in" / "triggers.jsonl" : root / filename;
			const auto coverage = root / "coverage" / filename;

			if (a_op == "review-list") {
				a_data = json::array();
				for (const auto& [_, note] : Notes(file, version)) {
					if (note.value("status", "") == "open") a_data.push_back(note);
				}
				return true;
			}

			const auto beat = a_args.value("beat", "");
			if (beat.empty() || (!triggers && !script.at("beats").contains(beat))) throw std::runtime_error("unknown review beat");
			const auto run = a_args.value("run", "");
			if (!ValidId(run)) throw std::runtime_error("invalid review run");
			if (a_op == "review-visit") {
				if (triggers) return true;
				const auto choice = a_args.value("choiceIndex", -1);
				const auto choiceKey = a_args.value("choiceKey", "");
				const auto next = a_args.value("nextBeat", "");
				const auto& b = script["beats"][beat];
				if (choice < -1 || (choice >= 0 && (!b.contains("choices") || static_cast<std::size_t>(choice) >= b["choices"].size())) ||
				    (!next.empty() && !script["beats"].contains(next))) throw std::runtime_error("invalid review visit");
				const json visit{ { "pack", pack }, { "story", story }, { "version", version }, { "beat", beat },
					{ "choiceIndex", choice }, { "choiceKey", choiceKey }, { "nextBeat", next }, { "run", run }, { "timestamp", Timestamp() } };
				if (!Covered(coverage, visit)) Append(coverage, visit);
				return true;
			}

			const auto id = a_args.value("id", "");
			const auto revision = a_args.value("revision", "");
			if (!ValidId(id) || !ValidId(revision)) throw std::runtime_error("invalid review note ID");
			const auto notes = Notes(file, version);
			const auto existing = notes.find(id);
			const bool edit = existing != notes.end();
			if (edit && existing->second.value("revision", "") == revision) {
				a_data = existing->second;
				return true;  // retry after a lost reply
			}
			const auto previous = a_args.value("previousRevision", "");
			const bool remove = a_args.value("remove", false);
			if (edit ? (existing->second.value("revision", "") != previous || existing->second.value("status", "") != "open") :
			           (remove || !previous.empty())) throw std::runtime_error("review note changed; reopen the panel");
			auto record = edit ? existing->second : a_args.at("target");
			if (!record.is_object() || record.value("lineKey", "").empty() || (edit && record.value("beat", "") != beat))
				throw std::runtime_error("invalid review target");
			if (!remove) {
				const auto kind = a_args.value("kind", "");
				const auto body = a_args.value("text", "");
				if (!(kind == "note" || kind == "delete-line" || kind == "add-after" || kind == "change-to") ||
				    body.size() > 12000 || (body.empty() && kind != "delete-line")) throw std::runtime_error("invalid review note");
				record["kind"] = kind;
				record["text"] = body;
			}
			if (!edit) {
				record["pack"] = pack;
				record["story"] = story;
				record["version"] = version;
				record["beat"] = beat;
				record["run"] = run;
			}
			record["id"] = id;
			record["revision"] = revision;
			record["previousRevision"] = previous;
			record["status"] = remove ? "deleted" : "open";
			record["timestamp"] = Timestamp();
			Append(file, record);
			a_data = std::move(record);
			return true;
		} catch (const std::exception& e) {
			logger::warn("Review notes: {}", e.what());
			a_err = "could not access review notes";
			return false;
		}
	}
}
