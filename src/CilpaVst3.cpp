// Cilpa: a VST3 instrument for Windows, Mac and Linux, around the same engine, presets and page as the Audio Unit.
#include "public.sdk/source/vst/vstsinglecomponenteffect.h" // must come before other SDK headers
#include "public.sdk/source/common/pluginview.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "Numbers.h"
#include "WebWindow.h"
#include "Version.h"
#include <algorithm>
#include <mutex>
#include <vector>
#ifndef __aarch64__
#include <xmmintrin.h>
#endif

using namespace Steinberg;
using namespace Steinberg::Vst;
using cilpa::kNumParams; using cilpa::kNumPresets; using cilpa::kParams; using cilpa::kPresets;

namespace {

#ifdef _WIN32
const FIDString kWindowType = kPlatformTypeHWND;
#elif defined __APPLE__
const FIDString kWindowType = kPlatformTypeNSView;
#else
const FIDString kWindowType = kPlatformTypeX11EmbedWindowID;
#endif

// Treats vanishingly small numbers as zero for as long as it lives: they are inaudible and slow.
struct NoTinyNumbers {
#ifdef __aarch64__
    NoTinyNumbers() { __asm__ volatile("mrs %0, fpcr" : "=r"(old_)); set(old_ | 1ull << 24); }
    ~NoTinyNumbers() { set(old_); }
private:
    static void set(unsigned long long v) { __asm__ volatile("msr fpcr, %0" : : "r"(v)); }
    unsigned long long old_;
#else
    NoTinyNumbers() : old_(_mm_getcsr()) { _mm_setcsr(old_ | 0x8040); }
    ~NoTinyNumbers() { _mm_setcsr(old_); }
private:
    unsigned old_;
#endif
};

// Never change these: songs refer to them. Sound parameters use their place in the ParamID list.
const FUID kCilpaUID(0x43696C70, 0x61447669, 0x73416C70, 0x68615633);
enum : ParamID { kProgramParam = 1000, kFirstMidiParam = 2000 };
const struct { CtrlNumber cc; const char* name; double def; } kMidi[] = {
    {kCtrlModWheel, "Mod Wheel", 0}, {kPitchBend, "Pitch Bend", .5}, {kCtrlSustainOnOff, "Sustain Pedal", 0},
    {kCtrlAllSoundsOff, "All Sounds Off", 0}, {kCtrlResetAllCtrlers, "Reset Controllers", 0}, {kCtrlAllNotesOff, "All Notes Off", 0}};
const int kNumMidi = sizeof kMidi / sizeof *kMidi;

const char* const kUnitNames[] = {"", "Tone", "Grain", "Bend", "Tape", "Space and Output"};
int unitOf(int id) { using namespace cilpa; return id == P_SOURCE || id == P_SEAM ? 2 : id <= P_TREMOLO ? 1 : id <= P_SPREAD ? 2 : id <= P_BENDRANGE ? 3 : id <= P_ECHOMIX ? 4 : 5; }

double toNorm(int id, double v) {
    auto& d = kParams[id]; double n = d.log ? std::log(v / d.min) / std::log(double(d.max) / d.min) : (v - d.min) / (double(d.max) - d.min);
    return std::min(1., std::max(0., n));
}
double fromNorm(int id, double n) {
    auto& d = kParams[id]; n = std::min(1., std::max(0., n));
    double v = d.log ? d.min * std::pow(double(d.max) / d.min, n) : d.min + n * (double(d.max) - d.min);
    return cilpa::clampParam(id, float(v));
}
void toHost(const char* utf8, String128 out) { // UTF-8 to UTF-16; all our names are in the first plane
    int n = 0; auto next = [&] { return (*utf8 & 0xC0) == 0x80 ? uint32(*utf8++ & 0x3F) : 0u; };
    while (*utf8 && n < 127) {
        const uint32 c = uint8(*utf8++);
        if (c < 0x80) out[n++] = TChar(c); else if (c < 0xE0) out[n++] = TChar((c & 0x1F) << 6 | next()); else { const uint32 b = next(); out[n++] = TChar((c & 0x0F) << 12 | b << 6 | next()); }
    }
    out[n] = 0;
}
bool sameText(const char* a, const char* b) { auto low = [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; }; while (*a && low(*a) == low(*b)) { ++a; ++b; } return !*a && !*b; }

int programOf(int preset) { for (int i = 0; i < kNumPresets; ++i) if (cilpa::presetInMenu(i) == preset) return i; return 0; }
double programNorm(int preset) { return double(programOf(preset)) / (kNumPresets - 1); }
int presetOfNorm(double n) { return cilpa::presetInMenu(std::min(kNumPresets - 1, std::max(0, int(n * (kNumPresets - 1) + .5)))); }

class SoundParam final : public Parameter {
public:
    explicit SoundParam(int id) : id_(id) {
        auto& d = kParams[id]; toHost(d.name, info.title); toHost(d.name, info.shortTitle);
        info.id = ParamID(id); info.unitId = unitOf(id); info.stepCount = d.unit == cilpa::U_INDEX ? int32(d.max - d.min) : 0;
        info.defaultNormalizedValue = valueNormalized = toNorm(id, d.def); info.flags = ParameterInfo::kCanAutomate | (d.choices ? ParameterInfo::kIsList : 0);
    }
    ParamValue toPlain(ParamValue n) const override { return fromNorm(id_, n); }
    ParamValue toNormalized(ParamValue v) const override { return toNorm(id_, v); }
    void toString(ParamValue n, String128 out) const override {
        char b[64]; { cilpa::PlainNumbers plain; cilpa::formatParam(id_, float(fromNorm(id_, n)), b, sizeof b); } toHost(b, out);
    }
    bool fromString(const TChar* text, ParamValue& n) const override {
        char b[256]; size_t n8 = 0; for (; text[n8]; ++n8) { if (n8 + 1 == sizeof b) return false; b[n8] = text[n8] < 0x80 ? char(text[n8]) : '?'; } b[n8] = 0; // values are plain ASCII
        auto& d = kParams[id_];
        if (d.choices) { for (int i = 0; d.choices[i]; ++i) if (sameText(b, d.choices[i])) { n = toNorm(id_, i); return true; } }
        for (char* c = b; *c; ++c) if (*c == ',') *c = '.';
        const char* s = b; while (*s == ' ' || *s == '+') ++s;
        double v; const char* unit = cilpa::readNumber(s, s + strlen(s), v); if (!unit) return false;
        while (*unit == ' ') ++unit;
        if (d.unit == cilpa::U_HZ && (*unit == 'k' || *unit == 'K')) v *= 1000;
        if (d.unit == cilpa::U_MS && (*unit == 's' || *unit == 'S')) v *= 1000;
        n = toNorm(id_, std::min<double>(d.max, std::max<double>(d.min, v))); return true;
    }
private:
    int id_;
};

class CilpaVst3;

class CilpaView final : public CPluginView, public IPlugViewContentScaleSupport {
public:
    explicit CilpaView(CilpaVst3* owner); ~CilpaView() override;
    tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override { return FIDStringsEqual(type, kWindowType) ? kResultTrue : kResultFalse; }
    tresult PLUGIN_API attached(void* parent, FIDString type) override;
    tresult PLUGIN_API removed() override { window_.reset(); return CPluginView::removed(); }
    tresult PLUGIN_API onSize(ViewRect* r) override {
        if (!r) return kInvalidArgument;
        rect = *r; if (window_) window_->resize(r->getWidth(), r->getHeight()); return kResultTrue;
    }
    tresult PLUGIN_API canResize() override { return kResultTrue; }
    tresult PLUGIN_API checkSizeConstraint(ViewRect* r) override { // keeps the proportions, following the side that moved more
        if (!r) return kInvalidArgument;
        double kw = double(r->getWidth()) / cilpa::kUiWidth, kh = double(r->getHeight()) / cilpa::kUiHeight, now = double(rect.getWidth()) / cilpa::kUiWidth;
        double k = std::min(4., std::max(.5, std::fabs(kw - now) >= std::fabs(kh - now) ? kw : kh)); size(*r, k); return kResultTrue;
    }
    tresult PLUGIN_API setContentScaleFactor(ScaleFactor f) override {
#ifdef __APPLE__
        return kResultFalse; // macOS does this itself: sizes here are in points, not pixels
#endif
        if (!(f >= .5f && f <= 8.f)) return kInvalidArgument;
        told_ = true; if (std::fabs(f - scale_) > .001) rescale(f); return kResultTrue;
    }
    DELEGATE_REFCOUNT(CPluginView)
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        QUERY_INTERFACE(iid, obj, IPlugViewContentScaleSupport::iid, IPlugViewContentScaleSupport)
        return CPluginView::queryInterface(iid, obj);
    }
private:
    static void size(ViewRect& r, double k) { r.right = r.left + int32(cilpa::kUiWidth * k + .5); r.bottom = r.top + int32(cilpa::kUiHeight * k + .5); }
    void rescale(double f) {
        double k = double(rect.getWidth()) / cilpa::kUiWidth * f / scale_; scale_ = f; ViewRect r = rect; size(r, k);
        if (plugFrame && isAttached()) plugFrame->resizeView(this, &r); else rect = r;
    }
    CilpaVst3* owner_; std::unique_ptr<cilpa::WebWindow> window_; double scale_ = 1; bool told_ = false;
};

