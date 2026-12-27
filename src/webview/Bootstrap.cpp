#include "webview/Bootstrap.h"
#include "WebAssets.h"          // generated: kWebAsset_selectorsJs, _privacyCss, _privacyJs

std::string JsStringLiteral(const std::string& text) {
    std::string out = "\"";
    out.reserve(text.size() + 64);
    for (char c : text) {
        switch (c) {
        case '\\': out += "\\\\"; break;
        case '"':  out += "\\\""; break;
        case '\n': out += "\\n";  break;
        case '\r': break;
        // </script> inside a string would terminate an inline script block.
        case '<':  out += "\\x3c"; break;
        default:   out += c;       break;
        }
    }
    return out + "\"";
}

std::string PrivacyBootstrapScript() {
    std::string js = "window.__wapPrivacyCss = " + JsStringLiteral(kWebAsset_privacyCss) + ";\n";
    js += kWebAsset_selectorsJs;
    // Record a bootstrap throw so the self-check can report it; without this the
    // engine just silently fails to define its globals.
    js += "\ntry{\n";
    js += kWebAsset_privacyJs;
    js += "\n}catch(e){window.__wapBootError=(e&&e.stack)||String(e);}\n";
    return js;
}
