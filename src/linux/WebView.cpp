#include "linux/WebView.h"
#include "links/LinkPolicy.h"
#include "privacy/PrivacyManager.h"
#include "webview/Bootstrap.h"
#include "WebAssets.h"          // generated: kWebAsset_test_privacyJs

namespace {

// Same interface as WebView2's chrome.webview, which web/privacy.js talks to.
constexpr char kBridgeJs[] =
    "window.__wapBridge = Object.assign(new EventTarget(), {"
    "  postMessage: (m) => window.webkit.messageHandlers.wap.postMessage(m) });\n";

WebKitWebContext* CreateContext(bool selfCheck) {
    if (selfCheck) return webkit_web_context_new_ephemeral();   // never touch the real session

    // Persistent, so the WhatsApp session (and therefore the QR login) survives
    // restarts.
    g_autofree char* data  = g_build_filename(g_get_user_data_dir(),  "privacyglass", nullptr);
    g_autofree char* cache = g_build_filename(g_get_user_cache_dir(), "privacyglass", nullptr);
    g_mkdir_with_parents(data, 0700);

    g_autoptr(WebKitWebsiteDataManager) store = webkit_website_data_manager_new(
        "base-data-directory", data, "base-cache-directory", cache, nullptr);
    WebKitWebContext* context = webkit_web_context_new_with_website_data_manager(store);

    // Unlike the rest of the site data, cookies stay in memory unless given a file.
    g_autofree char* cookies = g_build_filename(data, "cookies.sqlite", nullptr);
    webkit_cookie_manager_set_persistent_storage(
        webkit_web_context_get_cookie_manager(context), cookies,
        WEBKIT_COOKIE_PERSISTENT_STORAGE_SQLITE);
    return context;
}

}  // namespace

WebView::WebView(PrivacyManager* privacy, bool selfCheck)
    : privacy_(privacy), selfCheck_(selfCheck) {
    g_autoptr(WebKitUserContentManager) content = webkit_user_content_manager_new();

    // Runs before any page script on every document -- this is what makes the
    // boot blur beat WhatsApp's first paint.
    const std::string bootstrap = kBridgeJs + PrivacyBootstrapScript();
    g_autoptr(WebKitUserScript) script = webkit_user_script_new(
        bootstrap.c_str(), WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
        WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr);
    webkit_user_content_manager_add_script(content, script);

    // Inbound bridge messages. Connect before registering, per WebKit's docs.
    g_signal_connect(content, "script-message-received::wap", G_CALLBACK(
        +[](WebKitUserContentManager*, WebKitJavascriptResult* result, gpointer data) {
            auto* self = static_cast<WebView*>(data);
            g_autofree char* raw =
                jsc_value_to_string(webkit_javascript_result_get_js_value(result));
            const std::string json = raw ? raw : "";
            if (self->onMessage_) self->onMessage_(json);
            // The page has a fresh engine; re-push authoritative state.
            if (json.find("\"ready\"") != std::string::npos) self->PostState();
        }), this);
    webkit_user_content_manager_register_script_message_handler(content, "wap");

    g_autoptr(WebKitWebContext) context = CreateContext(selfCheck);
    g_signal_connect(context, "download-started", G_CALLBACK(OnDownloadStarted), this);

    view_ = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW,
                                         "web-context", context,
                                         "user-content-manager", content, nullptr));

    WebKitSettings* settings = webkit_web_view_get_settings(view_);
    webkit_settings_set_javascript_can_access_clipboard(settings, TRUE);   // "Copy" on a message
    webkit_settings_set_enable_media_stream(settings, TRUE);               // voice messages

    g_signal_connect(view_, "decide-policy", G_CALLBACK(OnDecidePolicy), this);
    g_signal_connect(view_, "create", G_CALLBACK(OnCreate), this);
    g_signal_connect(view_, "permission-request", G_CALLBACK(OnPermissionRequest), this);

    // Push state to every new document, including reloads and re-logins.
    g_signal_connect(view_, "load-changed", G_CALLBACK(
        +[](WebKitWebView* view, WebKitLoadEvent event, gpointer data) {
            auto* self = static_cast<WebView*>(data);
            if (event != WEBKIT_LOAD_FINISHED) return;
            self->PostState();
            if (self->selfCheck_)
                webkit_web_view_evaluate_javascript(view, kWebAsset_test_privacyJs, -1,
                                                    nullptr, nullptr, nullptr, nullptr, nullptr);
        }), this);

    // WhatsApp keeps the unread count in the document title.
    g_signal_connect(view_, "notify::title", G_CALLBACK(
        +[](WebKitWebView* view, GParamSpec*, gpointer data) {
            auto* self = static_cast<WebView*>(data);
            const char* title = webkit_web_view_get_title(view);
            if (self->onTitle_) self->onTitle_(title ? title : "");
        }), this);

    // Native state changes -> page.
    privacy_->SetSink([this](const PrivacyManager::State&) { PostState(); });
}