class CilpaVst3 final : public SingleComponentEffect, public IMidiMapping, public cilpa::UiHost {
public:
    static FUnknown* create(void*) { return static_cast<IAudioProcessor*>(new CilpaVst3); }

    tresult PLUGIN_API initialize(FUnknown* context) override {
        tresult r = SingleComponentEffect::initialize(context); if (r != kResultOk) return r;
        processContextRequirements.needTempo();
        addAudioOutput(u"Stereo Out", SpeakerArr::kStereo); addEventInput(u"MIDI In", 16);
        UnitInfo root{}; root.id = kRootUnitId; root.parentUnitId = kNoParentUnitId; toHost("Cilpa", root.name); root.programListId = ProgramListID(kProgramParam); addUnit(new Unit(root));
        for (int i = 1; i <= 5; ++i) { UnitInfo u{}; u.id = i; u.parentUnitId = kRootUnitId; toHost(kUnitNames[i], u.name); u.programListId = kNoProgramListId; addUnit(new Unit(u)); }
        for (int i = 0; i < kNumParams; ++i) parameters.addParameter(new SoundParam(i));
        auto* list = new ProgramList(u"Presets", ProgramListID(kProgramParam), kRootUnitId);
        for (int i = 0; i < kNumPresets; ++i) { String128 t; toHost(kPresets[cilpa::presetInMenu(i)].title, t); list->addProgram(t); }
        addProgramList(list); parameters.addParameter(list->getParameter());
        for (int i = 0; i < kNumMidi; ++i) {
            String128 t; toHost(kMidi[i].name, t);
            parameters.addParameter(t, nullptr, 0, kMidi[i].def, ParameterInfo::kIsHidden, int32(kFirstMidiParam + i));
        }
        events_.reserve(4096);
        engineFromPreset(0); showEngine(); return kResultOk;
    }

