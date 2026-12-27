#pragma once
#include <gtk/gtk.h>

#include <memory>
#include <string>

#include "linux/WebView.h"
#include "privacy/PrivacyManager.h"
#include "settings/Hotkey.h"

// GTK window: the web view, a header-bar menu with the privacy options, and the
// in-window keyboard shortcut.
class MainWindow {
public:
    MainWindow(GtkApplication* app, bool selfCheck);

    void Present() { gtk_window_present(GTK_WINDOW(window_)); }
    int  ExitCode() const { return exitCode_; }

private:
    GtkWidget* BuildMenu();
    GtkWidget* AddCheckItem(GtkWidget* menu, const char* label, const char* category);
    void SyncMenu();                 // refresh check marks from privacy_
    Hotkey::Combo ToggleHotkey() const;
    void ChangeHotkey();
    void ShowAbout();
    void ShowUnreadCount(int count);
    void ReportSelfCheck(const std::string& json);

    static gboolean OnKeyPress(GtkWidget*, GdkEventKey*, gpointer self);

    GtkApplication* app_;
    GtkWidget* window_ = nullptr;
    GtkWidget* masterItem_ = nullptr;
    GtkWidget* categoryItems_[5] = {};   // kCategories order
    bool syncing_ = false;               // SyncMenu() is setting the check marks
    int  exitCode_ = 0;
    PrivacyManager privacy_;
    std::unique_ptr<WebView> webview_;
};
