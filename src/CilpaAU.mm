// Cilpa (alpha): Audio Unit v2 instrument, written straight against the
// AudioToolbox plug-in interface. The view is the bundled HTML page.
#import <AudioToolbox/AudioToolbox.h>
#import <AudioUnit/AUCocoaUIView.h>
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#include <os/lock.h>
#include "CilpaEngine.h"
#include "CilpaJson.h"
#include "Version.h"

using namespace cilpa;

enum : AudioUnitPropertyID { kCilpaProp_Snapshot = 64001, kCilpaProp_UiMidi = 64002 };
struct UiSnapshot { Snapshot s; SInt32 preset; char name[128]; };
struct UiMidi { UInt8 status, d1, d2; };

@interface CilpaViewFactory_v1 : NSObject <AUCocoaUIBase>
@end

namespace {

struct Listener { AudioUnitPropertyID id; AudioUnitPropertyListenerProc proc; void* user; };
struct Notify { AURenderCallback proc; void* user; };
struct MidiEvent { UInt32 offset; UInt8 s, a, b; };

struct Unit {
    AudioComponentPlugInInterface iface;       // must be first: the host holds a pointer to this
    AudioUnit self = nullptr;
    Engine engine;
    double sampleRate = 44100;
    UInt32 maxFrames = 1156;
    bool initialized = false;
    AUPreset present{0, nullptr};
    HostCallbackInfo host{};
    OSStatus lastRenderError = noErr;
    UInt32 offline = 0;
    CFStringRef context = nullptr;
    std::vector<float> own[2];
    os_unfair_lock lock = OS_UNFAIR_LOCK_INIT; // guards the three lists below, held only for copies
    std::vector<Listener> listeners;
    std::vector<Notify> notifies;
    std::vector<MidiEvent> midi;
    std::vector<MidiEvent> midiNow;            // render thread's copy
    std::vector<Notify> notifyNow;
};

Unit* U(void* p) { return static_cast<Unit*>(p); }

const AUPreset* factoryPresets() {
    static AUPreset* list = [] {
        AUPreset* a = new AUPreset[kNumPresets];
        for (int i = 0; i < kNumPresets; ++i) a[i] = {i, CFStringCreateWithCString(nullptr, kPresets[i].title, kCFStringEncodingUTF8)};
        return a;
    }();
    return list;
}

void setPresent(Unit* u, SInt32 number, CFStringRef name) {
    if (name) CFRetain(name);
    if (u->present.presetName) CFRelease(u->present.presetName);
    u->present = {number, name};
}

void changed(Unit* u, AudioUnitPropertyID id, AudioUnitScope scope = kAudioUnitScope_Global) {
    os_unfair_lock_lock(&u->lock); auto copy = u->listeners; os_unfair_lock_unlock(&u->lock);
    for (auto& l : copy) if (l.id == id) l.proc(l.user, u->self, id, scope, 0);
}

AudioStreamBasicDescription format(double sr) {
    AudioStreamBasicDescription f{};
    f.mSampleRate = sr; f.mFormatID = kAudioFormatLinearPCM;
    f.mFormatFlags = kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved;
    f.mBytesPerPacket = f.mBytesPerFrame = 4; f.mFramesPerPacket = 1; f.mChannelsPerFrame = 2; f.mBitsPerChannel = 32;
    return f;
}

// ------------------------------------------------------------ saved state
CFStringRef const kStateKey = CFSTR("cilpa-values");

CFPropertyListRef copyState(Unit* u) {
    AudioComponentDescription d{}; AudioComponentGetDescription(AudioComponentInstanceGetComponent(u->self), &d);
    NSMutableDictionary* values = [NSMutableDictionary dictionary];
    for (int i = 0; i < kNumParams; ++i) values[@(kParams[i].key)] = @(u->engine.get(i));
    NSDictionary* state = @{
        @kAUPresetVersionKey: @0, @kAUPresetTypeKey: @(d.componentType), @kAUPresetSubtypeKey: @(d.componentSubType),
        @kAUPresetManufacturerKey: @(d.componentManufacturer), @kAUPresetNameKey: u->present.presetName ? (__bridge NSString*)u->present.presetName : @"Untitled",
        @kAUPresetDataKey: [NSData data], @"cilpa-preset": @(u->present.presetNumber), (__bridge NSString*)kStateKey: values };
    return CFBridgingRetain(state);
}

OSStatus restoreState(Unit* u, CFPropertyListRef plist) {
    id obj = (__bridge id)plist;
    if (![obj isKindOfClass:[NSDictionary class]]) return kAudioUnitErr_InvalidPropertyValue;
    NSDictionary* s = obj;
    AudioComponentDescription d{}; AudioComponentGetDescription(AudioComponentInstanceGetComponent(u->self), &d);
    NSNumber *sub = s[@kAUPresetSubtypeKey], *man = s[@kAUPresetManufacturerKey];
    if (![sub isKindOfClass:[NSNumber class]] || ![man isKindOfClass:[NSNumber class]]) return kAudioUnitErr_InvalidPropertyValue;
    if (sub.unsignedIntValue != d.componentSubType || man.unsignedIntValue != d.componentManufacturer) return kAudioUnitErr_InvalidPropertyValue;
    NSDictionary* values = s[(__bridge NSString*)kStateKey];
    if ([values isKindOfClass:[NSDictionary class]])
        for (int i = 0; i < kNumParams; ++i) {
            NSNumber* v = values[@(kParams[i].key)];
            u->engine.set(i, [v isKindOfClass:[NSNumber class]] ? v.floatValue : kParams[i].def);
        }
    NSString* name = s[@kAUPresetNameKey]; NSNumber* number = s[@"cilpa-preset"];
    SInt32 n = [number isKindOfClass:[NSNumber class]] ? number.intValue : -1;
    if (n >= kNumPresets) n = -1;
    setPresent(u, n, [name isKindOfClass:[NSString class]] ? (__bridge CFStringRef)name : CFSTR("Untitled"));
    changed(u, kAudioUnitProperty_PresentPreset);
    return noErr;
}

// ------------------------------------------------------------ properties
const char* const kClumps[] = {"", "Tone", "Grain", "Bend", "Tape", "Space and Output"};
UInt32 clumpOf(int id) { return id == P_SOURCE || id == P_SEAM ? 2 : id <= P_TREMOLO ? 1 : id <= P_SPREAD ? 2 : id <= P_BENDRANGE ? 3 : id <= P_ECHOMIX ? 4 : 5; }

OSStatus propertyInfo(void* self, AudioUnitPropertyID id, AudioUnitScope scope, AudioUnitElement el, UInt32* outSize, Boolean* outWritable) {
    UInt32 size = 0; Boolean w = false;
    const bool global = scope == kAudioUnitScope_Global;
    if (scope > kAudioUnitScope_Note && scope != kAudioUnitScope_Layer && scope != kAudioUnitScope_LayerItem) return kAudioUnitErr_InvalidScope;
    if (id != kAudioUnitProperty_ParameterInfo && id != kAudioUnitProperty_ParameterValueStrings && el != 0) return kAudioUnitErr_InvalidElement;
    switch (id) {
        case kAudioUnitProperty_ClassInfo: if (!global) return kAudioUnitErr_InvalidScope; size = sizeof(CFPropertyListRef); w = true; break;
        case kAudioUnitProperty_SampleRate: if (scope == kAudioUnitScope_Input) return kAudioUnitErr_InvalidScope; size = sizeof(Float64); w = true; break;
        case kAudioUnitProperty_StreamFormat: if (scope != kAudioUnitScope_Output && !global) return kAudioUnitErr_InvalidScope; size = sizeof(AudioStreamBasicDescription); w = true; break;
        case kAudioUnitProperty_ParameterList: size = global ? kNumParams * sizeof(AudioUnitParameterID) : 0; break;
        case kAudioUnitProperty_ParameterInfo: if (!global) return kAudioUnitErr_InvalidScope; if (el >= kNumParams) return kAudioUnitErr_InvalidParameter; size = sizeof(AudioUnitParameterInfo); break;
        case kAudioUnitProperty_ParameterValueStrings: if (!global) return kAudioUnitErr_InvalidScope; if (el >= kNumParams) return kAudioUnitErr_InvalidParameter; if (!kParams[el].choices) return kAudioUnitErr_InvalidProperty; size = sizeof(CFArrayRef); break;
        case kAudioUnitProperty_ParameterStringFromValue: if (!global) return kAudioUnitErr_InvalidScope; size = sizeof(AudioUnitParameterStringFromValue); break;
        case kAudioUnitProperty_ParameterClumpName: if (!global) return kAudioUnitErr_InvalidScope; size = sizeof(AudioUnitParameterNameInfo); break;
        case kAudioUnitProperty_ElementCount: size = sizeof(UInt32); break;
        case kAudioUnitProperty_Latency: case kAudioUnitProperty_TailTime: if (!global) return kAudioUnitErr_InvalidScope; size = sizeof(Float64); break;
        case kAudioUnitProperty_SupportedNumChannels: if (!global) return kAudioUnitErr_InvalidScope; size = sizeof(AUChannelInfo); break;
        case kAudioUnitProperty_MaximumFramesPerSlice: if (!global) return kAudioUnitErr_InvalidScope; size = sizeof(UInt32); w = true; break;
        case kAudioUnitProperty_LastRenderError: if (!global) return kAudioUnitErr_InvalidScope; size = sizeof(OSStatus); break;
        case kAudioUnitProperty_FactoryPresets: if (!global) return kAudioUnitErr_InvalidScope; size = sizeof(CFArrayRef); break;
        case kAudioUnitProperty_PresentPreset: if (!global) return kAudioUnitErr_InvalidScope; size = sizeof(AUPreset); w = true; break;
        case kAudioUnitProperty_HostCallbacks: if (!global) return kAudioUnitErr_InvalidScope; size = sizeof(HostCallbackInfo); w = true; break;
        case kAudioUnitProperty_ContextName: if (!global) return kAudioUnitErr_InvalidScope; size = sizeof(CFStringRef); w = true; break;
        case kAudioUnitProperty_OfflineRender: if (!global) return kAudioUnitErr_InvalidScope; size = sizeof(UInt32); w = true; break;
        case kAudioUnitProperty_CocoaUI: if (!global) return kAudioUnitErr_InvalidScope; size = sizeof(AudioUnitCocoaViewInfo); break;
        case kMusicDeviceProperty_InstrumentCount: if (!global) return kAudioUnitErr_InvalidScope; size = sizeof(UInt32); break;
        case kCilpaProp_Snapshot: size = sizeof(UiSnapshot); break;
        case kCilpaProp_UiMidi: size = sizeof(UiMidi); w = true; break;
        default: return kAudioUnitErr_InvalidProperty;
    }
    if (outSize) *outSize = size;
    if (outWritable) *outWritable = w;
    return noErr;
}

void describeParam(int i, AudioUnitParameterInfo& p) {
    static CFStringRef names[kNumParams];
    static dispatch_once_t once;
    dispatch_once(&once, ^{ for (int k = 0; k < kNumParams; ++k) names[k] = CFStringCreateWithCString(nullptr, kParams[k].name, kCFStringEncodingUTF8); });
    const ParamDef& d = kParams[i];
    p = {}; strlcpy(p.name, d.name, sizeof p.name); p.cfNameString = names[i];
    p.minValue = d.min; p.maxValue = d.max; p.defaultValue = d.def; p.clumpID = clumpOf(i);
    p.flags = kAudioUnitParameterFlag_IsReadable | kAudioUnitParameterFlag_IsWritable | kAudioUnitParameterFlag_HasCFNameString | kAudioUnitParameterFlag_HasClump;
    if (d.unit != U_INDEX) p.flags |= kAudioUnitParameterFlag_IsHighResolution;
    if (d.unit != U_INDEX) p.flags |= kAudioUnitParameterFlag_ValuesHaveStrings;
    if (d.log) p.flags |= kAudioUnitParameterFlag_DisplayLogarithmic;
    static const AudioUnitParameterUnit units[] = {kAudioUnitParameterUnit_Indexed, kAudioUnitParameterUnit_Percent, kAudioUnitParameterUnit_Hertz, kAudioUnitParameterUnit_Milliseconds,
                                                   kAudioUnitParameterUnit_Cents, kAudioUnitParameterUnit_RelativeSemiTones, kAudioUnitParameterUnit_Decibels};
    p.unit = units[d.unit];
}

OSStatus getProperty(void* self, AudioUnitPropertyID id, AudioUnitScope scope, AudioUnitElement el, void* out, UInt32* ioSize) {
    Unit* u = U(self);
    UInt32 need = 0; Boolean w;
    OSStatus err = propertyInfo(self, id, scope, el, &need, &w);
    if (err) return err;
    if (!ioSize) return kAudio_ParamError;
    if (!out) { *ioSize = need; return noErr; }
    if (*ioSize < need) return kAudioUnitErr_InvalidPropertyValue;
    *ioSize = need;
    @autoreleasepool { switch (id) {
        case kAudioUnitProperty_ClassInfo: *(CFPropertyListRef*)out = copyState(u); break;
        case kAudioUnitProperty_SampleRate: *(Float64*)out = u->sampleRate; break;
        case kAudioUnitProperty_StreamFormat: *(AudioStreamBasicDescription*)out = format(u->sampleRate); break;
        case kAudioUnitProperty_ParameterList: for (UInt32 i = 0; i < need / sizeof(AudioUnitParameterID); ++i) ((AudioUnitParameterID*)out)[i] = i; break;
        case kAudioUnitProperty_ParameterInfo: describeParam(int(el), *(AudioUnitParameterInfo*)out); break;
        case kAudioUnitProperty_ParameterValueStrings: {
            NSMutableArray* a = [NSMutableArray array]; for (int i = 0; kParams[el].choices[i]; ++i) [a addObject:@(kParams[el].choices[i])];
            *(CFArrayRef*)out = (CFArrayRef)CFBridgingRetain(a); break; }
        case kAudioUnitProperty_ParameterStringFromValue: {
            auto* q = (AudioUnitParameterStringFromValue*)out; if (q->inParamID >= kNumParams) return kAudioUnitErr_InvalidParameter;
            char b[64]; formatParam(int(q->inParamID), q->inValue ? *q->inValue : u->engine.get(int(q->inParamID)), b, sizeof b);
            q->outString = CFStringCreateWithCString(nullptr, b, kCFStringEncodingUTF8); break; }
        case kAudioUnitProperty_ParameterClumpName: {
            auto* q = (AudioUnitParameterNameInfo*)out; if (q->inID < 1 || q->inID > 5) return kAudioUnitErr_InvalidPropertyValue;
            q->outName = CFStringCreateWithCString(nullptr, kClumps[q->inID], kCFStringEncodingUTF8); break; }
        case kAudioUnitProperty_ElementCount: *(UInt32*)out = (scope == kAudioUnitScope_Global || scope == kAudioUnitScope_Output) ? 1 : 0; break;
        case kAudioUnitProperty_Latency: *(Float64*)out = 0; break;
        case kAudioUnitProperty_TailTime: *(Float64*)out = u->engine.tailSeconds(); break;
        case kAudioUnitProperty_SupportedNumChannels: *(AUChannelInfo*)out = {0, 2}; break;
        case kAudioUnitProperty_MaximumFramesPerSlice: *(UInt32*)out = u->maxFrames; break;
        case kAudioUnitProperty_LastRenderError: *(OSStatus*)out = u->lastRenderError; u->lastRenderError = noErr; break;
        case kAudioUnitProperty_FactoryPresets: {
            CFMutableArrayRef a = CFArrayCreateMutable(nullptr, kNumPresets, nullptr);
            for (int i = 0; i < kNumPresets; ++i) CFArrayAppendValue(a, &factoryPresets()[presetInMenu(i)]);
            *(CFArrayRef*)out = a; break; }
        case kAudioUnitProperty_PresentPreset: *(AUPreset*)out = u->present; if (u->present.presetName) CFRetain(u->present.presetName); break;
        case kAudioUnitProperty_HostCallbacks: *(HostCallbackInfo*)out = u->host; break;
        case kAudioUnitProperty_ContextName: *(CFStringRef*)out = u->context; if (u->context) CFRetain(u->context); break;
        case kAudioUnitProperty_OfflineRender: *(UInt32*)out = u->offline; break;
        case kAudioUnitProperty_CocoaUI: {
            auto* v = (AudioUnitCocoaViewInfo*)out; NSBundle* b = [NSBundle bundleForClass:[CilpaViewFactory_v1 class]];
            v->mCocoaAUViewBundleLocation = (CFURLRef)CFBridgingRetain(b.bundleURL); v->mCocoaAUViewClass[0] = CFSTR("CilpaViewFactory_v1"); break; }
        case kMusicDeviceProperty_InstrumentCount: *(UInt32*)out = 0; break;
        case kCilpaProp_Snapshot: { auto* s = (UiSnapshot*)out; u->engine.snapshot(s->s); s->preset = u->present.presetNumber; s->name[0] = 0;
            if (u->present.presetName) CFStringGetCString(u->present.presetName, s->name, sizeof s->name, kCFStringEncodingUTF8);
            break; }
        default: return kAudioUnitErr_InvalidProperty;
    } }
    return noErr;
}

OSStatus setProperty(void* self, AudioUnitPropertyID id, AudioUnitScope scope, AudioUnitElement el, const void* in, UInt32 size) {
    Unit* u = U(self);
    UInt32 need = 0; Boolean w = false;
    OSStatus err = propertyInfo(self, id, scope, el, &need, &w);
    if (err) return err;
    if (!w) return kAudioUnitErr_PropertyNotWritable;
    if (id == kAudioUnitProperty_HostCallbacks) { // hosts may pass an older, shorter struct
        u->host = {}; if (in) memcpy(&u->host, in, std::min<size_t>(size, sizeof u->host)); return noErr;
    }
    if (!in) return kAudioUnitErr_InvalidPropertyValue;
    if (size < need) return kAudioUnitErr_InvalidPropertyValue;
    @autoreleasepool { switch (id) {
        case kAudioUnitProperty_ClassInfo: return restoreState(u, *(const CFPropertyListRef*)in);
        case kAudioUnitProperty_SampleRate: case kAudioUnitProperty_StreamFormat: {
            double sr;
            if (id == kAudioUnitProperty_SampleRate) sr = *(const Float64*)in;
            else {
                auto& f = *(const AudioStreamBasicDescription*)in; sr = f.mSampleRate;
                if (f.mFormatID != kAudioFormatLinearPCM || f.mChannelsPerFrame != 2 || f.mBitsPerChannel != 32 || !(f.mFormatFlags & kAudioFormatFlagIsFloat)
                    || !(f.mFormatFlags & kAudioFormatFlagIsNonInterleaved) || (f.mFormatFlags & kAudioFormatFlagIsBigEndian)) return kAudioUnitErr_FormatNotSupported;
            }
            if (!(sr >= 8000 && sr <= 768000)) return kAudioUnitErr_FormatNotSupported;
            if (sr == u->sampleRate) return noErr;
            if (u->initialized) return kAudioUnitErr_Initialized;
            u->sampleRate = sr; changed(u, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output); changed(u, kAudioUnitProperty_SampleRate, kAudioUnitScope_Output); return noErr; }
        case kAudioUnitProperty_MaximumFramesPerSlice:
            if (u->initialized) return kAudioUnitErr_Initialized;
            u->maxFrames = *(const UInt32*)in; changed(u, id); return noErr;
        case kAudioUnitProperty_PresentPreset: {
            auto& p = *(const AUPreset*)in;
            if (p.presetNumber >= 0) {
                if (p.presetNumber >= kNumPresets) return kAudioUnitErr_InvalidPropertyValue;
                float v[kNumParams]; loadPreset(p.presetNumber, v); for (int i = 0; i < kNumParams; ++i) u->engine.set(i, v[i]);
                setPresent(u, p.presetNumber, factoryPresets()[p.presetNumber].presetName);
            } else { if (!p.presetName) return kAudioUnitErr_InvalidPropertyValue; setPresent(u, p.presetNumber, p.presetName); }
            changed(u, id); return noErr; }
        case kAudioUnitProperty_ContextName: { CFStringRef s = *(const CFStringRef*)in; if (s) CFRetain(s); if (u->context) CFRelease(u->context); u->context = s; return noErr; }
        case kAudioUnitProperty_OfflineRender: u->offline = *(const UInt32*)in; return noErr;
        case kCilpaProp_UiMidi: { auto& m = *(const UiMidi*)in; u->engine.queueUiMidi(m.status, m.d1, m.d2); return noErr; }
        default: return kAudioUnitErr_InvalidProperty;
    } }
}

OSStatus addListener(void* self, AudioUnitPropertyID id, AudioUnitPropertyListenerProc proc, void* user) {
    Unit* u = U(self); os_unfair_lock_lock(&u->lock); u->listeners.push_back({id, proc, user}); os_unfair_lock_unlock(&u->lock); return noErr;
}
OSStatus removeListenerUser(void* self, AudioUnitPropertyID id, AudioUnitPropertyListenerProc proc, void* user) {
    Unit* u = U(self); os_unfair_lock_lock(&u->lock);
    auto& l = u->listeners; l.erase(std::remove_if(l.begin(), l.end(), [&](const Listener& x) { return x.id == id && x.proc == proc && x.user == user; }), l.end());
    os_unfair_lock_unlock(&u->lock); return noErr;
}
OSStatus removeListener(void* self, AudioUnitPropertyID id, AudioUnitPropertyListenerProc proc) {
    Unit* u = U(self); os_unfair_lock_lock(&u->lock);
    auto& l = u->listeners; l.erase(std::remove_if(l.begin(), l.end(), [&](const Listener& x) { return x.id == id && x.proc == proc; }), l.end());
    os_unfair_lock_unlock(&u->lock); return noErr;
}
OSStatus addNotify(void* self, AURenderCallback proc, void* user) {
    Unit* u = U(self); os_unfair_lock_lock(&u->lock); if (u->notifies.size() < 32) u->notifies.push_back({proc, user}); os_unfair_lock_unlock(&u->lock); return noErr;
}
OSStatus removeNotify(void* self, AURenderCallback proc, void* user) {
    Unit* u = U(self); os_unfair_lock_lock(&u->lock);
    auto& l = u->notifies; l.erase(std::remove_if(l.begin(), l.end(), [&](const Notify& x) { return x.proc == proc && x.user == user; }), l.end());
    os_unfair_lock_unlock(&u->lock); return noErr;
}

// ------------------------------------------------------------ parameters
OSStatus getParameter(void* self, AudioUnitParameterID id, AudioUnitScope scope, AudioUnitElement el, AudioUnitParameterValue* out) {
    if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
    if (el != 0) return kAudioUnitErr_InvalidElement;
    if (id >= kNumParams) return kAudioUnitErr_InvalidParameter;
    if (!out) return kAudio_ParamError;
    *out = U(self)->engine.get(int(id)); return noErr;
}
OSStatus setParameter(void* self, AudioUnitParameterID id, AudioUnitScope scope, AudioUnitElement el, AudioUnitParameterValue v, UInt32) {
    if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
    if (el != 0) return kAudioUnitErr_InvalidElement;
    if (id >= kNumParams) return kAudioUnitErr_InvalidParameter;
    U(self)->engine.set(int(id), v); return noErr;
}
OSStatus scheduleParameters(void* self, const AudioUnitParameterEvent* ev, UInt32 n) {
    for (UInt32 i = 0; i < n; ++i) {
        const auto& e = ev[i];
        float v = e.eventType == kParameterEvent_Immediate ? e.eventValues.immediate.value : e.eventValues.ramp.endValue;
        OSStatus err = setParameter(self, e.parameter, e.scope, e.element, v, 0); if (err) return err;
    }
    return noErr;
}

// ------------------------------------------------------------ life cycle, MIDI and audio
OSStatus initialize(void* self) {
    Unit* u = U(self); if (u->initialized) return noErr;
    u->engine.prepare(u->sampleRate);
    for (auto& b : u->own) b.assign(u->maxFrames, 0.f);
    u->initialized = true; return noErr;
}
OSStatus uninitialize(void* self) { U(self)->initialized = false; return noErr; }
OSStatus resetUnit(void* self, AudioUnitScope, AudioUnitElement) {
    Unit* u = U(self); os_unfair_lock_lock(&u->lock); u->midi.clear(); os_unfair_lock_unlock(&u->lock);
    if (u->initialized) u->engine.reset(); return noErr;
}

OSStatus midiEvent(void* self, UInt32 status, UInt32 d1, UInt32 d2, UInt32 offset) {
    Unit* u = U(self); if (!u->initialized) return kAudioUnitErr_Uninitialized;
    os_unfair_lock_lock(&u->lock);
    if (u->midi.size() < u->midi.capacity()) u->midi.push_back({offset, UInt8(status), UInt8(d1 & 127), UInt8(d2 & 127)});
    os_unfair_lock_unlock(&u->lock); return noErr;
}
OSStatus sysEx(void*, const UInt8*, UInt32) { return noErr; }
OSStatus startNote(void* self, MusicDeviceInstrumentID, MusicDeviceGroupID, NoteInstanceID* outId, UInt32 offset, const MusicDeviceNoteParams* p) {
    if (!p || p->argCount < 2) return kAudio_ParamError;
    UInt32 note = UInt32(std::min(127.f, std::max(0.f, p->mPitch))), vel = UInt32(std::min(127.f, std::max(1.f, p->mVelocity)));
    if (outId) *outId = note; return midiEvent(self, 0x90, note, vel, offset);
}
OSStatus stopNote(void* self, MusicDeviceGroupID, NoteInstanceID id, UInt32 offset) { return midiEvent(self, 0x80, id, 0, offset); }

OSStatus render(void* self, AudioUnitRenderActionFlags* ioFlags, const AudioTimeStamp* ts, UInt32 bus, UInt32 frames, AudioBufferList* io) {
    Unit* u = U(self);
    if (!u->initialized) return kAudioUnitErr_Uninitialized;
    if (bus != 0) return kAudioUnitErr_InvalidElement;
    if (!io || !ts) return kAudio_ParamError;
    if (frames > u->maxFrames) return u->lastRenderError = kAudioUnitErr_TooManyFramesToProcess;
    if (io->mNumberBuffers != 2) return u->lastRenderError = kAudioUnitErr_FormatNotSupported;
    AudioUnitRenderActionFlags flags = ioFlags ? *ioFlags : 0;

    os_unfair_lock_lock(&u->lock);
    u->midiNow.assign(u->midi.begin(), u->midi.end()); u->midi.clear();
    u->notifyNow.assign(u->notifies.begin(), u->notifies.end());
    os_unfair_lock_unlock(&u->lock);

    for (auto& n : u->notifyNow) { AudioUnitRenderActionFlags f = flags | kAudioUnitRenderAction_PreRender; n.proc(n.user, &f, ts, bus, frames, io); }

    float* out[2];
    for (int c = 0; c < 2; ++c) {
        auto& b = io->mBuffers[c];
        if (!b.mData) b.mData = u->own[c].data();
        b.mNumberChannels = 1; b.mDataByteSize = frames * 4; out[c] = static_cast<float*>(b.mData);
    }
    if (u->host.beatAndTempoProc) {
        Float64 beat = 0, tempo = 0;
        if (u->host.beatAndTempoProc(u->host.hostUserData, &beat, &tempo) == noErr) u->engine.setTempo(tempo);
    }
    // events keep their arrival order within the same offset
    std::stable_sort(u->midiNow.begin(), u->midiNow.end(), [](const MidiEvent& a, const MidiEvent& b) { return a.offset < b.offset; });
    UInt32 at = 0;
    for (auto& m : u->midiNow) {
        UInt32 to = std::min(m.offset, frames);
        if (to > at) { u->engine.render(out[0] + at, out[1] + at, int(to - at)); at = to; }
        u->engine.midi(m.s, m.a, m.b);
    }
    if (at < frames) u->engine.render(out[0] + at, out[1] + at, int(frames - at));
    if (ioFlags) *ioFlags &= ~kAudioUnitRenderAction_OutputIsSilence;

    for (auto& n : u->notifyNow) { AudioUnitRenderActionFlags f = flags | kAudioUnitRenderAction_PostRender; n.proc(n.user, &f, ts, bus, frames, io); }
    return noErr;
}

OSStatus openUnit(void* self, AudioComponentInstance inst) {
    Unit* u = U(self); u->self = inst;
    u->midi.reserve(1024); u->midiNow.reserve(1024); u->notifyNow.reserve(32);
    float v[kNumParams]; loadPreset(0, v); for (int i = 0; i < kNumParams; ++i) u->engine.set(i, v[i]);
    setPresent(u, 0, factoryPresets()[0].presetName);
    return noErr;
}
OSStatus closeUnit(void* self) {
    Unit* u = U(self); if (u->present.presetName) CFRelease(u->present.presetName); if (u->context) CFRelease(u->context); delete u; return noErr;
}

AudioComponentMethod lookup(SInt16 sel) {
    #define M(f) reinterpret_cast<AudioComponentMethod>(reinterpret_cast<void*>(f))
    switch (sel) {
        case kAudioUnitInitializeSelect: return M(initialize);
        case kAudioUnitUninitializeSelect: return M(uninitialize);
        case kAudioUnitGetPropertyInfoSelect: return M(propertyInfo);
        case kAudioUnitGetPropertySelect: return M(getProperty);
        case kAudioUnitSetPropertySelect: return M(setProperty);
        case kAudioUnitAddPropertyListenerSelect: return M(addListener);
        case kAudioUnitRemovePropertyListenerSelect: return M(removeListener);
        case kAudioUnitRemovePropertyListenerWithUserDataSelect: return M(removeListenerUser);
        case kAudioUnitAddRenderNotifySelect: return M(addNotify);
        case kAudioUnitRemoveRenderNotifySelect: return M(removeNotify);
        case kAudioUnitGetParameterSelect: return M(getParameter);
        case kAudioUnitSetParameterSelect: return M(setParameter);
        case kAudioUnitScheduleParametersSelect: return M(scheduleParameters);
        case kAudioUnitRenderSelect: return M(render);
        case kAudioUnitResetSelect: return M(resetUnit);
        case kMusicDeviceMIDIEventSelect: return M(midiEvent);
        case kMusicDeviceSysExSelect: return M(sysEx);
        case kMusicDeviceStartNoteSelect: return M(startNote);
        case kMusicDeviceStopNoteSelect: return M(stopNote);
        default: return nullptr;
    }
    #undef M
}
using PlugUnit = Unit; // outside this namespace, plain "Unit" is ambiguous with cilpa::Unit
} // namespace