    // -------------------------------------------------------- audio
    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* in, int32 numIn, SpeakerArrangement* out, int32 numOut) override {
        return numIn == 0 && numOut == 1 && out && out[0] == SpeakerArr::kStereo ? SingleComponentEffect::setBusArrangements(in, numIn, out, numOut) : kResultFalse;
    }
    tresult PLUGIN_API canProcessSampleSize(int32 s) override { return s == kSample32 ? kResultTrue : kResultFalse; }
    tresult PLUGIN_API setupProcessing(ProcessSetup& s) override {
        if (s.symbolicSampleSize != kSample32 || !(s.sampleRate >= 8000 && s.sampleRate <= 768000)) return kResultFalse;
        return SingleComponentEffect::setupProcessing(s);
    }
    tresult PLUGIN_API setActive(TBool on) override {
        if (on) engine_.prepare(processSetup.sampleRate);
        active_ = on; return SingleComponentEffect::setActive(on);
    }
    tresult PLUGIN_API setProcessing(TBool) override { return kResultOk; }
    // The keyboard in the window can start a sound at any time, so hosts should not put the synth to sleep.
    uint32 PLUGIN_API getTailSamples() override { return kInfiniteTail; }

    tresult PLUGIN_API process(ProcessData& d) override {
        NoTinyNumbers fast;
        gather(d);
        float* out[2] = {nullptr, nullptr};
        if (d.numOutputs > 0 && d.outputs && d.outputs[0].numChannels >= 2 && d.outputs[0].channelBuffers32) { out[0] = d.outputs[0].channelBuffers32[0]; out[1] = d.outputs[0].channelBuffers32[1]; d.outputs[0].silenceFlags = 0; }
        if (d.processContext && (d.processContext->state & ProcessContext::kTempoValid)) engine_.setTempo(d.processContext->tempo);
        const bool sound = out[0] && out[1]; int32 at = 0;
        for (auto& e : events_) {
            int32 to = std::min(std::max<int32>(e.offset, 0), d.numSamples);
            if (to > at) { if (sound) engine_.render(out[0] + at, out[1] + at, to - at); at = to; }
            apply(e);
        }
        if (at < d.numSamples && sound) engine_.render(out[0] + at, out[1] + at, d.numSamples - at);
        return kResultOk;
    }

    // -------------------------------------------------------- parameters, as the host sees them
    // The engine takes automation from process(). These values are what the host's own controls show.
    tresult PLUGIN_API setParamNormalized(ParamID id, ParamValue v) override {
        tresult r = SingleComponentEffect::setParamNormalized(id, v); if (r != kResultOk) return r;
        if (id == kProgramParam && presetOfNorm(v) != shown_) {
            shown_ = presetOfNorm(v); float p[kNumParams]; cilpa::loadPreset(shown_, p);
            for (int i = 0; i < kNumParams; ++i) SingleComponentEffect::setParamNormalized(ParamID(i), toNorm(i, p[i]));
            if (!active_) engineFromPreset(shown_);
            if (componentHandler) componentHandler->restartComponent(kParamValuesChanged);
        } else if (id < kNumParams && !active_) engine_.set(int(id), float(fromNorm(int(id), v)));
        return r;
    }
    tresult PLUGIN_API getMidiControllerAssignment(int32 bus, int16, CtrlNumber cc, ParamID& id) override {
        if (bus == 0) for (int i = 0; i < kNumMidi; ++i) if (kMidi[i].cc == cc) { id = kFirstMidiParam + ParamID(i); return kResultTrue; }
        return kResultFalse;
    }

    // -------------------------------------------------------- saved state: lines of "key value"
    tresult PLUGIN_API getState(IBStream* s) override {
        if (!s) return kInvalidArgument;
        std::string t = "cilpa 1\nversion " CILPA_VERSION "\npreset " + std::to_string(int(preset_)) + "\nprogram " + std::to_string(int(program_)) + "\nname " + name() + "\n";
        for (int i = 0; i < kNumParams; ++i) t += std::string(kParams[i].key) + " " + cilpa::exactNumber(engine_.get(i)) + "\n";
        int32 done = 0; return s->write(t.data(), int32(t.size()), &done) == kResultOk && done == int32(t.size()) ? kResultOk : kResultFalse;
    }
    tresult PLUGIN_API setState(IBStream* s) override {
        if (!s) return kInvalidArgument;
        std::string t; char b[2048]; int32 n = 0;
        while (s->read(b, sizeof b, &n) == kResultOk && n > 0 && t.size() < 65536) t.append(b, size_t(n));
        if (t.compare(0, 6, "cilpa ")) return kResultFalse;
        float v[kNumParams]; for (int i = 0; i < kNumParams; ++i) v[i] = kParams[i].def;
        int preset = -1, program = 0; std::string title = "Untitled";
        for (size_t at = 0; at < t.size();) {
            size_t e = std::min(t.find('\n', at), t.size()), sp = t.find(' ', at);
            if (sp < e) {
                std::string key = t.substr(at, sp - at), value = t.substr(sp + 1, e - sp - 1); const char *f = value.data(), *l = f + value.size(); float x;
                if (key == "name") title = value.substr(0, 120);
                else if (key == "preset") std::from_chars(f, l, preset);
                else if (key == "program") std::from_chars(f, l, program);
                else for (int i = 0; i < kNumParams; ++i) if (key == kParams[i].key && cilpa::readNumber(f, l, x) && std::isfinite(x)) v[i] = x;
            }
            at = e + 1;
        }
        for (int i = 0; i < kNumParams; ++i) engine_.set(i, v[i]);
        program_ = program >= 0 && program < kNumPresets ? program : 0; rename(title); preset_ = preset >= -1 && preset < kNumPresets ? preset : -1;
        showEngine(); return kResultOk;
    }
    tresult PLUGIN_API setComponentState(IBStream*) override { showEngine(); return kResultOk; } // one object: setState already did it

    IPlugView* PLUGIN_API createView(FIDString name) override { return FIDStringsEqual(name, ViewType::kEditor) ? new CilpaView(this) : nullptr; }

    // -------------------------------------------------------- the window
    FUnknown* host() { return getHostContext(); }
    void uiState(cilpa::UiState& q) override { engine_.snapshot(q.s); q.preset = preset_; q.name = name(); }
    void uiBegin(int i) override { beginEdit(ParamID(i)); }
    void uiEnd(int i) override { endEdit(ParamID(i)); }
    void uiSet(int i, float v) override {
        engine_.set(i, v); double n = toNorm(i, engine_.get(i)); SingleComponentEffect::setParamNormalized(ParamID(i), n); performEdit(ParamID(i), n);
    }
    void uiPreset(int p) override {
        engineFromPreset(p); showEngine();
        beginEdit(kProgramParam); performEdit(kProgramParam, programNorm(p)); endEdit(kProgramParam);
        if (componentHandler) componentHandler->restartComponent(kParamValuesChanged);
        setDirty(true);
    }
    void uiName(const std::string& n) override { rename(n); preset_ = -1; setDirty(true); }
    void uiNote(int note, int velocity) override { engine_.queueUiMidi(velocity ? 0x90 : 0x80, uint8_t(note), uint8_t(velocity)); }

    OBJ_METHODS(CilpaVst3, SingleComponentEffect)
    DEFINE_INTERFACES
        DEF_INTERFACE(IMidiMapping)
    END_DEFINE_INTERFACES(SingleComponentEffect)
    REFCOUNT_METHODS(SingleComponentEffect)

