#include "linux/MainWindow.h"
#include "AppIdentity.h"
#include "selfcheck/NativeChecks.h"

#include <cstdio>
#include <cstring>

namespace {

struct Session {
    bool selfCheck = false;
    std::unique_ptr<MainWindow> window;
};

}  // namespace

int main(int argc, char** argv) {
    Session session;
    for (int i = 1; i < argc; ++i)
        if (!std::strcmp(argv[i], "--selfcheck")) session.selfCheck = true;

    if (session.selfCheck) {
        if (const int failed = RunNativeChecks()) {
            std::printf("[FAIL] native check %d\n", failed);
            return failed;
        }
    }

    // Sets the X11 window class / Wayland app id, which is how the desktop finds
    // our icon and launcher.
    g_set_prgname(kAppId);
    g_set_application_name("PrivacyGlass");

    // GApplication gives us single-instance: a second launch re-activates the
    // first. Not for --selfcheck, which must run while a normal instance is open.
    g_autoptr(GtkApplication) app = gtk_application_new(
        kAppId, session.selfCheck ? G_APPLICATION_NON_UNIQUE : GApplicationFlags(0));
    g_signal_connect(app, "activate", G_CALLBACK(+[](GtkApplication* app, gpointer data) {
        auto* s = static_cast<Session*>(data);
        if (s->window) s->window->Present();
        else s->window = std::make_unique<MainWindow>(app, s->selfCheck);
    }), &session);

    const int status = g_application_run(G_APPLICATION(app), 1, argv);
    return session.window ? session.window->ExitCode() : status;
}
