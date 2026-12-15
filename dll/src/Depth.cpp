// The rendered frame's depth at a few screen points: see Depth.h. The math is FrameCheck.h (unit-tested).
#include "Depth.h"
#include "FrameCheck.h"
#include "Settings.h"

namespace OSV::Depth
{
	namespace
	{
		namespace W = REX::W32;

		// how the buffer's values become distances: the frustum's planes, standard or reversed, or the game's projection
		// fitted on two points along the view axis (FrameCheck::FitDepth, from the caller)
		enum class Mode { Unknown, Standard, Reversed, Fitted, Off };
		const char* Name(Mode a_m) { return a_m == Mode::Standard ? "standard" : a_m == Mode::Reversed ? "reversed" : "the game's projection"; }
		std::atomic<Mode> g_mode{ Mode::Unknown };
		std::atomic<bool> g_hooked{ false };   // the frame-end hook is in (Install)
		int               g_misses = 0;        // reads with points on the actors, none at its own distance, before one was (tasks)
		constexpr int     kMaxMisses = 6;      // ... this many: the buffer isn't the one the game draws into here, reads stop
		constexpr int     kMaxFrames = 30;     // the copy is mapped (never waited on) at each later frame's end, at most this often
		constexpr int     kServeMs = 3000;     // a read not answered in this time: the frame-end hook didn't run ...
		constexpr int     kMaxStalls = 3;      // ... this many times in a row: reads stop
		std::atomic<int>  g_stalls{ 0 };
		constexpr W::HRESULT kStillDrawing = static_cast<W::HRESULT>(0x887A000Au);   // DXGI_ERROR_WAS_STILL_DRAWING

		struct Request
		{
			std::uint64_t            id = 0;
			std::vector<Probe>       probes;
			std::vector<std::size_t> anchors;
			Then                     then;
			float                    nearZ = 0, farZ = 0;
			std::optional<FrameCheck::DepthFit> fit;
			std::uint32_t            width = 0, height = 0;   // the copy's (for the log)
			int                      format = 0;

			std::optional<float> Linear(float a_d, Mode a_m) const
			{
				if (a_m == Mode::Fitted) return fit ? FrameCheck::LinearDepth(a_d, *fit) : std::nullopt;
				return FrameCheck::LinearDepth(a_d, nearZ, farZ, a_m == Mode::Reversed);
			}
			int Anchors(const std::vector<float>& a_raw, Mode a_m) const
			{
				std::vector<std::optional<float>> lin;
				std::vector<float>                expect;
				for (const auto i : anchors)
					if (i < a_raw.size()) {
						lin.push_back(Linear(a_raw[i], a_m));
						expect.push_back(probes[i].expect);
					}
				return FrameCheck::AnchorsMatching(lin, expect);
			}
		};

		// Every D3D11 call below runs on the render thread, in the frame-end hook (OnFrameEnd): the immediate context isn't
		// thread-safe, and the game, Community Shaders and frame generation use it there. The game side only queues a
		// request and gets its answer as an SKSE task. All of this under g_lock; the render thread never waits for it.
		std::mutex              g_lock;
		std::optional<Request>  g_pending;   // asked; the copy is made at the next frame's end
		std::optional<Request>  g_copied;    // the copy is made; mapped at a later frame's end
		int                     g_frames = 0;
		std::uint64_t           g_ids = 0;
		W::ID3D11Texture2D*     g_staging = nullptr;
		W::D3D11_TEXTURE2D_DESC g_desc{};
		bool                    g_freeWanted = false;

		void TurnOff(const std::string& a_why)
		{
			if (g_mode.exchange(Mode::Off) == Mode::Off) return;
			logger::warn("camera: depth: {}; the framing checks use the line tests only", a_why);
		}

		// the answer goes to the game side as a task (from the render thread or a timer)
		void Fail(Request&& a_req)
		{
			SKSE::GetTaskInterface()->AddTask([then = std::move(a_req.then)]() { then(std::nullopt); });
		}

		void FreeStaging()   // render thread, under g_lock
		{
			if (g_staging) g_staging->Release();
			g_staging = nullptr;
			g_desc = {};
			g_freeWanted = false;
		}

