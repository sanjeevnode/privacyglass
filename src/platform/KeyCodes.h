#pragma once

// Win32 virtual-key and MOD_* codes, which are what settings.json stores. Other
// platforms translate their own key events into these, so the shortcut code and
// the settings format are the same everywhere.
#ifdef _WIN32
#include <windows.h>
#else
enum : unsigned {
    MOD_ALT = 0x1, MOD_CONTROL = 0x2, MOD_SHIFT = 0x4, MOD_WIN = 0x8,

    VK_TAB = 0x09, VK_SPACE = 0x20, VK_PRIOR = 0x21, VK_NEXT = 0x22,
    VK_END = 0x23, VK_HOME = 0x24, VK_LEFT = 0x25, VK_UP = 0x26,
    VK_RIGHT = 0x27, VK_DOWN = 0x28, VK_INSERT = 0x2D, VK_DELETE = 0x2E,

    VK_F1 = 0x70, VK_F2, VK_F3, VK_F4, VK_F5, VK_F6,
    VK_F7, VK_F8, VK_F9, VK_F10, VK_F11, VK_F12,
};
#endif
