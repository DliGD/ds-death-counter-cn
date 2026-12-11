#include "data_store.h"
#include "games/sekiro_data.h"
#include "util.h"
#include <nlohmann/json.hpp>

using nlohmann::json;

namespace {

json ToJson(const Settings& s)
{
    return json{
        { "firstRunDone", s.firstRunDone },
        { "gameExePath", s.gameExePath },
        { "startWithWindows", s.startWithWindows },
        { "closeToTray", s.closeToTray },
        { "hotkeyEnabled", s.hotkeyEnabled },
        { "overlayEnabled", s.overlayEnabled },
        { "overlayOnlyWhenFocused", s.overlayOnlyWhenFocused },
        { "overlayHideInMenu", s.overlayHideInMenu },
        { "overlayShowName", s.overlayShowName },
        { "overlayScaleWithGame", s.overlayScaleWithGame },
        { "overlayAnchor", s.overlayAnchor },
        { "overlayOffsetX", s.overlayOffsetX },
        { "overlayOffsetY", s.overlayOffsetY },
        { "overlayFontSize", s.overlayFontSize },
        { "overlayFont", s.overlayFont },
        { "overlayBold", s.overlayBold },
        { "overlayLabel", s.overlayLabel },
        { "overlayOutline", s.overlayOutline },
        { "colorNormal", s.colorNormal },
        { "colorEdited", s.colorEdited },
        { "colorOutline", s.colorOutline },
        { "obsTextEnabled", s.obsTextEnabled },
        { "obsTextPath", s.obsTextPath },
        { "obsTextFormat", s.obsTextFormat },
    };
}

void FromJson(const json& j, Settings& s)
{
    Settings d;
    s.firstRunDone = j.value("firstRunDone", d.firstRunDone);
    s.gameExePath = j.value("gameExePath", d.gameExePath);
    s.startWithWindows = j.value("startWithWindows", d.startWithWindows);
    s.closeToTray = j.value("closeToTray", d.closeToTray);
    s.hotkeyEnabled = j.value("hotkeyEnabled", d.hotkeyEnabled);
    s.overlayEnabled = j.value("overlayEnabled", d.overlayEnabled);
    s.overlayOnlyWhenFocused = j.value("overlayOnlyWhenFocused", d.overlayOnlyWhenFocused);
    s.overlayHideInMenu = j.value("overlayHideInMenu", d.overlayHideInMenu);
    s.overlayShowName = j.value("overlayShowName", d.overlayShowName);
    s.overlayScaleWithGame = j.value("overlayScaleWithGame", d.overlayScaleWithGame);
    s.overlayAnchor = j.value("overlayAnchor", d.overlayAnchor);
    s.overlayOffsetX = j.value("overlayOffsetX", d.overlayOffsetX);
    s.overlayOffsetY = j.value("overlayOffsetY", d.overlayOffsetY);
    s.overlayFontSize = j.value("overlayFontSize", d.overlayFontSize);
    s.overlayFont = j.value("overlayFont", d.overlayFont);
    s.overlayBold = j.value("overlayBold", d.overlayBold);
    s.overlayLabel = j.value("overlayLabel", d.overlayLabel);
    s.overlayOutline = j.value("overlayOutline", d.overlayOutline);
    s.colorNormal = j.value("colorNormal", d.colorNormal);
    s.colorEdited = j.value("colorEdited", d.colorEdited);
    s.colorOutline = j.value("colorOutline", d.colorOutline);
    s.obsTextEnabled = j.value("obsTextEnabled", d.obsTextEnabled);
    s.obsTextPath = j.value("obsTextPath", d.obsTextPath);
    s.obsTextFormat = j.value("obsTextFormat", d.obsTextFormat);
}

json ToJson(const DeathRecord& r)
{
    json j{
        { "id", r.id }, { "gameCount", r.gameCount }, { "time", r.time }, { "playTimeMs", r.playTimeMs },
        { "mapArea", r.mapArea }, { "mapBlock", r.mapBlock }, { "area", r.area }, { "bonfire", r.bonfire },
        { "cause", r.cause }, { "causeEdited", r.causeEdited }, { "untracked", r.untracked },
    };
    if (r.hasPos) j["pos"] = { r.x, r.y, r.z };
    if (r.mapId) j["mapId"] = r.mapId;
    return j;
}

DeathRecord RecordFromJson(const json& j)
{
    DeathRecord r;
    r.id = j.value("id", (int64_t)0);
    r.gameCount = j.value("gameCount", 0);
    r.time = j.value("time", std::string());
    r.playTimeMs = j.value("playTimeMs", 0u);
    r.mapArea = j.value("mapArea", -1);
    r.mapBlock = j.value("mapBlock", -1);
    r.mapId = j.value("mapId", 0u);
    r.area = j.value("area", std::string());
    r.bonfire = j.value("bonfire", 0);
    r.cause = j.value("cause", std::string());
    r.causeEdited = j.value("causeEdited", false);
    r.untracked = j.value("untracked", false);
    if (j.contains("pos") && j["pos"].is_array() && j["pos"].size() == 3) {
        r.hasPos = true;
        r.x = j["pos"][0].get<float>();
        r.y = j["pos"][1].get<float>();
        r.z = j["pos"][2].get<float>();
    }
    return r;
}

json ToJson(const Profile& p)
{
    json deaths = json::array();
    for (const auto& r : p.deaths) deaths.push_back(ToJson(r));
    return json{
        { "game", p.game },
        { "key", p.key }, { "baseKey", p.baseKey }, { "name", p.name }, { "slot", p.slot },
        { "gameDeaths", p.gameDeaths }, { "baseDeaths", p.baseDeaths }, { "offset", p.offset },
        { "edited", p.edited }, { "playTimeMs", p.playTimeMs }, { "soulLevel", p.soulLevel },
        { "ngPlus", p.ngPlus }, { "firstSeen", p.firstSeen }, { "lastSeen", p.lastSeen },
        { "deaths", deaths },
    };
}

Profile ProfileFromJson(const json& j)
{
    Profile p;
    p.game = j.value("game", std::string("dsr"));
    p.key = j.value("key", std::string());
    p.baseKey = j.value("baseKey", p.key);
    p.name = j.value("name", std::string());
    p.slot = j.value("slot", -1);
    p.gameDeaths = j.value("gameDeaths", 0);
    p.baseDeaths = j.value("baseDeaths", 0);
    p.offset = j.value("offset", 0);
    p.edited = j.value("edited", false);
    p.playTimeMs = j.value("playTimeMs", 0u);
    p.soulLevel = j.value("soulLevel", 0);
    p.ngPlus = j.value("ngPlus", 0);
    p.firstSeen = j.value("firstSeen", std::string());
    p.lastSeen = j.value("lastSeen", std::string());
    if (j.contains("deaths") && j["deaths"].is_array())
        for (const auto& d : j["deaths"]) p.deaths.push_back(RecordFromJson(d));
    return p;
}

} // namespace