		// the staging format for a depth format (a typed depth format can't be a staging texture's; its typeless group can)
		std::optional<W::DXGI_FORMAT> StagingFormat(W::DXGI_FORMAT a_f)
		{
			switch (a_f) {
			case W::DXGI_FORMAT_R24G8_TYPELESS:
			case W::DXGI_FORMAT_D24_UNORM_S8_UINT: return W::DXGI_FORMAT_R24G8_TYPELESS;
			case W::DXGI_FORMAT_R32G8X24_TYPELESS:
			case W::DXGI_FORMAT_D32_FLOAT_S8X24_UINT: return W::DXGI_FORMAT_R32G8X24_TYPELESS;
			case W::DXGI_FORMAT_R32_TYPELESS:
			case W::DXGI_FORMAT_D32_FLOAT: return W::DXGI_FORMAT_R32_TYPELESS;
			case W::DXGI_FORMAT_R16_TYPELESS:
			case W::DXGI_FORMAT_D16_UNORM: return W::DXGI_FORMAT_R16_TYPELESS;
			default: return std::nullopt;
			}
		}

		// the depth (0..1) in one texel of the mapped copy
		float RawAt(const W::D3D11_MAPPED_SUBRESOURCE& a_m, std::uint32_t a_x, std::uint32_t a_y)
		{
			const auto row = static_cast<const std::byte*>(a_m.data) + static_cast<std::size_t>(a_y) * a_m.rowPitch;
			switch (g_desc.format) {
			case W::DXGI_FORMAT_R24G8_TYPELESS: {
				std::uint32_t v = 0;
				std::memcpy(&v, row + a_x * 4u, 4);
				return static_cast<float>(v & 0xFFFFFFu) / 16777215.0f;
			}
			case W::DXGI_FORMAT_R32G8X24_TYPELESS: {
				float v = 0;
				std::memcpy(&v, row + a_x * 8u, 4);
				return v;
			}
			case W::DXGI_FORMAT_R32_TYPELESS: {
				float v = 0;
				std::memcpy(&v, row + a_x * 4u, 4);
				return v;
			}
			default: {
				std::uint16_t v = 0;
				std::memcpy(&v, row + a_x * 2u, 2);
				return static_cast<float>(v) / 65535.0f;
			}
			}
		}

		// the main depth buffer copied into g_staging (made or remade to match it); false: nothing copied. Render thread.
		// A depth-stencil texture can only be copied whole (CopySubresourceRegion takes no box for one): one GPU-side copy
		// per check, a few MB, no stall; only the asked pixels are read back.
		bool Copy()
		{
			const auto r = RE::BSGraphics::Renderer::GetSingleton();
			if (!r) return false;
			auto&      data = r->GetRuntimeData();
			const auto ctx = data.context;
			const auto dev = data.forwarder;
			const auto src = r->GetDepthStencilData().depthStencils[RE::RENDER_TARGETS_DEPTHSTENCIL::kMAIN].texture;
			if (!ctx || !dev || !src) return false;
			W::D3D11_TEXTURE2D_DESC d{};
			src->GetDesc(&d);
			if (d.sampleDesc.count > 1) {
				TurnOff(fmt::format("the depth buffer is multisampled ({}x)", d.sampleDesc.count));
				return false;
			}
			const auto format = StagingFormat(d.format);
			if (!format) {
				TurnOff(fmt::format("the depth buffer's format ({}) isn't one read here", static_cast<int>(d.format)));
				return false;
			}
			if (!g_staging || d.width != g_desc.width || d.height != g_desc.height || *format != g_desc.format || d.mipLevels != g_desc.mipLevels ||
				d.arraySize != g_desc.arraySize) {
				FreeStaging();
				auto s = d;
				s.format = *format;
				s.usage = W::D3D11_USAGE_STAGING;
				s.bindFlags = 0;
				s.cpuAccessFlags = W::D3D11_CPU_ACCESS_READ;
				s.miscFlags = 0;
				if (dev->CreateTexture2D(&s, nullptr, &g_staging) < 0 || !g_staging) {
					g_staging = nullptr;
					TurnOff("a copy of the depth buffer could not be made");
					return false;
				}
				g_desc = s;
			}
			ctx->CopyResource(g_staging, src);
			return true;
		}

