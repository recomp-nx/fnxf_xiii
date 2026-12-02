// fnxf_xiii (2026-12-02): the console's mode in play (handheld or docked) and the boot menu's page of settings for
// each (console_mode.cpp).
//
// Until now the page of the mode the game was started in was applied once (nx_shaders/boot_menu_switch.cpp Apply);
// docking or undocking in play changed the output's size and nothing else, so the other page's frame interval,
// resolution and dynamic resolution never came. Now the mode is read once a frame (the render thread's bookkeeping,
// through render/dynamic_resolution.cpp DrsFrameStartLocked) and its page rules from that frame on:
// - Frame interval: fnxf_xiii_frame_interval is set to the page's (frame_interval.cpp reads it at every use).
// - Resolution and dynamic resolution: render/dynamic_resolution.cpp. The game's scene has one size for the whole run
//   (its start-up parameters, cpu/fnxf_xiii_render_resolution.cpp): the larger of the two pages'. The page with the
//   smaller one draws its part of the scene's targets, the way dynamic resolution draws a lower level.
// Anti-aliasing and the upscaler are one choice for both modes (the menu's Shared graphics settings).
#pragma once

namespace fnxf_xiii::console_mode {

// A mode's page, as the renderer needs it.
struct Page {
  int interval = 0;  // fnxf_xiii_frame_interval's value: 1-4 refreshes a frame, 0 the game's own lock
  int height = 0;    // the 3D scene's height in lines: 576, 720, 900 or 1080
  int dynres = 0;    // dynamic resolution: 0 off, else its lowest height in percent of 'height' (50-100)
};

// The boot menu's two pages and the mode it applied (before the renderer starts). Without them (no boot menu) the
// options alone rule, the same in both modes, as before.
void SetPages(const Page &handheld, const Page &docked, bool docked_now);
bool HasPages();
Page PageOf(bool docked);

// The mode as the game should take it now: Reverse-NX's when its overlay rules, else the console's
// (fnxf_xiii_diag_output 2, the test of a docked output in hand: docked).
bool DockedNow();

// Once a frame: reads the mode. True when it changed since the last frame; the frame interval is the new page's then.
bool LatchFrame();
// The mode read last (the frame's); before the first frame the one the boot menu applied.
bool Docked();

}  // namespace fnxf_xiii::console_mode
