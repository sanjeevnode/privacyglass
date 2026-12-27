#include "linux/MainWindow.h"
#include "AppIdentity.h"
#include "settings/Settings.h"
#include "window/UnreadCount.h"

#include <cstdio>
#include <cstdlib>

namespace {

constexpr char kRepoUrl[] = "https://github.com/sanjeevnode/privacyglass";

struct Category { const char* key; const char* label; };
constexpr Category kCategories[5] = {
    { "names",       "Names"           },
    { "messages",    "Messages"        },
    { "pictures",    "Photos"          },
    { "previews",    "Previews"        },
    { "hoverReveal", "Hover to reveal" },
};

std::string Narrow(const std::wstring& ascii) { return { ascii.begin(), ascii.end() }; }

unsigned KeyvalToVk(guint keyval) {
    keyval = gdk_keyval_to_upper(keyval);
    if ((keyval >= 'A' && keyval <= 'Z') || (keyval >= '0' && keyval <= '9')) return keyval;
    if (keyval >= GDK_KEY_F1 && keyval <= GDK_KEY_F12) return VK_F1 + (keyval - GDK_KEY_F1);
    switch (keyval) {
    case GDK_KEY_space:     return VK_SPACE;
    case GDK_KEY_Tab:       return VK_TAB;
    case GDK_KEY_Insert:    return VK_INSERT;
    case GDK_KEY_Delete:    return VK_DELETE;
    case GDK_KEY_Home:      return VK_HOME;
    case GDK_KEY_End:       return VK_END;
    case GDK_KEY_Page_Up:   return VK_PRIOR;
    case GDK_KEY_Page_Down: return VK_NEXT;
    case GDK_KEY_Up:        return VK_UP;
    case GDK_KEY_Down:      return VK_DOWN;
    case GDK_KEY_Left:      return VK_LEFT;
    case GDK_KEY_Right:     return VK_RIGHT;
    }
    return 0;
}

// Translates a key press to Win32 codes. vk is 0 for keys that cannot be part of
// a shortcut, including a modifier on its own.
//
// Looks at what the physical key means without modifiers, because ev->keyval is
// already shifted: Shift+1 arrives as "!". The current layout wins, then any
// other installed one, so the shortcut also works while typing in Cyrillic.
Hotkey::Combo ComboFromEvent(const GdkEventKey* ev) {
    GdkKeymap* keymap = gdk_keymap_get_for_display(gdk_window_get_display(ev->window));
    Hotkey::Combo c;

    GdkKeymapKey* keys = nullptr;
    guint* keyvals = nullptr;
    int n = 0;
    if (gdk_keymap_get_entries_for_keycode(keymap, ev->hardware_keycode, &keys, &keyvals, &n)) {
        for (int i = 0; i < n; ++i) {
            if (keys[i].level != 0) continue;
            const unsigned vk = KeyvalToVk(keyvals[i]);
            if (vk && (!c.vk || keys[i].group == ev->group)) c.vk = vk;
        }
        g_free(keys);
        g_free(keyvals);
    }

    auto state = static_cast<GdkModifierType>(ev->state);
    gdk_keymap_add_virtual_modifiers(keymap, &state);   // resolves Super
    if (state & GDK_CONTROL_MASK) c.mods |= MOD_CONTROL;
    if (state & GDK_SHIFT_MASK)   c.mods |= MOD_SHIFT;
    if (state & GDK_MOD1_MASK)    c.mods |= MOD_ALT;
    if (state & GDK_SUPER_MASK)   c.mods |= MOD_WIN;
    return c;
}

}  // namespace

