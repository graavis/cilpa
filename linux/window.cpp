// Cilpa (alpha) for Linux: the program that shows the plug-in window. The plug-in starts it.
//   cilpa-window <X11 window to live in> <width> <height>    with the line to the plug-in as file 3
// GTK 3 and WebKitGTK are found when it runs, so one build suits every distribution that has them.
#include "../src/Version.h"
#include "../src/WebWindow.h"
#include "Wire.h"
#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <dlfcn.h>
#include <fstream>
#include <iterator>
#include <poll.h>
#include <csignal>
#include <unistd.h>

namespace {

// ------------------------------------------------------------ what is used of X11, GTK and WebKit
using Ptr = void*; using XID = unsigned long;
bool found = true;
Ptr sym(const char* n) { return dlsym(RTLD_DEFAULT, n); }
#define FN(ret, name, ...) ret (*name)(__VA_ARGS__) = nullptr
#define GET(name) (name = reinterpret_cast<decltype(name)>(sym(#name)), found = found && name)

FN(Ptr, XOpenDisplay, const char*); FN(int, XSetErrorHandler, int (*)(Ptr, Ptr)); FN(XID, XCreateSimpleWindow, Ptr, XID, int, int, unsigned, unsigned, unsigned, unsigned long, unsigned long);
FN(int, XSelectInput, Ptr, XID, long); FN(int, XMapWindow, Ptr, XID); FN(int, XPending, Ptr); FN(int, XNextEvent, Ptr, Ptr); FN(int, XFlush, Ptr); FN(int, XConnectionNumber, Ptr);
FN(Ptr, XCreateGC, Ptr, XID, unsigned long, Ptr); FN(int, XSetForeground, Ptr, Ptr, unsigned long); FN(int, XDrawString, Ptr, XID, Ptr, int, int, const char*, int); FN(int, XMoveResizeWindow, Ptr, XID, int, int, unsigned, unsigned);
FN(XID, XLoadFont, Ptr, const char*); FN(int, XSetFont, Ptr, Ptr, XID);

FN(int, gtk_init_check, int*, char***); FN(void, gtk_main, void); FN(Ptr, gtk_plug_new, XID); FN(XID, gtk_plug_get_id, Ptr); FN(Ptr, gdk_x11_get_default_xdisplay, void); FN(void, gtk_container_add, Ptr, Ptr); FN(void, gtk_widget_show_all, Ptr);
FN(void, gtk_widget_set_can_focus, Ptr, int); FN(void, gtk_window_resize, Ptr, int, int); FN(void, gtk_window_set_default_size, Ptr, int, int); FN(Ptr, gtk_settings_get_default, void); FN(void, gtk_widget_realize, Ptr);
FN(Ptr, gtk_widget_get_window, Ptr); FN(void, gdk_window_move_resize, Ptr, int, int, int, int);
FN(void, g_object_set, Ptr, const char*, ...); FN(unsigned long, g_signal_connect_data, Ptr, const char*, Ptr, Ptr, Ptr, int); FN(unsigned, g_unix_fd_add, int, int, Ptr, Ptr); FN(void, g_free, Ptr); FN(void, g_object_unref, Ptr);
FN(unsigned, g_timeout_add, unsigned, Ptr, Ptr); FN(int, g_app_info_launch_default_for_uri, const char*, Ptr, Ptr*);

FN(Ptr, webkit_web_context_new_ephemeral, void); FN(Ptr, webkit_user_content_manager_new, void); FN(int, webkit_user_content_manager_register_script_message_handler, Ptr, const char*);
FN(Ptr, webkit_web_view_get_settings, Ptr); FN(void, webkit_web_view_load_html, Ptr, const char*, const char*); FN(void, webkit_web_view_set_zoom_level, Ptr, double);
FN(void, webkit_web_view_run_javascript, Ptr, const char*, Ptr, Ptr, Ptr); FN(void, webkit_web_view_evaluate_javascript, Ptr, const char*, ssize_t, const char*, const char*, Ptr, Ptr, Ptr);
FN(Ptr, webkit_javascript_result_get_js_value, Ptr); FN(char*, jsc_value_to_string, Ptr); FN(unsigned long, webkit_web_view_get_type, void); FN(Ptr, g_object_new, unsigned long, const char*, ...);
FN(void, webkit_web_view_set_background_color, Ptr, const double*);

bool open(std::initializer_list<const char*> names) { for (auto n : names) if (dlopen(n, RTLD_NOW | RTLD_GLOBAL)) return true; return false; }
bool loadX() {
    if (!open({"libX11.so.6"})) return false;
    found = true; GET(XOpenDisplay); GET(XSetErrorHandler); GET(XCreateSimpleWindow); GET(XSelectInput); GET(XMapWindow); GET(XPending); GET(XNextEvent); GET(XFlush); GET(XConnectionNumber); GET(XCreateGC); GET(XSetForeground); GET(XDrawString); GET(XMoveResizeWindow); GET(XLoadFont); GET(XSetFont);
    return found;
}
bool loadWeb() {
    if (!open({"libwebkit2gtk-4.1.so.0", "libwebkit2gtk-4.0.so.37"}) || !open({"libgtk-3.so.0"})) return false;
    found = true;
    GET(gtk_init_check); GET(gtk_main); GET(gtk_plug_new); GET(gtk_plug_get_id); GET(gdk_x11_get_default_xdisplay); GET(gtk_container_add); GET(gtk_widget_show_all); GET(gtk_widget_set_can_focus); GET(gtk_window_resize); GET(gtk_window_set_default_size); GET(gtk_settings_get_default); GET(gtk_widget_realize);
    GET(gtk_widget_get_window); GET(gdk_window_move_resize); GET(g_object_set); GET(g_signal_connect_data); GET(g_unix_fd_add); GET(g_free); GET(g_object_unref); GET(g_timeout_add); GET(g_app_info_launch_default_for_uri); GET(g_object_new);
    GET(webkit_web_context_new_ephemeral); GET(webkit_user_content_manager_new); GET(webkit_user_content_manager_register_script_message_handler); GET(webkit_web_view_get_settings); GET(webkit_web_view_load_html); GET(webkit_web_view_set_zoom_level);
    GET(webkit_javascript_result_get_js_value); GET(jsc_value_to_string); GET(webkit_web_view_get_type); GET(webkit_web_view_set_background_color);
    const bool all = found; GET(webkit_web_view_evaluate_javascript); GET(webkit_web_view_run_javascript); // the first replaced the second in 2.40
    return all && (webkit_web_view_evaluate_javascript || webkit_web_view_run_javascript);
}

// ------------------------------------------------------------ the window
cilpa::Wire wire(3);
Ptr plug, view; int width, height;

void fit() { // the page is always 1040 by 700 of its own units; the window decides how large that is
    webkit_web_view_set_zoom_level(view, std::min(double(width) / cilpa::kUiWidth, double(height) / cilpa::kUiHeight));
    gtk_window_resize(plug, width, height); if (Ptr w = gtk_widget_get_window(plug)) gdk_window_move_resize(w, 0, 0, width, height);
}
void scriptDone(Ptr, Ptr, Ptr) { if (!wire.send(cilpa::kScriptDone, "")) _exit(0); }
void fromPage(Ptr, Ptr result, Ptr) {
    char* c = jsc_value_to_string(webkit_javascript_result_get_js_value(result)); const std::string s = c ? c : ""; g_free(c);
    if (!s.compare(0, 7, "update\n")) { // the web browser, not this window, and without what was set for this program alone
        for (auto v : {"GDK_BACKEND", "GDK_SCALE", "GDK_DPI_SCALE", "WEBKIT_DISABLE_DMABUF_RENDERER"}) unsetenv(v);
        g_app_info_launch_default_for_uri(CILPA_DOWNLOAD_URL, nullptr, nullptr); return;
    }
    if (!wire.send(cilpa::kFromPage, s)) _exit(0);
}
int fromPlugin(int, int, Ptr) {
    const bool alive = wire.fill(); char kind; std::string b;
    while (wire.next(kind, b)) {
        if (kind == cilpa::kResize) { if (sscanf(b.c_str(), "%d %d", &width, &height) == 2) fit(); }
        else if (kind != cilpa::kRunScript) continue;
        else if (webkit_web_view_evaluate_javascript) webkit_web_view_evaluate_javascript(view, b.data(), ssize_t(b.size()), nullptr, nullptr, nullptr, Ptr(scriptDone), nullptr);
        else webkit_web_view_run_javascript(view, b.c_str(), nullptr, Ptr(scriptDone), nullptr);
    }
    if (!alive) _exit(0); // the plug-in closed the window, or the music app is gone
    return 1;
}
int flushSoon(Ptr) { if (!wire.flush()) _exit(0); return 1; }
int always(Ptr, Ptr, Ptr) { return 1; } // "handled": no context menu
int crashed(Ptr, int, Ptr) { _exit(1); }
int ignoreX(Ptr, Ptr) { return 0; } // the host may take its window away at any moment

int show(XID parent, const std::string& page) {
    gtk_init_check(nullptr, nullptr); XSetErrorHandler(ignoreX);
    g_object_set(gtk_settings_get_default(), "gtk-xft-dpi", 96 * 1024, nullptr); // the size comes from the host alone
    plug = gtk_plug_new(parent); gtk_window_set_default_size(plug, width, height);
    Ptr manager = webkit_user_content_manager_new();
    view = g_object_new(webkit_web_view_get_type(), "web-context", webkit_web_context_new_ephemeral(), "user-content-manager", manager, nullptr);
    Ptr settings = webkit_web_view_get_settings(view);
    g_object_set(settings, "hardware-acceleration-policy", 2 /* never: a drawing this small does not need it, and drivers vary */, "enable-developer-extras", 0, "enable-page-cache", 0, nullptr);
    const double body[4] = {243 / 255., 243 / 255., 243 / 255., 1}; webkit_web_view_set_background_color(view, body);
    g_signal_connect_data(manager, "script-message-received::host", Ptr(fromPage), nullptr, nullptr, 0); webkit_user_content_manager_register_script_message_handler(manager, "host");
    g_signal_connect_data(view, "context-menu", Ptr(always), nullptr, nullptr, 0); g_signal_connect_data(view, "web-process-terminated", Ptr(crashed), nullptr, nullptr, 0);
    gtk_widget_set_can_focus(view, 0); // the keyboard stays with the music app
    gtk_container_add(plug, view); gtk_widget_show_all(plug); fit();
    XMapWindow(gdk_x11_get_default_xdisplay(), gtk_plug_get_id(plug)); // GTK leaves this to the socket on the other side, and a music app's window is not one
    webkit_web_view_load_html(view, page.c_str(), nullptr);
    g_unix_fd_add(3, POLLIN | POLLHUP | POLLERR, Ptr(fromPlugin), nullptr); g_timeout_add(50, Ptr(flushSoon), nullptr);
    gtk_main(); return 0;
}

// Without WebKitGTK: plain words, drawn with nothing but X11.
int explain(XID parent) {
    Ptr d = XOpenDisplay(nullptr); if (!d) return 1;
    XSetErrorHandler(ignoreX); XID w = XCreateSimpleWindow(d, parent, 0, 0, unsigned(width), unsigned(height), 0, 0, 0xf3f3f3); Ptr gc = XCreateGC(d, w, 0, nullptr); XSetForeground(d, gc, 0x0a0a0a);
    if (XID f = XLoadFont(d, "9x15")) XSetFont(d, gc, f);
    XSelectInput(d, w, 1L << 15 /* exposure */); XMapWindow(d, w); XFlush(d);
    const char* text[] = {"Cilpa's window needs WebKitGTK for GTK 3, a free system library that is not installed here.", "", "Debian, Ubuntu, Mint:   sudo apt install libwebkit2gtk-4.1-0", "Fedora:                 sudo dnf install webkit2gtk4.1", "Arch, Manjaro:          sudo pacman -S webkit2gtk-4.1", "", "Then open this window again.", "Sound, presets and automation keep working without the window."};
    for (;;) {
        pollfd p[2] = {{XConnectionNumber(d), POLLIN, 0}, {3, POLLIN, 0}}; if (!XPending(d)) poll(p, 2, -1);
        while (XPending(d)) { long e[24]; XNextEvent(d, e); int y = height / 3; for (auto t : text) { XDrawString(d, w, gc, width / 12, y, t, int(strlen(t))); y += 22; } }
        if (p[1].revents) { char k; std::string b; const bool alive = wire.fill(); while (wire.next(k, b)) if (k == cilpa::kResize && sscanf(b.c_str(), "%d %d", &width, &height) == 2) XMoveResizeWindow(d, w, 0, 0, unsigned(width), unsigned(height)); if (!alive) return 0; }
        XFlush(d);
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 4) { fprintf(stderr, "Cilpa " CILPA_VERSION ": this program shows the plug-in's window. The plug-in starts it by itself.\n"); return 2; }
    if (DIR* d = opendir("/proc/self/fd")) { // files the music app left open are not ours to keep
        int own = dirfd(d); std::string list; while (dirent* e = readdir(d)) { int f = atoi(e->d_name); if (f > 3 && f != own) list += std::to_string(f) + " "; }
        closedir(d); for (char* p = &list[0]; *p;) close(int(strtol(p, &p, 10))), p += *p == ' ';
    }
    const XID parent = strtoul(argv[1], nullptr, 10); width = atoi(argv[2]); height = atoi(argv[3]);
    if (!loadX()) return 1;
    std::string exe(4096, 0); ssize_t n = readlink("/proc/self/exe", &exe[0], exe.size()); exe.resize(n > 0 ? size_t(n) : 0);
    std::ifstream f(exe.substr(0, exe.find_last_of('/') + 1) + "../Resources/index.html", std::ios::binary); const std::string page((std::istreambuf_iterator<char>(f)), {});
    return !page.empty() && !getenv("CILPA_NO_WEBKIT") && loadWeb() ? show(parent, page) : explain(parent);
}
