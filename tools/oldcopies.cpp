// Finds and removes other copies of Cilpa's VST3, for the Windows installer and the Linux install script.
//   oldcopies <the copy to keep> [folder...]
// Without folders it looks where music apps look: the shared VST3 folders and every user's own.
// A copy counts as Cilpa only if the plug-in itself reports Cilpa's class ID. Its name and its folder do not matter.
// Prints a line for each copy. Exit code 0: nothing is left, 2: a copy could not be removed.
#include "pluginterfaces/base/ipluginbase.h"
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#include <userenv.h>
#else
#include <dlfcn.h>
#endif
namespace fs = std::filesystem;
using namespace Steinberg;

// The same as kCilpaUID in src/CilpaVst3.cpp.
static const TUID kId = INLINE_UID(0x43696C70, 0x61447669, 0x73416C70, 0x68615633);

static std::string text(const fs::path& p) { return p.u8string(); }

static bool isCilpa(const fs::path& file) {
    std::error_code ec; const auto size = fs::file_size(file, ec); if (ec || size > 16u << 20) return false; // every Cilpa is under 2 MB
    { // Only a file that has the first words of Cilpa's saved songs in it gets loaded, so no other maker's plug-in ever is.
        std::ifstream f(file, std::ios::binary); const std::string all((std::istreambuf_iterator<char>(f)), {});
        if (all.find("cilpa 1\nversion ") == all.npos) return false;
    }
    bool yes = false;
    auto ask = [&](void* entry) {
        IPluginFactory* factory = entry ? reinterpret_cast<IPluginFactory*(PLUGIN_API*)()>(entry)() : nullptr; if (!factory) return;
        for (int32 i = 0; i < factory->countClasses(); ++i) { PClassInfo c; if (factory->getClassInfo(i, &c) == kResultOk && !memcmp(c.cid, kId, sizeof(TUID))) yes = true; }
        factory->release();
    };
#ifdef _WIN32
    if (HMODULE m = LoadLibraryExW(file.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH)) { ask(reinterpret_cast<void*>(GetProcAddress(m, "GetPluginFactory"))); FreeLibrary(m); }
#else
    if (void* m = dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL)) { ask(dlsym(m, "GetPluginFactory")); dlclose(m); }
#endif
    return yes;
}

static bool isLink(const fs::path& p) {
#ifdef _WIN32
    const DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    std::error_code ec; return fs::is_symlink(p, ec);
#endif
}

// Plug-in files below a folder. Links are not followed any further: what they point to may be anything.
static void collect(const fs::path& dir, int depth, std::vector<fs::path>& out) {
    std::error_code ec; 
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path p = it->path(); std::error_code e;
        if (isLink(p)) {
#ifndef _WIN32
            if (p.extension() == ".vst3") out.push_back(p); // a linked copy: only the link itself would be removed
#endif
            continue;
        }
        if (fs::is_directory(p, e)) { if (depth > 0) collect(p, depth - 1, out); }
        else if (p.extension() == ".vst3" || p.extension() == ".so") out.push_back(p);
    }
}

static bool removeCopy(const fs::path& file, const fs::path& bundle) {
    std::error_code ec; fs::remove(file, ec); if (ec) return false; // first the plug-in: if it is in use, nothing else is touched
    if (bundle == file) return true;
    fs::remove_all(bundle / "Contents", ec); const bool ok = !ec;
    fs::remove(bundle, ec); // stays if somebody keeps other things in it
    return ok;
}

static std::vector<fs::path> usualFolders() {
    std::vector<fs::path> v;
#ifdef _WIN32
    PWSTR p = nullptr; if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramFilesCommonX64, 0, nullptr, &p))) v.push_back(fs::path(p) / "VST3"); CoTaskMemFree(p);
    p = nullptr; if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p))) v.push_back(fs::path(p) / "Programs/Common/VST3"); CoTaskMemFree(p);
    wchar_t users[MAX_PATH]; DWORD n = MAX_PATH; std::error_code ec;
    if (GetProfilesDirectoryW(users, &n)) for (fs::directory_iterator it(users, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) if (!isLink(it->path())) v.push_back(it->path() / "AppData/Local/Programs/Common/VST3");
#else
    if (const char* home = getenv("HOME")) v.push_back(fs::path(home) / ".vst3");
    v.push_back("/usr/lib/vst3"); v.push_back("/usr/local/lib/vst3");
#endif
    return v;
}

static int run(const std::vector<fs::path>& args) {
    if (args.empty()) { puts("usage: oldcopies <the copy to keep> [folder...]"); return 1; }
    int left = 0; std::vector<fs::path> files; const std::vector<fs::path> folders = args.size() > 1 ? std::vector<fs::path>(args.begin() + 1, args.end()) : usualFolders();
    for (auto& d : folders) collect(d, 6, files);
    for (auto& f : files) {
        std::error_code ec; if (!fs::exists(f, ec)) continue; // the same folder by another way, already done
        fs::path bundle = f; if (f.parent_path().parent_path().filename() == "Contents") bundle = f.parent_path().parent_path().parent_path();
        if (fs::equivalent(bundle, args[0], ec)) continue; // the very same copy, however it is reached
        fs::path plugin = f; if (isLink(f)) for (fs::directory_iterator it(f / "Contents/x86_64-linux", ec), end; !ec && it != end; it.increment(ec)) if (it->path().extension() == ".so") plugin = it->path();
        if (!isCilpa(plugin)) continue;
        if (removeCopy(f, bundle)) printf("removed %s\n", text(bundle).c_str()); else { printf("could not remove %s\n", text(bundle).c_str()); left = 2; }
    }
    return left;
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) { SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX); return run({argv + 1, argv + argc}); }
#else
int main(int argc, char** argv) { return run({argv + 1, argv + argc}); }
#endif