private:
    enum Kind : uint8 { kSound, kProgram, kMidiParam, kOn, kOff };
    struct Ev { int32 offset; uint32 order; Kind kind; int32 id; double v; };

    void push(int32 offset, Kind k, int32 id, double v) { if (events_.size() < events_.capacity()) events_.push_back({offset, uint32(events_.size()), k, id, v}); }
    void gather(ProcessData& d) {
        events_.clear();
        if (auto* c = d.inputParameterChanges) for (int32 q = 0, nq = c->getParameterCount(); q < nq; ++q) {
            auto* queue = c->getParameterData(q); if (!queue) continue;
            const ParamID id = queue->getParameterId();
            Kind k; int32 index;
            if (id < kNumParams) { k = kSound; index = int32(id); } else if (id == kProgramParam) { k = kProgram; index = 0; }
            else if (id >= kFirstMidiParam && id < kFirstMidiParam + kNumMidi) { k = kMidiParam; index = int32(id - kFirstMidiParam); } else continue;
            for (int32 p = 0, np = queue->getPointCount(); p < np; ++p) { int32 at; ParamValue v; if (queue->getPoint(p, at, v) == kResultOk) push(at, k, index, v); }
        }
        if (auto* l = d.inputEvents) for (int32 i = 0, n = l->getEventCount(); i < n; ++i) {
            Event e; if (l->getEvent(i, e) != kResultOk) continue;
            if (e.type == Event::kNoteOnEvent && e.noteOn.velocity > 0) push(e.sampleOffset, kOn, e.noteOn.pitch, e.noteOn.velocity);
            else if (e.type == Event::kNoteOnEvent) push(e.sampleOffset, kOff, e.noteOn.pitch, 0);
            else if (e.type == Event::kNoteOffEvent) push(e.sampleOffset, kOff, e.noteOff.pitch, 0);
        }
        // by time; at the same moment, parameters before notes and otherwise in order of arrival
        std::sort(events_.begin(), events_.end(), [](const Ev& a, const Ev& b) { return a.offset != b.offset ? a.offset < b.offset : a.order < b.order; });
    }
    void apply(const Ev& e) {
        switch (e.kind) {
            case kSound: engine_.set(e.id, float(fromNorm(e.id, e.v))); break;
            case kProgram: { int p = presetOfNorm(e.v); if (programOf(p) != program_) engineFromPreset(p); break; } // hosts repeat the current one: that must not undo edits
            case kOn: if (e.id >= 0 && e.id < 128) engine_.midi(0x90, uint8_t(e.id), uint8_t(std::min(127, std::max(1, int(e.v * 127 + .5))))); break;
            case kOff: if (e.id >= 0 && e.id < 128) engine_.midi(0x80, uint8_t(e.id), 0); break;
            case kMidiParam: {
                const CtrlNumber cc = kMidi[e.id].cc; const double v = std::min(1., std::max(0., e.v));
                if (cc == kPitchBend) { int b = v == .5 ? 8192 : int(v * 16383 + .5); engine_.midi(0xE0, uint8_t(b & 127), uint8_t(b >> 7)); }
                else if (cc == kCtrlModWheel || cc == kCtrlSustainOnOff) engine_.midi(0xB0, uint8_t(cc), uint8_t(v * 127 + .5));
                else engine_.midi(0xB0, uint8_t(cc), 0); // these three are commands, their value means nothing
            }
        }
    }

    void engineFromPreset(int p) { // also called from the audio thread: touches nothing but atomics
        float v[kNumParams]; cilpa::loadPreset(p, v); for (int i = 0; i < kNumParams; ++i) engine_.set(i, v[i]);
        preset_ = p; program_ = programOf(p);
    }
    void showEngine() { // the host's view of the parameters follows the engine
        for (int i = 0; i < kNumParams; ++i) SingleComponentEffect::setParamNormalized(ParamID(i), toNorm(i, engine_.get(i)));
        shown_ = cilpa::presetInMenu(program_); SingleComponentEffect::setParamNormalized(kProgramParam, programNorm(shown_));
    }
    std::string name() { int p = preset_; if (p >= 0) return kPresets[p].title; std::lock_guard<std::mutex> g(nameLock_); return name_; }
    void rename(const std::string& n) { std::lock_guard<std::mutex> g(nameLock_); name_ = n; for (char& c : name_) if (c == '\n' || c == '\r') c = ' '; }

    cilpa::Engine engine_;
    std::vector<Ev> events_;
    std::atomic<int> preset_{0}, program_{0}; // preset_ is -1 for a sound with its own name; program_ is its place in the menu
    std::atomic<bool> active_{false};
    int shown_ = 0;
    std::mutex nameLock_; std::string name_;
};

