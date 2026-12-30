// FW: collection (origin: total-miner-forge-vita/vita/engine_ext/vita_collection.cpp; CMZ/Maed copies for the options).
#include "xcollection.h"
#include <cstdio>
#ifdef __vita__
#include <psp2/appmgr.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/message_dialog.h>
#include <string.h>
#else
#include <sys/stat.h>
#endif

namespace xcoll {

namespace {
void Log(const Ops& ops, const char* text) {
    if (ops.log) ops.log(text, ops.user);
}
bool Exists(const Ops& ops, const std::string& p) { return ops.file_exists && ops.file_exists(p.c_str(), ops.user); }
void MakeDir(const Ops& ops, const std::string& p) {
    if (ops.make_dir) ops.make_dir(p.c_str(), ops.user);
}
}  // namespace

std::string Join(const std::string& dir, const std::string& name) {
    size_t n = dir.size();
    while (n > 0 && dir[n - 1] == '/') n--;
    size_t s = 0;
    while (s < name.size() && name[s] == '/') s++;
    if (n == 0 && dir.empty()) return name.substr(s);
    return dir.substr(0, n) + "/" + name.substr(s);
}

std::string CollectionDir(const Options& o) { return Join(o.root, o.gameId); }

bool Detect(const Options& o, const Ops& ops, const std::string& standaloneDir, State* st) {
    st->inside = false;
    st->noReturn = false;
    st->dataDir = standaloneDir;
    // an empty or path-like id could escape ux0:data/xcc/<id>: then we are never "inside"
    if (o.gameId.empty() || o.gameId.find('/') != std::string::npos || o.gameId.find('\\') != std::string::npos ||
        o.gameId.find("..") != std::string::npos)
        return false;
    const std::string self = o.selfName.empty() ? o.gameId + ".self" : o.selfName;
    // "app0:" + name stays "app0:name" (the contract's form); a folder gets one slash
    const std::string app = o.appDir.empty() ? std::string("app0:") : o.appDir;
    const char last = app[app.size() - 1];
    if (!Exists(ops, (last == ':' || last == '/') ? app + self : Join(app, self))) return false;
    st->inside = true;
    st->dataDir = CollectionDir(o);
    if (o.makeDirs) {
        MakeDir(ops, o.root);
        MakeDir(ops, st->dataDir);
    }
    return true;
}

bool ContentMissing(const Options& o, const State& st, const Ops& ops) {
    if (!st.inside || o.contentDir.empty()) return false;
    return !Exists(ops, o.contentDir);
}

int ReturnToMenu(const Options& o, const State& st, const Ops& ops) {
    if (!st.inside || st.noReturn) return 0;
    const int r = ops.load_exec ? ops.load_exec(o.returnPath.c_str(), ops.user) : -1;
    if (r >= 0) {
        if (ops.delay_us) ops.delay_us(o.returnDelayUs, ops.user);
    } else {
        char b[96];
        std::snprintf(b, sizeof b, "collection: return to menu failed 0x%08x", (unsigned)r);
        Log(ops, b);
    }
    return r;
}

void ExitApp(const Options& o, const State& st, const Ops& ops, int code) {
    ReturnToMenu(o, st, ops);
    if (ops.exit_process) ops.exit_process(code, ops.user);
}

bool RequireContent(const Options& o, const State& st, const Ops& ops) {
    if (!ContentMissing(o, st, ops)) return false;
    Log(ops, ("collection: game data missing (" + o.contentDir + ")").c_str());
    if (ops.message && !o.missingMessage.empty()) ops.message(o.missingMessage.c_str(), ops.user);
    ExitApp(o, st, ops, 0);
    return true;
}

// ---- real platform calls ------------------------------------------------------------------------------------------------
namespace {
void (*g_pump)() = nullptr;
bool RealExists(const char* p, void*) {
#ifdef __vita__
    SceIoStat s;
    return sceIoGetstat(p, &s) >= 0;
#else
    struct stat s;
    return stat(p, &s) == 0;
#endif
}
void RealMkdir(const char* p, void*) {
#ifdef __vita__
    sceIoMkdir(p, 0777);
#else
    mkdir(p, 0777);
#endif
}
#ifdef __vita__
int RealLoadExec(const char* p, void*) { return sceAppMgrLoadExec(p, nullptr, nullptr); }
void RealDelay(unsigned us, void*) { sceKernelDelayThread(us); }
void RealExit(int code, void*) { sceKernelExitProcess(code); }
void RealMessage(const char* text, void*) {
    SceMsgDialogParam p;
    sceMsgDialogParamInit(&p);
    SceMsgDialogUserMessageParam m;
    memset(&m, 0, sizeof m);
    m.buttonType = SCE_MSG_DIALOG_BUTTON_TYPE_OK;
    m.msg = (const SceChar8*)text;
    p.mode = SCE_MSG_DIALOG_MODE_USER_MSG;
    p.userMsgParam = &m;
    if (sceMsgDialogInit(&p) < 0) return;
    while (sceMsgDialogGetStatus() == SCE_COMMON_DIALOG_STATUS_RUNNING) {
        if (g_pump) g_pump(); else sceKernelDelayThread(16000);
    }
    sceMsgDialogTerm();
}
#endif
}  // namespace

Ops DefaultOps(void (*pump)()) {
    Ops o;
    g_pump = pump;
    o.file_exists = RealExists;
    o.make_dir = RealMkdir;
#ifdef __vita__
    o.load_exec = RealLoadExec;
    o.delay_us = RealDelay;
    o.exit_process = RealExit;
    o.message = RealMessage;
#endif
    return o;
}

}  // namespace xcoll
