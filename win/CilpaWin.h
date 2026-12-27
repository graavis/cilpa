// Cilpa (alpha) for Windows: what the plug-in window needs from the synth.
#pragma once
#include "../src/CilpaEngine.h"
#include <string>
#include <windows.h>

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

// The page in a WebView2 child window. When WebView2 is missing it says so instead.
class WebWindow {
public:
    static WebWindow* create(HWND parent, int width, int height, UiHost& host); // null if Windows refuses the window
    virtual ~WebWindow() = default;
    virtual void resize(int width, int height) = 0;
};

// Number formatting must not follow the host's language settings: some use a decimal comma.
struct PlainNumbers {
    PlainNumbers(); ~PlainNumbers();
private:
    int mode_; std::string old_;
};

} // namespace cilpa
