// Cilpa (alpha) for Windows: the plug-in window, a WebView2 control showing the same page as on the Mac.
#include "CilpaWin.h"
#include "../src/CilpaJson.h"
#include <charconv>
#include <clocale>
#include <functional>
#include <memory>
#include <locale.h>
#include <shellapi.h>
#include <shlobj.h>
#include <WebView2.h>

namespace cilpa {

PlainNumbers::PlainNumbers() : mode_(_configthreadlocale(_ENABLE_PER_THREAD_LOCALE)), old_(setlocale(LC_NUMERIC, nullptr)) { setlocale(LC_NUMERIC, "C"); }
PlainNumbers::~PlainNumbers() { setlocale(LC_NUMERIC, old_.c_str()); if (mode_ != -1) _configthreadlocale(mode_); }

namespace {

const IID kController3 = {0xf9614724, 0x5d2b, 0x41dc, {0xae, 0xf7, 0x73, 0xd6, 0x2b, 0x51, 0x54, 0x3b}};
const IID kController2 = {0xc979903e, 0xd4ca, 0x4228, {0x92, 0xeb, 0x47, 0xee, 0x3f, 0xa9, 0x6e, 0xab}};
const IID kSettings3 = {0xfdb5ab74, 0xaf33, 0x4854, {0x84, 0xf0, 0x0a, 0x63, 0x1d, 0xeb, 0x5e, 0xba}};
const IID kSettings5 = {0x183e7052, 0x1d03, 0x43a0, {0xab, 0x99, 0x98, 0xe0, 0x43, 0xb6, 0x6b, 0x39}};
const IID kSettings6 = {0x11cb3acd, 0x9bc8, 0x43b8, {0x83, 0xbf, 0xf4, 0x07, 0x53, 0x71, 0x4f, 0x87}};
const IID kEnvironmentDone = {0x4e8a3389, 0xc9d8, 0x4bd2, {0xb6, 0xb5, 0x12, 0x4f, 0xee, 0x6c, 0xc1, 0x4d}};
const IID kControllerDone = {0x6c4819f3, 0xc9b7, 0x4260, {0x81, 0x27, 0xc9, 0xf5, 0xbd, 0xe7, 0xf6, 0x8c}};
const IID kScriptDone = {0x49511172, 0xcc67, 0x4bca, {0x99, 0x23, 0x13, 0x71, 0x12, 0xf4, 0xc4, 0xcc}};
const IID kMessage = {0x57213f19, 0x00e6, 0x49fa, {0x8e, 0x07, 0x89, 0x8e, 0xa0, 0x1e, 0xcb, 0xd2}};
const IID kProcessFailed = {0x79e0aea4, 0x990b, 0x42d9, {0xaa, 0x1d, 0x0f, 0xcc, 0x2e, 0x5b, 0xc7, 0xf1}};

const wchar_t* const kHelpUrl = L"https://developer.microsoft.com/microsoft-edge/webview2/#download-section";
const COLORREF kBody = RGB(0xf3, 0xf3, 0xf3), kInk = RGB(0x0a, 0x0a, 0x0a);

template <class T> struct Com { // the few lines of a smart pointer this file needs
    T* p = nullptr;
    Com() = default; Com(const Com&) = delete; Com& operator=(const Com&) = delete; ~Com() { reset(); }
    void reset(T* q = nullptr) { if (q) q->AddRef(); T* old = p; p = q; if (old) old->Release(); }
    T** out() { reset(); return &p; }
    T* operator->() const { return p; } explicit operator bool() const { return p != nullptr; }
};

template <class I, class A, class B> struct Callback final : I {
    LONG refs = 1; const IID& iid; std::function<void(A, B)> f;
    Callback(const IID& i, std::function<void(A, B)> fn) : iid(i), f(std::move(fn)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        if (IsEqualIID(id, IID_IUnknown) || IsEqualIID(id, iid)) { *out = this; AddRef(); return S_OK; }
        *out = nullptr; return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&refs)); }
    ULONG STDMETHODCALLTYPE Release() override { LONG n = InterlockedDecrement(&refs); if (!n) delete this; return ULONG(n); }
    HRESULT STDMETHODCALLTYPE Invoke(A a, B b) override { f(a, b); return S_OK; }
};
using EnvironmentDone = Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment*>;
using ControllerDone = Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller*>;
using ScriptDone = Callback<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>;
using Message = Callback<ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs*>;
using ProcessFailed = Callback<ICoreWebView2ProcessFailedEventHandler, ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs*>;

