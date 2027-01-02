// Test host, for Windows, Mac and Linux: loads the plug-in the way a music app does.
//   hosttest <Cilpa.vst3> play <dir> <first> <every>   plays presets, writes a wav of each
//   hosttest <Cilpa.vst3> info                         maker, name, version and ID in every field a host can read
//   hosttest <Cilpa.vst3> save|open <file>             saves an edited sound as a song would, or opens one and compares
//   hosttest <Cilpa.vst3> check                        parameters, program list, automation, saved state
//   hosttest <Cilpa.vst3> window <seconds> [dir]       opens the plug-in window, plays a chord and reports what the window sends
#include "../src/CilpaEngine.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/hosting/plugprovider.h"
#include "public.sdk/source/vst/utility/stringconvert.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "pluginterfaces/vst/ivstunits.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/vst/vstspeaker.h"
#include <atomic>
#include <chrono>
#include <map>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#elif defined __APPLE__
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#include <unistd.h>
#else
#include <X11/Xlib.h>
#include <poll.h>
#include <unistd.h>
#undef None
#endif
using namespace Steinberg; using namespace Steinberg::Vst;

static int failures = 0;
static void expect(bool ok, const char* what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++failures; }
static std::atomic<int> begins, ends, edits, restarts;

struct Handler : IComponentHandler {
    std::map<ParamID, ParamValue> last;
    tresult PLUGIN_API beginEdit(ParamID) override { ++begins; return kResultOk; }
    tresult PLUGIN_API performEdit(ParamID id, ParamValue v) override { ++edits; last[id] = v; return kResultOk; }
    tresult PLUGIN_API endEdit(ParamID) override { ++ends; return kResultOk; }
    tresult PLUGIN_API restartComponent(int32) override { ++restarts; return kResultOk; }
    tresult PLUGIN_API queryInterface(const TUID, void** o) override { *o = nullptr; return kNoInterface; }
    uint32 PLUGIN_API addRef() override { return 1; } uint32 PLUGIN_API release() override { return 1; }
};

struct Rig {
    VST3::Hosting::Module::Ptr module; IPtr<PlugProvider> provider; IPtr<IComponent> comp; IPtr<IEditController> ctl; FUnknownPtr<IAudioProcessor> proc{nullptr};
    Handler handler; ProcessSetup setup{kRealtime, kSample32, 1024, 48000}; ProcessContext ctx{};
    ParameterChanges in; EventList events; float l[1024], r[1024];
    bool load(const char* path) {
        std::string err; module = VST3::Hosting::Module::create(path, err); if (!module) { printf("FAIL load: %s\n", err.c_str()); return false; }
        for (auto& c : module->getFactory().classInfos()) if (c.category() == kVstAudioEffectClass) {
            printf("%s | %s | %s | %s\n", c.name().c_str(), c.subCategoriesString().c_str(), c.version().c_str(), c.ID().toString().c_str());
            provider = owned(new PlugProvider(module->getFactory(), c, true)); if (!provider->initialize()) return false;
            comp = provider->getComponentPtr(); ctl = provider->getControllerPtr(); proc = FUnknownPtr<IAudioProcessor>(comp); break;
        }
        if (!comp || !ctl || !proc) return false;
        ctl->setComponentHandler(&handler);
        SpeakerArrangement st = SpeakerArr::kStereo; proc->setBusArrangements(nullptr, 0, &st, 1); comp->activateBus(kAudio, kOutput, 0, true); comp->activateBus(kEvent, kInput, 0, true);
        ctx.state = ProcessContext::kTempoValid; ctx.tempo = 92; return proc->setupProcessing(setup) == kResultOk;
    }
    void active(bool on) { if (on) { comp->setActive(true); proc->setProcessing(true); } else { proc->setProcessing(false); comp->setActive(false); } }
    void param(ParamID id, double v, int32 at = 0) { int32 i, k; in.addParameterData(id, i)->addPoint(at, v, k); }
    void note(int pitch, float vel, int32 at = 0) { Event e{}; e.sampleOffset = at; if (vel > 0) { e.type = Event::kNoteOnEvent; e.noteOn.pitch = int16(pitch); e.noteOn.velocity = vel; e.noteOn.noteId = -1; } else { e.type = Event::kNoteOffEvent; e.noteOff.pitch = int16(pitch); e.noteOff.noteId = -1; } events.addEvent(e); }
    void block(int n) {
        float* ch[2] = {l, r}; AudioBusBuffers out; out.numChannels = 2; out.channelBuffers32 = ch;
        ProcessData d; d.processMode = kRealtime; d.symbolicSampleSize = kSample32; d.numSamples = n; d.numOutputs = 1; d.outputs = &out; d.inputParameterChanges = &in; d.inputEvents = &events; d.processContext = &ctx;
        proc->process(d); in.clearQueue(); events.clear();
    }
    double get(ParamID id) { return ctl->normalizedParamToPlain(id, ctl->getParamNormalized(id)); }
    std::string text(ParamID id, double n) { String128 s; ctl->getParamStringByValue(id, n, s); return StringConvert::convert(s); }
    std::string state() { MemoryStream m; comp->getState(&m); return std::string(m.getData(), size_t(m.getSize())); }
};

