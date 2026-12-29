// Cilpa (alpha) for Linux: the plug-in's side of its window. The page runs in a small program of its own
// (window.cpp), so the plug-in never loads GTK or WebKit into the music app, where another version may live.
#include "../src/UiLink.h"
#include "Wire.h"
#include "pluginterfaces/gui/iplugview.h"
#include <csignal>
#include <ctime>
#include <dlfcn.h>
#include <fcntl.h>
#include <memory>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern char** environ;

namespace cilpa {
namespace {

using namespace Steinberg;

double now() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return double(t.tv_sec) + t.tv_nsec * 1e-9; }

std::string program() { // next to this plug-in's own file
    Dl_info i{}; if (!dladdr(reinterpret_cast<void*>(&program), &i) || !i.dli_fname) return {};
    std::string s = i.dli_fname; const size_t slash = s.find_last_of('/'); return (slash == s.npos ? std::string(".") : s.substr(0, slash)) + "/cilpa-window";
}

// Music apps that carry their own libraries point these at them. The window needs the system's.
bool passOn(const char* e) {
    for (const char* n : {"LD_LIBRARY_PATH=", "LD_PRELOAD=", "GTK_PATH=", "GTK_EXE_PREFIX=", "GTK_DATA_PREFIX=", "GTK_MODULES=", "GTK_IM_MODULE_FILE=", "GDK_PIXBUF_MODULE_FILE=", "GDK_PIXBUF_MODULEDIR=",
                          "GIO_MODULE_DIR=", "GIO_EXTRA_MODULES=", "GDK_BACKEND=", "GDK_SCALE=", "GDK_DPI_SCALE=", "WEBKIT_DISABLE_DMABUF_RENDERER="}) if (!strncmp(e, n, strlen(n))) return false;
    return true;
}

class Window final : public WebWindow, public Linux::IEventHandler, public Linux::ITimerHandler {
public:
    Window(unsigned long parent, int w, int h, UiHost& host, Linux::IRunLoop* loop) : host_(host), parent_(parent), loop_(loop), w_(w), h_(h) { loop_->addRef(); }
    ~Window() override {
        if (ticking_) loop_->unregisterTimer(this);
        stop(); loop_->release();
    }
    bool open() { if (!start()) return false; ticking_ = loop_->registerTimer(this, 16) == kResultTrue; return ticking_; }
    void resize(int w, int h) override { w_ = w; h_ = h; if (fd_ >= 0) wire_.send(kResize, std::to_string(w) + " " + std::to_string(h)); }

    void PLUGIN_API onFDIsSet(Linux::FileDescriptor) override {
        if (fd_ < 0) return;
        const bool alive = wire_.fill(); char kind; std::string body;
        while (fd_ >= 0 && wire_.next(kind, body)) {
            if (kind == kScriptDone) busy_ = false;
            else if (kind == kFromPage && receive(body, host_) == "ready") { wire_.send(kRunScript, initScript()); busy_ = true; ready_ = true; }
        }
        if (alive) return;
        stop(); // the window's program ended by itself: start it again, but not for ever
        if (++restarts_ <= 3) start();
    }
    void PLUGIN_API onTimer() override {
        if (fd_ < 0) return;
        wire_.flush(); if (!ready_ || busy_ || wire_.waiting()) return;
        busy_ = true; wire_.send(kRunScript, updateScript(host_));
    }

    // Lives as long as the plug-in's view, whatever the host counts.
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        QUERY_INTERFACE(iid, obj, FUnknown::iid, Linux::IEventHandler)
        QUERY_INTERFACE(iid, obj, Linux::IEventHandler::iid, Linux::IEventHandler)
        QUERY_INTERFACE(iid, obj, Linux::ITimerHandler::iid, Linux::ITimerHandler)
        *obj = nullptr; return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1000; }
    uint32 PLUGIN_API release() override { return 1000; }

private:
    bool start() {
        const std::string exe = program(); if (exe.empty()) return false;
        int s[2]; if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, s)) return false;
        int theirs = fcntl(s[1], F_DUPFD_CLOEXEC, 10); ::close(s[1]); if (theirs < 0) { ::close(s[0]); return false; } // well clear of 3, where the program expects it
        const std::string xid = std::to_string(parent_), w = std::to_string(w_), h = std::to_string(h_);
        char* argv[] = {const_cast<char*>(exe.c_str()), const_cast<char*>(xid.c_str()), const_cast<char*>(w.c_str()), const_cast<char*>(h.c_str()), nullptr};
        std::vector<char*> env; for (char** e = environ; e && *e; ++e) if (passOn(*e)) env.push_back(*e);
        static char x11[] = "GDK_BACKEND=x11", one[] = "GDK_SCALE=1", dpi[] = "GDK_DPI_SCALE=1", dmabuf[] = "WEBKIT_DISABLE_DMABUF_RENDERER=1"; // the last one: blank windows on some graphics drivers
        for (char* e : {x11, one, dpi, dmabuf}) env.push_back(e);
        env.push_back(nullptr);
        posix_spawn_file_actions_t files; posix_spawn_file_actions_init(&files); posix_spawn_file_actions_adddup2(&files, theirs, 3);
        posix_spawnattr_t attr; posix_spawnattr_init(&attr); sigset_t none, all; sigemptyset(&none); sigfillset(&all);
        posix_spawnattr_setsigmask(&attr, &none); posix_spawnattr_setsigdefault(&attr, &all); posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
        const int err = posix_spawn(&pid_, exe.c_str(), &files, &attr, argv, env.data());
        posix_spawnattr_destroy(&attr); posix_spawn_file_actions_destroy(&files); ::close(theirs);
        if (err) { pid_ = -1; ::close(s[0]); return false; }
        fd_ = s[0]; wire_.reset(fd_); ready_ = busy_ = false;
        if (loop_->registerEventHandler(this, fd_) == kResultTrue) return true;
        stop(); return false;
    }
    void stop() {
        ready_ = busy_ = false;
        if (fd_ >= 0) { loop_->unregisterEventHandler(this); ::close(fd_); fd_ = -1; }
        if (pid_ > 0) { // it leaves when the line closes; one that does not is made to
            const double until = now() + .4; int r;
            while ((r = waitpid(pid_, nullptr, WNOHANG)) == 0 && now() < until) usleep(2000);
            if (r == 0) { kill(pid_, SIGKILL); waitpid(pid_, nullptr, 0); }
            pid_ = -1;
        }
    }

    UiHost& host_; unsigned long parent_; Linux::IRunLoop* loop_; int w_, h_;
    Wire wire_; int fd_ = -1; pid_t pid_ = -1; bool ticking_ = false, ready_ = false, busy_ = false; int restarts_ = 0;
};

} // namespace

WebWindow* WebWindow::create(void* parent, int width, int height, UiHost& host, void* loop) {
    if (!loop) return nullptr;
    auto w = std::make_unique<Window>(reinterpret_cast<unsigned long>(parent), width, height, host, static_cast<Linux::IRunLoop*>(loop)); return w->open() ? w.release() : nullptr;
}

} // namespace cilpa
