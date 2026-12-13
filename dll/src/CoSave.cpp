// The flags and last choices saved with the game (SKSE co-save), with the run counter, Transform.cpp's record and
// SceneWatch.cpp's watch poses.
#include "ScriptsInternal.h"
#include "Summon.h"

namespace OSV::Scripts
{
	namespace
	{
		std::map<std::string, std::int32_t> g_flags;
		std::map<std::string, std::string>  g_choices;   // script id -> its last choice "beat:index"

		constexpr std::uint32_t kUid = 'OSVN';
		constexpr std::uint32_t kFlags = 'FLAG';
		constexpr std::uint32_t kChoices = 'CHOI';
		constexpr std::uint32_t kTransforms = 'TRNS';   // Transform.cpp: actors in another form
		constexpr std::uint32_t kSummons = 'SUMN';
		constexpr std::uint32_t kRunSequence = 'RUNS';
		constexpr std::uint32_t kWatchPoses = 'WTCH';
		constexpr std::uint32_t kSeatChair = 'SCHR';
		constexpr std::uint32_t kVersion = 1;

		void Save(SKSE::SerializationInterface* a_intfc)
		{
			Transform::Save(a_intfc, kTransforms, kVersion);
			Summon::Save(a_intfc, kSummons);
			Scene::SaveWatchPoses(a_intfc, kWatchPoses);
			Scene::SaveSeatChair(a_intfc, kSeatChair);
			std::scoped_lock l(g_lock);
			const auto lastRun = g_runSequence.Last();
			a_intfc->WriteRecord(kRunSequence, kVersion, &lastRun, sizeof(lastRun));
			auto write = [a_intfc](const std::string& s) {
				const auto n = static_cast<std::uint32_t>(s.size());
				a_intfc->WriteRecordData(&n, sizeof(n));
				a_intfc->WriteRecordData(s.data(), n);
			};
			if (a_intfc->OpenRecord(kFlags, kVersion)) {
				const auto n = static_cast<std::uint32_t>(g_flags.size());
				a_intfc->WriteRecordData(&n, sizeof(n));
				for (const auto& [k, v] : g_flags) {
					write(k);
					a_intfc->WriteRecordData(&v, sizeof(v));
				}
			}
			if (a_intfc->OpenRecord(kChoices, kVersion)) {
				const auto n = static_cast<std::uint32_t>(g_choices.size());
				a_intfc->WriteRecordData(&n, sizeof(n));
				for (const auto& [k, v] : g_choices) {
					write(k);
					write(v);
				}
			}
		}

		std::string SavedStoryId(const std::string& a_id);   // g_lock is held by the co-save loader

		void Load(SKSE::SerializationInterface* a_intfc)
		{
			std::scoped_lock l(g_lock);
			g_flags.clear();
			g_choices.clear();
			auto read = [a_intfc](std::string& s) {
				std::uint32_t n = 0;
				if (a_intfc->ReadRecordData(&n, sizeof(n)) != sizeof(n) || n > 4096) return false;
				s.resize(n);
				return n == 0 || a_intfc->ReadRecordData(s.data(), n) == n;
			};
			std::uint32_t type = 0, version = 0, length = 0;
			Transform::Revert();
			Summon::Revert();
			Scene::RevertWatchPoses();
			Scene::RevertSeatChair();
			while (a_intfc->GetNextRecordInfo(type, version, length)) {
				if (type == kSeatChair) {
					Scene::LoadSeatChair(a_intfc, version, length);
					continue;
				}
				if (type == kWatchPoses) {
					Scene::LoadWatchPoses(a_intfc, version, length);
					continue;
				}
				if (type == kRunSequence) {
					std::uint64_t lastRun = 0;
					if (version == kVersion && length == sizeof(lastRun) &&
						a_intfc->ReadRecordData(&lastRun, sizeof(lastRun)) == sizeof(lastRun))
						g_runSequence.Restore(lastRun);
					continue;
				}
				if (type == kTransforms) {
					Transform::Load(a_intfc);
					continue;
				}
				if (type == kSummons) {
					Summon::Load(a_intfc, version, length);
					continue;
				}
				if (type != kFlags && type != kChoices) continue;   // a newer record this build doesn't know
				std::uint32_t n = 0;
				if (a_intfc->ReadRecordData(&n, sizeof(n)) != sizeof(n)) continue;
				for (std::uint32_t i = 0; i < n; ++i) {
					std::string k, v;
					std::int32_t iv = 0;
					if (!read(k)) break;
					if (type == kFlags) {
						if (a_intfc->ReadRecordData(&iv, sizeof(iv)) != sizeof(iv)) break;
						// Legacy saves can have several spellings. Prefer an already folded key, then the first saved value.
						const auto key = FoldId(k);
						if (k == key) g_flags[key] = iv;
						else g_flags.try_emplace(key, iv);
					} else if (type == kChoices) {
						if (!read(v)) break;
						const auto story = SavedStoryId(k);
						if (k == story) g_choices[story] = v;
						else g_choices.try_emplace(story, v);
					}
				}
			}
			logger::info("save loaded: {} flags, {} last choices", g_flags.size(), g_choices.size());
		}