static void wav(const std::string& path, const std::vector<float>& L, const std::vector<float>& R) { // raw 32-bit float, left then right
    FILE* f = fopen(path.c_str(), "wb"); fwrite(L.data(), 4, L.size(), f); fwrite(R.data(), 4, R.size(), f); fclose(f);
}

static int play(Rig& g, const std::string& dir, int first, int every) {
    struct Ev { float t; int note; bool on; }; const int sr = 48000; // the same music as tools/render.cpp
    std::vector<Ev> chord, bass; const int ch[4][4] = {{57, 64, 67, 72}, {53, 60, 64, 69}, {60, 64, 67, 71}, {55, 59, 62, 69}};
    for (int c = 0; c < 4; ++c) for (int k = 0; k < 4; ++k) { chord.push_back({c * 3.f + k * .25f, ch[c][k], true}); chord.push_back({c * 3.f + 2.7f, ch[c][k], false}); }
    for (int c = 0; c < 4; ++c) { bass.push_back({c * 3.f, ch[c][0] - 24, true}); bass.push_back({c * 3.f + 1.4f, ch[c][0] - 24, false}); bass.push_back({c * 3.f + 1.5f, ch[c][1] - 24, true}); bass.push_back({c * 3.f + 2.8f, ch[c][1] - 24, false}); }
    for (int i = first; i < cilpa::kNumPresets; i += every) {
        int place = 0; while (cilpa::presetInMenu(place) != i) ++place;
        g.ctl->setParamNormalized(1000, double(place) / (cilpa::kNumPresets - 1)); g.active(true);
        std::vector<float> L(size_t(sr) * 17), R(L.size());
        for (size_t p = 0; p < L.size(); p += 256) {
            for (auto& q : cilpa::kPresets[i].group == cilpa::G_BASS ? bass : chord) if (q.t * sr >= p && q.t * sr < p + 256) g.note(q.note, q.on ? 92 / 127.f : 0);
            int n = int(std::min<size_t>(256, L.size() - p)); g.block(n); memcpy(&L[p], g.l, size_t(n) * 4); memcpy(&R[p], g.r, size_t(n) * 4);
        }
        g.active(false); char name[32]; snprintf(name, sizeof name, "/%02d.f32", i + 1); wav(dir + name, L, R);
    }
    return 0;
}

// Every place a host can read the names from, straight from the plug-in's factory.
static int info(const char* path) {
    std::string err; auto module = VST3::Hosting::Module::create(path, err); if (!module) { printf("FAIL load: %s\n", err.c_str()); return 1; }
    auto f = module->getFactory().get(); PFactoryInfo fi; f->getFactoryInfo(&fi);
    printf("factory   maker [%.64s] url [%.256s] email [%.128s]\n", fi.vendor, fi.url, fi.email);
    FUnknownPtr<IPluginFactory2> f2(f); FUnknownPtr<IPluginFactory3> f3(f);
    for (int32 i = 0; i < f->countClasses(); ++i) {
        PClassInfo a; if (f->getClassInfo(i, &a) == kResultOk) printf("class     name [%.64s] id %s\n", a.name, VST3::UID(a.cid).toString().c_str());
        PClassInfo2 b; if (f2 && f2->getClassInfo2(i, &b) == kResultOk) printf("class 2   name [%.64s] maker [%.64s] version [%.64s]\n", b.name, b.vendor, b.version);
        PClassInfoW w; if (f3 && f3->getClassInfoUnicode(i, &w) == kResultOk) printf("unicode   name [%s] maker [%s] version [%s]\n", StringConvert::convert(w.name, 64).c_str(), StringConvert::convert(w.vendor, 64).c_str(), StringConvert::convert(w.version, 64).c_str());
    }
    return 0;
}

