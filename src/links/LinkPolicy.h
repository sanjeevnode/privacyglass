#pragma once
#include <string_view>

// Decides where a URL opens. This window is only ever WhatsApp Web; every other
// web page belongs in the user's own browser.
enum class LinkTarget {
    InApp,     // WhatsApp Web itself, or a document it generated (blob:, about:)
    Browser,   // hand to the system's default browser / mail client
    Other,     // unknown scheme: never passed to the OS, see LinkPolicy.cpp
};

LinkTarget ClassifyLink(std::string_view uri);