		// one read's raw values to linear depths, once the buffer is known to read right (an SKSE task)
		void Answer(Request& a_req, const std::vector<float>& a_raw)
		{
			g_stalls = 0;
			auto mode = g_mode.load();
			if (mode == Mode::Off) return a_req.then(std::nullopt);
			if (mode == Mode::Unknown) {
				Mode best = Mode::Unknown;
				int  bestN = 0;
				for (const auto m : { Mode::Standard, Mode::Reversed, Mode::Fitted })
					if (const int n = a_req.Anchors(a_raw, m); n > bestN) {
						best = m;
						bestN = n;
					}
				if (best == Mode::Unknown) {
					if (!a_req.anchors.empty() && ++g_misses >= kMaxMisses)
						TurnOff(fmt::format("in {} reads no point on the actors was at its own distance in the depth buffer (another renderer, an "
											"upscaler or a post-process injector may draw into its own)", kMaxMisses));
					return a_req.then(std::nullopt);
				}
				auto expected = Mode::Unknown;
				if (!g_mode.compare_exchange_strong(expected, best)) return a_req.then(std::nullopt);   // turned off meanwhile
				mode = best;
				logger::info("camera: depth: the depth buffer reads ({}x{}, format {}, {} depth, planes {:.1f}..{:.0f}; {} of {} points on the actors "
							 "at their own distance; read at the frame's end on the render thread); the framing checks use it",
					a_req.width, a_req.height, a_req.format, Name(best), a_req.nearZ, a_req.farZ, bestN, a_req.anchors.size());
			} else if (a_req.Anchors(a_raw, mode) == 0) {
				// no actor at its own distance this time: trusted only when the values differ (a cleared buffer is flat)
				if (a_raw.empty() || std::ranges::all_of(a_raw, [&](float v) { return v == a_raw.front(); })) return a_req.then(std::nullopt);
			}
			std::vector<float> out;
			out.reserve(a_raw.size());
			for (const float d : a_raw) {
				const auto w = a_req.Linear(d, mode);
				out.push_back(w ? *w : std::numeric_limits<float>::infinity());
			}
			a_req.then(std::move(out));
		}

		// the copy made last time mapped without waiting; true: done with it (answered or failed). Render thread, under g_lock
		bool MapCopy(W::ID3D11DeviceContext* a_ctx)
		{
			W::D3D11_MAPPED_SUBRESOURCE m{};
			const W::HRESULT hr = a_ctx->Map(g_staging, 0, W::D3D11_MAP_READ, W::D3D11_MAP_FLAG_DO_NOT_WAIT, &m);
			if (hr == kStillDrawing) {
				if (++g_frames < kMaxFrames) return false;
				logger::info("camera: depth: the copy of the depth buffer wasn't ready in {} frames; this check uses the line tests", kMaxFrames);
				Fail(std::move(*g_copied));
				return true;
			}
			if (hr < 0 || !m.data) {
				TurnOff(fmt::format("the copy of the depth buffer could not be read (0x{:08X})", static_cast<std::uint32_t>(hr)));
				Fail(std::move(*g_copied));
				return true;
			}
			std::vector<float> raw;
			raw.reserve(g_copied->probes.size());
			for (const auto& p : g_copied->probes) {
				const auto [x, y] = FrameCheck::PixelOf(p.x, p.y, g_desc.width, g_desc.height);
				raw.push_back(RawAt(m, x, y));
			}
			a_ctx->Unmap(g_staging, 0);
			SKSE::GetTaskInterface()->AddTask([req = std::move(*g_copied), raw = std::move(raw)]() mutable { Answer(req, raw); });
			return true;
		}

		// at the end of every frame, on the render thread, before the frame is presented: the depth buffer holds this frame
		void OnFrameEnd()
		{
			static std::atomic<bool> s_said{ false };
			if (!s_said.exchange(true)) logger::info("camera: depth: the frame-end hook runs (render thread {})", GetCurrentThreadId());
			std::unique_lock l(g_lock, std::try_to_lock);
			if (!l.owns_lock()) return;   // the game side is queueing: next frame
			if (!g_pending && !g_copied) {
				if (g_freeWanted) FreeStaging();
				return;
			}
			const auto r = RE::BSGraphics::Renderer::GetSingleton();
			const auto ctx = r ? r->GetRuntimeData().context : nullptr;
			if (g_copied) {
				if (!ctx || !g_staging) {
					Fail(std::move(*g_copied));
					g_copied.reset();
				} else if (MapCopy(ctx)) {
					g_copied.reset();
				}
				if (!g_copied && g_freeWanted && !g_pending) FreeStaging();
				return;   // a pending read is copied on a later frame (one copy in flight)
			}
			if (g_mode.load() == Mode::Off || !Copy()) {
				Fail(std::move(*g_pending));
				g_pending.reset();
				return;
			}
			g_pending->width = g_desc.width;
			g_pending->height = g_desc.height;
			g_pending->format = static_cast<int>(g_desc.format);
			g_copied = std::move(g_pending);
			g_pending.reset();
			g_frames = 0;
		}

