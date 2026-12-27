#include "links/LinkPolicy.h"

#include <string>

LinkTarget ClassifyLink(std::string_view uri) {
    const size_t colon = uri.find(':');
    if (colon == std::string_view::npos) return LinkTarget::InApp;   // "" = blank window

    auto lower = [](std::string_view s) {
        std::string out(s);
        for (char& c : out)
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        return out;
    };

    const std::string scheme = lower(uri.substr(0, colon));
    if (scheme == "about" || scheme == "blob" || scheme == "data") return LinkTarget::InApp;
    if (scheme == "mailto") return LinkTarget::Browser;

    // An allow-list, not a block-list: links arrive in messages from other
    // people, and the OS would happily launch a program for file: or any
    // custom scheme an installed application has registered.
    if (scheme != "http" && scheme != "https") return LinkTarget::Other;

    std::string_view rest = uri.substr(colon + 1);
    if (rest.substr(0, 2) != "//") return LinkTarget::Other;
    rest.remove_prefix(2);

    // The host is what follows any "user@", so that
    // https://web.whatsapp.com@evil.example is not mistaken for WhatsApp.
    std::string_view authority = rest.substr(0, rest.find_first_of("/?#\\"));
    if (const size_t at = authority.rfind('@'); at != std::string_view::npos)
        authority.remove_prefix(at + 1);

    const std::string host = lower(authority);
    if (scheme == "https" && (host == "web.whatsapp.com" || host == "web.whatsapp.com:443"))
        return LinkTarget::InApp;
    return LinkTarget::Browser;
}
