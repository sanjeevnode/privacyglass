#pragma once
#include <string>

// The UTF-8 script every platform injects at document creation: the stylesheet,
// the selectors and the privacy engine, in that order.
std::string PrivacyBootstrapScript();

// Quotes UTF-8 text as a JS string literal, including the quotes.
std::string JsStringLiteral(const std::string& text);
