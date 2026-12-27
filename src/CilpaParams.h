// Cilpa (alpha): parameter table and factory presets.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstring>

namespace cilpa {

enum ParamID {
    // The eight digits: tone, attack, decay, sustain level, sustain time, release, vibrato, tremolo
    P_TONE, P_ATTACK, P_DECAY, P_SUSTAIN, P_SUSTIME, P_RELEASE, P_VIBRATO, P_TREMOLO,
    // Grain
    P_DENSITY, P_SIZE, P_SHAPE, P_SPRAY, P_POSITION, P_SCAN, P_LOOPMODE, P_SCATTER, P_OCTAVES, P_REVERSE, P_SPREAD,
    // Bend
    P_DRIFT, P_WOW, P_FLUTTER, P_SAG, P_GLIDE, P_BENDRANGE,
    // Tape
    P_AGE, P_FILTER, P_HISS, P_ECHOTIME, P_ECHOSYNC, P_ECHOFB, P_ECHOMIX,
    // Space and output
    P_SPACE, P_DISTANCE, P_BODY, P_LEVEL,
    // Added in 0.2. New parameters go last, so automation written with older versions still fits.
    P_SOURCE, P_SEAM,
    kNumParams
};

enum Unit { U_INDEX, U_PERCENT, U_HZ, U_MS, U_CENTS, U_SEMI, U_DB };

struct ParamDef {
    const char* key;     // stable identifier used by the interface
    const char* name;    // host-facing name
    float min, max, def;
    Unit unit;
    bool log;
    const char* const* choices;
};

static const char* const kToneNames[] = {"Piano", "Fantasy", "Violin", "Flute", "Guitar I", "Guitar II",
                                         "Horn", "Electro I", "Electro II", "Electro III", nullptr};
static const char* const kSourceNames[] = {"Calculator", "Choir", "Zither", "Music Box", "Glass", "Felt Piano", "Reed Organ",
                                           "Bell", "Shortwave", "Rain", "Whale", "Numbers", "Dust", nullptr};
static const char* const kLoopNames[] = {"Loop", "Swing", "Once", nullptr};
static const char* const kSyncNames[] = {"Free", "1/16", "1/8", "1/8 dot", "1/4", "1/4 dot", "1/2", nullptr};

static const ParamDef kParams[kNumParams] = {
    {"tone", "Tone", 0, 9, 1, U_INDEX, false, kToneNames},
    {"attack", "Attack", 0, 9, 2, U_INDEX, false, nullptr},
    {"decay", "Decay", 0, 9, 5, U_INDEX, false, nullptr},
    {"sustain", "Sustain Level", 0, 9, 6, U_INDEX, false, nullptr},
    {"sustime", "Sustain Time", 0, 9, 5, U_INDEX, false, nullptr},
    {"release", "Release", 0, 9, 5, U_INDEX, false, nullptr},
    {"vibrato", "Vibrato", 0, 9, 2, U_INDEX, false, nullptr},
    {"tremolo", "Tremolo", 0, 9, 1, U_INDEX, false, nullptr},

    {"density", "Density", 1, 120, 22, U_HZ, true, nullptr},
    {"size", "Grain Size", 10, 800, 160, U_MS, true, nullptr},
    {"shape", "Grain Shape", 0, 100, 45, U_PERCENT, false, nullptr},
    {"spray", "Spray", 0, 100, 12, U_PERCENT, false, nullptr},
    {"position", "Position", 0, 100, 0, U_PERCENT, false, nullptr},
    {"scan", "Scan Speed", -200, 200, 60, U_PERCENT, false, nullptr},
    {"loopmode", "Loop Mode", 0, 2, 0, U_INDEX, false, kLoopNames},
    {"scatter", "Pitch Scatter", 0, 100, 8, U_CENTS, false, nullptr},
    {"octaves", "Octaves", 0, 100, 0, U_PERCENT, false, nullptr},
    {"reverse", "Reverse", 0, 100, 15, U_PERCENT, false, nullptr},
    {"spread", "Spread", 0, 100, 60, U_PERCENT, false, nullptr},

    {"drift", "Drift", 0, 100, 30, U_PERCENT, false, nullptr},
    {"wow", "Wow", 0, 100, 25, U_PERCENT, false, nullptr},
    {"flutter", "Flutter", 0, 100, 20, U_PERCENT, false, nullptr},
    {"sag", "Sag", -100, 100, 12, U_PERCENT, false, nullptr},
    {"glide", "Glide", 0, 1000, 0, U_MS, false, nullptr},
    {"bendrange", "Bend Range", 1, 24, 5, U_SEMI, false, nullptr},

    {"age", "Tape Age", 0, 100, 35, U_PERCENT, false, nullptr},
    {"filter", "Filter", 150, 18000, 7000, U_HZ, true, nullptr},
    {"hiss", "Hiss", 0, 100, 10, U_PERCENT, false, nullptr},
    {"echotime", "Echo Time", 40, 1500, 380, U_MS, true, nullptr},
    {"echosync", "Echo Sync", 0, 6, 0, U_INDEX, false, kSyncNames},
    {"echofb", "Echo Feedback", 0, 100, 45, U_PERCENT, false, nullptr},
    {"echomix", "Echo Mix", 0, 100, 25, U_PERCENT, false, nullptr},

    {"space", "Space", 0, 100, 25, U_PERCENT, false, nullptr},
    {"distance", "Space Size", 0, 100, 55, U_PERCENT, false, nullptr},
    {"body", "Body", 0, 100, 15, U_PERCENT, false, nullptr},
    {"level", "Level", -48, 6, -6, U_DB, false, nullptr},

    {"source", "Source", 0, 12, 0, U_INDEX, false, kSourceNames},
    {"seam", "Loop Melt", 0, 100, 70, U_PERCENT, false, nullptr},
};

inline float clampParam(int id, float v) {
    const ParamDef& d = kParams[id];
    if (!(v == v)) v = d.def;
    v = v < d.min ? d.min : (v > d.max ? d.max : v);
    return d.unit == U_INDEX ? std::floor(v + 0.5f) : v;
}

struct PresetValue { int id; float v; };
enum Group { G_PADS, G_KEYS, G_PLUCKS, G_BASS, G_PERC, G_FX, kNumGroups };
static const char* const kGroupNames[kNumGroups] = {"Pads", "Keys", "Plucks", "Bass", "Percussive", "Noise & FX"};

struct Preset {
    Group group;
    const char* title;     // the title-card name, also the host-facing name
    const char* line;      // the small second line on the card
    const char* code;      // eight digits
    PresetValue v[32];     // changes from the defaults, ended by id -1
};

#define END_ {-1, 0}
// Songs remember a preset by its place in this list, so new ones go at the end.
// Menus show them by group.
static const Preset kPresets[] = {
    {G_PADS, "A Cruel Angel's Tape", "the projector is still warm", "12565521",
        {{P_LEVEL, -6}, END_}},
    {G_PADS, "Tape Left in the Sun", "every note leans", "34674631",
        {{P_DENSITY, 14}, {P_SIZE, 340}, {P_SPRAY, 20}, {P_SCAN, 35}, {P_DRIFT, 55}, {P_WOW, 58}, {P_FLUTTER, 24}, {P_SAG, 34},
         {P_AGE, 58}, {P_FILTER, 3200}, {P_HISS, 22}, {P_SPACE, 34}, {P_BODY, 25}, {P_LEVEL, -9}, END_}},
    {G_FX, "Moth Calculator", "wings against the display", "10434452",
        {{P_DENSITY, 46}, {P_SIZE, 42}, {P_SHAPE, 18}, {P_SPRAY, 34}, {P_SCAN, 80}, {P_SCATTER, 14}, {P_OCTAVES, 34}, {P_REVERSE, 30},
         {P_SPREAD, 95}, {P_FLUTTER, 62}, {P_WOW, 18}, {P_ECHOMIX, 34}, {P_ECHOFB, 58}, {P_SPACE, 30}, {P_BODY, 0}, {P_LEVEL, -4}, END_}},
    {G_PADS, "Sea of Orange", "nobody has a shape here", "35796820",
        {{P_DENSITY, 26}, {P_SIZE, 640}, {P_SHAPE, 55}, {P_SPRAY, 62}, {P_POSITION, 30}, {P_SCAN, 8}, {P_LOOPMODE, 1}, {P_SCATTER, 13},
         {P_OCTAVES, 24}, {P_REVERSE, 50}, {P_SPREAD, 100}, {P_DRIFT, 44}, {P_WOW, 34}, {P_FLUTTER, 8}, {P_SAG, 8}, {P_AGE, 28},
         {P_FILTER, 4200}, {P_HISS, 12}, {P_ECHOMIX, 28}, {P_ECHOFB, 62}, {P_ECHOTIME, 720}, {P_SPACE, 62}, {P_DISTANCE, 88}, {P_BODY, 0}, {P_LEVEL, -11}, END_}},
    {G_KEYS, "Pocket Piano, 1981", "batteries included", "00453200",
        {{P_DENSITY, 34}, {P_SIZE, 90}, {P_SPRAY, 1}, {P_SCAN, 100}, {P_LOOPMODE, 2}, {P_SCATTER, 2}, {P_REVERSE, 0}, {P_SPREAD, 25},
         {P_DRIFT, 12}, {P_WOW, 12}, {P_FLUTTER, 8}, {P_SAG, 4}, {P_AGE, 18}, {P_FILTER, 11000}, {P_HISS, 4}, {P_ECHOMIX, 10}, {P_SPACE, 12}, {P_BODY, 70}, {P_LEVEL, -2}, END_}},
    {G_KEYS, "Instrument Landing", "second verse, slower", "61575541",
        {{P_DENSITY, 18}, {P_SIZE, 260}, {P_SPRAY, 10}, {P_SCAN, 70}, {P_DRIFT, 40}, {P_WOW, 44}, {P_FLUTTER, 30}, {P_SAG, 48}, {P_GLIDE, 90},
         {P_AGE, 46}, {P_FILTER, 3800}, {P_ECHOMIX, 30}, {P_ECHOSYNC, 5}, {P_SPACE, 26}, {P_BODY, 45}, {P_LEVEL, -6}, END_}},
    {G_PLUCKS, "Paper Loop", "cut, turned over, joined", "40342310",
        {{P_DENSITY, 11}, {P_SIZE, 120}, {P_SHAPE, 8}, {P_SPRAY, 6}, {P_SCAN, 130}, {P_LOOPMODE, 1}, {P_SCATTER, 5}, {P_OCTAVES, 12}, {P_REVERSE, 45},
         {P_WOW, 30}, {P_SAG, 18}, {P_ECHOMIX, 42}, {P_ECHOFB, 66}, {P_ECHOSYNC, 3}, {P_BODY, 0}, {P_LEVEL, -5}, END_}},
    {G_FX, "Your Name in Static", "tune slowly", "90675532",
        {{P_DENSITY, 60}, {P_SIZE, 34}, {P_SHAPE, 30}, {P_SPRAY, 80}, {P_SCAN, 22}, {P_SCATTER, 26}, {P_OCTAVES, 18}, {P_REVERSE, 50}, {P_SPREAD, 100},
         {P_FLUTTER, 48}, {P_AGE, 82}, {P_FILTER, 5200}, {P_HISS, 44}, {P_SPACE, 40}, {P_BODY, 0}, {P_LEVEL, -6}, END_}},
    {G_BASS, "Low Sun Bass", "one key at a time", "50574210",
        {{P_DENSITY, 40}, {P_SIZE, 110}, {P_SPRAY, 0}, {P_SCAN, 60}, {P_SCATTER, 2}, {P_REVERSE, 0}, {P_SPREAD, 10}, {P_DRIFT, 18}, {P_WOW, 14}, {P_FLUTTER, 10},
         {P_SAG, 22}, {P_GLIDE, 60}, {P_AGE, 50}, {P_FILTER, 1500}, {P_HISS, 6}, {P_ECHOMIX, 4}, {P_SPACE, 5}, {P_BODY, 75}, {P_LEVEL, -2}, END_}},
    {G_PADS, "Choir of Small Machines", "all of them awake", "24787730",
        {{P_DENSITY, 34}, {P_SIZE, 420}, {P_SPRAY, 44}, {P_POSITION, 22}, {P_SCAN, 14}, {P_LOOPMODE, 1}, {P_SCATTER, 17}, {P_OCTAVES, 14}, {P_REVERSE, 40}, {P_SPREAD, 100},
         {P_DRIFT, 36}, {P_WOW, 22}, {P_FLUTTER, 14}, {P_AGE, 24}, {P_FILTER, 5600}, {P_ECHOMIX, 18}, {P_SPACE, 56}, {P_DISTANCE, 80}, {P_BODY, 0}, {P_LEVEL, -11}, END_}},
    {G_PERC, "Flickering Hallway", "count the lamps", "80464349",
        {{P_SEAM, 30}, {P_DENSITY, 9}, {P_SIZE, 75}, {P_SHAPE, 4}, {P_SPRAY, 25}, {P_SCAN, 100}, {P_SCATTER, 6}, {P_OCTAVES, 40}, {P_SPREAD, 90}, {P_FLUTTER, 70}, {P_WOW, 20},
         {P_AGE, 44}, {P_ECHOMIX, 46}, {P_ECHOFB, 72}, {P_ECHOTIME, 210}, {P_SPACE, 44}, {P_DISTANCE, 70}, {P_BODY, 0}, {P_LEVEL, -2}, END_}},
    {G_PADS, "Backwards Summer", "the tide goes out first", "33685720",
        {{P_DENSITY, 12}, {P_SIZE, 480}, {P_SHAPE, 92}, {P_SPRAY, 16}, {P_POSITION, 70}, {P_SCAN, -50}, {P_REVERSE, 100}, {P_DRIFT, 38}, {P_WOW, 40}, {P_SAG, -20},
         {P_AGE, 40}, {P_FILTER, 4600}, {P_ECHOMIX, 34}, {P_ECHOFB, 55}, {P_SPACE, 48}, {P_DISTANCE, 74}, {P_BODY, 0}, {P_LEVEL, -7}, END_}},
    {G_PADS, "Weather Report, Channel 4", "clouds, then a melody", "13685641",
        {{P_DENSITY, 20}, {P_SIZE, 230}, {P_SPRAY, 18}, {P_SCAN, 40}, {P_SCATTER, 11}, {P_DRIFT, 62}, {P_WOW, 46}, {P_FLUTTER, 34}, {P_SAG, 20}, {P_AGE, 68},
         {P_FILTER, 2600}, {P_HISS, 30}, {P_ECHOMIX, 20}, {P_SPACE, 30}, {P_BODY, 35}, {P_LEVEL, -9}, END_}},
    {G_PLUCKS, "Glass Abacus", "it adds up to rain", "70323410",
        {{P_DENSITY, 28}, {P_SIZE, 26}, {P_SHAPE, 5}, {P_SPRAY, 40}, {P_SCAN, 60}, {P_SCATTER, 4}, {P_OCTAVES, 65}, {P_SPREAD, 100}, {P_DRIFT, 14}, {P_WOW, 10}, {P_FLUTTER, 10},
         {P_AGE, 12}, {P_FILTER, 12000}, {P_HISS, 0}, {P_ECHOMIX, 40}, {P_ECHOFB, 60}, {P_ECHOSYNC, 3}, {P_SPACE, 50}, {P_DISTANCE, 72}, {P_BODY, 0}, {P_LEVEL, -2}, END_}},
    {G_KEYS, "Power Cut", "hold the key, then let go", "60476651",
        {{P_DENSITY, 30}, {P_SIZE, 180}, {P_SPRAY, 8}, {P_SCAN, 50}, {P_DRIFT, 30}, {P_WOW, 30}, {P_FLUTTER, 26}, {P_SAG, 100}, {P_AGE, 60}, {P_FILTER, 4000},
         {P_ECHOMIX, 26}, {P_SPACE, 28}, {P_BODY, 40}, {P_LEVEL, -7}, END_}},
    {G_PADS, "The End of the Loop", "omedetou", "17896930",
        {{P_DENSITY, 18}, {P_SIZE, 760}, {P_SHAPE, 60}, {P_SPRAY, 35}, {P_POSITION, 45}, {P_SCAN, 0}, {P_SCATTER, 9}, {P_OCTAVES, 38}, {P_REVERSE, 50}, {P_SPREAD, 100},
         {P_DRIFT, 50}, {P_WOW, 52}, {P_FLUTTER, 16}, {P_SAG, 60}, {P_AGE, 52}, {P_FILTER, 3000}, {P_HISS, 20}, {P_ECHOMIX, 40}, {P_ECHOFB, 78}, {P_ECHOTIME, 940},
         {P_SPACE, 60}, {P_DISTANCE, 95}, {P_BODY, 10}, {P_LEVEL, -11}, END_}},
    {G_PADS, "Davis Super Cool", "summer camp, reel two", "24687631",
        {{P_SOURCE, 6}, {P_DENSITY, 16}, {P_SIZE, 420}, {P_SHAPE, 48}, {P_SPRAY, 14}, {P_SCAN, 35}, {P_SCATTER, 7}, {P_REVERSE, 20}, {P_SPREAD, 75}, {P_DRIFT, 48}, {P_WOW, 62}, {P_FLUTTER, 22}, {P_SAG, 26}, {P_GLIDE, 45},
         {P_AGE, 60}, {P_FILTER, 2300}, {P_HISS, 20}, {P_ECHOMIX, 24}, {P_ECHOFB, 48}, {P_ECHOSYNC, 5}, {P_SPACE, 32}, {P_DISTANCE, 60}, {P_BODY, 48}, {P_SEAM, 85}, {P_LEVEL, -8}, END_}},
    {G_PLUCKS, "Zither Swallowed by Birds", "midsummer, 4 a.m.", "40766610",
        {{P_SOURCE, 2}, {P_DENSITY, 58}, {P_SIZE, 55}, {P_SHAPE, 12}, {P_SPRAY, 38}, {P_SCAN, 90}, {P_SCATTER, 6}, {P_OCTAVES, 72}, {P_REVERSE, 30}, {P_SPREAD, 100}, {P_FLUTTER, 58}, {P_WOW, 22},
         {P_AGE, 18}, {P_FILTER, 13000}, {P_HISS, 6}, {P_ECHOMIX, 38}, {P_ECHOFB, 62}, {P_ECHOSYNC, 3}, {P_SPACE, 48}, {P_DISTANCE, 70}, {P_BODY, 0}, {P_LEVEL, -6}, END_}},
    {G_FX, "Counting Station", "seven, seven, seagull", "91666520",
        {{P_SOURCE, 11}, {P_DENSITY, 13}, {P_SIZE, 210}, {P_SPRAY, 5}, {P_SCAN, 55}, {P_SCATTER, 3}, {P_REVERSE, 0}, {P_SPREAD, 40}, {P_DRIFT, 50}, {P_WOW, 50}, {P_FLUTTER, 40}, {P_SAG, 26},
         {P_AGE, 78}, {P_FILTER, 4200}, {P_HISS, 40}, {P_ECHOMIX, 30}, {P_ECHOFB, 60}, {P_ECHOTIME, 460}, {P_SPACE, 26}, {P_BODY, 12}, {P_LEVEL, -6}, END_}},
    {G_FX, "Music Box in a Dryer", "warranty void", "00667700",
        {{P_SOURCE, 3}, {P_DENSITY, 90}, {P_SIZE, 30}, {P_SHAPE, 6}, {P_SPRAY, 70}, {P_SCAN, 200}, {P_SCATTER, 60}, {P_OCTAVES, 60}, {P_REVERSE, 50}, {P_SPREAD, 100}, {P_DRIFT, 70}, {P_WOW, 78}, {P_FLUTTER, 80},
         {P_AGE, 30}, {P_FILTER, 12000}, {P_ECHOMIX, 50}, {P_ECHOFB, 80}, {P_ECHOTIME, 95}, {P_SPACE, 36}, {P_BODY, 0}, {P_LEVEL, -6}, END_}},
    {G_PADS, "Leviathan Lullaby", "it hums back", "35886830",
        {{P_SOURCE, 10}, {P_DENSITY, 16}, {P_SIZE, 720}, {P_SHAPE, 55}, {P_SPRAY, 30}, {P_SCAN, 25}, {P_LOOPMODE, 1}, {P_SCATTER, 10}, {P_OCTAVES, 34}, {P_REVERSE, 40}, {P_SPREAD, 100}, {P_DRIFT, 60}, {P_WOW, 46}, {P_SAG, 62}, {P_GLIDE, 420},
         {P_AGE, 40}, {P_FILTER, 3600}, {P_ECHOMIX, 40}, {P_ECHOFB, 74}, {P_ECHOTIME, 1100}, {P_SPACE, 70}, {P_DISTANCE, 98}, {P_BODY, 14}, {P_LEVEL, -13}, END_}},
    {G_PERC, "Breakbeat Dentist", "open wide", "80337700",
        {{P_SOURCE, 12}, {P_DENSITY, 16}, {P_SIZE, 62}, {P_SHAPE, 2}, {P_SPRAY, 58}, {P_SCAN, 100}, {P_SCATTER, 0}, {P_OCTAVES, 30}, {P_REVERSE, 35}, {P_SPREAD, 80}, {P_DRIFT, 0}, {P_WOW, 8}, {P_FLUTTER, 30}, {P_SAG, 45},
         {P_AGE, 66}, {P_FILTER, 15000}, {P_HISS, 10}, {P_ECHOMIX, 34}, {P_ECHOFB, 70}, {P_ECHOSYNC, 1}, {P_SPACE, 12}, {P_BODY, 0}, {P_LEVEL, 0}, END_}},
    {G_FX, "Cathedral.exe Has Stopped", "send report?", "72686640",
        {{P_SOURCE, 7}, {P_DENSITY, 7}, {P_SIZE, 800}, {P_SHAPE, 96}, {P_SPRAY, 55}, {P_SCAN, -120}, {P_SCATTER, 22}, {P_OCTAVES, 50}, {P_REVERSE, 85}, {P_SPREAD, 100}, {P_DRIFT, 66}, {P_WOW, 60}, {P_SAG, -70},
         {P_AGE, 72}, {P_FILTER, 6000}, {P_ECHOMIX, 44}, {P_ECHOFB, 82}, {P_ECHOTIME, 640}, {P_SPACE, 66}, {P_DISTANCE, 94}, {P_BODY, 0}, {P_LEVEL, -10}, END_}},
    {G_FX, "Rain Learns to Sing", "in unison, eventually", "35796620",
        {{P_SOURCE, 9}, {P_DENSITY, 44}, {P_SIZE, 90}, {P_SHAPE, 20}, {P_SPRAY, 50}, {P_SCAN, 60}, {P_SCATTER, 4}, {P_OCTAVES, 40}, {P_SPREAD, 100}, {P_DRIFT, 20}, {P_WOW, 20}, {P_AGE, 10}, {P_FILTER, 14000}, {P_HISS, 0},
         {P_ECHOMIX, 45}, {P_ECHOFB, 68}, {P_ECHOTIME, 300}, {P_SPACE, 64}, {P_DISTANCE, 86}, {P_BODY, 30}, {P_LEVEL, -11}, END_}},
    {G_FX, "Eleven Broken Radios", "one of them knows", "92667755",
        {{P_SOURCE, 8}, {P_DENSITY, 110}, {P_SIZE, 48}, {P_SHAPE, 40}, {P_SPRAY, 88}, {P_SCAN, 160}, {P_LOOPMODE, 1}, {P_SCATTER, 100}, {P_OCTAVES, 66}, {P_REVERSE, 50}, {P_SPREAD, 100}, {P_DRIFT, 90}, {P_WOW, 70}, {P_FLUTTER, 88}, {P_SAG, 80},
         {P_AGE, 90}, {P_FILTER, 7000}, {P_HISS, 50}, {P_ECHOMIX, 40}, {P_ECHOFB, 84}, {P_ECHOTIME, 70}, {P_SPACE, 40}, {P_BODY, 0}, {P_LEVEL, -4}, END_}},
    {G_KEYS, "Night Shift Piano", "the vending machine joins in", "02676420",
        {{P_SOURCE, 5}, {P_DENSITY, 20}, {P_SIZE, 280}, {P_SHAPE, 25}, {P_SPRAY, 9}, {P_SCAN, 80}, {P_SCATTER, 5}, {P_OCTAVES, 6}, {P_REVERSE, 10}, {P_DRIFT, 46}, {P_WOW, 48}, {P_FLUTTER, 22}, {P_SAG, 24},
         {P_AGE, 56}, {P_FILTER, 3400}, {P_HISS, 24}, {P_ECHOMIX, 22}, {P_SPACE, 34}, {P_BODY, 0}, {P_LEVEL, -7}, END_}},
    {G_PADS, "Reeds Under Ice", "breathe in, wait", "64886710",
        {{P_SOURCE, 6}, {P_DENSITY, 24}, {P_SIZE, 540}, {P_SHAPE, 52}, {P_SPRAY, 26}, {P_SCAN, 20}, {P_SCATTER, 14}, {P_OCTAVES, 18}, {P_REVERSE, 40}, {P_SPREAD, 95}, {P_DRIFT, 52}, {P_WOW, 34}, {P_FLUTTER, 12}, {P_SAG, 16},
         {P_AGE, 32}, {P_FILTER, 2800}, {P_ECHOMIX, 20}, {P_SPACE, 58}, {P_DISTANCE, 84}, {P_BODY, 10}, {P_LEVEL, -11}, END_}},
    {G_FX, "Glass Animal Stampede", "mind the shelf", "70555533",
        {{P_SOURCE, 4}, {P_DENSITY, 120}, {P_SIZE, 18}, {P_SHAPE, 3}, {P_SPRAY, 64}, {P_SCAN, 180}, {P_SCATTER, 30}, {P_OCTAVES, 85}, {P_REVERSE, 40}, {P_SPREAD, 100}, {P_FLUTTER, 92}, {P_WOW, 40}, {P_SAG, -45}, {P_GLIDE, 180},
         {P_AGE, 14}, {P_FILTER, 16000}, {P_HISS, 0}, {P_ECHOMIX, 48}, {P_ECHOFB, 76}, {P_ECHOTIME, 140}, {P_SPACE, 52}, {P_DISTANCE, 76}, {P_BODY, 0}, {P_LEVEL, -4}, END_}},
    {G_PADS, "Unfamiliar Ceiling", "you have stared at it before", "35796710",
        {{P_SOURCE, 4}, {P_DENSITY, 20}, {P_SIZE, 620}, {P_SHAPE, 54}, {P_SPRAY, 20}, {P_SCAN, 18}, {P_LOOPMODE, 1}, {P_SCATTER, 6}, {P_OCTAVES, 12}, {P_REVERSE, 40}, {P_SPREAD, 100}, {P_DRIFT, 34}, {P_WOW, 36}, {P_FLUTTER, 8}, {P_SAG, 10}, {P_AGE, 26}, {P_FILTER, 3800}, {P_ECHOMIX, 22}, {P_ECHOFB, 50}, {P_SPACE, 54}, {P_DISTANCE, 86}, {P_BODY, 22}, {P_SEAM, 90}, {P_LEVEL, -11}, END_}},
    {G_PADS, "Alprazolam", "soft edges only", "14676620",
        {{P_SOURCE, 1}, {P_DENSITY, 22}, {P_SIZE, 460}, {P_SHAPE, 50}, {P_SPRAY, 12}, {P_SCAN, 22}, {P_SCATTER, 5}, {P_OCTAVES, 0}, {P_REVERSE, 25}, {P_SPREAD, 80}, {P_DRIFT, 36}, {P_WOW, 40}, {P_FLUTTER, 10}, {P_SAG, 14}, {P_AGE, 44}, {P_FILTER, 1700}, {P_HISS, 14}, {P_ECHOMIX, 14}, {P_SPACE, 36}, {P_DISTANCE, 64}, {P_BODY, 42}, {P_SEAM, 90}, {P_LEVEL, -9}, END_}},
    {G_KEYS, "Hedgehog's Dilemma", "closer, but not that close", "60867521",
        {{P_SOURCE, 6}, {P_DENSITY, 30}, {P_SIZE, 200}, {P_SPRAY, 4}, {P_SCAN, 60}, {P_SCATTER, 3}, {P_REVERSE, 0}, {P_SPREAD, 45}, {P_DRIFT, 24}, {P_WOW, 30}, {P_FLUTTER, 26}, {P_SAG, 10}, {P_AGE, 38}, {P_FILTER, 5200}, {P_HISS, 8}, {P_ECHOMIX, 12}, {P_SPACE, 24}, {P_BODY, 30}, {P_SEAM, 80}, {P_LEVEL, -7}, END_}},
    {G_KEYS, "Kaworu on Hold", "fifth in the queue", "32686631",
        {{P_DENSITY, 32}, {P_SIZE, 150}, {P_SPRAY, 3}, {P_SCAN, 70}, {P_SCATTER, 2}, {P_REVERSE, 0}, {P_SPREAD, 30}, {P_DRIFT, 34}, {P_WOW, 40}, {P_FLUTTER, 16}, {P_SAG, 26}, {P_GLIDE, 80}, {P_AGE, 42}, {P_FILTER, 4600}, {P_HISS, 12}, {P_ECHOMIX, 30}, {P_ECHOFB, 52}, {P_ECHOSYNC, 3}, {P_SPACE, 28}, {P_BODY, 55}, {P_SEAM, 85}, {P_LEVEL, -8}, END_}},
    {G_PLUCKS, "AT Field Elastic", "everybody has one", "40342310",
        {{P_SOURCE, 2}, {P_DENSITY, 36}, {P_SIZE, 70}, {P_SHAPE, 8}, {P_SPRAY, 2}, {P_SCAN, 100}, {P_LOOPMODE, 2}, {P_SCATTER, 3}, {P_REVERSE, 0}, {P_SPREAD, 50}, {P_DRIFT, 16}, {P_WOW, 18}, {P_FLUTTER, 8}, {P_SAG, 20}, {P_AGE, 24}, {P_FILTER, 9000}, {P_HISS, 2}, {P_ECHOMIX, 18}, {P_ECHOSYNC, 3}, {P_SPACE, 18}, {P_BODY, 35}, {P_LEVEL, -2}, END_}},
    {G_PLUCKS, "Toy Shop Window", "closed on Sundays", "00332410",
        {{P_SOURCE, 3}, {P_DENSITY, 26}, {P_SIZE, 110}, {P_SHAPE, 5}, {P_SPRAY, 3}, {P_SCAN, 120}, {P_LOOPMODE, 2}, {P_SCATTER, 4}, {P_OCTAVES, 14}, {P_REVERSE, 0}, {P_SPREAD, 70}, {P_DRIFT, 30}, {P_WOW, 34}, {P_FLUTTER, 12}, {P_SAG, 8}, {P_AGE, 30}, {P_FILTER, 8000}, {P_HISS, 8}, {P_ECHOMIX, 32}, {P_ECHOFB, 55}, {P_ECHOSYNC, 5}, {P_SPACE, 34}, {P_DISTANCE, 60}, {P_BODY, 15}, {P_LEVEL, 0}, END_}},
    {G_PLUCKS, "Postcard Guitar", "wish you were louder", "40453310",
        {{P_DENSITY, 40}, {P_SIZE, 80}, {P_SHAPE, 10}, {P_SPRAY, 2}, {P_SCAN, 90}, {P_LOOPMODE, 2}, {P_SCATTER, 4}, {P_REVERSE, 0}, {P_SPREAD, 40}, {P_DRIFT, 36}, {P_WOW, 44}, {P_FLUTTER, 14}, {P_SAG, 24}, {P_AGE, 48}, {P_FILTER, 3600}, {P_HISS, 14}, {P_ECHOMIX, 26}, {P_ECHOFB, 50}, {P_ECHOTIME, 420}, {P_SPACE, 24}, {P_BODY, 60}, {P_LEVEL, -5}, END_}},
    {G_PLUCKS, "Icicle Orchestra", "performing until April", "70333410",
        {{P_SOURCE, 7}, {P_DENSITY, 30}, {P_SIZE, 60}, {P_SHAPE, 4}, {P_SPRAY, 4}, {P_SCAN, 110}, {P_LOOPMODE, 2}, {P_SCATTER, 2}, {P_OCTAVES, 30}, {P_REVERSE, 0}, {P_SPREAD, 85}, {P_DRIFT, 10}, {P_WOW, 12}, {P_FLUTTER, 6}, {P_SAG, 0}, {P_AGE, 8}, {P_FILTER, 14000}, {P_HISS, 0}, {P_ECHOMIX, 34}, {P_ECHOFB, 58}, {P_ECHOSYNC, 2}, {P_SPACE, 46}, {P_DISTANCE, 74}, {P_BODY, 10}, {P_LEVEL, 0}, END_}},
    {G_PLUCKS, "Pen Pen's Harp", "kept in the second fridge", "10343310",
        {{P_DENSITY, 50}, {P_SIZE, 45}, {P_SHAPE, 6}, {P_SPRAY, 8}, {P_SCAN, 80}, {P_LOOPMODE, 2}, {P_SCATTER, 6}, {P_OCTAVES, 45}, {P_REVERSE, 0}, {P_SPREAD, 90}, {P_DRIFT, 18}, {P_WOW, 20}, {P_FLUTTER, 20}, {P_SAG, 6}, {P_AGE, 16}, {P_FILTER, 10000}, {P_HISS, 2}, {P_ECHOMIX, 30}, {P_ECHOFB, 52}, {P_ECHOSYNC, 3}, {P_SPACE, 30}, {P_BODY, 25}, {P_LEVEL, -4}, END_}},
    {G_BASS, "Terminal Dogma", "lowest floor, doors opening", "12576310",
        {{P_SOURCE, 10}, {P_DENSITY, 36}, {P_SIZE, 130}, {P_SPRAY, 1}, {P_SCAN, 40}, {P_SCATTER, 1}, {P_REVERSE, 0}, {P_SPREAD, 8}, {P_DRIFT, 12}, {P_WOW, 12}, {P_FLUTTER, 4}, {P_SAG, 18}, {P_GLIDE, 70}, {P_AGE, 36}, {P_FILTER, 1300}, {P_HISS, 2}, {P_ECHOMIX, 0}, {P_SPACE, 4}, {P_BODY, 62}, {P_SEAM, 90}, {P_LEVEL, -3}, END_}},
    {G_BASS, "Get in the Robot", "or someone else has to", "00463210",
        {{P_DENSITY, 44}, {P_SIZE, 70}, {P_SHAPE, 20}, {P_SPRAY, 0}, {P_SCAN, 70}, {P_SCATTER, 0}, {P_REVERSE, 0}, {P_SPREAD, 6}, {P_DRIFT, 8}, {P_WOW, 8}, {P_FLUTTER, 4}, {P_SAG, 52}, {P_GLIDE, 40}, {P_AGE, 40}, {P_FILTER, 1900}, {P_HISS, 0}, {P_ECHOMIX, 0}, {P_SPACE, 2}, {P_BODY, 70}, {P_LEVEL, -2}, END_}},
    {G_BASS, "Sunken Organ", "forty meters, still in tune", "62776410",
        {{P_SOURCE, 6}, {P_DENSITY, 34}, {P_SIZE, 180}, {P_SPRAY, 2}, {P_SCAN, 30}, {P_SCATTER, 2}, {P_REVERSE, 0}, {P_SPREAD, 12}, {P_DRIFT, 16}, {P_WOW, 16}, {P_FLUTTER, 6}, {P_SAG, 8}, {P_AGE, 34}, {P_FILTER, 900}, {P_HISS, 4}, {P_ECHOMIX, 0}, {P_SPACE, 8}, {P_BODY, 58}, {P_SEAM, 90}, {P_LEVEL, -4}, END_}},
    {G_BASS, "Umbilical Cable", "five minutes without it", "50565210",
        {{P_DENSITY, 60}, {P_SIZE, 48}, {P_SHAPE, 15}, {P_SPRAY, 4}, {P_SCAN, 60}, {P_SCATTER, 0}, {P_REVERSE, 0}, {P_SPREAD, 10}, {P_DRIFT, 8}, {P_WOW, 6}, {P_FLUTTER, 24}, {P_SAG, 30}, {P_GLIDE, 110}, {P_AGE, 54}, {P_FILTER, 2600}, {P_HISS, 2}, {P_ECHOMIX, 4}, {P_SPACE, 2}, {P_BODY, 55}, {P_SEAM, 80}, {P_LEVEL, -4}, END_}},
    {G_BASS, "Wet Concrete", "footprints included", "50575310",
        {{P_SOURCE, 5}, {P_DENSITY, 30}, {P_SIZE, 150}, {P_SHAPE, 18}, {P_SPRAY, 2}, {P_SCAN, 50}, {P_SCATTER, 2}, {P_REVERSE, 0}, {P_SPREAD, 10}, {P_DRIFT, 20}, {P_WOW, 22}, {P_FLUTTER, 6}, {P_SAG, 22}, {P_AGE, 46}, {P_FILTER, 1100}, {P_HISS, 8}, {P_ECHOMIX, 4}, {P_SPACE, 6}, {P_BODY, 60}, {P_SEAM, 80}, {P_LEVEL, -3}, END_}},
    {G_BASS, "NERV Escalator", "nobody talks on this one", "80476313",
        {{P_DENSITY, 16}, {P_SIZE, 60}, {P_SHAPE, 6}, {P_SPRAY, 1}, {P_SCAN, 80}, {P_SCATTER, 0}, {P_REVERSE, 0}, {P_SPREAD, 14}, {P_DRIFT, 10}, {P_WOW, 10}, {P_FLUTTER, 30}, {P_SAG, 14}, {P_AGE, 50}, {P_FILTER, 2200}, {P_HISS, 2}, {P_ECHOMIX, 8}, {P_ECHOSYNC, 1}, {P_ECHOFB, 40}, {P_SPACE, 4}, {P_BODY, 30}, {P_SEAM, 80}, {P_LEVEL, 0}, END_}},
    {G_PERC, "Asuka Strikes", "first, as always", "00887100",
        {{P_SOURCE, 12}, {P_DENSITY, 30}, {P_SIZE, 90}, {P_SHAPE, 3}, {P_SPRAY, 0}, {P_SCAN, 200}, {P_SCATTER, 0}, {P_OCTAVES, 0}, {P_REVERSE, 0}, {P_SPREAD, 20}, {P_DRIFT, 0}, {P_WOW, 6}, {P_FLUTTER, 6}, {P_SAG, 0}, {P_AGE, 34}, {P_FILTER, 14000}, {P_HISS, 6}, {P_ECHOMIX, 6}, {P_ECHOSYNC, 2}, {P_SPACE, 8}, {P_BODY, 0}, {P_SEAM, 0}, {P_LEVEL, -10}, END_}},
    {G_PERC, "Liepāja Tram", "one line, all the wind", "90212100",
        {{P_DENSITY, 18}, {P_SIZE, 22}, {P_SHAPE, 2}, {P_SPRAY, 12}, {P_SCAN, 100}, {P_SCATTER, 5}, {P_OCTAVES, 35}, {P_REVERSE, 0}, {P_SPREAD, 80}, {P_DRIFT, 4}, {P_WOW, 6}, {P_FLUTTER, 20}, {P_SAG, 30}, {P_AGE, 40}, {P_FILTER, 9000}, {P_HISS, 6}, {P_ECHOMIX, 26}, {P_ECHOFB, 48}, {P_ECHOSYNC, 1}, {P_SPACE, 14}, {P_BODY, 0}, {P_SEAM, 10}, {P_LEVEL, -1}, END_}},
    {G_PERC, "Knuckles on Glass", "anybody home?", "70222100",
        {{P_SOURCE, 4}, {P_DENSITY, 12}, {P_SIZE, 34}, {P_SHAPE, 2}, {P_SPRAY, 20}, {P_SCAN, 100}, {P_SCATTER, 8}, {P_OCTAVES, 40}, {P_REVERSE, 0}, {P_SPREAD, 85}, {P_DRIFT, 4}, {P_WOW, 6}, {P_FLUTTER, 10}, {P_SAG, 60}, {P_AGE, 14}, {P_FILTER, 12000}, {P_HISS, 0}, {P_ECHOMIX, 30}, {P_ECHOFB, 50}, {P_ECHOSYNC, 3}, {P_SPACE, 24}, {P_BODY, 0}, {P_SEAM, 10}, {P_LEVEL, 1}, END_}},
    {G_PERC, "Kettle Abacus", "carry the one, drop the pan", "00322200",
        {{P_SOURCE, 7}, {P_DENSITY, 14}, {P_SIZE, 55}, {P_SHAPE, 2}, {P_SPRAY, 10}, {P_SCAN, 130}, {P_LOOPMODE, 2}, {P_SCATTER, 3}, {P_OCTAVES, 25}, {P_REVERSE, 0}, {P_SPREAD, 50}, {P_DRIFT, 4}, {P_WOW, 8}, {P_FLUTTER, 10}, {P_SAG, 75}, {P_AGE, 36}, {P_FILTER, 6500}, {P_HISS, 4}, {P_ECHOMIX, 22}, {P_ECHOFB, 46}, {P_ECHOSYNC, 2}, {P_SPACE, 16}, {P_BODY, 20}, {P_LEVEL, 3}, END_}},
    {G_PERC, "Congratulations!", "thank you, everyone", "90666300",
        {{P_SOURCE, 12}, {P_DENSITY, 48}, {P_SIZE, 26}, {P_SHAPE, 2}, {P_SPRAY, 66}, {P_SCAN, 140}, {P_SCATTER, 30}, {P_OCTAVES, 30}, {P_REVERSE, 20}, {P_SPREAD, 100}, {P_DRIFT, 0}, {P_WOW, 8}, {P_FLUTTER, 50}, {P_SAG, 0}, {P_AGE, 62}, {P_FILTER, 11000}, {P_HISS, 10}, {P_ECHOMIX, 18}, {P_ECHOFB, 40}, {P_ECHOTIME, 60}, {P_SPACE, 18}, {P_BODY, 0}, {P_SEAM, 40}, {P_LEVEL, -5}, END_}},
    {G_FX, "Pattern Blue", "not one of ours", "24787740",
        {{P_SOURCE, 10}, {P_DENSITY, 10}, {P_SIZE, 700}, {P_SHAPE, 80}, {P_SPRAY, 36}, {P_SCAN, -60}, {P_SCATTER, 18}, {P_OCTAVES, 45}, {P_REVERSE, 70}, {P_SPREAD, 100}, {P_DRIFT, 60}, {P_WOW, 54}, {P_FLUTTER, 20}, {P_SAG, 100}, {P_GLIDE, 600}, {P_AGE, 58}, {P_FILTER, 3000}, {P_HISS, 20}, {P_ECHOMIX, 40}, {P_ECHOFB, 80}, {P_ECHOTIME, 820}, {P_SPACE, 64}, {P_DISTANCE, 96}, {P_BODY, 0}, {P_LEVEL, -9}, END_}},
    {G_FX, "The Dog Ate the Tape", "and enjoyed it", "22676554",
        {{P_SOURCE, 11}, {P_DENSITY, 80}, {P_SIZE, 36}, {P_SHAPE, 30}, {P_SPRAY, 46}, {P_SCAN, -140}, {P_SCATTER, 36}, {P_OCTAVES, 30}, {P_REVERSE, 60}, {P_SPREAD, 90}, {P_DRIFT, 80}, {P_WOW, 90}, {P_FLUTTER, 95}, {P_SAG, 60}, {P_AGE, 88}, {P_FILTER, 5200}, {P_HISS, 30}, {P_ECHOMIX, 26}, {P_ECHOFB, 66}, {P_ECHOTIME, 110}, {P_SPACE, 18}, {P_BODY, 0}, {P_LEVEL, -4}, END_}},
    {G_FX, "S-DAT Track 25", "then 26, then 25 again", "75796820",
        {{P_SOURCE, 8}, {P_DENSITY, 24}, {P_SIZE, 360}, {P_SHAPE, 50}, {P_SPRAY, 40}, {P_SCAN, 30}, {P_SCATTER, 10}, {P_OCTAVES, 50}, {P_REVERSE, 40}, {P_SPREAD, 100}, {P_DRIFT, 70}, {P_WOW, 44}, {P_FLUTTER, 30}, {P_SAG, -80}, {P_AGE, 46}, {P_FILTER, 6000}, {P_HISS, 24}, {P_ECHOMIX, 44}, {P_ECHOFB, 76}, {P_ECHOTIME, 560}, {P_SPACE, 56}, {P_DISTANCE, 90}, {P_BODY, 10}, {P_LEVEL, -12}, END_}},
};
#undef END_
static const int kNumPresets = sizeof(kPresets) / sizeof(kPresets[0]);

// The order menus show: by group, and within a group as listed above.
inline int presetInMenu(int place) {
    for (int g = 0; g < kNumGroups; ++g) for (int i = 0; i < kNumPresets; ++i) if (kPresets[i].group == g && place-- == 0) return i;
    return 0;
}

inline void loadPreset(int index, float* out) {
    for (int i = 0; i < kNumParams; ++i) out[i] = kParams[i].def;
    const Preset& p = kPresets[index];
    for (int i = 0; i < 8; ++i) out[i] = float(p.code[i] - '0');
    for (const PresetValue* v = p.v; v->id >= 0; ++v) out[v->id] = clampParam(v->id, v->v);
}

inline void formatParam(int id, float v, char* out, size_t n) {
    const ParamDef& d = kParams[id];
    if (d.choices) { snprintf(out, n, "%s", d.choices[int(clampParam(id, v))]); return; }
    switch (d.unit) {
        case U_INDEX: snprintf(out, n, "%d", int(v + 0.5f)); break;
        case U_PERCENT: snprintf(out, n, "%.0f %%", v); break;
        case U_HZ: if (v >= 1000) snprintf(out, n, "%.1f kHz", v / 1000); else snprintf(out, n, v < 20 ? "%.1f Hz" : "%.0f Hz", v); break;
        case U_MS: snprintf(out, n, "%.0f ms", v); break;
        case U_CENTS: snprintf(out, n, "%.0f ct", v); break;
        case U_SEMI: snprintf(out, n, "%.0f st", v); break;
        case U_DB: snprintf(out, n, "%.1f dB", v); break;
    }
}

} // namespace cilpa