CilpaView::CilpaView(CilpaVst3* owner) : owner_(owner) { owner_->addRef(); size(rect, 1); }
CilpaView::~CilpaView() { window_.reset(); owner_->release(); }

tresult PLUGIN_API CilpaView::attached(void* parent, FIDString type) {
    if (isPlatformTypeSupported(type) != kResultTrue || !parent) return kResultFalse;
    CPluginView::attached(parent, type);
    void* loop = nullptr;
#ifdef _WIN32
    if (!told_) { // the host did not mention screen scaling, so ask the window it gave us
        auto dpi = reinterpret_cast<UINT(WINAPI*)(HWND)>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow")));
        if (UINT d = dpi ? dpi(HWND(parent)) : 96) if (std::fabs(d / 96. - scale_) > .001) rescale(d / 96.);
    }
#elif defined __linux__
    FUnknownPtr<Linux::IRunLoop> fromFrame(plugFrame), fromHost(owner_->host()); // the host's event loop: the frame has it, or else the host itself
    loop = fromFrame ? fromFrame.get() : fromHost.get();
#endif
    window_.reset(cilpa::WebWindow::create(parent, rect.getWidth(), rect.getHeight(), *owner_, loop));
    if (window_) return kResultTrue;
    CPluginView::removed(); return kResultFalse;
}

} // namespace


// The maker name, plain ASCII, as the factory's and as the class's own. Hosts read either.
BEGIN_FACTORY_DEF(CILPA_MAKER, "https://github.com/graavis/cilpa", "")
    {
        TUID id = INLINE_UID_FROM_FUID(kCilpaUID);
        static PClassInfo2 info(id, PClassInfo::kManyInstances, kVstAudioEffectClass, "Cilpa", 0, "Instrument|Synth", CILPA_MAKER, CILPA_VERSION, kVstVersionString);
        gPluginFactory->registerClass(&info, CilpaVst3::create);
    }
END_FACTORY