std::wstring DataStore::FilePath() const
{
    return GetAppDataDir() + L"\\data.json";
}

bool DataStore::Load()
{
    std::string text;
    if (!ReadWholeFile(FilePath(), text)) return false;   // first run
    try {
        json j = json::parse(text);
        if (j.contains("settings")) FromJson(j["settings"], settings);
        if (settings.overlayLabel == "Mortes: ") settings.overlayLabel = "死亡次数：";
        if (settings.obsTextFormat == "Mortes: {mortes}") settings.obsTextFormat = "死亡次数：{mortes}";
        profiles.clear();
        if (j.contains("profiles") && j["profiles"].is_array())
            for (const auto& p : j["profiles"]) profiles.push_back(ProfileFromJson(p));
        for (auto& p : profiles) {
            if (p.game == "sekiro") {
                for (auto& r : p.deaths) {
                    if (!r.causeEdited) {
                        if (r.cause == "Não registrada (contador fechado)") r.cause = "未记录（计数器关闭期间）";
                        else if (r.cause == "Queda") r.cause = "坠落";
                        else if (r.cause == "Veneno") r.cause = "中毒";
                        else if (r.cause == "Queimadura") r.cause = "灼烧";
                        else if (r.cause == "Terror") r.cause = "恐惧";
                        else if (r.cause == "Raio") r.cause = "雷电";
                        else if (r.cause == "Inimigo comum") r.cause = "普通敌人";
                        else if (r.cause == "Emboscada / grupo") r.cause = "埋伏 / 敌群";
                    }
                    if (r.area == "Hirata Estate") r.area = "平田宅邸";
                    else if (r.area == "Ashina Outskirts") r.area = "苇名城城邑";
                    else if (r.area == "Ashina Castle") r.area = "苇名城";
                    else if (r.area == "Ashina Reservoir") r.area = "苇名城贮水城区";
                    else if (r.area == "Abandoned Dungeon") r.area = "地牢";
                    else if (r.area == "Ashina Depths (Hidden Forest / Mibu Village)") r.area = "苇名之底（隐秘森林 / 水生村）";
                    else if (r.area == "Sunken Valley / Ashina Depths") r.area = "坠落之谷 / 苇名之底";
                    else if (r.area == "Senpou Temple, Mt. Kongo") r.area = "金刚山仙峰寺";
                    else if (r.area == "Fountainhead Palace") r.area = "源之宫";
                }
            }
            for (const auto& r : p.deaths) lastId_ = std::max(lastId_, r.id);
        }
        return true;
    } catch (...) {
        // Keep the unreadable file instead of overwriting it.
        std::wstring backup = FilePath() + L".corrompido-" + Utf8ToWide(std::to_string(GetTickCount64()));
        MoveFileExW(FilePath().c_str(), backup.c_str(), MOVEFILE_REPLACE_EXISTING);
        return false;
    }
}

bool DataStore::Save()
{
    json profs = json::array();
    for (const auto& p : profiles) profs.push_back(ToJson(p));
    json j{ { "format", 1 }, { "settings", ToJson(settings) }, { "profiles", profs } };
    bool ok = WriteFileAtomic(FilePath(), j.dump(1, '\t', false, json::error_handler_t::replace));
    if (ok) dirty_ = false;
    return ok;
}

Profile* DataStore::Find(const std::string& key)
{
    for (auto& p : profiles)
        if (p.key == key) return &p;
    return nullptr;
}

int64_t DataStore::NextRecordId()
{
    return ++lastId_;
}