MainWindow::MainWindow(GtkApplication* app, bool selfCheck) : app_(app) {
    // Restore saved preferences before the web view exists, so the very first
    // state pushed to the page is the user's, not the defaults. Skipped under
    // --selfcheck: a test run must not use the real settings.
    if (!selfCheck) privacy_.Set(Settings::Load());

    window_ = gtk_application_window_new(app);
    gtk_window_set_default_size(GTK_WINDOW(window_), 1100, 800);
    gtk_window_set_icon_name(GTK_WINDOW(window_), kAppId);

    webview_ = std::make_unique<WebView>(&privacy_, selfCheck);
    gtk_container_add(GTK_CONTAINER(window_), webview_->Widget());

    if (selfCheck) {
        // Never shown; it is a test run, not a UI.
        exitCode_ = 1;
        webview_->SetMessageHandler([this](const std::string& json) {
            if (json.find("\"selfcheck\"") != std::string::npos) ReportSelfCheck(json);
        });
        // Don't hang forever if the page never reports.
        g_timeout_add_seconds(30, +[](gpointer data) -> gboolean {
            std::puts("[FAIL] TIMEOUT");
            g_application_quit(G_APPLICATION(data));
            return G_SOURCE_REMOVE;
        }, app);
        webview_->Load();
        return;
    }

    GtkWidget* header = gtk_header_bar_new();
    gtk_header_bar_set_show_close_button(GTK_HEADER_BAR(header), TRUE);
    gtk_header_bar_set_title(GTK_HEADER_BAR(header), "PrivacyGlass");
    GtkWidget* button = gtk_menu_button_new();
    gtk_button_set_image(GTK_BUTTON(button),
        gtk_image_new_from_icon_name("open-menu-symbolic", GTK_ICON_SIZE_BUTTON));
    gtk_widget_set_tooltip_text(button, "Privacy options");
    gtk_menu_button_set_popup(GTK_MENU_BUTTON(button), BuildMenu());
    gtk_header_bar_pack_end(GTK_HEADER_BAR(header), button);
    gtk_window_set_titlebar(GTK_WINDOW(window_), header);
    gtk_window_set_title(GTK_WINDOW(window_), "PrivacyGlass");

    privacy_.SetOnChange([this](const PrivacyManager::State& s) {
        Settings::Save(s);
        SyncMenu();
    });
    webview_->SetTitleHandler([this](const char* title) {
        // Byte-wise widening is enough: only the leading ASCII "(n)" is read.
        const std::string s(title);
        ShowUnreadCount(ParseUnreadCount(std::wstring(s.begin(), s.end()).c_str()));
    });

    // On the window rather than the web view, and before the default handler, so
    // it works wherever focus sits and the page never sees the combination. Only
    // this window's own key presses arrive here; nothing is grabbed globally.
    g_signal_connect(window_, "key-press-event", G_CALLBACK(OnKeyPress), this);

    webview_->Load();
    gtk_widget_show_all(window_);
    gtk_widget_grab_focus(webview_->Widget());
}

// --- menu ----------------------------------------------------------------------

// category == nullptr is the master toggle.
GtkWidget* MainWindow::AddCheckItem(GtkWidget* menu, const char* label, const char* category) {
    GtkWidget* item = gtk_check_menu_item_new_with_label(label);
    g_object_set_data(G_OBJECT(item), "category", const_cast<char*>(category));
    g_signal_connect(item, "toggled", G_CALLBACK(+[](GtkWidget* item, gpointer data) {
        auto* self = static_cast<MainWindow*>(data);
        if (self->syncing_) return;
        auto* key = static_cast<const char*>(g_object_get_data(G_OBJECT(item), "category"));
        if (key) self->privacy_.ToggleCategory(key);
        else     self->privacy_.Toggle();
    }), this);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
    return item;
}