// A song, as far as the plug-in is concerned: "save" writes an edited preset's state, "open" reads one and compares.
static int song(Rig& g, bool save, const char* path) {
    auto body = [](std::string s) { size_t a = s.find("\nversion "), b = s.find('\n', a + 1); return a == s.npos ? s : s.erase(a, b - a); };
    if (save) {
        g.active(true); g.param(1000, 7. / (cilpa::kNumPresets - 1)); g.block(512);
        for (int i = 0; i < cilpa::kNumParams; ++i) if (i % 3 == 1) g.param(ParamID(i), .37);
        g.block(512); std::string s = g.state(); FILE* f = fopen(path, "wb"); fwrite(s.data(), 1, s.size(), f); fclose(f); printf("saved %d bytes\n", int(s.size())); return 0;
    }
    std::string s; FILE* f = fopen(path, "rb"); if (!f) { expect(false, "song file"); return failures; } char b[4096]; while (size_t n = fread(b, 1, sizeof b, f)) s.append(b, n); fclose(f);
    expect(body(g.state()) != body(s), "starts out different from the song"); MemoryStream m(s.data(), TSize(s.size()));
    expect(g.comp->setState(&m) == kResultOk, "song opens"); expect(body(g.state()) == body(s), "every setting and the preset are as saved"); return failures;
}

static int check(Rig& g) {
    using namespace cilpa;
    int sound = 0; for (int32 i = 0; i < g.ctl->getParameterCount(); ++i) { ParameterInfo p; g.ctl->getParameterInfo(i, p); if (p.id < kNumParams) ++sound; }
    expect(sound == kNumParams, "38 sound parameters");
    FUnknownPtr<IUnitInfo> units(g.ctl); ProgramListInfo pl{}; units->getProgramListInfo(0, pl); expect(pl.programCount == kNumPresets, "51 programs");
    bool names = true; for (int i = 0; i < pl.programCount; ++i) { String128 s; units->getProgramName(pl.id, i, s); names = names && StringConvert::convert(s) == kPresets[presetInMenu(i)].title; } expect(names, "program names, in group order");
    printf("     texts: %s, %s, %s, %s, %s\n", g.text(P_FILTER, g.ctl->plainParamToNormalized(P_FILTER, 7000)).c_str(), g.text(P_DENSITY, g.ctl->plainParamToNormalized(P_DENSITY, 12.5)).c_str(), g.text(P_SOURCE, 2 / 12.).c_str(), g.text(P_LEVEL, .5).c_str(), g.text(1000, 1).c_str());
    bool trip = true; for (int i = 0; i < kNumParams; ++i) for (double n : {0., .25, .5, 1.}) { String128 s; g.ctl->getParamStringByValue(i, n, s); ParamValue m = -1; if (g.ctl->getParamValueByString(i, s, m) != kResultOk || std::fabs(m - g.ctl->plainParamToNormalized(i, g.ctl->normalizedParamToPlain(i, n))) > .06) { trip = false; printf("     %s at %g -> %s -> %g\n", kParams[i].key, n, StringConvert::convert(s).c_str(), m); } } expect(trip, "values survive being typed back in");

    // a host loads a program from the audio side, edits a knob, repeats the program number, saves and restores
    g.active(true);
    const double prog = 5. / (kNumPresets - 1); g.param(1000, prog); g.block(512); float v[kNumParams]; loadPreset(presetInMenu(5), v);
    std::string a = g.state(); expect(a.find(std::string("name ") + kPresets[presetInMenu(5)].title) != a.npos, "program change by automation");
    g.param(P_DENSITY, g.ctl->plainParamToNormalized(P_DENSITY, 77), 100); g.block(512); g.param(1000, prog); g.block(512); g.block(0);
    std::string s = g.state(); expect(s.find("\ndensity 77\n") != s.npos || s.find("\ndensity 76.99") != s.npos || s.find("\ndensity 77.0") != s.npos, "an edit survives the same program number again");
    MemoryStream m(s.data(), TSize(s.size())); g.param(1000, 0); g.block(512); expect(g.state() != s, "another program changes the state");
    int64 pos; m.seek(0, IBStream::kIBSeekSet, &pos); g.comp->setState(&m); expect(g.state() == s, "state restored exactly"); expect(std::fabs(g.get(P_DENSITY) - 77) < .01, "host sees restored values");
    char junk[] = "not a cilpa state"; MemoryStream bad(junk, sizeof junk); g.comp->setState(&bad); expect(g.state() == s, "a foreign state changes nothing");

    // timing inside a block, pedal, bend, silence after All Sounds Off
    g.param(1000, 0); g.block(512); g.param(P_HISS, 0); for (int i = 0; i < 800; ++i) g.block(1024); // let it go quiet
    auto energy = [&](int a0, int b0) { double e = 0; for (int i = a0; i < b0; ++i) e += g.l[i] * g.l[i]; return e; };
    g.param(P_ATTACK, 0); g.param(P_DENSITY, 1); g.block(1024); double before = 0, after = 0; g.note(60, .9f, 700); g.block(1024); before = energy(0, 700); after = energy(700, 1024); expect(after > before * 10 + 1e-9, "a note starts inside the block, not at its beginning");
    FUnknownPtr<IMidiMapping> map(g.ctl); Steinberg::Vst::ParamID bend = 0, pedal = 0; expect(map && map->getMidiControllerAssignment(0, 0, kPitchBend, bend) == kResultTrue && map->getMidiControllerAssignment(0, 3, kCtrlSustainOnOff, pedal) == kResultTrue, "pitch bend and pedal are mapped");
    g.param(pedal, 1); g.block(512); g.note(60, 0); for (int i = 0; i < 100; ++i) g.block(1024); double held = energy(0, 1024); g.param(pedal, 0); for (int i = 0; i < 800; ++i) g.block(1024); expect(held > 1e-3 && energy(0, 1024) < held * .01, "the pedal holds a note and lets it go");
    g.active(false); g.active(true); g.block(512); expect(true, "off and on again"); g.active(false);
    printf(failures ? "%d FAILED\n" : "all checks passed\n", failures); return failures;
}

