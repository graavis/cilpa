// A tiny host: loads the test copy of Cilpa that build.sh installs (type code ClpT), plays it, checks saved state, opens its
// view, drives a control from the page and saves a picture. usage: hosttest <out dir>
#import <AudioToolbox/AudioToolbox.h>
#import <AudioUnit/AUCocoaUIView.h>
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#include <cmath>
#include <vector>
#define OK(x) do { OSStatus e_ = (x); if (e_) { printf("FAIL %s -> %d\n", #x, int(e_)); exit(1); } } while (0)
static AudioUnit au; static double sampleTime = 0;
static float play(double seconds) {
    static float L[512], R[512]; float peak = 0;
    for (int n = int(seconds * 44100 / 512); n-- > 0;) {
        struct { AudioBufferList l; AudioBuffer extra; } b; b.l.mNumberBuffers = 2; b.l.mBuffers[0] = {1, 2048, L}; b.l.mBuffers[1] = {1, 2048, R};
        AudioTimeStamp ts{}; ts.mSampleTime = sampleTime; ts.mFlags = kAudioTimeStampSampleTimeValid; AudioUnitRenderActionFlags f = 0;
        OK(AudioUnitRender(au, &f, &ts, 0, 512, &b.l)); sampleTime += 512;
        for (int i = 0; i < 512; ++i) { if (!std::isfinite(L[i])) { puts("FAIL not finite"); exit(1); } peak = std::max(peak, std::fabs(L[i])); }
    }
    return peak;
}
static WKWebView* findWeb(NSView* v) { if ([v isKindOfClass:[WKWebView class]]) return (WKWebView*)v; for (NSView* s in v.subviews) if (WKWebView* w = findWeb(s)) return w; return nil; }
static void spin(double s, bool audio) { NSDate* end = [NSDate dateWithTimeIntervalSinceNow:s]; while (end.timeIntervalSinceNow > 0) { if (audio) play(.0117); [[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.011]]; } }
int main(int argc, char** argv) { @autoreleasepool {
    NSString* dir = argc > 1 ? @(argv[1]) : @".";
    [NSApplication sharedApplication]; [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
    AudioComponentDescription d{'aumu', 'ClpT', 'Dvis', 0, 0}; AudioComponent c = AudioComponentFindNext(nullptr, &d);
    if (!c) { puts("FAIL component not found"); return 1; }
    OK(AudioComponentInstanceNew(c, &au)); OK(AudioUnitInitialize(au));
    CFArrayRef pr; UInt32 z = sizeof pr; OK(AudioUnitGetProperty(au, kAudioUnitProperty_FactoryPresets, 0, 0, &pr, &z));
    for (CFIndex i = 0; i < CFArrayGetCount(pr); ++i) {
        auto* p = (const AUPreset*)CFArrayGetValueAtIndex(pr, i); OK(AudioUnitSetProperty(au, kAudioUnitProperty_PresentPreset, 0, 0, p, sizeof *p));
        OK(MusicDeviceMIDIEvent(au, 0x90, 60, 100, 0)); float peak = play(1.5); OK(MusicDeviceMIDIEvent(au, 0x80, 60, 0, 0)); play(.5);
        printf("preset %2ld %-28s peak %.2f %s\n", long(i + 1), [(__bridge NSString*)p->presetName UTF8String], peak, peak > .02f ? "ok" : "SILENT");
    }
    // state round trip
    AudioUnitParameterValue v; OK(AudioUnitSetParameter(au, 8, 0, 0, 77, 0)); CFPropertyListRef st; z = sizeof st; OK(AudioUnitGetProperty(au, kAudioUnitProperty_ClassInfo, 0, 0, &st, &z));
    OK(AudioUnitSetParameter(au, 8, 0, 0, 5, 0)); OK(AudioUnitSetProperty(au, kAudioUnitProperty_ClassInfo, 0, 0, &st, sizeof st)); OK(AudioUnitGetParameter(au, 8, 0, 0, &v)); printf("state %s\n", std::fabs(v - 77) < .01 ? "ok" : "FAIL");
    // view
    AudioUnitCocoaViewInfo info; z = sizeof info; OK(AudioUnitGetProperty(au, kAudioUnitProperty_CocoaUI, 0, 0, &info, &z));
    NSBundle* b = [NSBundle bundleWithURL:(__bridge NSURL*)info.mCocoaAUViewBundleLocation]; Class cls = [b classNamed:(__bridge NSString*)info.mCocoaAUViewClass[0]];
    NSView* view = [(id<AUCocoaUIBase>)[cls new] uiViewForAudioUnit:au withSize:NSMakeSize(1040, 700)]; if (!view) { puts("FAIL no view"); return 1; }
    NSWindow* win = [[NSWindow alloc] initWithContentRect:view.frame styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO]; win.contentView = view; win.level = NSFloatingWindowLevel; [win orderFrontRegardless];
    AUPreset p1 = *(const AUPreset*)CFArrayGetValueAtIndex(pr, 1); OK(AudioUnitSetProperty(au, kAudioUnitProperty_PresentPreset, 0, 0, &p1, sizeof p1));
    for (int n : {45, 57, 64, 71}) OK(MusicDeviceMIDIEvent(au, 0x90, UInt32(n), 100, 0));
    spin(4, true);
    WKWebView* web = findWeb(view); __block bool done = false;
    [web evaluateJavaScript:@"JSON.stringify([P.length, $('cardTitle').textContent, live.notes, grains.length, document.fonts.check('20px \"Cilpa Mincho\"')])" completionHandler:^(id r, NSError* e) { printf("page %s\n", [[(r ?: e) description] UTF8String]); }];
    [web takeSnapshotWithConfiguration:nil completionHandler:^(NSImage* im, NSError* e) {
        if (im) { NSBitmapImageRep* rep = [NSBitmapImageRep imageRepWithData:im.TIFFRepresentation]; [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[dir stringByAppendingPathComponent:@"view.png"] atomically:YES]; puts("picture ok"); } else printf("picture FAIL %s\n", e.description.UTF8String); done = true; }];
    for (int i = 0; i < 100 && !done; ++i) spin(.05, false);
    [web evaluateJavaScript:@"setParam(ix.density, 33); send({t:'note', n:84, v:100}); 0" completionHandler:nil]; spin(.5, true);
    OK(AudioUnitGetParameter(au, 8, 0, 0, &v)); printf("page to synth %s\n", std::fabs(v - 33) < .01 ? "ok" : "FAIL");
    // frames per second while eight voices of a dense preset play
    AUPreset busy = *(const AUPreset*)CFArrayGetValueAtIndex(pr, 9); OK(AudioUnitSetProperty(au, kAudioUnitProperty_PresentPreset, 0, 0, &busy, sizeof busy));
    for (int n = 0; n < 8; ++n) OK(MusicDeviceMIDIEvent(au, 0x90, UInt32(48 + n * 4), 100, 0));
    spin(1, true); [web evaluateJavaScript:@"window.f0 = frames; window.t0f = performance.now(); 0" completionHandler:nil]; spin(3, true);
    [web evaluateJavaScript:@"((frames - f0) * 1000 / (performance.now() - t0f)).toFixed(1)" completionHandler:^(id r, NSError* e) { printf("frames per second %s\n", [[(r ?: e) description] UTF8String]); }]; spin(.3, true);
    [web evaluateJavaScript:@"randomize(); 0" completionHandler:nil]; spin(1, true); AUPreset now; z = sizeof now; OK(AudioUnitGetProperty(au, kAudioUnitProperty_PresentPreset, 0, 0, &now, &z));
    printf("randomize %s: %s\n", now.presetNumber == -1 && play(1) > .005f ? "ok" : "FAIL", [(__bridge NSString*)now.presetName UTF8String]);
    win.contentView = nil; view = nil; spin(.2, false); OK(AudioUnitUninitialize(au)); OK(AudioComponentInstanceDispose(au)); puts("done");
} return 0; }