std::wstring wide(const std::string& s) {
    std::wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size())); return w;
}
std::string narrow(const wchar_t* w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr); if (n <= 1) return {};
    std::string s(size_t(n), 0); WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr); s.pop_back(); return s;
}
HINSTANCE module() { // this plug-in, not the host
    static HMODULE m = [] { HMODULE h = nullptr; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&kController3), &h); return h; }();
    return m;
}
std::wstring moduleFile(HMODULE m) { std::wstring s(1024, 0); s.resize(GetModuleFileNameW(m, s.data(), DWORD(s.size()))); return s; }

const std::wstring& page() {
    static const std::wstring p = [] {
        HRSRC r = FindResourceW(module(), L"PAGE", MAKEINTRESOURCEW(10)); if (!r) return std::wstring();
        return wide(std::string(static_cast<const char*>(LockResource(LoadResource(module(), r))), SizeofResource(module(), r)));
    }();
    return p;
}

using CreateEnvironment = HRESULT(STDAPICALLTYPE*)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*, ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);
CreateEnvironment loader() {
    static CreateEnvironment f = [] {
        std::wstring dir = moduleFile(module()); dir.resize(dir.find_last_of(L"\\/") + 1);
        HMODULE m = LoadLibraryExW((dir + L"WebView2Loader.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        return m ? reinterpret_cast<CreateEnvironment>(reinterpret_cast<void*>(GetProcAddress(m, "CreateCoreWebView2EnvironmentWithOptions"))) : nullptr;
    }();
    return f;
}

// One folder per music app: WebView2 refuses to share one between apps with different screen scaling.
std::wstring dataFolder() {
    PWSTR base = nullptr; std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) dir = base;
    CoTaskMemFree(base);
    std::wstring exe = moduleFile(nullptr); exe = exe.substr(exe.find_last_of(L"\\/") + 1);
    dir += L"\\Cilpa\\WebView2\\" + exe; SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr); return dir;
}

std::string quoted(const std::string& s) {
    std::string o = "\"";
    for (char c : s) { if (c == '"' || c == '\\') { o += '\\'; o += c; } else if (static_cast<unsigned char>(c) >= 32) o += c; }
    return o + "\"";
}

class Window final : public WebWindow {
public:
    Window(HWND parent, UiHost& host) : host_(host), parent_(parent), self_(std::make_shared<Window*>(this)) {}
    ~Window() override {
        *self_ = nullptr;                               // answers still on their way find nobody home
        if (hwnd_) { KillTimer(hwnd_, 1); }
        closeWeb();
        if (hwnd_) { SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0); DestroyWindow(hwnd_); }
    }
    bool open(int w, int h) {
        // Once the page has run, Windows may still call into this file after the host lets go of it.
        HMODULE pin = nullptr; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&kController3), &pin);
        static const std::wstring cls = [] {
            std::wstring n = L"CilpaWindow" + std::to_wstring(reinterpret_cast<uintptr_t>(module()));
            WNDCLASSEXW c{}; c.cbSize = sizeof c; c.lpfnWndProc = proc; c.hInstance = module(); c.lpszClassName = n.c_str(); c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
            return RegisterClassExW(&c) ? n : std::wstring();
        }();
        hwnd_ = CreateWindowExW(0, cls.c_str(), L"Cilpa", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, w, h, parent_, nullptr, module(), nullptr);
        if (!hwnd_) return false;
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        SetTimer(hwnd_, 1, USER_TIMER_MINIMUM, nullptr);
        startWeb(); return true;
    }
    void resize(int w, int h) override { SetWindowPos(hwnd_, nullptr, 0, 0, w, h, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE); }