void WebView::Load() {
    webkit_web_view_load_uri(view_, selfCheck_ ? "about:blank" : "https://web.whatsapp.com");
}

GtkWindow* WebView::Window() const {
    GtkWidget* top = gtk_widget_get_toplevel(GTK_WIDGET(view_));
    return GTK_IS_WINDOW(top) ? GTK_WINDOW(top) : nullptr;
}

void WebView::PostState() {
    const std::wstring wide = privacy_->ToJson();
    const std::string json(wide.begin(), wide.end());   // ASCII by construction
    const std::string js =
        "window.__wapBridge && __wapBridge.dispatchEvent(new MessageEvent('message', {data: " +
        JsStringLiteral(json) + "}));";
    webkit_web_view_evaluate_javascript(view_, js.c_str(), -1, nullptr, nullptr,
                                        nullptr, nullptr, nullptr);
}

// --- links -------------------------------------------------------------------

bool WebView::HandleIfExternal(const char* uri) {
    if (!uri || ClassifyLink(uri) != LinkTarget::Browser) return false;

    g_autoptr(GError) error = nullptr;
    if (!gtk_show_uri_on_window(Window(), uri, GDK_CURRENT_TIME, &error)) {
        GtkWidget* dialog = gtk_message_dialog_new(
            Window(), GTK_DIALOG_DESTROY_WITH_PARENT, GTK_MESSAGE_WARNING, GTK_BUTTONS_CLOSE,
            "The link could not be opened in your browser.");
        gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog), "%s\n\n%s",
                                                 uri, error->message);
        g_signal_connect(dialog, "response", G_CALLBACK(gtk_widget_destroy), nullptr);
        gtk_widget_show(dialog);
    }
    return true;
}

gboolean WebView::OnDecidePolicy(WebKitWebView* view, WebKitPolicyDecision* decision,
                                 WebKitPolicyDecisionType type, gpointer data) {
    auto* self = static_cast<WebView*>(data);

    if (type == WEBKIT_POLICY_DECISION_TYPE_RESPONSE) {
        auto* response = WEBKIT_RESPONSE_POLICY_DECISION(decision);
        // Page-initiated navigation of the main document (location.href = ...).
        // Caught here because this is the only stage where WebKitGTK says
        // whether a load belongs to the main frame; embedded players in iframes
        // must keep working. Nothing has been displayed yet.
        if (webkit_response_policy_decision_is_main_frame_main_resource(response) &&
            self->HandleIfExternal(webkit_uri_request_get_uri(
                webkit_response_policy_decision_get_request(response)))) {
            webkit_policy_decision_ignore(decision);
            return TRUE;
        }
        return FALSE;
    }

    WebKitNavigationAction* action = webkit_navigation_policy_decision_get_navigation_action(
        WEBKIT_NAVIGATION_POLICY_DECISION(decision));
    const char* uri = webkit_uri_request_get_uri(webkit_navigation_action_get_request(action));

    if (type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION) {
        // There is only ever one window: a WhatsApp link loads in it, anything
        // else goes to the browser or nowhere.
        if (!self->HandleIfExternal(uri) && uri && g_str_has_prefix(uri, "https:") &&
            ClassifyLink(uri) == LinkTarget::InApp)
            webkit_web_view_load_uri(view, uri);
        webkit_policy_decision_ignore(decision);
        return TRUE;
    }

    if (webkit_navigation_action_get_navigation_type(action) ==
            WEBKIT_NAVIGATION_TYPE_LINK_CLICKED &&
        self->HandleIfExternal(uri)) {
        webkit_policy_decision_ignore(decision);
        return TRUE;
    }
    return FALSE;
}

// window.open() arrives here without a decide-policy call first.
GtkWidget* WebView::OnCreate(WebKitWebView*, WebKitNavigationAction* action, gpointer data) {
    static_cast<WebView*>(data)->HandleIfExternal(
        webkit_uri_request_get_uri(webkit_navigation_action_get_request(action)));
    return nullptr;   // never open a second window
}

