#pragma once
#include <webkit2/webkit2.h>

#include <functional>
#include <string>

class PrivacyManager;

// The Linux counterpart of WebViewManager: owns the WebKitGTK view, injects the
// privacy assets, and carries the two-way native<->JS bridge.
class WebView {
public:
    // selfCheck: load a blank page and run web/test_privacy.js instead of
    // navigating to WhatsApp. Requires no login and no network.
    WebView(PrivacyManager* privacy, bool selfCheck);

    GtkWidget* Widget() const { return GTK_WIDGET(view_); }
    void Load();

    // Writes selector/perf diagnostics to DiagnosticsPath() (Shift+Alt+D).
    void DumpDiagnostics();
    static std::string DiagnosticsPath();

    void SetMessageHandler(std::function<void(const std::string&)> h) { onMessage_ = std::move(h); }
    void SetTitleHandler(std::function<void(const char*)> h) { onTitle_ = std::move(h); }

private:
    void PostState();
    bool HandleIfExternal(const char* uri);   // true if sent to the browser
    GtkWindow* Window() const;

    static gboolean OnDecidePolicy(WebKitWebView*, WebKitPolicyDecision*,
                                   WebKitPolicyDecisionType, gpointer self);
    static GtkWidget* OnCreate(WebKitWebView*, WebKitNavigationAction*, gpointer self);
    static gboolean OnPermissionRequest(WebKitWebView*, WebKitPermissionRequest*, gpointer self);
    static void OnDownloadStarted(WebKitWebContext*, WebKitDownload*, gpointer self);
    static gboolean OnDecideDestination(WebKitDownload*, const char* suggested, gpointer self);

    PrivacyManager* privacy_;
    bool selfCheck_;
    WebKitWebView* view_ = nullptr;
    std::function<void(const std::string&)> onMessage_;
    std::function<void(const char*)> onTitle_;
};
