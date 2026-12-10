#pragma once

#include <QScreen>

// Whether a screen is showing HDR now: macOS reports headroom above SDR white, Windows an HDR10 colour space
// for the output. Elsewhere the renderer asks its Vulkan surface instead.
bool DisplaySupportsHdr(QScreen *screen);

#ifdef __APPLE__
// Compiled as Objective-C++, like the other .m files
bool chiaki_mac_display_supports_hdr(const char *screen_name);
#endif
