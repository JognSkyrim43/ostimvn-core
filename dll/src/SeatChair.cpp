// OSV::Scene: a conjured chair for a seated watch (setup.seat.summon; docs/api.md section 12, "Seat and focus").
//
// No free chair or bench near the cast and the story says summon: a vanilla chair is placed between the player and the
// cast, turned to face them, with the conjure flash and sound (Skyrim.esm SummonTargetFX + its sound, as Summon.cpp's
// summoned actors). It is the seat's furniture like a found one. When nobody uses it any more (the seat ended, and the
// leaver of a swap got up), it fades with the unsummon shader and is deleted. A save made meanwhile keeps the chair's
// form id in the co-save ('SCHR'); loading that save deletes the leftover (only a dynamic FF reference).
// Game thread only.
#include "SceneInternal.h"
#include "Summon.h"

namespace OSV::Scene
{
	namespace
	{
		using namespace std::chrono_literals;
		constexpr std::array<RE::FormID, 2> kChairBases{ 0x06B691, 0x0B9C04 };   // Skyrim.esm NobleChair01, CommonChair02
		// from the first cast actor: never nearer than kMinFromCast, so the chair stands outside a ring or circle the scene
		// sits in (the U playtest's 07b conjured one 170 units away, inside the candles, beside the pair)
		constexpr float kMinFromCast = 280.0f, kMaxFromCast = 400.0f;

		RE::FormID              g_chair = 0;      // the conjured chair now (0: none)
		std::uint64_t           g_chairSeq = 0;
		std::vector<RE::FormID> g_loaded;         // leftovers named by the loaded save's co-save

		void Later(std::chrono::milliseconds a_delay, std::function<void()> a_task)
		{
			std::thread([a_delay, task = std::move(a_task), generation = LoadGeneration()]() {
				std::this_thread::sleep_for(a_delay);
				if (const auto tasks = SKSE::GetTaskInterface())
					tasks->AddTask([task, generation]() {
						if (LoadGeneration() == generation) task();
					});
			}).detach();
		}

		void Flash(RE::TESObjectREFR* a_ref, bool a_arriving)
		{
			if (!a_ref || !a_ref->Is3DLoaded()) return;
			if (a_arriving) {
				if (const auto art = RE::TESForm::LookupByID<RE::BGSArtObject>(0x03F811)) a_ref->ApplyArtObject(art, 1.25f);
			} else if (const auto shader = RE::TESForm::LookupByID<RE::TESEffectShader>(0x0EA8FF)) {
				a_ref->ApplyEffectShader(shader, 0.65f);
			}
			const auto sound = RE::TESForm::LookupByID<RE::BGSSoundDescriptorForm>(a_arriving ? 0x04E792 : 0x086EFE);
			RE::BSSoundHandle handle;
			if (const auto audio = RE::BSAudioManager::GetSingleton(); audio && sound && audio->GetSoundHandle(handle, sound)) {
				handle.SetPosition(a_ref->GetPosition());
				handle.Play();
			}
		}

		bool Delete(RE::FormID a_id)
		{
			if ((a_id >> 24) != 0xFF) return false;   // only a reference created at runtime
			const auto ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_id);
			if (!ref || !ref->GetBaseObject() || !ref->GetBaseObject()->Is(RE::FormType::Furniture)) return false;
			if (!ref->IsDisabled()) ref->Disable();
			ref->SetDelete(true);
			return true;
		}