GtkWidget* MainWindow::BuildMenu() {
    GtkWidget* menu = gtk_menu_new();
    auto separator = [&] {
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());
    };
    auto action = [&](const char* label, GCallback callback) {
        GtkWidget* item = gtk_menu_item_new_with_label(label);
        g_signal_connect(item, "activate", callback, this);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
    };

    masterItem_ = AddCheckItem(menu, "", nullptr);   // labelled by SyncMenu()
    for (int i = 0; i < 5; ++i) {
        if (i == 4) separator();
        categoryItems_[i] = AddCheckItem(menu, kCategories[i].label, kCategories[i].key);
    }
    separator();
    action("Change shortcut...", G_CALLBACK(+[](GtkWidget*, gpointer self) {
        static_cast<MainWindow*>(self)->ChangeHotkey();
    }));
    // No in-app updater here: packages are installed by the package manager.
    action("Open releases page...", G_CALLBACK(+[](GtkWidget*, gpointer self) {
        gtk_show_uri_on_window(GTK_WINDOW(static_cast<MainWindow*>(self)->window_),
                               (std::string(kRepoUrl) + "/releases/latest").c_str(),
                               GDK_CURRENT_TIME, nullptr);
    }));
    action("About...", G_CALLBACK(+[](GtkWidget*, gpointer self) {
        static_cast<MainWindow*>(self)->ShowAbout();
    }));

    SyncMenu();
    gtk_widget_show_all(menu);
    return menu;
}

void MainWindow::SyncMenu() {
    syncing_ = true;
    // The label carries the live shortcut, so it stays correct after a change.
    const std::string label = "Privacy Mode  (" + Narrow(Hotkey::Format(ToggleHotkey())) + ")";
    gtk_menu_item_set_label(GTK_MENU_ITEM(masterItem_), label.c_str());

    const bool on = privacy_.Get().on;
    gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(masterItem_), on);
    for (int i = 0; i < 5; ++i) {
        gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(categoryItems_[i]),
                                       privacy_.GetCategory(kCategories[i].key));
        gtk_widget_set_sensitive(categoryItems_[i], on);   // gated by the master toggle
    }
    syncing_ = false;
}

// --- shortcut --------------------------------------------------------------------

Hotkey::Combo MainWindow::ToggleHotkey() const {
    const auto& s = privacy_.Get();
    const Hotkey::Combo c{ s.hotkeyMods, s.hotkeyVk };
    return c.valid() ? c : Hotkey::Default();
}

gboolean MainWindow::OnKeyPress(GtkWidget*, GdkEventKey* ev, gpointer data) {
    auto* self = static_cast<MainWindow*>(data);
    const Hotkey::Combo pressed = ComboFromEvent(ev);
    auto is = [&](const Hotkey::Combo& c) { return pressed.vk == c.vk && pressed.mods == c.mods; };

    if (is(self->ToggleHotkey()))         { self->privacy_.Toggle(); return TRUE; }
    if (is(Hotkey::DefaultDiagnostics())) { self->webview_->DumpDiagnostics(); return TRUE; }
    return FALSE;
}

// Captures the combination by keypress, so nobody has to spell it out.
void MainWindow::ChangeHotkey() {
    struct Capture { Hotkey::Combo combo; GtkWidget* label; GtkWidget* dialog; } capture;
    capture.combo = ToggleHotkey();

    capture.dialog = gtk_message_dialog_new(
        GTK_WINDOW(window_), GTK_DIALOG_MODAL, GTK_MESSAGE_OTHER, GTK_BUTTONS_OK_CANCEL,
        "Press the new shortcut");
    gtk_window_set_title(GTK_WINDOW(capture.dialog), "Change shortcut");
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(capture.dialog),
        "Hold one or more of Ctrl, Shift, Alt or Win and press a letter, number or "
        "function key. It works only while this window is focused.");
    gtk_dialog_set_default_response(GTK_DIALOG(capture.dialog), GTK_RESPONSE_OK);

    capture.label = gtk_label_new(Narrow(Hotkey::Format(capture.combo)).c_str());
    gtk_container_add(
        GTK_CONTAINER(gtk_message_dialog_get_message_area(GTK_MESSAGE_DIALOG(capture.dialog))),
        capture.label);
    gtk_widget_show(capture.label);

    g_signal_connect(capture.dialog, "key-press-event", G_CALLBACK(
        +[](GtkWidget*, GdkEventKey* ev, gpointer data) -> gboolean {
            auto* cap = static_cast<Capture*>(data);
            const Hotkey::Combo c = ComboFromEvent(ev);
            // No modifier: leave it to the dialog (Tab, Enter, Esc). Such a
            // shortcut would swallow an ordinary key anyway.
            if (!c.mods) return FALSE;
            if (!c.valid()) return TRUE;
            cap->combo = c;
            gtk_label_set_text(GTK_LABEL(cap->label), Narrow(Hotkey::Format(c)).c_str());
            return TRUE;
        }), &capture);

    if (gtk_dialog_run(GTK_DIALOG(capture.dialog)) == GTK_RESPONSE_OK) {
        auto s = privacy_.Get();
        s.hotkeyMods = capture.combo.mods;
        s.hotkeyVk   = capture.combo.vk;
        privacy_.Set(s);   // persists, and relabels the menu
    }
    gtk_widget_destroy(capture.dialog);
}

