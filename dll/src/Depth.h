#pragma once
#include "FrameCheck.h"
// The rendered frame's depth at a few screen points, for the framing check's faces (Framing.cpp, FrameCheck.h's Look).
//
// How: the main depth-stencil texture (BSGraphics::Renderer, RENDER_TARGETS_DEPTHSTENCIL::kMAIN) is copied whole into a
// CPU-readable staging texture once per check (D3D11 copies a depth texture only whole), then mapped without waiting a
// frame or more later and read at the asked pixels. Every D3D11 call is made on the render thread, in a hook at the
// frame's end (BSGraphics::Renderer::End's present call): the immediate context isn't thread-safe, and the SKSE tasks
// the checks run in come on the game's job threads (the Y playtest's driver crashes came from copies made there).
// The game side only queues a read and gets the answer as a task. DepthCheck = 0 (OStimVN.ini) leaves the hook out.
// Safe fallback: a multisampled or unknown-format buffer, a copy that can't be made or read, or a buffer in which no
// point on the actors reads at its own distance (another renderer, an upscaler or an injector that keeps its own depth)
// turns the reads off for the session with one log line; a_then then gets nullopt and the checks use the lines alone.
// Three ways of reading the values are tried until one puts the actors at their own distance: the camera frustum's planes
// as standard or reversed depth, and the game's own projection (a_fit). Game thread; never in VR.

namespace OSV::Depth
{
	struct Probe
	{
		float x = 0, y = 0;   // on screen, 0..1, y from the bottom (NiCamera::WorldPtToScreenPt3 with the port 0..1)
		float expect = 0;     // the point's distance along the camera's view axis
	};
	// per probe the depth there as a distance along the view axis; nullopt: no reading this time (or never on this setup).
	// a_anchors: the probes on the actors' own bodies (each face's and chest's middle) that prove the buffer reads right.
	// a_fit: the game's projection as a depth curve (FrameCheck::FitDepth on two points along the view axis), when known
	using Then = std::function<void(std::optional<std::vector<float>>)>;
	void Read(std::vector<Probe> a_probes, std::vector<std::size_t> a_anchors, std::optional<FrameCheck::DepthFit> a_fit, Then a_then);
	void Install();   // the frame-end hook, unless DepthCheck = 0 or the call isn't where expected (kDataLoaded, trampoline)
	bool Usable();    // false when off (the setting, no hook) or once reads were turned off on this setup
	void Release();   // the scene ended: the copy texture is freed (made again on the next read)
}
