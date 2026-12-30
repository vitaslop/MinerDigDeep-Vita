// FW: collection (origin: total-miner-forge-vita/vita/engine_ext/vita_collection.cpp, maed-zombies-vita/src/collection_extras.cpp,
// castleminer-z-vita/vita/src/platform/collection.cpp; contract: xna-games-collection/ports/CONTRACT.md).
// The XNA Games Collection glue every game repeated: am I inside the collection, where do logs/data go, return to the dashboard,
// "game data missing" message. C++11, no exceptions/RTTI, no Game loop needed (core/ games and hand-written vitaGL games alike).
// Opt-in: nothing runs unless a game calls it. Platform calls are injectable (Ops) so the logic runs on a host.
// Saves and profile folders are NOT here: use modules/profile (xprofile.h) with the same gameId.
#pragma once
#include <string>

namespace xcoll {

// Platform calls. Any member may be null: file_exists -> false, make_dir/delay/message/pump -> skipped, load_exec -> -1,
// exit_process -> ExitApp just returns (host).
struct Ops {
    bool (*file_exists)(const char* path, void* user) = nullptr;
    void (*make_dir)(const char* path, void* user) = nullptr;
    int (*load_exec)(const char* path, void* user) = nullptr;     // >= 0 = the new process is starting
    void (*delay_us)(unsigned us, void* user) = nullptr;
    void (*exit_process)(int code, void* user) = nullptr;
    void (*log)(const char* line, void* user) = nullptr;
    // Show `text` with an OK button and return after the player closed it. Null = nothing is shown.
    void (*message)(const char* text, void* user) = nullptr;
    void* user = nullptr;
};

// The real Vita calls (stat, mkdir, sceAppMgrLoadExec, sceKernelExitProcess, sceMsgDialog). On a host: stat/mkdir only,
// load_exec = -1, message = null. `pump` (may be null) is called each frame while the message dialog runs: swap buffers there.
Ops DefaultOps(void (*pump)() = nullptr);

struct Options {
    std::string gameId;                         // folder name under root, the loader's id (required)
    std::string selfName;                       // file in appDir that marks the collection; empty = gameId + ".self"
    std::string root = "ux0:data/xcc";
    std::string appDir = "app0:";
    std::string returnPath = "app0:eboot.bin";  // what LoadExec starts to get back to the dashboard
    unsigned returnDelayUs = 10u * 1000 * 1000; // wait after a started LoadExec (TMF 10 s, CMZ 5 s)
    std::string contentDir;                     // folder that must exist, "" = no check (TMF: <dataDir>/Content)
    std::string missingMessage;                 // shown when contentDir is missing
    bool makeDirs = true;                       // create root and root/gameId when inside
};

struct State {
    bool inside = false;
    std::string dataDir;                        // root/gameId inside the collection, else the standalone dir given to Detect
    bool noReturn = false;                      // set when the player chose "turn off" in the Guide: ExitApp skips the dashboard
};

// True when appDir/selfName exists. Fills `st`. standaloneDir = dataDir outside the collection (no trailing slash needed).
bool Detect(const Options& o, const Ops& ops, const std::string& standaloneDir, State* st);

// "<root>/<gameId>" with no trailing slash (the logs and data folder inside the collection).
std::string CollectionDir(const Options& o);

// Pure path rule: join a folder and a name with exactly one '/'.
std::string Join(const std::string& dir, const std::string& name);

// Inside: true when contentDir is missing (no check configured, or standalone = false).
bool ContentMissing(const Options& o, const State& st, const Ops& ops);

// Inside and not noReturn: LoadExec(returnPath), wait returnDelayUs if it started. Returns the LoadExec result, or 0 when skipped.
int ReturnToMenu(const Options& o, const State& st, const Ops& ops);

// ReturnToMenu, then exit_process(code). Standalone: exit_process only.
void ExitApp(const Options& o, const State& st, const Ops& ops, int code);

// When the content is missing inside the collection: log, show missingMessage, ExitApp(0). Returns true if it exited/would exit.
bool RequireContent(const Options& o, const State& st, const Ops& ops);

}  // namespace xcoll