#ifdef _WIN32
struct Frame : IPlugFrame {
    HWND top = nullptr; int asked = 0;
    tresult PLUGIN_API resizeView(IPlugView* v, ViewRect* r) override { ++asked; RECT q{0, 0, r->getWidth(), r->getHeight()}; AdjustWindowRect(&q, WS_OVERLAPPEDWINDOW, FALSE); SetWindowPos(top, nullptr, 0, 0, q.right - q.left, q.bottom - q.top, SWP_NOMOVE | SWP_NOZORDER); return v->onSize(r); }
    tresult PLUGIN_API queryInterface(const TUID, void** o) override { *o = nullptr; return kNoInterface; }
    uint32 PLUGIN_API addRef() override { return 1; } uint32 PLUGIN_API release() override { return 1; }
};
static void pump(double seconds) { ULONGLONG end = GetTickCount64() + ULONGLONG(seconds * 1000); MSG m; while (GetTickCount64() < end) { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(2); } }

static int window(Rig& g, double seconds) {
    OleInitialize(nullptr); WNDCLASSW c{}; c.lpfnWndProc = DefWindowProcW; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"CilpaTestHost"; c.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&c);
    g.active(true); std::atomic<bool> run{true};
    std::thread audio([&] { int n = 0; while (run) { if (n % 200 == 20) for (int k : {48, 55, 64, 71}) g.note(k, .7f); if (n % 200 == 150) for (int k : {48, 55, 64, 71}) g.note(k, 0); g.block(960); ++n; Sleep(20); } });
    for (int round = 0; round < 3; ++round) { // open, close and open again; the second time closed before the page can finish loading
        Frame f; IPtr<IPlugView> v = owned(g.ctl->createView(ViewType::kEditor)); ViewRect r; v->getSize(&r); RECT q{0, 0, r.getWidth(), r.getHeight()}; AdjustWindowRect(&q, WS_OVERLAPPEDWINDOW, FALSE);
        f.top = CreateWindowW(c.lpszClassName, L"Cilpa test host", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_VISIBLE, 0, 0, q.right - q.left, q.bottom - q.top, nullptr, nullptr, c.hInstance, nullptr); v->setFrame(&f);
        expect(v->isPlatformTypeSupported(kPlatformTypeHWND) == kResultTrue && v->attached(f.top, kPlatformTypeHWND) == kResultTrue, "window attached");
        if (round == 1) pump(.05); else pump(round ? 3 : seconds);
        if (round == 0) { ViewRect w(0, 0, 1300, 700); v->checkSizeConstraint(&w); expect(w.getWidth() == 1300 && w.getHeight() == 875, "resizing keeps the proportions"); f.resizeView(v, &w); pump(2); }
        v->removed(); v->setFrame(nullptr); v = nullptr; DestroyWindow(f.top); pump(.1);
    }
    run = false; audio.join(); g.active(false);
    printf("edits from the window: begin %d, set %d, end %d, restarts %d\n", begins.load(), edits.load(), ends.load(), restarts.load()); expect(begins == ends, "every begin has an end"); printf("%s", g.state().substr(0, 90).c_str()); return failures;
}
#elif defined __APPLE__
struct Frame : IPlugFrame {
    NSWindow* top = nil; int asked = 0;
    tresult PLUGIN_API resizeView(IPlugView* v, ViewRect* r) override { ++asked; [top setContentSize:NSMakeSize(r->getWidth(), r->getHeight())]; return v->onSize(r); }
    tresult PLUGIN_API queryInterface(const TUID, void** o) override { *o = nullptr; return kNoInterface; }
    uint32 PLUGIN_API addRef() override { return 1; } uint32 PLUGIN_API release() override { return 1; }
};
static void pump(double seconds) { NSDate* end = [NSDate dateWithTimeIntervalSinceNow:seconds]; while (end.timeIntervalSinceNow > 0) @autoreleasepool { [[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.01]]; } }
static WKWebView* findWeb(NSView* v) { if ([v isKindOfClass:[WKWebView class]]) return (WKWebView*)v; for (NSView* s in v.subviews) if (WKWebView* w = findWeb(s)) return w; return nil; }
static std::string ask(WKWebView* web, NSString* js) { // runs something in the page and waits for its answer
    __block std::string out; __block bool done = false;
    [web evaluateJavaScript:js completionHandler:^(id r, NSError* e) { out = [[(r ?: e) description] UTF8String] ?: ""; done = true; }];
    for (int i = 0; i < 300 && !done; ++i) pump(.01); return out;
}
static void picture(WKWebView* web, NSString* path) {
    __block bool done = false, ok = false;
    [web takeSnapshotWithConfiguration:nil completionHandler:^(NSImage* im, NSError*) {
        if (im) ok = [[[NSBitmapImageRep imageRepWithData:im.TIFFRepresentation] representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:path atomically:YES]; done = true; }];
    for (int i = 0; i < 500 && !done; ++i) pump(.01); expect(ok, "picture of the window");
}

static int window(Rig& g, double seconds, const char* dir) { // also writes vst3-window.png and vst3-large.png into dir
    [NSApplication sharedApplication]; [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
    g.active(true); std::atomic<bool> run{true};
    std::thread audio([&] { int n = 0; while (run) { if (n % 200 == 20) for (int k : {48, 55, 64, 71}) g.note(k, .7f); if (n % 200 == 150) for (int k : {48, 55, 64, 71}) g.note(k, 0); g.block(960); ++n; usleep(20000); } });
    for (int round = 0; round < 3; ++round) @autoreleasepool { // open, close and open again; the second time closed before the page can finish loading
        Frame f; IPtr<IPlugView> v = owned(g.ctl->createView(ViewType::kEditor)); ViewRect r; v->getSize(&r);
        f.top = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, r.getWidth(), r.getHeight()) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO]; f.top.releasedWhenClosed = NO; f.top.level = NSFloatingWindowLevel; [f.top orderFrontRegardless]; v->setFrame(&f);
        NSView* parent = f.top.contentView; void* p = (__bridge void*)parent;
        expect(v->isPlatformTypeSupported(kPlatformTypeNSView) == kResultTrue && v->attached(p, kPlatformTypeNSView) == kResultTrue, "window attached");
        if (round == 1) pump(.05); else pump(round ? 3 : seconds);
        __weak WKWebView* web = findWeb(parent); expect(web != nil, "the page is in the window");
        if (round == 0) {
            printf("     page: %s\n", ask(web, @"JSON.stringify([P.length, presets.length, $('cardTitle').textContent, live.notes.length, document.fonts.check('20px \"Cilpa Mincho\"'), innerWidth, innerHeight])").c_str());
            picture(web, [@(dir) stringByAppendingPathComponent:@"vst3-window.png"]);
            ask(web, @"window.f0 = frames; window.t0f = performance.now(); 0"); pump(3); printf("     frames per second: %s\n", ask(web, @"((frames - f0) * 1000 / (performance.now() - t0f)).toFixed(1)").c_str());
            ask(web, @"send({t:'begin', i:ix.density}); setParam(ix.density, 33); send({t:'end', i:ix.density}); 0"); pump(.3);
            expect(std::fabs(g.get(cilpa::P_DENSITY) - 33) < .01 && g.handler.last.count(cilpa::P_DENSITY), "a knob in the page reaches the host");
            ask(web, @"send({t:'preset', i:5}); 0"); pump(.3); expect(g.state().find(std::string("name ") + cilpa::kPresets[5].title) != std::string::npos, "a preset picked in the page loads");
            ask(web, @"randomize(); 0"); pump(.5); expect(g.state().find("\npreset -1\n") != std::string::npos, "Randomize names a new sound");
            ViewRect w(0, 0, 1300, 700); v->checkSizeConstraint(&w); expect(w.getWidth() == 1300 && w.getHeight() == 875, "resizing keeps the proportions"); f.resizeView(v, &w); pump(1);
            printf("     page after resizing: %s\n", ask(web, @"JSON.stringify([innerWidth, innerHeight])").c_str()); picture(web, [@(dir) stringByAppendingPathComponent:@"vst3-large.png"]);
            expect(![web acceptsFirstResponder], "the page leaves the keyboard to the music app");
        }
        v->removed(); expect(parent.subviews.count == 0, "nothing left in the host's window"); v->setFrame(nullptr); v = nullptr; [f.top close]; f.top = nil; pump(.1);
    }
    run = false; audio.join(); g.active(false);
    printf("edits from the window: begin %d, set %d, end %d, restarts %d\n", begins.load(), edits.load(), ends.load(), restarts.load()); expect(begins == ends, "every begin has an end"); printf("%s\n", g.state().substr(0, 90).c_str()); return failures;
}
#else
struct Frame : IPlugFrame, Linux::IRunLoop {
    ::Window top = 0; int asked = 0; std::map<Linux::IEventHandler*, int> files; std::map<Linux::ITimerHandler*, int> timers;
    tresult PLUGIN_API resizeView(IPlugView* v, ViewRect* r) override { ++asked; XResizeWindow(display(), top, unsigned(r->getWidth()), unsigned(r->getHeight())); XFlush(display()); return v->onSize(r); }
    tresult PLUGIN_API registerEventHandler(Linux::IEventHandler* h, Linux::FileDescriptor fd) override { files[h] = fd; return kResultTrue; }
    tresult PLUGIN_API unregisterEventHandler(Linux::IEventHandler* h) override { return files.erase(h) ? kResultTrue : kResultFalse; }
    tresult PLUGIN_API registerTimer(Linux::ITimerHandler* h, Linux::TimerInterval ms) override { timers[h] = int(ms); return kResultTrue; }
    tresult PLUGIN_API unregisterTimer(Linux::ITimerHandler* h) override { return timers.erase(h) ? kResultTrue : kResultFalse; }
    tresult PLUGIN_API queryInterface(const TUID iid, void** o) override { if (FUnknownPrivate::iidEqual(iid, Linux::IRunLoop::iid)) { *o = static_cast<Linux::IRunLoop*>(this); return kResultOk; } *o = nullptr; return kNoInterface; }
    uint32 PLUGIN_API addRef() override { return 1; } uint32 PLUGIN_API release() override { return 1; }
    static Display* display() { static Display* d = XOpenDisplay(nullptr); return d; }
    void pump(double seconds) {
        auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds); auto tick = std::chrono::steady_clock::now();
        while (std::chrono::steady_clock::now() < end) {
            for (auto f : std::map<Linux::IEventHandler*, int>(files)) { pollfd p{f.second, POLLIN, 0}; if (poll(&p, 1, 0) > 0) f.first->onFDIsSet(f.second); }
            if (std::chrono::steady_clock::now() - tick > std::chrono::milliseconds(16)) { tick = std::chrono::steady_clock::now(); for (auto t : std::map<Linux::ITimerHandler*, int>(timers)) t.first->onTimer(); }
            while (XPending(display())) { XEvent e; XNextEvent(display(), &e); }
            usleep(1000);
        }
    }
};

