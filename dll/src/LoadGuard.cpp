// A guard for a game crash on loading a save, seen 3 times in playtest AB (2026-12-15, notes/AB-report.md):
// EXCEPTION_ACCESS_VIOLATION at SkyrimSE.exe+0290130 (1.6.1170, ID 18301+0x20, movss xmm0,[rcx+0x40]) on the render
// thread, while the load screen's MistMenu draws (ID 52308 -> 52727 -> NiCamera 106437 -> BSShaderAccumulator 106592 ->
// 107125 -> SceneGraph 36845, next to SceneGraph::GetNearClipValue 36844). 18301 is a BGSLightingTemplate function;
// +0x40 in a BGSLightingTemplate is data.clipDist (TESForm 0x20 + INTERIOR_DATA 0x20), so 36845 is the far clip of the
// interior cell. rcx was 0x000A1196 every time: the form id of FarmLightingTemplate (Skyrim.esm), the template of the
// Hall of Attainment, where each crashing load began. The cell's LTMP slot still held the id read from the plugin, not
// yet turned into a pointer (InitItem), while the load screen asked it for the far clip: a race inside the game's own
// load, not something OStim VN writes. No OStim VN frame is on the stack.
//
// The guard sits on that one call (36845 -> 18301) and only on this game build: a template "pointer" below 4 GiB that
// is the form id of a lighting template is replaced with that template (what InitItem puts there a moment later);
// anything else below 4 GiB that is not a template's address gets a zeroed stand-in, so the read returns 0 for that
// frame of the load screen instead of crashing. Real pointers and null pass through untouched.
#include "LoadGuard.h"

namespace OSV::LoadGuard
{
	namespace
	{
		constexpr std::uint64_t kAboveIds = 0x1'0000'0000ull;   // form ids are 32 bits; Skyrim's heap lives above this
		constexpr std::uintptr_t kCallerOffset = 0xB3;          // 36845+0xB3: the call; the crash's return address is +0xB8
		constexpr std::uintptr_t kReadOffset = 0x20;            // 18301+0x20: movss xmm0, [rcx+0x40]

		// filled once on the main thread before the hook goes in, then only read (render thread): no lock
		std::vector<std::pair<std::uint32_t, RE::BGSLightingTemplate*>> g_byId;
		std::vector<std::uintptr_t>                                     g_addresses;

		alignas(16) std::array<std::uint8_t, 0x200> g_blank{};   // larger than a BGSLightingTemplate (0xA0)

		std::atomic<std::uint32_t> g_resolved{ 0 };
		std::atomic<std::uint32_t> g_blanked{ 0 };
		std::atomic<std::uint32_t> g_lastId{ 0 };

		using Fn = float(void*, void*, void*, void*);
		REL::Relocation<Fn> g_orig;

		// Kept free of calls and logging: it runs on the render thread inside the game's draw.
		void* Fix(std::uintptr_t a_value)
		{
			const auto id = static_cast<std::uint32_t>(a_value);
			const auto it = std::lower_bound(g_byId.begin(), g_byId.end(), id, [](const auto& e, std::uint32_t v) { return e.first < v; });
			if (it != g_byId.end() && it->first == id) {
				g_resolved.fetch_add(1, std::memory_order_relaxed);
				g_lastId.store(id, std::memory_order_relaxed);
				return it->second;
			}
			if (std::binary_search(g_addresses.begin(), g_addresses.end(), a_value)) return reinterpret_cast<void*>(a_value);
			g_blanked.fetch_add(1, std::memory_order_relaxed);
			g_lastId.store(id, std::memory_order_relaxed);
			return g_blank.data();
		}

		// The four integer argument registers pass through as they came (only the first is known: the template).
		float Thunk(void* a_template, void* a_2, void* a_3, void* a_4)
		{
			const auto value = reinterpret_cast<std::uintptr_t>(a_template);
			if (value != 0 && value < kAboveIds) a_template = Fix(value);
			return g_orig(a_template, a_2, a_3, a_4);
		}

		std::string Hex(std::uintptr_t a_at, std::size_t a_count)
		{
			std::string out;
			for (std::size_t i = 0; i < a_count; ++i) out += fmt::format("{:02X}", reinterpret_cast<const std::uint8_t*>(a_at)[i]);
			return out;
		}
	}

	void Install()
	{
		if (!REL::Module::IsAE() || REL::Module::get().version() != REL::Version(1, 6, 1170, 0)) {
			logger::info("load guard: not used (written for Skyrim 1.6.1170 only)");
			return;
		}
		const auto caller = REL::ID(36845).address();
		const auto callee = REL::ID(18301).address();
		const auto site = caller + kCallerOffset;
		const auto bytes = reinterpret_cast<const std::uint8_t*>(site);
		std::int32_t displacement = 0;
		std::memcpy(&displacement, bytes + 1, sizeof(displacement));
		static constexpr std::array<std::uint8_t, 5> kRead{ 0xF3, 0x0F, 0x10, 0x41, 0x40 };
		const bool readThere = std::memcmp(reinterpret_cast<const void*>(callee + kReadOffset), kRead.data(), kRead.size()) == 0;
		if (bytes[0] != 0xE8 || site + 5 + displacement != callee || !readThere) {
			logger::warn("load guard: not installed: the far-clip call is not where expected (call {}, read {})", Hex(site, 5), Hex(callee + kReadOffset, 5));
			return;
		}
		const auto data = RE::TESDataHandler::GetSingleton();
		if (!data) return;
		for (const auto form : data->GetFormArray<RE::BGSLightingTemplate>()) {
			if (!form) continue;
			g_byId.emplace_back(form->GetFormID(), form);
			g_addresses.push_back(reinterpret_cast<std::uintptr_t>(form));
		}
		std::ranges::sort(g_byId, {}, &decltype(g_byId)::value_type::first);
		std::ranges::sort(g_addresses);
		g_orig = SKSE::GetTrampoline().write_call<5>(site, Thunk);
		// the bytes before the read: if they load rcx from somewhere, the guard sees a cell rather than the template
		logger::info("load guard: on ({} lighting templates); the far-clip read starts {}", g_byId.size(), Hex(callee, kReadOffset + kRead.size()));
	}

	void Report()
	{
		const auto resolved = g_resolved.exchange(0);
		const auto blanked = g_blanked.exchange(0);
		if (!resolved && !blanked) return;
		const auto id = g_lastId.load();
		const auto form = RE::TESForm::LookupByID(id);
		const char* name = form ? form->GetFormEditorID() : nullptr;
		logger::warn("load guard: the load screen read {} interior lighting template(s) that were still a form id ({} put right, {} "
					 "given a blank; last {:08X}{}); the game would have crashed here (SkyrimSE.exe+0290130)",
			resolved + blanked, resolved, blanked, id, name && *name ? fmt::format(" {}", name) : std::string());
	}
}