// --- the rest ----------------------------------------------------------------------

void MainWindow::ShowAbout() {
    const std::string comments =
        "Blurs names, messages, photos and previews in WhatsApp Web.\n\n" +
        Narrow(Hotkey::Format(ToggleHotkey())) +
        " toggles privacy instantly, from anywhere in the window.\n\n"
        "Everything runs locally: no server, no accounts, and chat content is "
        "never logged.\n\n"
        "Not affiliated with or endorsed by WhatsApp or Meta. WhatsApp is a "
        "trademark of WhatsApp LLC.";
    gtk_show_about_dialog(GTK_WINDOW(window_),
                          "program-name", "PrivacyGlass",
                          "version", APP_VERSION,
                          "logo-icon-name", kAppId,
                          "comments", comments.c_str(),
                          "website", kRepoUrl,
                          "website-label", "Source code",
                          "license-type", GTK_LICENSE_MIT_X11,
                          nullptr);
}

// Badge on the dock icon, through the LauncherEntry signal that Ubuntu's dock,
// Dash to Dock and KDE Plasma listen for. Elsewhere it goes unheard. Carries only
// a number, so it shows regardless of Privacy Mode.
void MainWindow::ShowUnreadCount(int count) {
    GDBusConnection* bus = g_application_get_dbus_connection(G_APPLICATION(app_));
    if (!bus) return;

    GVariantBuilder props;
    g_variant_builder_init(&props, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&props, "{sv}", "count", g_variant_new_int64(count));
    g_variant_builder_add(&props, "{sv}", "count-visible", g_variant_new_boolean(count > 0));

    const std::string launcher = std::string("application://") + kAppId + ".desktop";
    g_dbus_connection_emit_signal(bus, nullptr, "/com/canonical/unity/launcherentry/privacyglass",
                                  "com.canonical.Unity.LauncherEntry", "Update",
                                  g_variant_new("(sa{sv})", launcher.c_str(), &props), nullptr);
}

// Prints the JS self-check output and quits with 0 (all passed) or 1.
void MainWindow::ReportSelfCheck(const std::string& json) {
    auto number = [&](const char* key) {
        const size_t p = json.find(key);
        const size_t colon = p == std::string::npos ? p : json.find(':', p);
        return colon == std::string::npos ? -1 : std::atoi(json.c_str() + colon + 1);
    };
    const int passed = number("\"passed\"");
    const int total  = number("\"total\"");

    // "lines" holds \n-escaped [PASS]/[FAIL] rows; unescape for readability.
    std::string body;
    if (size_t p = json.find("\"lines\":\""); p != std::string::npos) {
        for (size_t i = p + 9; i < json.size() && json[i] != '"'; ++i) {
            if (json[i] == '\\' && i + 1 < json.size()) {
                ++i;
                body += json[i] == 'n' ? '\n' : json[i];
            } else {
                body += json[i];
            }
        }
    }
    std::printf("%s\n%d/%d passed\n", body.c_str(), passed, total);
    exitCode_ = total > 0 && passed == total ? 0 : 1;
    g_application_quit(G_APPLICATION(app_));
}
