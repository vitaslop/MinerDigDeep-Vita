// FW: achievements (port setup). See achievements_port.h.
#include <xna/achievements_port.h>
#include <xna/achievements.h>
#include <xna/achievements_ui.h>
#include <xna/backend.h>
#include <xna/collection_features.h>
#include <cstdio>

namespace xna {

bool SetupAchievements(const AchievementPort& p) {
    const auto say = [&p](const std::string& s) { if (p.log) p.log(s.c_str()); };
    if (!p.enabled) {
        Achievements::Shutdown();
        AchievementsUI::Disable();
        say("achievements: off (setting)");
        return false;
    }
    if (p.collectionFeatures >= 0) xna_collection_features_set(p.collectionFeatures);
    const bool show = xna_collection_features() != 0;  // FW: COLLECTION-FEATURE-GATE. Off: unlocks are saved, nothing else happens
    if (p.log && xna_collection_features_say()) say(std::string("collection features: ") + xna_collection_features_why());
    const bool test = p.test || p.testReset || p.testList || !p.testUnlock.empty();
    AchievementConfig c;
    c.titleId = p.titleId;
    c.titleName = p.titleName;
    c.log = p.log;
    c.popups = show;
    if (test) {
        c.profileDir = GetBackend()->ProfileDir() + "_test";
    } else if (!p.collectionId.empty()) {
        // only inside the collection: a standalone VPK of the same build keeps the shared folder
        if (FILE* self = std::fopen((p.appDir + p.collectionId + ".self").c_str(), "rb")) {
            std::fclose(self);
            c.profileDir = CollectionAchievementsDir(p.collectionRoot);
        }
    }
    if (!Achievements::InitializeFromFile(c, p.listFile)) {
        say("achievements: off (" + Achievements::LastError() + ")");
        return false;
    }
    if (p.testReset) Achievements::ResetEarned();
    Achievements::WriteDashboardFiles();
    AchievementsUIOptions o;
    o.backLabel = p.backLabel;
    o.skinDir = p.skinDir;
    o.skinRoot = p.collectionRoot;
    AchievementsUI::Enable(o);
    const AchievementCollection list = Achievements::List();
    int earned = 0;
    for (const Achievement& a : list) earned += a.IsEarned ? 1 : 0;
    say("achievements: " + std::to_string(earned) + " of " + std::to_string(list.Count()) + " earned, folder " +
        (c.profileDir.empty() ? GetBackend()->ProfileDir() : c.profileDir) + (test ? " (TEST)" : ""));
    for (size_t from = 0; from < p.testUnlock.size();) {
        size_t to = p.testUnlock.find(',', from);
        if (to == std::string::npos) to = p.testUnlock.size();
        if (to > from) Achievements::Unlock(p.testUnlock.substr(from, to - from));
        from = to + 1;
    }
    if (p.testList) Guide::ShowAchievements();
    return true;
}

}  // namespace xna
