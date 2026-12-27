#include "webview/WebViewManager.h"
#include "privacy/PrivacyManager.h"
#include "links/LinkPolicy.h"
#include "webview/Bootstrap.h"
#include "WebAssets.h"          // generated: kWebAsset_test_privacyJs

#include <WebView2EnvironmentOptions.h>

#include <shellapi.h>
#include <shlobj.h>
#include <string>

using namespace Microsoft::WRL;

namespace {

// %LOCALAPPDATA%\PrivacyGlass\WebView2 -- persistent so the WhatsApp session
// (and therefore the QR login) survives restarts.
std::wstring UserDataFolder() {
    PWSTR local = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local)))
        return L"";
    std::wstring path(local);
    CoTaskMemFree(local);
    path += L"\\PrivacyGlass\\WebView2";
    return path;
}

std::wstring Widen(const char* utf8) {
    if (!utf8 || !*utf8) return L"";
    const int len = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    if (len <= 0) return L"";
    std::wstring out(static_cast<size_t>(len - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, out.data(), len);
    return out;
}

std::string Narrow(const wchar_t* wide) {
    const int len = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return "";
    std::string out(static_cast<size_t>(len - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, out.data(), len, nullptr, nullptr);
    return out;
}

// Opens `uri` in the default browser if it does not belong in this window.
// Returns true if it did, meaning the WebView must not load it as well.
bool OpenedInBrowser(HWND host, const wchar_t* uri) {
    if (ClassifyLink(Narrow(uri)) != LinkTarget::Browser) return false;
    ShellExecuteW(host, L"open", uri, nullptr, nullptr, SW_SHOWNORMAL);
    return true;
}

} // namespace

WebViewManager::WebViewManager(HWND host, PrivacyManager* privacy)
    : host_(host), privacy_(privacy) {}

void WebViewManager::Initialize() {
    const std::wstring udf = UserDataFolder();

    // WebView2 defaults to a process-per-site model sized for a browser, which
    // costs ~1.5 GB across ~25 processes for what is effectively one page.
    // Sharing one renderer and capping the JS heap brings that down a long way.
    auto options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
    options->put_AdditionalBrowserArguments(
        L"--process-per-site "                    // one renderer for web.whatsapp.com
        L"--renderer-process-limit=2 "
        L"--disable-features=SpareRendererForSitePerProcess "  // no idle spare renderer
        L"--js-flags=--max-old-space-size=256");

    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, udf.empty() ? nullptr : udf.c_str(), options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [this](HRESULT r, ICoreWebView2Environment* env) {
                return OnEnvironmentReady(r, env);
            }).Get());

    if (FAILED(hr)) {
        MessageBoxW(host_,
            L"Failed to create the WebView2 environment.\n\n"
            L"Ensure the Microsoft Edge WebView2 Runtime is installed.",
            L"PrivacyGlass", MB_ICONERROR | MB_OK);
    }
}

HRESULT WebViewManager::OnEnvironmentReady(HRESULT result, ICoreWebView2Environment* env) {
    if (FAILED(result) || !env) return result;

    return env->CreateCoreWebView2Controller(host_,
        Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
            [this](HRESULT r, ICoreWebView2Controller* c) {
                return OnControllerReady(r, c);
            }).Get());
}

HRESULT WebViewManager::OnControllerReady(HRESULT result, ICoreWebView2Controller* controller) {
    if (FAILED(result) || !controller) return result;

    controller_ = controller;
    controller_->get_CoreWebView2(&webview_);
    if (!webview_) return E_FAIL;

    InjectPrivacyAssets();

    // Inbound bridge messages.
    EventRegistrationToken token{};
    webview_->add_WebMessageReceived(
        Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [this](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                LPWSTR raw = nullptr;
                if (SUCCEEDED(args->TryGetWebMessageAsString(&raw)) && raw) {
                    HandleWebMessage(raw);
                    CoTaskMemFree(raw);
                }
                return S_OK;
            }).Get(), &token);

    // Push state to every new document, including SPA reloads and re-logins.
    EventRegistrationToken navToken{};
    webview_->add_NavigationCompleted(
        Callback<ICoreWebView2NavigationCompletedEventHandler>(
            [this](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*) -> HRESULT {
                if (privacy_) PostJson(privacy_->ToJson());
                if (selfCheck_)
                    webview_->ExecuteScript(Widen(kWebAsset_test_privacyJs).c_str(), nullptr);
                return S_OK;
            }).Get(), &navToken);

    // Links in chats ask for a new window (target="_blank"), which WebView2 would
    // otherwise satisfy with a bare popup of its own.
    EventRegistrationToken newWindowToken{};
    webview_->add_NewWindowRequested(
        Callback<ICoreWebView2NewWindowRequestedEventHandler>(
            [this](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                LPWSTR uri = nullptr;
                if (SUCCEEDED(args->get_Uri(&uri)) && uri) {
                    if (OpenedInBrowser(host_, uri)) args->put_Handled(TRUE);
                    CoTaskMemFree(uri);
                }
                return S_OK;
            }).Get(), &newWindowToken);

    // Links that would replace WhatsApp in this window. Fires for the top-level
    // document only, so embedded players and the like are unaffected.
    EventRegistrationToken navStartToken{};
    webview_->add_NavigationStarting(
        Callback<ICoreWebView2NavigationStartingEventHandler>(
            [this](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                LPWSTR uri = nullptr;
                if (SUCCEEDED(args->get_Uri(&uri)) && uri) {
                    if (OpenedInBrowser(host_, uri)) args->put_Cancel(TRUE);
                    CoTaskMemFree(uri);
                }
                return S_OK;
            }).Get(), &navStartToken);

    // WhatsApp keeps the unread count in the document title.
    EventRegistrationToken titleToken{};
    webview_->add_DocumentTitleChanged(
        Callback<ICoreWebView2DocumentTitleChangedEventHandler>(
            [this](ICoreWebView2* sender, IUnknown*) -> HRESULT {
                if (!onTitle_) return S_OK;
                LPWSTR title = nullptr;
                if (SUCCEEDED(sender->get_DocumentTitle(&title)) && title) {
                    onTitle_(title);
                    CoTaskMemFree(title);
                }
                return S_OK;
            }).Get(), &titleToken);

    // Native state changes -> page.
    if (privacy_) {
        privacy_->SetSink([this](const PrivacyManager::State&) {
            if (privacy_) PostJson(privacy_->ToJson());
        });
    }

    if (selfCheck_) {
        // Blank page + mock DOM; the engine still injects on document-created,
        // so this exercises the real injection path.
        webview_->Navigate(L"about:blank");
    } else {
        webview_->Navigate(L"https://web.whatsapp.com");
    }
    Resize();
    return S_OK;
}