		// BSGraphics::Renderer::End's call that presents the frame (SE 75461, AE 77246, +0x9): the render thread at a point
		// where nothing else draws. The arguments are passed through as they came.
		struct FrameEnd
		{
			static void Thunk(std::uintptr_t a1, std::uintptr_t a2, std::uintptr_t a3, std::uintptr_t a4)
			{
				OnFrameEnd();
				orig(a1, a2, a3, a4);
			}
			static inline REL::Relocation<decltype(Thunk)> orig;
		};

		// a read the render thread never took (the hook didn't run): failed; kMaxStalls in a row turn reads off (a timer -> task)
		void Stale(std::uint64_t a_id)
		{
			std::optional<Request> stuck;
			{
				std::scoped_lock l(g_lock);
				if (g_pending && g_pending->id == a_id) {
					stuck = std::move(g_pending);
					g_pending.reset();
				}
			}
			if (!stuck) return;
			if (++g_stalls >= kMaxStalls) TurnOff(fmt::format("{} reads in a row were not taken at the frame's end", kMaxStalls));
			stuck->then(std::nullopt);
		}
	}

	void Install()
	{
		if (REL::Module::IsVR()) return;
		if (!GetSettings().depthCheck) {
			g_mode = Mode::Off;
			logger::info("camera: depth: off (DepthCheck = 0 in OStimVN.ini); the framing checks use the line tests only");
			return;
		}
		REL::Relocation<std::uintptr_t> site{ RELOCATION_ID(75461, 77246), REL::VariantOffset(0x9, 0x9, 0x9) };
		if (*reinterpret_cast<const std::uint8_t*>(site.address()) != 0xE8) {
			TurnOff("the frame's end is not where expected in this game build");
			return;
		}
		FrameEnd::orig = SKSE::GetTrampoline().write_call<5>(site.address(), FrameEnd::Thunk);
		g_hooked = true;
		logger::info("camera: depth: on (DepthCheck = 1); reads are made at the frame's end on the render thread");
	}

	void Read(std::vector<Probe> a_probes, std::vector<std::size_t> a_anchors, std::optional<FrameCheck::DepthFit> a_fit, Then a_then)
	{
		if (!Usable() || a_probes.empty()) return a_then(std::nullopt);
		const auto cam = RE::Main::WorldRootCamera();
		if (!cam) return a_then(std::nullopt);
		const auto& fr = cam->GetRuntimeData2().viewFrustum;
		if (fr.bOrtho || !(fr.fNear > 0.0f) || !(fr.fFar > fr.fNear)) return a_then(std::nullopt);
		std::uint64_t id = 0;
		{
			// one read at a time: a second check meanwhile (rare: the seat's and the page's) uses its lines only, never a copy
			// made before a camera cut it can't know about
			std::scoped_lock l(g_lock);
			if (!g_pending && !g_copied) {
				id = ++g_ids;
				g_pending = Request{ id, std::move(a_probes), std::move(a_anchors), std::move(a_then), fr.fNear, fr.fFar, a_fit };
			}
		}
		if (!id) return a_then(std::nullopt);
		std::thread([id]() {
			std::this_thread::sleep_for(std::chrono::milliseconds(kServeMs));
			SKSE::GetTaskInterface()->AddTask([id]() { Stale(id); });
		}).detach();
	}

	bool Usable() { return !REL::Module::IsVR() && g_hooked.load() && g_mode.load() != Mode::Off; }

	void Release()
	{
		std::scoped_lock l(g_lock);
		g_freeWanted = true;   // freed at a frame's end once no read is in flight
	}
}