		void Revert(SKSE::SerializationInterface*)
		{
			Transform::Revert();
			Summon::Revert();
			Scene::RevertWatchPoses();
			Scene::RevertSeatChair();
			std::scoped_lock l(g_lock);
			g_flags.clear();
			g_choices.clear();
		}

		std::string SavedStoryId(const std::string& a_id) { return StoryOf(*g_state, a_id); }
	}

	std::int32_t GetFlag(const std::string& a_key)
	{
		std::scoped_lock l(g_lock);
		const auto it = g_flags.find(FoldId(a_key));
		return it == g_flags.end() ? 0 : it->second;
	}

	void SetFlag(const std::string& a_key, std::int32_t a_value)
	{
		{
			std::scoped_lock l(g_lock);
			g_flags[FoldId(a_key)] = a_value;
		}
		Quests::FlagsChanged();   // the dialogue gates of quest starts read flags
	}

	json ApplySets(const json& a_sets, bool a_notifyQuests)
	{
		json before = json::object();
		if (!a_sets.is_object()) return before;
		{
			std::scoped_lock l(g_lock);
			std::set<std::string> touched;
			for (auto& [k, v] : a_sets.items()) {
				const auto key = FoldId(k);
				const auto it = g_flags.find(key);
				const auto old = it == g_flags.end() ? 0 : it->second;
				std::int32_t value = 0;
				if (v.is_number_integer()) value = v.get<std::int32_t>();
				else if (v.is_string()) {
					const auto& text = v.get_ref<const std::string&>();
					try {
						const auto n = std::stoi(text);
						value = (text.front() == '+' || text.front() == '-') ? old + n : n;
					} catch (...) {
						continue;
					}
				} else continue;
				if (touched.insert(key).second) before[k] = old;
				g_flags[key] = value;
				logger::info("flag {} = {}", k, value);
			}
		}
		if (a_notifyQuests && !before.empty()) Quests::FlagsChanged();
		return before;
	}

	std::string LastChoice(const std::string& a_script)
	{
		const auto story = Story(a_script);
		std::scoped_lock l(g_lock);
		const auto it = g_choices.find(story);
		return it == g_choices.end() ? std::string() : it->second;
	}

	void SetLastChoice(const std::string& a_script, const std::string& a_choice)
	{
		const auto story = Story(a_script);
		std::scoped_lock l(g_lock);
		g_choices[story] = a_choice;
	}

	void RegisterSerialization()
	{
		const auto s = SKSE::GetSerializationInterface();
		if (!s) return;
		s->SetUniqueID(kUid);
		s->SetSaveCallback(Save);
		s->SetLoadCallback(Load);
		s->SetRevertCallback(Revert);
	}
}