extern "C" __attribute__((visibility("default"))) void* CilpaFactory(const AudioComponentDescription*) {
    PlugUnit* u = new (std::nothrow) PlugUnit; if (!u) return nullptr;
    u->iface.Open = openUnit; u->iface.Close = closeUnit; u->iface.Lookup = lookup; u->iface.reserved = nullptr;
    return u;
}

// ------------------------------------------------------------ the view
// The page never takes the keyboard, so Musical Typing keeps working in Logic.
@interface CilpaWebView_v1 : WKWebView
@end
@implementation CilpaWebView_v1
- (BOOL)acceptsFirstResponder { return NO; }
- (BOOL)acceptsFirstMouse:(NSEvent*)e { return YES; }
@end

@interface CilpaMessages_v1 : NSObject <WKScriptMessageHandler>
@property(weak) id<WKScriptMessageHandler> target;
@end
@implementation CilpaMessages_v1
- (void)userContentController:(WKUserContentController*)c didReceiveScriptMessage:(WKScriptMessage*)m { [self.target userContentController:c didReceiveScriptMessage:m]; }
@end

@interface CilpaView_v1 : NSView <WKScriptMessageHandler, WKNavigationDelegate>
- (instancetype)initWithUnit:(AudioUnit)unit;
@end
@implementation CilpaView_v1 {
    AudioUnit _unit; CilpaWebView_v1* _web; NSTimer* _timer; BOOL _ready; BOOL _busy;
}
- (instancetype)initWithUnit:(AudioUnit)unit {
    if (!(self = [super initWithFrame:NSMakeRect(0, 0, 1040, 700)])) return nil;
    _unit = unit; self.wantsLayer = YES; self.layer.backgroundColor = NSColor.blackColor.CGColor;
    CilpaMessages_v1* proxy = [CilpaMessages_v1 new]; proxy.target = self;
    WKWebViewConfiguration* cfg = [WKWebViewConfiguration new];
    cfg.websiteDataStore = [WKWebsiteDataStore nonPersistentDataStore];
    [cfg.userContentController addScriptMessageHandler:proxy name:@"cilpa"];
    _web = [[CilpaWebView_v1 alloc] initWithFrame:self.bounds configuration:cfg];
    _web.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable; _web.navigationDelegate = self;
    if (@available(macOS 12.0, *)) _web.underPageBackgroundColor = NSColor.blackColor;
    [self addSubview:_web];
    [self loadPage];
    return self;
}
- (void)loadPage {
    _ready = NO; _busy = NO;
    NSURL* url = [[NSBundle bundleForClass:[self class]] URLForResource:@"index" withExtension:@"html"];
    NSString* html = url ? [NSString stringWithContentsOfURL:url encoding:NSUTF8StringEncoding error:nil] : nil;
    if (html) [_web loadHTMLString:html baseURL:nil];
}
- (void)webViewWebContentProcessDidTerminate:(WKWebView*)w { [self loadPage]; }
- (NSSize)intrinsicContentSize { return NSMakeSize(1040, 700); }
- (void)dealloc { [_timer invalidate]; }
- (void)viewDidMoveToWindow {
    [super viewDidMoveToWindow];
    [_timer invalidate]; _timer = nil;
    if (!self.window) return;
    __weak CilpaView_v1* weak = self;
    _timer = [NSTimer timerWithTimeInterval:1 / 60.0 repeats:YES block:^(NSTimer* t) { CilpaView_v1* s = weak; if (s) [s tick]; else [t invalidate]; }];
    _timer.tolerance = .002;
    [[NSRunLoop mainRunLoop] addTimer:_timer forMode:NSRunLoopCommonModes];
}
- (void)tick {
    if (!_ready || _busy) return;
    UiSnapshot q; UInt32 size = sizeof q;
    if (AudioUnitGetProperty(_unit, kCilpaProp_Snapshot, kAudioUnitScope_Global, 0, &q, &size) != noErr) return;
    std::string j = "cilpa.update({\"p\":["; char b[128];
    auto num = [&](double v, bool comma) { if (!(v == v) || std::fabs(v) > 1e9) v = 0; snprintf(b, sizeof b, comma ? ",%.6g" : "%.6g", v); j += b; };
    for (int i = 0; i < kNumParams; ++i) num(q.s.params[i], i);
    j += "],\"seg\":["; for (int i = 0; i < 4; ++i) num(q.s.seg[i], i);
    j += "],\"heads\":["; for (int i = 0; i < kVoices; ++i) num(q.s.heads[i], i);
    j += "],\"amps\":["; for (int i = 0; i < kVoices; ++i) num(q.s.amps[i], i);
    j += "],\"notes\":["; for (int i = 0; i < kVoices; ++i) num(q.s.notes[i], i);
    j += "],\"loop\":["; for (int i = 0; i < 3; ++i) num(q.s.loop[i], i);
    j += "],\"level\":"; num(q.s.level, false); j += ",\"bend\":"; num(q.s.bend, false); j += ",\"seconds\":"; num(q.s.seconds, false); j += ",\"preset\":"; num(q.preset, false);
    NSData* name = [NSJSONSerialization dataWithJSONObject:@[@(q.name) ?: @""] options:0 error:nil]; // quoted safely, as a one-item list
    j += ",\"name\":"; j.append(static_cast<const char*>(name.bytes), name.length); j += "[0]";
    j += ",\"ev\":[";
    for (int i = 0; i < q.s.numEvents; ++i) { auto& e = q.s.events[i]; j += i ? ",[" : "["; num(e.pos, false); num(e.size, true); num(e.ratio, true); num(e.pan, true); num(e.level, true); j += "]"; }
    j += "]});0";
    _busy = YES;
    __weak CilpaView_v1* weak = self;
    [_web evaluateJavaScript:@(j.c_str()) completionHandler:^(id, NSError*) { CilpaView_v1* s = weak; if (s) s->_busy = NO; }];
}
- (void)userContentController:(WKUserContentController*)c didReceiveScriptMessage:(WKScriptMessage*)m {
    NSDictionary* d = m.body; if (![d isKindOfClass:[NSDictionary class]]) return;
    NSString* t = d[@"t"]; NSNumber *i = d[@"i"], *v = d[@"v"];
    if (![t isKindOfClass:[NSString class]]) return;
    if ([t isEqualToString:@"ready"]) {
        [_web evaluateJavaScript:[NSString stringWithFormat:@"cilpa.init(%@);0", @(describeJson().c_str())] completionHandler:nil]; _ready = YES; return;
    }
    if ([t isEqualToString:@"note"]) {
        NSNumber* n = d[@"n"]; if (![n isKindOfClass:[NSNumber class]] || ![v isKindOfClass:[NSNumber class]]) return;
        UiMidi e{UInt8(v.intValue > 0 ? 0x90 : 0x80), UInt8(n.intValue & 127), UInt8(v.intValue & 127)};
        AudioUnitSetProperty(_unit, kCilpaProp_UiMidi, kAudioUnitScope_Global, 0, &e, sizeof e); return;
    }
    if ([t isEqualToString:@"name"]) { // a randomized sound gets its own name, saved with the song
        NSString* n = d[@"name"]; if (![n isKindOfClass:[NSString class]] || n.length == 0 || n.length > 60) return;
        AUPreset p{-1, (__bridge CFStringRef)n}; AudioUnitSetProperty(_unit, kAudioUnitProperty_PresentPreset, kAudioUnitScope_Global, 0, &p, sizeof p); return;
    }
    if ([t isEqualToString:@"update"]) { [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:@CILPA_DOWNLOAD_URL]]; return; }
    if (![i isKindOfClass:[NSNumber class]]) return;
    if ([t isEqualToString:@"preset"]) {
        if (i.intValue < 0 || i.intValue >= kNumPresets) return;
        AUPreset p = factoryPresets()[i.intValue];
        AudioUnitSetProperty(_unit, kAudioUnitProperty_PresentPreset, kAudioUnitScope_Global, 0, &p, sizeof p);
        AudioUnitParameter any{_unit, kAUParameterListener_AnyParameter, kAudioUnitScope_Global, 0};
        AUParameterListenerNotify(nullptr, nullptr, &any); return;
    }
    if (i.intValue < 0 || i.intValue >= kNumParams) return;
    AudioUnitParameter p{_unit, AudioUnitParameterID(i.intValue), kAudioUnitScope_Global, 0};
    if ([t isEqualToString:@"set"]) { if ([v isKindOfClass:[NSNumber class]]) AUParameterSet(nullptr, nullptr, &p, v.floatValue, 0); return; }
    AudioUnitEvent e{}; e.mArgument.mParameter = p;
    if ([t isEqualToString:@"begin"]) e.mEventType = kAudioUnitEvent_BeginParameterChangeGesture;
    else if ([t isEqualToString:@"end"]) e.mEventType = kAudioUnitEvent_EndParameterChangeGesture;
    else return;
    AUEventListenerNotify(nullptr, nullptr, &e);
}
@end

@implementation CilpaViewFactory_v1
- (unsigned)interfaceVersion { return 0; }
- (NSString*)description { return @"Cilpa"; }
- (NSView*)uiViewForAudioUnit:(AudioUnit)unit withSize:(NSSize)size { return [[CilpaView_v1 alloc] initWithUnit:unit]; }
@end