// --- permissions and downloads -----------------------------------------------

// Only the microphone/camera is ever offered. Everything else keeps WebKit's
// default of "denied" -- notably notifications, which would put names and
// message text on screen unblurred.
gboolean WebView::OnPermissionRequest(WebKitWebView*, WebKitPermissionRequest* request,
                                      gpointer data) {
    if (!WEBKIT_IS_USER_MEDIA_PERMISSION_REQUEST(request)) return FALSE;

    const bool video = webkit_user_media_permission_is_for_video_device(
        WEBKIT_USER_MEDIA_PERMISSION_REQUEST(request));
    GtkWidget* dialog = gtk_message_dialog_new(
        static_cast<WebView*>(data)->Window(), GTK_DIALOG_DESTROY_WITH_PARENT,
        GTK_MESSAGE_QUESTION, GTK_BUTTONS_YES_NO,
        "Allow WhatsApp to use your %s?", video ? "camera" : "microphone");
    g_signal_connect_data(dialog, "response", G_CALLBACK(
        +[](GtkDialog* dlg, int response, gpointer req) {
            if (response == GTK_RESPONSE_YES)
                webkit_permission_request_allow(WEBKIT_PERMISSION_REQUEST(req));
            else
                webkit_permission_request_deny(WEBKIT_PERMISSION_REQUEST(req));
            gtk_widget_destroy(GTK_WIDGET(dlg));
        }), g_object_ref(request),
        +[](gpointer req, GClosure*) { g_object_unref(req); }, GConnectFlags(0));
    gtk_widget_show(dialog);
    return TRUE;
}

void WebView::OnDownloadStarted(WebKitWebContext*, WebKitDownload* download, gpointer self) {
    g_signal_connect(download, "decide-destination", G_CALLBACK(OnDecideDestination), self);
}

gboolean WebView::OnDecideDestination(WebKitDownload* download, const char* suggested,
                                      gpointer data) {
    GtkFileChooserNative* dialog = gtk_file_chooser_native_new(
        "Save file", static_cast<WebView*>(data)->Window(),
        GTK_FILE_CHOOSER_ACTION_SAVE, nullptr, nullptr);
    auto* chooser = GTK_FILE_CHOOSER(dialog);
    gtk_file_chooser_set_do_overwrite_confirmation(chooser, TRUE);
    if (const char* dir = g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD))
        gtk_file_chooser_set_current_folder(chooser, dir);
    if (suggested && *suggested) gtk_file_chooser_set_current_name(chooser, suggested);

    if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        g_autofree char* uri = gtk_file_chooser_get_uri(chooser);
        webkit_download_set_allow_overwrite(download, TRUE);   // confirmed in the dialog
        webkit_download_set_destination(download, uri);
    } else {
        webkit_download_cancel(download);
    }
    g_object_unref(dialog);
    return TRUE;
}

// --- diagnostics -------------------------------------------------------------

std::string WebView::DiagnosticsPath() {
    g_autofree char* path =
        g_build_filename(g_get_user_data_dir(), "privacyglass", "diagnostics.txt", nullptr);
    return path;
}

// Runs the page-side probes and writes the result to a file, so selectors can be
// fixed against the real DOM rather than guessed at.
void WebView::DumpDiagnostics() {
    webkit_web_view_evaluate_javascript(view_,
        "JSON.stringify({stats:window.__wapStats&&__wapStats(),"
        "imgs:window.__wapProbe&&__wapProbe(),"
        "counts:window.__wapSelectorCounts&&__wapSelectorCounts(),"
        "overlaps:window.__wapOverlaps&&__wapOverlaps(),"
        "bleed:window.__wapAncestorBleed&&__wapAncestorBleed()},null,1)",
        -1, nullptr, nullptr, nullptr,
        +[](GObject* view, GAsyncResult* result, gpointer) {
            g_autoptr(JSCValue) value =
                webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(view), result, nullptr);
            if (!value) return;
            g_autofree char* text = jsc_value_to_string(value);
            // Owner-only: the samples can include short snippets of chat text.
            g_file_set_contents_full(DiagnosticsPath().c_str(), text, -1,
                                     G_FILE_SET_CONTENTS_CONSISTENT, 0600, nullptr);
        }, nullptr);
}