static int window(Rig& g, double seconds) {
    XInitThreads(); Display* d = Frame::display(); if (!d) { printf("FAIL no X display\n"); return 1; }
    g.active(true); std::atomic<bool> run{true};
    std::thread audio([&] { int n = 0; while (run) { if (n % 200 == 20) for (int k : {48, 55, 64, 71}) g.note(k, .7f); if (n % 200 == 150) for (int k : {48, 55, 64, 71}) g.note(k, 0); g.block(960); ++n; usleep(20000); } });
    for (int round = 0; round < 3; ++round) { // open, close and open again; the second time closed before the page can finish loading
        Frame f; IPtr<IPlugView> v = owned(g.ctl->createView(ViewType::kEditor)); ViewRect r; v->getSize(&r);
        f.top = XCreateSimpleWindow(d, DefaultRootWindow(d), 0, 0, unsigned(r.getWidth()), unsigned(r.getHeight()), 0, 0, 0); XStoreName(d, f.top, "Cilpa test host"); XMapWindow(d, f.top); XSync(d, 0); v->setFrame(&f);
        expect(v->isPlatformTypeSupported(kPlatformTypeX11EmbedWindowID) == kResultTrue && v->attached(reinterpret_cast<void*>(f.top), kPlatformTypeX11EmbedWindowID) == kResultTrue, "window attached");
        expect(f.files.size() == 1 && f.timers.size() == 1, "one line and one timer in the host's loop");
        if (round == 1) f.pump(.05); else f.pump(round ? 3 : seconds);
        if (round == 0) { ViewRect w(0, 0, 1300, 700); v->checkSizeConstraint(&w); expect(w.getWidth() == 1300 && w.getHeight() == 875, "resizing keeps the proportions"); f.resizeView(v, &w); f.pump(2); }
        auto t0 = std::chrono::steady_clock::now(); v->removed(); double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); printf("     closed in %.0f ms\n", took * 1000); expect(took < .3, "closes quickly");
        expect(f.files.empty() && f.timers.empty(), "nothing left in the host's loop"); v->setFrame(nullptr); v = nullptr; XDestroyWindow(d, f.top); XSync(d, 0); f.pump(.1);
    }
    run = false; audio.join(); g.active(false);
    printf("edits from the window: begin %d, set %d, end %d, restarts %d\n", begins.load(), edits.load(), ends.load(), restarts.load()); expect(begins == ends, "every begin has an end"); printf("%s", g.state().substr(0, 90).c_str()); return failures;
}
#endif

int main(int argc, char** argv) {
    if (argc > 2 && !strcmp(argv[2], "info")) return info(argv[1]);
    setvbuf(stdout, nullptr, _IONBF, 0); if (argc < 3) return 2;
    HostApplication app; PluginContextFactory::instance().setPluginContext(&app); int result = 1;
    { Rig g; if (!g.load(argv[1])) { printf("FAIL could not start the plug-in\n"); return 1; }
      std::string mode = argv[2]; if (mode == "play") result = play(g, argv[3], atoi(argv[4]), atoi(argv[5])); else if (mode == "check") result = check(g); else if (mode == "save" || mode == "open") result = song(g, mode == "save", argv[3]);
#ifdef __APPLE__
      else result = window(g, argc > 3 ? atof(argv[3]) : 5, argc > 4 ? argv[4] : ".");
#else
      else result = window(g, argc > 3 ? atof(argv[3]) : 5);
#endif
    }
    printf("closed cleanly\n"); return result;
}
