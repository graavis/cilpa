// Cilpa (alpha): what the VST3 plug-in and its window need from each other, on Windows, Mac and Linux.
#pragma once
#include "CilpaEngine.h"
#include <clocale>
#include <string>
#ifdef _WIN32
#include <windows.h>
#else
#include <locale.h>
#ifdef __APPLE__
#include <xlocale.h>
#endif
#endif

namespace cilpa {

struct UiState { Snapshot s; int preset; std::string name; };

// Every call arrives on the interface thread.
struct UiHost {
    virtual ~UiHost() = default;
    virtual void uiState(UiState&) = 0;
    virtual void uiBegin(int param) = 0;
    virtual void uiSet(int param, float value) = 0;
    virtual void uiEnd(int param) = 0;
    virtual void uiPreset(int preset) = 0;
    virtual void uiName(const std::string& name) = 0;       // a randomized sound names itself
    virtual void uiNote(int note, int velocity) = 0;        // velocity 0 lets go
};

static const int kUiWidth = 1040, kUiHeight = 700;

// The page inside the host's window. When the system has nothing to show a page with, it says so instead.
//   parent: the host's window, an HWND, an NSView or an X11 window number
//   loop:   Linux only, the host's Steinberg::Linux::IRunLoop
class WebWindow {
public:
    static WebWindow* create(void* parent, int width, int height, UiHost& host, void* loop); // null if the system refuses the window
    virtual ~WebWindow() = default;
    virtual void resize(int width, int height) = 0;
};

// Number formatting must not follow the host's language settings: some use a decimal comma.
#ifdef _WIN32
struct PlainNumbers {
    PlainNumbers() : mode_(_configthreadlocale(_ENABLE_PER_THREAD_LOCALE)), old_(setlocale(LC_NUMERIC, nullptr)) { setlocale(LC_NUMERIC, "C"); }
    ~PlainNumbers() { setlocale(LC_NUMERIC, old_.c_str()); if (mode_ != -1) _configthreadlocale(mode_); }
private:
    int mode_; std::string old_;
};
#else
struct PlainNumbers {
    PlainNumbers() : c_(newlocale(LC_ALL_MASK, "C", locale_t(0))), old_(uselocale(c_)) {}
    ~PlainNumbers() { uselocale(old_); if (c_) freelocale(c_); }
private:
    locale_t c_, old_;
};
#endif

} // namespace cilpa