void WebViewManager::InjectPrivacyAssets() {
    // AddScriptToExecuteOnDocumentCreated runs before any page script on EVERY
    // document -- this is what makes the boot blur beat WhatsApp's first paint.
    webview_->AddScriptToExecuteOnDocumentCreated(
        Widen(PrivacyBootstrapScript().c_str()).c_str(), nullptr);
}

void WebViewManager::HandleWebMessage(const std::wstring& json) {
    if (onMessage_) onMessage_(json);

    // On {"type":"ready"} the page has a fresh engine; re-push authoritative state.
    if (json.find(L"\"ready\"") != std::wstring::npos && privacy_)
        PostJson(privacy_->ToJson());
}

void WebViewManager::PostJson(const std::wstring& json) {
    if (webview_) webview_->PostWebMessageAsString(json.c_str());
}

// Runs the page-side probes and writes the result to diagnostics.txt beside the
// exe, so selectors can be fixed against the real DOM rather than guessed at.
void WebViewManager::DumpDiagnostics() {
    if (!webview_) return;

    webview_->ExecuteScript(
        L"JSON.stringify({stats:window.__wapStats&&__wapStats(),"
        L"imgs:window.__wapProbe&&__wapProbe(),"
        L"counts:window.__wapSelectorCounts&&__wapSelectorCounts(),"
        L"overlaps:window.__wapOverlaps&&__wapOverlaps(),"
        L"bleed:window.__wapAncestorBleed&&__wapAncestorBleed()},null,1)",
        Microsoft::WRL::Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
            [](HRESULT, LPCWSTR json) -> HRESULT {
                if (!json) return S_OK;
                wchar_t path[MAX_PATH]{};
                GetModuleFileNameW(nullptr, path, MAX_PATH);
                std::wstring out(path);
                out = out.substr(0, out.find_last_of(L'\\') + 1) + L"diagnostics.txt";

                // ExecuteScript returns a JSON string literal; unescape it.
                std::wstring s(json), text;
                for (size_t i = 0; i < s.size(); ++i) {
                    if (s[i] == L'\\' && i + 1 < s.size()) {
                        if (s[i + 1] == L'n') { text += L"\r\n"; ++i; continue; }
                        if (s[i + 1] == L'"') { text += L'"';    ++i; continue; }
                        if (s[i + 1] == L'\\'){ text += L'\\';   ++i; continue; }
                    }
                    if (s[i] != L'"' || i != 0) text += s[i];
                }

                if (HANDLE f = CreateFileW(out.c_str(), GENERIC_WRITE, 0, nullptr,
                                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                    f != INVALID_HANDLE_VALUE) {
                    int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1,
                                                nullptr, 0, nullptr, nullptr);
                    std::string utf8(n > 0 ? n - 1 : 0, '\0');
                    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1,
                                        utf8.data(), n, nullptr, nullptr);
                    DWORD w = 0;
                    WriteFile(f, utf8.data(), static_cast<DWORD>(utf8.size()), &w, nullptr);
                    CloseHandle(f);
                }
                return S_OK;
            }).Get());
}

void WebViewManager::Resize() {
    if (!controller_) return;
    RECT bounds{};
    GetClientRect(host_, &bounds);
    bounds.top = topInset_;                       // leave room for the toolbar
    if (bounds.bottom < bounds.top) bounds.bottom = bounds.top;
    controller_->put_Bounds(bounds);
}
