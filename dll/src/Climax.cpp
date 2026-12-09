// OStim's ModAPI, Threads interface and Papyrus API have no per-thread end-on-climax override.
// Its climax listeners run before ThreadActor::climaxInner writes the timer. Guard those writes
// at their source so we don't clear an existing duration timer or change the user's MCM.
#include "PCH.h"
#include "Climax.h"
#include "StoryLifetime.h"

#include <Windows.h>
#include <xbyak/xbyak.h>

namespace OSV::Climax
{
	namespace
	{
		// OStim Standalone 7.5.2a (OStim.dll 7.5.2.1): player-only, male/female or all actors, and NPC-only.
		constexpr std::uint32_t kTimestamp = 0x6AF6CB29;
		constexpr std::uint32_t kImageSize = 0x884000;
		constexpr std::array kSites{ 0xCA36Du, 0xCA3BEu, 0xCA3FCu };
		constexpr std::array<std::uint8_t, 17> kOriginal{
			0x48, 0x8B, 0x86, 0xB0, 0x00, 0x00, 0x00,                    // mov rax, [rsi+0xB0] (ThreadActor::thread)
			0xC7, 0x80, 0x24, 0x01, 0x00, 0x00, 0xA0, 0x0F, 0x00, 0x00  // mov dword [rax+0x124], 4000
		};
		// The continuations overwrite flags before reading them or tail-call.
		constexpr std::array<std::array<std::uint8_t, 13>, 3> kResume{{
			{ 0x80, 0xBE, 0xD5, 0x00, 0x00, 0x00, 0x00, 0x74, 0x1B, 0x80, 0xBE, 0xD6, 0x00 },
			{ 0x48, 0x8B, 0x8E, 0xB0, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x01, 0xFF, 0x50, 0x08 },
			{ 0x48, 0x8B, 0x8E, 0xB0, 0x00, 0x00, 0x00, 0x4C, 0x8D, 0x5C, 0x24, 0x60, 0x49 },
		}};
		// This nearby thread-ID load also checks the layout used by the guard.
		constexpr std::array<std::uint8_t, 6> kThreadIDLoad{ 0x48, 0x8B, 0xD0, 0x8B, 0x49, 0x10 };
		constexpr std::uint32_t kThreadIDLoadRva = 0xCA272;
		constexpr int kPlayerThreadId = 0;

		// Low bit: a story is playing. Remaining bits: generation, so a delayed page call
		// cannot guard a replacement thread. The x64 stub reads the flag from this aligned atomic.
		alignas(8) std::atomic<std::uint64_t> g_state{ 0 };
		static_assert(decltype(g_state)::is_always_lock_free && sizeof(g_state) == 8);
		std::atomic<std::uint32_t> g_watchThread{ 0 };
		static_assert(decltype(g_watchThread)::is_always_lock_free && sizeof(g_watchThread) == 4);
		bool g_installed = false;

		bool Matches(const std::uint8_t* a_image)
		{
			const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(a_image);
			const auto pe = reinterpret_cast<const IMAGE_NT_HEADERS64*>(a_image + dos->e_lfanew);
			if (pe->FileHeader.TimeDateStamp != kTimestamp || pe->OptionalHeader.SizeOfImage != kImageSize) return false;
			if (std::memcmp(a_image + kThreadIDLoadRva, kThreadIDLoad.data(), kThreadIDLoad.size())) return false;
			for (std::size_t i = 0; i < kSites.size(); ++i) {
				const auto site = a_image + kSites[i];
				if (std::memcmp(site, kOriginal.data(), kOriginal.size()) ||
					std::memcmp(site + kOriginal.size(), kResume[i].data(), kResume[i].size())) return false;
			}
			return true;
		}
	}

	std::uint64_t ThreadBoundary()
	{
		return AdvanceThreadBoundary(g_state);
	}

	bool CurrentThread(std::uint64_t a_thread) { return (g_state.load() & ~std::uint64_t{1}) == a_thread; }

	bool StoryPlaying(std::uint64_t a_thread, bool a_playing)
	{
		return SetThreadPlaying(g_state, a_thread, a_playing);
	}

	bool WatchSupported() { return g_installed; }

	void SetWatchThread(std::uint32_t a_id) { g_watchThread = a_id; }

	void Install(void* a_ostim)
	{
		const auto image = static_cast<std::uint8_t*>(a_ostim);
		if (!Matches(image)) {
			logger::warn("climax guard: unsupported OStim.dll build or modified timer code");
			return;
		}

		constexpr std::size_t kCodeSize = 512;
		const auto code = VirtualAlloc(nullptr, kCodeSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
		if (!code) {
			logger::warn("climax guard: could not allocate code");
			return;
		}
		std::array<const std::uint8_t*, kSites.size()> entries{};
		Xbyak::CodeGenerator stub(kCodeSize, code);
		for (std::size_t i = 0; i < kSites.size(); ++i) {
			entries[i] = stub.getCurr();
			Xbyak::Label npc, write, resume, target;
			stub.mov(stub.rax, stub.ptr[stub.rsi + 0xB0]);   // the original thread load
			stub.cmp(stub.dword[stub.rax + 0x10], kPlayerThreadId);
			stub.jne(npc);
			stub.mov(stub.rax, reinterpret_cast<std::uintptr_t>(&g_state));
			stub.test(stub.byte[stub.rax], 1);
			stub.mov(stub.rax, stub.ptr[stub.rsi + 0xB0]);
			stub.jnz(resume);
			stub.jmp(write);
			stub.L(npc);
			stub.push(stub.rcx);
			stub.mov(stub.ecx, stub.dword[stub.rax + 0x10]);
			stub.mov(stub.rax, reinterpret_cast<std::uintptr_t>(&g_watchThread));
			stub.cmp(stub.ecx, stub.dword[stub.rax]);
			stub.pop(stub.rcx);
			stub.mov(stub.rax, stub.ptr[stub.rsi + 0xB0]);
			stub.je(resume);
			stub.L(write);
			stub.mov(stub.dword[stub.rax + 0x124], 4000);
			stub.L(resume);
			stub.jmp(stub.ptr[stub.rip + target]);
			stub.L(target);
			stub.dq(reinterpret_cast<std::uintptr_t>(image + kSites[i] + kOriginal.size()));
		}
		stub.ready();

		const auto first = image + kSites.front();
		const auto span = kSites.back() - kSites.front() + kOriginal.size();
		DWORD protection;
		if (!VirtualProtect(code, kCodeSize, PAGE_EXECUTE_READ, &protection) ||
			!FlushInstructionCache(GetCurrentProcess(), code, stub.getSize()) ||
			!VirtualProtect(first, span, PAGE_EXECUTE_READWRITE, &protection)) {
			VirtualFree(code, 0, MEM_RELEASE);
			logger::warn("climax guard: could not set code protection");
			return;
		}
		for (std::size_t i = 0; i < kSites.size(); ++i) {
			// jmp qword [rip] with an inline absolute target; OStim and the stub can be any distance apart.
			std::array<std::uint8_t, kOriginal.size()> jump{ 0xFF, 0x25, 0, 0, 0, 0 };
			std::memcpy(jump.data() + 6, &entries[i], sizeof(entries[i]));
			std::memcpy(image + kSites[i], jump.data(), jump.size());
		}
		FlushInstructionCache(GetCurrentProcess(), first, span);
		DWORD ignored;
		VirtualProtect(first, span, protection, &ignored);
		g_installed = true;
		logger::info("climax guard: enabled for player and watch stories on OStim 7.5.2a");
	}
}