		bool InUse()
		{
			return g_seat.phase != SeatPhase::None || SwapBusy() || NpcSeatActor() != nullptr;
		}
	}

	namespace detail
	{
		RE::TESObjectREFR* SummonSeatChair(RE::TESObjectREFR* a_center)
		{
			const auto pc = RE::PlayerCharacter::GetSingleton();
			const auto data = RE::TESDataHandler::GetSingleton();
			if (!pc || !a_center || !data || !pc->GetParentCell()) return nullptr;
			RE::TESBoundObject* base = nullptr;
			for (const auto id : kChairBases)
				if ((base = RE::TESForm::LookupByID<RE::TESBoundObject>(id))) break;
			if (!base) return nullptr;
			// between the cast and the player, at a comfortable distance, facing the cast
			const auto c = a_center->GetPosition(), p = pc->GetPosition();
			RE::NiPoint3 dir{ p.x - c.x, p.y - c.y, 0.0f };
			auto len = std::hypot(dir.x, dir.y);
			if (len < 1.0f) {
				const auto a = pc->GetAngleZ();
				dir = { -std::sin(a), -std::cos(a), 0.0f };
				len = 1.0f;
			}
			dir = dir / len;
			const float dist = std::clamp(len, kMinFromCast, kMaxFromCast);
			RE::NiPoint3 at{ c.x + dir.x * dist, c.y + dir.y * dist, p.z };
			if (const auto ground = Summon::OnNavmesh(pc->GetParentCell(), at)) at = *ground;
			else if (std::abs(p.z - c.z) < 64.0f) at.z = std::min(p.z, c.z);
			const RE::NiPoint3 angle{ 0.0f, 0.0f, std::atan2(-dir.x, -dir.y) };   // the chair's front looks back at the cast
			const auto ref = data->CreateReferenceAtLocation(base, at, angle, pc->GetParentCell(), pc->GetWorldspace(),
				nullptr, nullptr, {}, false, false).get();
			if (!ref) return nullptr;
			if (g_chair && g_chair != ref->GetFormID()) Delete(g_chair);
			g_chair = ref->GetFormID();
			++g_chairSeq;
			logger::info("seat: conjured a chair {:08X} ({:.0f} units from the scene)", g_chair, dist);
			const auto handle = ref->CreateRefHandle();
			Later(150ms, [handle]() { if (const auto r = handle.get()) Flash(r.get(), true); });
			return ref.get();
		}

		bool IsSeatChairConjured(RE::TESObjectREFR* a_ref) { return a_ref && g_chair && a_ref->GetFormID() == g_chair; }

		// the seat is over: the chair goes once nobody sits on it (a swap's leaver may still)
		void ReleaseSeatChair()
		{
			if (!g_chair) return;
			const auto seq = g_chairSeq;
			auto poll = std::make_shared<std::function<void(int)>>();
			*poll = [seq, poll](int a_tries) {
				if (seq != g_chairSeq || !g_chair) { *poll = nullptr; return; }
				if (InUse() && a_tries < 3600) return Later(500ms, [poll, a_tries]() { if (*poll) (*poll)(a_tries + 1); });
				const auto id = std::exchange(g_chair, 0u);
				const auto ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(id);
				*poll = nullptr;
				if (ref && ref->Is3DLoaded()) Flash(ref, false);
				Later(700ms, [id]() {
					if (Delete(id)) logger::info("seat: the conjured chair {:08X} is gone", id);
				});
			};
			Later(1500ms, [poll]() { if (*poll) (*poll)(0); });
		}
	}

	void SaveSeatChair(SKSE::SerializationInterface* a_save, std::uint32_t a_type)
	{
		if (g_chair) a_save->WriteRecord(a_type, 1, &g_chair, sizeof(g_chair));
	}

	void LoadSeatChair(SKSE::SerializationInterface* a_save, std::uint32_t a_version, std::uint32_t a_length)
	{
		RE::FormID saved = 0, id = 0;
		if (a_version != 1 || a_length != sizeof(saved) || a_save->ReadRecordData(saved) != sizeof(saved)) return;
		if (a_save->ResolveFormID(saved, id) && (id >> 24) == 0xFF) g_loaded.push_back(id);
	}

	void RevertSeatChair()
	{
		g_chair = 0;
		++g_chairSeq;
		g_loaded.clear();
	}

	void SeatChairLoaded()
	{
		auto ids = std::exchange(g_loaded, {});
		if (ids.empty()) return;
		if (const auto tasks = SKSE::GetTaskInterface())
			tasks->AddTask([ids = std::move(ids), generation = LoadGeneration()]() {
				if (generation != LoadGeneration()) return;
				for (const auto id : ids)
					if (Delete(id)) logger::info("seat: removed a conjured chair {:08X} left in the loaded save", id);
			});
	}
}
