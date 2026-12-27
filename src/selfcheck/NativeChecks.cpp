#include "selfcheck/NativeChecks.h"
#include "links/LinkPolicy.h"
#include "settings/Hotkey.h"
#include "settings/Settings.h"
#include "window/UnreadCount.h"

namespace {

// Round-trips settings through the real file and reports via exit code.
// Runs as part of --selfcheck so the persistence path is covered too.
bool SettingsRoundTripOk() {
    const PrivacyManager::State original = Settings::Load();

    PrivacyManager::State probe;
    probe.on = false;  probe.names = true;   probe.messages = false;
    probe.pictures = true; probe.previews = false; probe.hoverReveal = true;

    Settings::Save(probe);
    const PrivacyManager::State back = Settings::Load();

    Settings::Save(original);   // never clobber the user's real preferences

    return back.on == probe.on && back.names == probe.names &&
           back.messages == probe.messages && back.pictures == probe.pictures &&
           back.previews == probe.previews && back.hoverReveal == probe.hoverReveal;
}

// The badge count is parsed from a title WhatsApp controls, so the parser has
// to reject anything that is not a real count rather than show a wrong number.
bool UnreadParseOk() {
    struct { const wchar_t* title; int expect; } cases[] = {
        { L"(3) WhatsApp",   3   },
        { L"(12) WhatsApp",  12  },
        { L"(99+) WhatsApp", 99  },   // WhatsApp's own cap notation
        { L"WhatsApp",       0   },   // no unread
        { L"",               0   },
        { L"(x) WhatsApp",   0   },   // not digits
        { L"(3 WhatsApp",    0   },   // unclosed, must not read as 3
        { L"3) WhatsApp",    0   },   // no opening paren
        { L"  (7) WhatsApp", 7   },   // leading space
        { nullptr,           0   },   // null must not crash
    };
    for (const auto& c : cases)
        if (ParseUnreadCount(c.title) != c.expect) return false;
    return true;
}

// Shortcut parsing takes free text from the user, so it has to reject the
// malformed cases rather than register something unexpected system-wide.
bool HotkeyParseOk() {
    struct { const wchar_t* text; unsigned mods; unsigned vk; } cases[] = {
        { L"Shift+Alt+W",  MOD_SHIFT | MOD_ALT,      'W'     },
        { L"shift alt w",  MOD_SHIFT | MOD_ALT,      'W'     },   // spaces
        { L"Ctrl+Alt+P",   MOD_CONTROL | MOD_ALT,    'P'     },
        { L"ctrl+shift+f9", MOD_CONTROL | MOD_SHIFT, VK_F9   },
        { L"Win+Alt+K",    MOD_WIN | MOD_ALT,        'K'     },
        { L"W",            0, 0 },   // no modifier: would swallow a bare key
        { L"Shift+Alt",    MOD_SHIFT | MOD_ALT, 0 },   // modifiers only
        { L"",             0, 0 },
    };
    for (const auto& c : cases) {
        const Hotkey::Combo got = Hotkey::Parse(c.text);
        if (got.mods != c.mods || got.vk != c.vk) return false;
    }
    // Round-trip: formatting a combo must parse back to the same combo.
    const Hotkey::Combo d = Hotkey::Default();
    const Hotkey::Combo back = Hotkey::Parse(Hotkey::Format(d));
    return back.mods == d.mods && back.vk == d.vk;
}

// Getting this wrong either traps the user's links inside the app or throws
// WhatsApp itself out of it, so the lookalike hosts matter as much as the plain
// cases.
bool LinkPolicyOk() {
    struct { const char* uri; LinkTarget expect; } cases[] = {
        { "https://web.whatsapp.com",                 LinkTarget::InApp   },
        { "https://web.whatsapp.com/send?phone=1",    LinkTarget::InApp   },
        { "HTTPS://WEB.WHATSAPP.COM/",                LinkTarget::InApp   },
        { "blob:https://web.whatsapp.com/1234",       LinkTarget::InApp   },
        { "about:blank",                              LinkTarget::InApp   },
        { "",                                         LinkTarget::InApp   },
        { "https://example.com/a?b=c#d",              LinkTarget::Browser },
        { "http://example.com",                       LinkTarget::Browser },
        { "https://faq.whatsapp.com/",                LinkTarget::Browser },
        { "mailto:someone@example.com",               LinkTarget::Browser },
        { "https://web.whatsapp.com.evil.example/",   LinkTarget::Browser },
        { "https://web.whatsapp.com@evil.example/",   LinkTarget::Browser },
        { "https://evil.example/web.whatsapp.com",    LinkTarget::Browser },
        { "https://evil.example?@web.whatsapp.com",   LinkTarget::Browser },
        { "file:///etc/passwd",                       LinkTarget::Other   },
        { "javascript:alert(1)",                      LinkTarget::Other   },
        { "ms-msdt:/id",                              LinkTarget::Other   },
    };
    for (const auto& c : cases)
        if (ClassifyLink(c.uri) != c.expect) return false;
    return true;
}

}  // namespace

int RunNativeChecks() {
    if (!SettingsRoundTripOk()) return 3;
    if (!UnreadParseOk())       return 5;
    if (!HotkeyParseOk())       return 6;
    if (!LinkPolicyOk())        return 7;
    return 0;
}
