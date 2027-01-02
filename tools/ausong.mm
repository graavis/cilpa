// Saves an edited sound of an installed Cilpa Audio Unit the way a song does, or opens one and compares every setting.
//   ausong <type code> save|open <file>     The type code is Clpa for an installed Cilpa, ClpT for build.sh's test copy.
// Build: clang++ -std=c++17 -fobjc-arc tools/ausong.mm -o ausong -framework AudioToolbox -framework Foundation
#import <AudioToolbox/AudioToolbox.h>
#import <Foundation/Foundation.h>
#include <cmath>
#define OK(x) do { OSStatus e_ = (x); if (e_) { printf("FAIL %s -> %d\n", #x, int(e_)); return 1; } } while (0)
int main(int argc, char** argv) { @autoreleasepool {
    if (argc < 4 || strlen(argv[1]) != 4) return 2;
    AudioComponentDescription d{'aumu', OSType(argv[1][0] << 24 | argv[1][1] << 16 | argv[1][2] << 8 | argv[1][3]), 'Dvis', 0, 0}; AudioComponent c = AudioComponentFindNext(nullptr, &d); if (!c) { puts("FAIL not found"); return 1; }
    CFStringRef name = nullptr; AudioComponentCopyName(c, &name); UInt32 version = 0; AudioComponentGetVersion(c, &version); printf("%s, version %u.%u.%u\n", [(__bridge NSString*)name UTF8String], version >> 16, version >> 8 & 255, version & 255);
    AudioUnit au; OK(AudioComponentInstanceNew(c, &au)); OK(AudioUnitInitialize(au)); const bool save = !strcmp(argv[2], "save"); NSString* file = @(argv[3]);
    AudioUnitParameterID ids[256]; UInt32 z = sizeof ids; OK(AudioUnitGetProperty(au, kAudioUnitProperty_ParameterList, 0, 0, ids, &z)); const int n = int(z / sizeof *ids);
    auto values = [&] { NSMutableArray* a = [NSMutableArray new]; for (int i = 0; i < n; ++i) { float v = 0; AudioUnitGetParameter(au, ids[i], 0, 0, &v); [a addObject:@(v)]; } return a; };
    auto preset = [&] { AUPreset p{}; UInt32 s = sizeof p; AudioUnitGetProperty(au, kAudioUnitProperty_PresentPreset, 0, 0, &p, &s); return [NSString stringWithFormat:@"%d %@", int(p.presetNumber), (__bridge NSString*)p.presetName]; };
    if (save) {
        CFArrayRef list; z = sizeof list; OK(AudioUnitGetProperty(au, kAudioUnitProperty_FactoryPresets, 0, 0, &list, &z)); AUPreset p = *(const AUPreset*)CFArrayGetValueAtIndex(list, 7); OK(AudioUnitSetProperty(au, kAudioUnitProperty_PresentPreset, 0, 0, &p, sizeof p));
        for (int i = 1; i < n; i += 3) { AudioUnitParameterInfo q; z = sizeof q; OK(AudioUnitGetProperty(au, kAudioUnitProperty_ParameterInfo, 0, ids[i], &q, &z)); OK(AudioUnitSetParameter(au, ids[i], 0, 0, q.minValue + .37f * (q.maxValue - q.minValue), 0)); }
        CFPropertyListRef state; z = sizeof state; OK(AudioUnitGetProperty(au, kAudioUnitProperty_ClassInfo, 0, 0, &state, &z));
        [@{@"state": (__bridge id)state, @"values": values(), @"preset": preset()} writeToFile:file atomically:YES]; printf("saved %d settings, preset %s\n", n, preset().UTF8String); return 0;
    }
    NSDictionary* song = [NSDictionary dictionaryWithContentsOfFile:file]; NSMutableDictionary* state = [song[@"state"] mutableCopy]; if (!state) { puts("FAIL no song"); return 1; }
    state[@"subtype"] = @(d.componentSubType); // the test copy has its own type code
    CFPropertyListRef s = (__bridge CFPropertyListRef)state; OK(AudioUnitSetProperty(au, kAudioUnitProperty_ClassInfo, 0, 0, &s, sizeof s));
    NSArray *want = song[@"values"], *got = values(); int wrong = want.count != got.count; for (NSUInteger i = 0; i < MIN(want.count, got.count); ++i) { const float a = [want[i] floatValue], b = [got[i] floatValue]; if (std::fabs(a - b) > 1e-4f * (1 + std::fabs(a))) { ++wrong; printf("setting %d was %g, is %g\n", int(i), a, b); } }
    const bool same = [preset() isEqualToString:song[@"preset"]]; printf("%s %d settings compared, preset %s\n", wrong || !same ? "FAIL" : "ok  ", int(got.count), preset().UTF8String); return wrong || !same;
} }