private:
    // -------------------------------------------------------- WebView2 life cycle
    void startWeb() {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); // hosts have usually done this already
        auto create = loader(); if (!create) return fail(L"WebView2Loader.dll is missing next to the plug-in.", 0);
        auto self = self_;
        auto* done = new EnvironmentDone(kEnvironmentDone, [self](HRESULT hr, ICoreWebView2Environment* env) {
            Window* w = *self; if (!w) return;
            if (FAILED(hr) || !env) return w->fail(nullptr, hr);
            auto* got = new ControllerDone(kControllerDone, [self](HRESULT r, ICoreWebView2Controller* c) {
                Window* x = *self; if (!x) { if (c) c->Close(); return; }
                if (FAILED(r) || !c) return x->fail(nullptr, r);
                x->attach(c);
            });
            HRESULT r = env->CreateCoreWebView2Controller(w->hwnd_, got); got->Release(); if (FAILED(r)) w->fail(nullptr, r);
        });
        HRESULT hr = create(nullptr, dataFolder().c_str(), nullptr, done); done->Release();
        if (FAILED(hr)) fail(nullptr, hr);
    }
    void attach(ICoreWebView2Controller* c) {
        control_.reset(c);
        if (FAILED(c->get_CoreWebView2(web_.out())) || !web_) return fail(nullptr, E_FAIL);
        Com<ICoreWebView2Settings> s;
        if (SUCCEEDED(web_->get_Settings(s.out())) && s) {
            s->put_AreDefaultContextMenusEnabled(FALSE); s->put_AreDevToolsEnabled(FALSE); s->put_IsStatusBarEnabled(FALSE); s->put_IsZoomControlEnabled(FALSE);
            s->put_AreDefaultScriptDialogsEnabled(FALSE);
            Com<ICoreWebView2Settings3> s3; if (SUCCEEDED(s->QueryInterface(kSettings3, reinterpret_cast<void**>(s3.out())))) s3->put_AreBrowserAcceleratorKeysEnabled(FALSE);
            Com<ICoreWebView2Settings5> s5; if (SUCCEEDED(s->QueryInterface(kSettings5, reinterpret_cast<void**>(s5.out())))) s5->put_IsPinchZoomEnabled(FALSE);
            Com<ICoreWebView2Settings6> s6; if (SUCCEEDED(s->QueryInterface(kSettings6, reinterpret_cast<void**>(s6.out())))) s6->put_IsSwipeNavigationEnabled(FALSE);
        }
        Com<ICoreWebView2Controller2> c2; if (SUCCEEDED(c->QueryInterface(kController2, reinterpret_cast<void**>(c2.out())))) c2->put_DefaultBackgroundColor({255, 0xf3, 0xf3, 0xf3});
        auto self = self_; EventRegistrationToken token;
        auto* m = new Message(kMessage, [self](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* a) {
            LPWSTR t = nullptr; if (FAILED(a->TryGetWebMessageAsString(&t)) || !t) return;
            std::string s = narrow(t); CoTaskMemFree(t); if (Window* w = *self) w->received(s);
        });
        web_->add_WebMessageReceived(m, &token); m->Release();
        auto* p = new ProcessFailed(kProcessFailed, [self](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* a) {
            COREWEBVIEW2_PROCESS_FAILED_KIND kind{}; a->get_ProcessFailedKind(&kind); Window* w = *self; if (!w) return;
            if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED || kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED) PostMessageW(w->hwnd_, WM_APP, 0, 0);
        });
        web_->add_ProcessFailed(p, &token); p->Release();
        fit(); c->put_IsVisible(TRUE);
        if (FAILED(web_->NavigateToString(page().c_str()))) fail(nullptr, E_FAIL);
    }
    void closeWeb() {
        ready_ = busy_ = false;
        web_.reset(); if (control_) { control_->Close(); control_.reset(); }
    }
    void restart() { closeWeb(); if (++restarts_ <= 3) startWeb(); else fail(nullptr, E_ABORT); }
    void fail(const wchar_t* why, HRESULT hr) {
        closeWeb(); wchar_t code[32]; swprintf(code, 32, L" (code %08lX)", static_cast<unsigned long>(hr));
        failed_ = why ? why : L"Cilpa's window needs Microsoft Edge WebView2, a free part of Windows that is missing or not working here." + std::wstring(code);
        failed_ += L"\n\nClick here to open Microsoft's download page. Choose the Evergreen Bootstrapper, then open this window again.\n\nSound, presets and automation keep working without the window.";
        InvalidateRect(hwnd_, nullptr, TRUE);
    }
    // The page is always 1040 by 700 of its own units; the window decides how large that is.
    void fit() {
        if (!control_) return;
        RECT r; GetClientRect(hwnd_, &r); if (r.right < 1 || r.bottom < 1) return;
        double k = std::min(double(r.right) / kUiWidth, double(r.bottom) / kUiHeight);
        Com<ICoreWebView2Controller3> c3;
        if (SUCCEEDED(control_->QueryInterface(kController3, reinterpret_cast<void**>(c3.out())))) { c3->put_ShouldDetectMonitorScaleChanges(FALSE); c3->put_RasterizationScale(k); }
        control_->put_Bounds(r);
    }

    // -------------------------------------------------------- talking to the page
    void tick() {
        if (!ready_ || busy_ || !web_) return;
        LARGE_INTEGER now, hz; QueryPerformanceCounter(&now); QueryPerformanceFrequency(&hz);
        if (double(now.QuadPart - last_) / double(hz.QuadPart) < .013) return;
        last_ = now.QuadPart;
        UiState q; host_.uiState(q);
        std::string j = "cilpa.update({\"p\":["; char b[32];
        auto num = [&](double v, bool comma) {
            if (!(v == v) || std::fabs(v) > 1e9) v = 0;
            if (comma) j += ','; j.append(b, std::to_chars(b, b + sizeof b, v, std::chars_format::general, 6).ptr);
        };
        for (int i = 0; i < kNumParams; ++i) num(q.s.params[i], i);
        j += "],\"seg\":["; for (int i = 0; i < 4; ++i) num(q.s.seg[i], i);
        j += "],\"heads\":["; for (int i = 0; i < kVoices; ++i) num(q.s.heads[i], i);
        j += "],\"amps\":["; for (int i = 0; i < kVoices; ++i) num(q.s.amps[i], i);
        j += "],\"notes\":["; for (int i = 0; i < kVoices; ++i) num(q.s.notes[i], i);
        j += "],\"loop\":["; for (int i = 0; i < 3; ++i) num(q.s.loop[i], i);
        j += "],\"level\":"; num(q.s.level, false); j += ",\"bend\":"; num(q.s.bend, false); j += ",\"seconds\":"; num(q.s.seconds, false); j += ",\"preset\":"; num(q.preset, false);
        j += ",\"name\":" + quoted(q.name) + ",\"ev\":[";
        for (int i = 0; i < q.s.numEvents; ++i) { auto& e = q.s.events[i]; j += i ? ",[" : "["; num(e.pos, false); num(e.size, true); num(e.ratio, true); num(e.pan, true); num(e.level, true); j += "]"; }
        j += "]});0";
        busy_ = true; auto self = self_;
        auto* done = new ScriptDone(kScriptDone, [self](HRESULT, LPCWSTR) { if (Window* w = *self) w->busy_ = false; });
        if (FAILED(web_->ExecuteScript(wide(j).c_str(), done))) busy_ = false;
        done->Release();
    }
    // Messages are four lines: kind, index, value, name (see build.sh).
    void received(const std::string& s) {
        std::string f[4]; size_t at = 0;
        for (int i = 0; i < 4; ++i) { size_t e = i < 3 ? s.find('\n', at) : s.size(); if (e == std::string::npos) return; f[i] = s.substr(at, e - at); at = e + 1; }
        const std::string& t = f[0]; int i = -1; float v = 0;
        std::from_chars(f[1].data(), f[1].data() + f[1].size(), i); auto r = std::from_chars(f[2].data(), f[2].data() + f[2].size(), v);
        if (t == "ready") {
            std::string d; { PlainNumbers plain; d = describeJson(); }
            web_->ExecuteScript(wide("cilpa.init(" + d + ");0").c_str(), nullptr); ready_ = true; return;
        }
        if (t == "focus") { SetFocus(parent_); return; } // hand the keyboard back, so the space bar still plays the song
        if (t == "name") { if (!f[3].empty() && f[3].size() <= 120) host_.uiName(f[3]); return; }
        if (t == "update") { ShellExecuteW(nullptr, L"open", wide(CILPA_DOWNLOAD_URL).c_str(), nullptr, nullptr, SW_SHOWNORMAL); return; }
        if (i < 0) return;
        if (t == "note") { if (i < 128 && v >= 0 && v < 128) host_.uiNote(i, int(v)); return; }
        if (t == "preset") { if (i < kNumPresets) host_.uiPreset(i); return; }
        if (i >= kNumParams) return;
        if (t == "begin") host_.uiBegin(i); else if (t == "end") host_.uiEnd(i); else if (t == "set" && r.ec == std::errc() && std::isfinite(v)) host_.uiSet(i, v);
    }

    // -------------------------------------------------------- the window itself
    void paint() {
        PAINTSTRUCT ps; HDC dc = BeginPaint(hwnd_, &ps); RECT r; GetClientRect(hwnd_, &r);
        HBRUSH b = CreateSolidBrush(kBody); FillRect(dc, &r, b); DeleteObject(b);
        if (!failed_.empty()) {
            const int m = r.right / 8; RECT q{m, r.bottom / 3, r.right - m, r.bottom};
            HFONT f = CreateFontW(-std::max<int>(12, r.right / 58), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI"); HGDIOBJ old = SelectObject(dc, f);
            SetBkMode(dc, TRANSPARENT); SetTextColor(dc, kInk); DrawTextW(dc, failed_.c_str(), -1, &q, DT_WORDBREAK | DT_NOPREFIX); SelectObject(dc, old); DeleteObject(f);
        }
        EndPaint(hwnd_, &ps);
    }
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM a, LPARAM b) {
        Window* w = reinterpret_cast<Window*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (w) switch (m) {
            case WM_TIMER: w->tick(); return 0;
            case WM_SIZE: w->fit(); InvalidateRect(h, nullptr, FALSE); return 0;
            case WM_PAINT: w->paint(); return 0;
            case WM_ERASEBKGND: return 1;
            case WM_LBUTTONUP: if (!w->failed_.empty()) ShellExecuteW(nullptr, L"open", kHelpUrl, nullptr, nullptr, SW_SHOWNORMAL); return 0;
            case WM_APP: w->restart(); return 0;
            case WM_NCDESTROY: w->hwnd_ = nullptr; break; // the host destroyed our parent first
        }
        return DefWindowProcW(h, m, a, b);
    }

    UiHost& host_; HWND parent_, hwnd_ = nullptr;
    std::shared_ptr<Window*> self_;
    Com<ICoreWebView2Controller> control_; Com<ICoreWebView2> web_;
    bool ready_ = false, busy_ = false; int restarts_ = 0; LONGLONG last_ = 0;
    std::wstring failed_;
};

} // namespace

WebWindow* WebWindow::create(HWND parent, int width, int height, UiHost& host) {
    auto w = std::make_unique<Window>(parent, host); return w->open(width, height) ? w.release() : nullptr;
}

} // namespace cilpa
