#define IMGUI_DEFINE_MATH_OPERATORS
#include "app.h"
#include "ds1_data.h"
#include "games/games.h"
#include "platform.h"
#include "util.h"
#include "version.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <map>
#include <numeric>

namespace {

const ImVec4 kAccent(1.00f, 0.62f, 0.25f, 1.0f);
const ImVec4 kGreen(0.45f, 0.85f, 0.45f, 1.0f);
const ImVec4 kYellow(0.95f, 0.80f, 0.35f, 1.0f);
const ImVec4 kRed(0.95f, 0.40f, 0.35f, 1.0f);

ImVec4 Argb(uint32_t c)
{
    return ImVec4(((c >> 16) & 255) / 255.0f, ((c >> 8) & 255) / 255.0f, (c & 255) / 255.0f, ((c >> 24) & 255) / 255.0f);
}

uint32_t ToArgb(const ImVec4& v)
{
    auto b = [](float f) { return (uint32_t)std::lround(std::clamp(f, 0.0f, 1.0f) * 255.0f); };
    return b(v.w) << 24 | b(v.x) << 16 | b(v.y) << 8 | b(v.z);
}

std::string Lower(std::string s)
{
    for (auto& ch : s) ch = (char)tolower((unsigned char)ch);
    return s;
}

bool Contains(const std::string& haystack, const std::string& lowerNeedle)
{
    return lowerNeedle.empty() || Lower(haystack).find(lowerNeedle) != std::string::npos;
}

void StatusDot(const ImVec4& col)
{
    float h = ImGui::GetTextLineHeight();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + h * 0.35f, p.y + h * 0.5f), h * 0.28f, ImGui::GetColorU32(col));
    ImGui::Dummy(ImVec2(h * 0.8f, h));
    ImGui::SameLine();
}

void Badge(const char* text, const ImVec4& bg)
{
    ImVec2 ts = ImGui::CalcTextSize(text);
    ImVec2 pad(6, 2);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, p + ts + pad * 2, ImGui::GetColorU32(bg), 4.0f);
    dl->AddText(p + pad, IM_COL32(20, 14, 10, 255), text);
    ImGui::Dummy(ts + pad * 2);
}

std::string SlotText(int slot)
{
    return slot >= 0 ? std::to_string(slot + 1) : std::string("?");
}

std::string CsvField(const std::string& s)
{
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += '"';
        out += c;
    }
    return out + "\"";
}

} // namespace

void App::DrawUI()
{
    Profile* active = tracker_.active();
    std::string activeKey = active ? active->key : std::string();
    if (activeKey != lastActiveKey_) {
        if (!activeKey.empty()) selectedKey_ = activeKey;   // follow the character being played
        lastActiveKey_ = activeKey;
    }

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("##root", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                    ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    UiHeader();

    bool settingsOpen = false;
    if (ImGui::BeginTabBar("tabs")) {
        if (ImGui::BeginTabItem("角色")) { UiProfilesTab(); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("设置")) { settingsOpen = true; UiSettingsTab(); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("诊断")) { UiDiagnosticsTab(); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("关于")) { UiAboutTab(); ImGui::EndTabItem(); }
        ImGui::EndTabBar();
    }
    if (!settingsOpen) overlayPreview_ = false;

    UiPopups();
    UiWelcome();
    ImGui::End();
}

void App::UiHeader()
{
    const Settings& s = store_.settings;
    Profile* active = tracker_.active();
    ImVec2 start = ImGui::GetCursorPos();

    ImGui::PushFont(fontTitle_);
    ImGui::TextColored(kAccent, "DS DEATH COUNTER");
    ImGui::PopFont();
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    if (reader_.state() == GameReader::State::NotRunning) {
        std::string tags;
        for (const GameInfo* g : AllGames()) tags += (tags.empty() ? "" : "  ·  ") + std::string(g->shortName);
        ImGui::TextDisabled("%s", tags.c_str());
    } else {
        ImGui::TextDisabled("%s", reader_.game().name);
    }

    switch (reader_.state()) {
        case GameReader::State::NotRunning:
            StatusDot(ImVec4(0.55f, 0.52f, 0.48f, 1));
            ImGui::TextDisabled("等待游戏启动…");
            ImGui::SameLine();
            if (ImGui::SmallButton("启动 Dark Souls")) LaunchGame(Utf8ToWide(s.gameExePath));
            break;
        case GameReader::State::AccessDenied:
            StatusDot(kRed);
            ImGui::TextColored(kRed, "游戏正在以管理员身份运行：请也以管理员身份启动 DS Death Counter。");
            break;
        case GameReader::State::Unsupported:
            StatusDot(kRed);
            ImGui::TextColored(kRed, "不支持此游戏版本（%s）：计数器仅支持 64 位版本。",
                               reader_.UnsupportedReason().c_str());
            break;
        case GameReader::State::Scanning:
            StatusDot(kYellow);
            if (reader_.AccessPending())
                ImGui::TextColored(kYellow, "已检测到 %s，正在%s后读取…", reader_.game().name,
                                   reader_.AccessReason().c_str());
            else
                ImGui::TextColored(kYellow, "已检测到 %s，正在准备读取…", reader_.game().name);
            break;
        case GameReader::State::Passive: {
            // The game is not opened at all (e.g. Easy Anti-Cheat): its module counts without it.
            StatusDot(kGreen);
            std::string how = reader_.module() ? reader_.module()->WithoutProcessStatus() : std::string();
            if (active)
                ImGui::Text("正在统计 %s（存档位 %s）的死亡次数 %s", active->name.c_str(), SlotText(active->slot).c_str(),
                            how.c_str());
            else
                ImGui::Text("%s：%s", reader_.game().name, how.c_str());
            ImGui::SetItemTooltip("%s.\n程序不会打开游戏进程：死亡次数可能会延迟几秒更新。",
                                  reader_.AccessReason().c_str());
            break;
        }
        case GameReader::State::Ready:
            StatusDot(kGreen);
            if (active)
                ImGui::Text("正在统计 %s（存档位 %s）的死亡次数", active->name.c_str(), SlotText(active->slot).c_str());
            else
                ImGui::Text("已连接游戏（版本 %s）。请载入角色。", reader_.VersionName().c_str());
            break;
    }
    if (GetTickCount64() < statusMessageUntil_) {
        ImGui::SameLine();
        ImGui::TextColored(kAccent, "   %s", statusMessage_.c_str());
    }
    ImVec2 end = ImGui::GetCursorPos();

    // Current character's count on the right.
    if (active) {
        std::string num = std::to_string(active->Shown());
        ImGui::PushFont(fontMid_);
        float w = ImGui::CalcTextSize(num.c_str()).x;
        ImGui::PopFont();
        float labelW = ImGui::CalcTextSize("死亡次数").x;
        float x = ImGui::GetWindowContentRegionMax().x - w - labelW - ImGui::GetStyle().ItemSpacing.x;
        ImGui::SetCursorPos(ImVec2(x, start.y));
        ImGui::PushFont(fontMid_);
        ImVec4 col = Argb(active->edited ? s.colorEdited : s.colorNormal);
        col.w = 1.0f;
        ImGui::TextColored(col, "%s", num.c_str());
        ImGui::PopFont();
        ImGui::SameLine();
        ImGui::SetCursorPosY(start.y + fontMid_->FontSize - ImGui::GetTextLineHeight());
        ImGui::TextDisabled("死亡次数");
        ImGui::SetCursorPos(end);
    }
    ImGui::Spacing();
}

// ---------------------------------------------------------------------------------------------
// Characters

void App::UiProfilesTab()
{
    if (store_.profiles.empty()) {
        ImGui::Spacing();
        ImGui::Spacing();
        ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x * 0.8f);
        ImGui::TextUnformatted("暂无角色。");
        ImGui::TextDisabled("启动游戏（%s）并载入存档：角色会自动显示在这里，"
                            "每个存档都会单独统计死亡次数。", SupportedGamesText().c_str());
        ImGui::PopTextWrapPos();
        return;
    }

    Profile* active = tracker_.active();
    std::vector<int> order(store_.profiles.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        const Profile& pa = store_.profiles[a];
        const Profile& pb = store_.profiles[b];
        bool aa = active && pa.key == active->key, ab = active && pb.key == active->key;
        if (aa != ab) return aa;
        return pa.lastSeen > pb.lastSeen;
    });
    if (!store_.Find(selectedKey_)) selectedKey_ = store_.profiles[order[0]].key;

    const Settings& s = store_.settings;
    ImGui::BeginChild("##list", ImVec2(280 * dpiScale_, 0), ImGuiChildFlags_Borders);
    ImGui::TextDisabled("存档 / 角色");
    for (int idx : order) {
        Profile& p = store_.profiles[idx];
        ImGui::PushID(p.key.c_str());
        float line = ImGui::GetTextLineHeight();
        float pad = 8.0f * dpiScale_;
        float rowH = line * 2 + pad * 1.5f;
        if (ImGui::Selectable("##row", p.key == selectedKey_, 0, ImVec2(0, rowH))) selectedKey_ = p.key;
        ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        ImDrawList* dl = ImGui::GetWindowDrawList();

        std::string count = std::to_string(p.Shown());
        ImVec2 cs = fontTitle_->CalcTextSizeA(fontTitle_->FontSize, FLT_MAX, 0.0f, count.c_str());
        ImVec4 cc = Argb(p.edited ? s.colorEdited : s.colorNormal);
        cc.w = 1.0f;
        dl->AddText(fontTitle_, fontTitle_->FontSize, ImVec2(b.x - cs.x - pad, a.y + (rowH - cs.y) * 0.5f),
                    ImGui::GetColorU32(cc), count.c_str());

        float textMaxX = b.x - cs.x - pad * 2;
        ImVec4 clip(a.x, a.y, textMaxX, b.y);
        std::string name = p.name.empty() ? "（未命名）" : p.name;
        dl->AddText(fontBold_, fontBold_->FontSize, ImVec2(a.x + pad, a.y + pad * 0.5f),
                    ImGui::GetColorU32(ImGuiCol_Text), name.c_str(), nullptr, 0.0f, &clip);
        const GameInfo& pg = GameById(p.game);
        std::string subText = std::string(pg.shortName) + (p.slot >= 0 ? "  ·  存档位 " + SlotText(p.slot) : std::string());
        if (pg.hasLevel) subText += "  ·  等级 " + std::to_string(p.soulLevel);
        if (p.ngPlus > 0) subText += "  ·  NG+" + std::to_string(p.ngPlus);
        const char* sub = subText.c_str();
        bool isActive = active && active->key == p.key;
        float subX = a.x + pad;
        if (isActive) {
            dl->AddCircleFilled(ImVec2(subX + line * 0.3f, a.y + pad * 0.5f + line * 1.5f), line * 0.22f, ImGui::GetColorU32(kGreen));
            subX += line * 0.8f;
        }
        dl->AddText(fontUi_, fontUi_->FontSize, ImVec2(subX, a.y + pad * 0.5f + line),
                    ImGui::GetColorU32(ImGuiCol_TextDisabled), sub, nullptr, 0.0f, &clip);
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##detail", ImVec2(0, 0), ImGuiChildFlags_None);
    if (Profile* sel = store_.Find(selectedKey_)) UiProfileDetail(*sel);
    ImGui::EndChild();
}

void App::UiProfileDetail(Profile& p)
{
    const Settings& s = store_.settings;
    Profile* active = tracker_.active();
    bool isActive = active && active->key == p.key;

    ImGui::PushFont(fontTitle_);
    ImGui::TextUnformatted(p.name.empty() ? "（未命名）" : p.name.c_str());
    ImGui::PopFont();
    if (isActive) {
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kGreen, "\xE2\x97\x8F 正在游戏中");
    }
    std::string cycle = p.ngPlus > 0 ? "周目+" + std::to_string(p.ngPlus) : std::string("周目");
    std::string level = GameById(p.game).hasLevel ? "  ·  等级 " + std::to_string(p.soulLevel) : std::string();
    std::string slot = p.slot >= 0 ? "  ·  存档位 " + SlotText(p.slot) : std::string();
    ImGui::TextDisabled("%s%s%s  ·  %s  ·  游戏时间 %s", GameById(p.game).name, slot.c_str(),
                        level.c_str(), cycle.c_str(), FormatPlayTime(p.playTimeMs).c_str());
    ImGui::TextDisabled("首次记录：%s  ·  最近游玩：%s", p.firstSeen.c_str(), p.lastSeen.c_str());

    ImVec4 col = Argb(p.edited ? s.colorEdited : s.colorNormal);
    col.w = 1.0f;
    ImGui::PushFont(fontBig_);
    ImGui::TextColored(col, "%d", p.Shown());
    ImGui::PopFont();
    ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::Dummy(ImVec2(0, fontBig_->FontSize * 0.15f));
    ImGui::PushFont(fontMid_);
    ImGui::TextUnformatted("死亡次数");
    ImGui::PopFont();
    if (p.edited) {
        Badge("已手动调整", Argb(s.colorEdited | 0xFF000000));
        ImGui::TextDisabled("游戏计数：%d  ·  手动调整：%+d", p.gameDeaths, p.offset);
    } else {
        ImGui::TextDisabled(GameById(p.game).countsItself ? "由程序统计（游戏本身没有死亡计数器）"
                                                          : "读取游戏内的死亡计数");
    }
    ImGui::EndGroup();

    if (ImGui::Button("编辑计数…")) {
        openEditCount_ = true;
        editCountValue_ = p.Shown();
    }
    if (p.edited) {
        ImGui::SameLine();
        if (ImGui::Button("恢复游戏原始计数")) {
            p.offset = 0;
            p.edited = false;
            store_.Save();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("导出 CSV…")) ExportCsv(p);
    ImGui::SameLine();
    if (ImGui::Button("删除角色…")) openDeleteProfile_ = true;

    if (p.baseDeaths > 0) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("计数器首次识别此角色前已死亡 %d 次：这些次数会计入总数，但不会出现在死亡明细中。",
                            p.baseDeaths);
        ImGui::PopTextWrapPos();
    }

    ImGui::Spacing();
    if (ImGui::BeginTabBar("detailTabs")) {
        char label[64];
        snprintf(label, sizeof(label), "死亡记录（%d）###deaths", (int)p.deaths.size());
        if (ImGui::BeginTabItem(label)) { UiDeathTable(p); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("按区域")) { UiStatsTable(p, false); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("按原因")) { UiStatsTable(p, true); ImGui::EndTabItem(); }
        ImGui::EndTabBar();
    }
}

void App::UiDeathTable(Profile& p)
{
    ImGui::SetNextItemWidth(300 * dpiScale_);
    ImGui::InputTextWithHint("##filter", "按区域、复活点或死亡原因筛选…", &deathFilter_);
    ImGui::SameLine();
    ImGui::TextDisabled("点击死亡原因进行编辑 · 右键单击记录查看更多选项");

    const GameInfo& game = GameById(p.game);
    std::string needle = Lower(deathFilter_);
    std::vector<int> rows;
    for (int i = (int)p.deaths.size() - 1; i >= 0; --i) {
        const DeathRecord& r = p.deaths[i];
        if (Contains(r.area, needle) || Contains(r.cause, needle) || Contains(game.bonfireName(r.bonfire), needle))
            rows.push_back(i);
    }
    if (p.deaths.empty()) {
        ImGui::Spacing();
        ImGui::TextDisabled("尚无死亡记录。愿火焰庇佑你。");
        return;
    }

    int64_t deleteId = 0;
    ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_BordersOuterH |
                            ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp;
    if (ImGui::BeginTable("deaths", 6, flags)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 56 * dpiScale_);
        ImGui::TableSetupColumn("日期 / 时间", ImGuiTableColumnFlags_WidthFixed, 150 * dpiScale_);
        ImGui::TableSetupColumn("区域", ImGuiTableColumnFlags_WidthStretch, 2.2f);
        ImGui::TableSetupColumn(game.checkpointLabel, ImGuiTableColumnFlags_WidthStretch, 1.6f);
        ImGui::TableSetupColumn("原因", ImGuiTableColumnFlags_WidthStretch, 1.6f);
        ImGui::TableSetupColumn("游戏时间", ImGuiTableColumnFlags_WidthFixed, 100 * dpiScale_);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin((int)rows.size());
        while (clipper.Step()) {
            for (int ri = clipper.DisplayStart; ri < clipper.DisplayEnd; ++ri) {
                DeathRecord& r = p.deaths[rows[ri]];
                ImGui::PushID((int)r.id);
                ImGui::TableNextRow();
                if (r.untracked) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));

                ImGui::TableSetColumnIndex(0);
                std::string num = r.gameCount > 0 ? std::to_string(r.gameCount) : "-";
                ImGui::Selectable(num.c_str(), false, ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap);
                if (ImGui::BeginPopupContextItem("rowMenu")) {
                    if (ImGui::MenuItem("编辑死亡原因")) {
                        editRecordId_ = r.id; editingArea_ = false; editBuffer_ = r.cause; openEditRecord_ = true;
                    }
                    if (ImGui::MenuItem("编辑区域")) {
                        editRecordId_ = r.id; editingArea_ = true; editBuffer_ = r.area; openEditRecord_ = true;
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("删除此记录")) deleteId = r.id;
                    ImGui::EndPopup();
                }

                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(r.time.c_str());

                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(r.area.c_str());
                if (r.mapId) {
                    char id[24];
                    snprintf(id, sizeof(id), "m%02u_%02u_%02u_%02u", r.mapId >> 24, (r.mapId >> 16) & 0xFF,
                             (r.mapId >> 8) & 0xFF, r.mapId & 0xFF);
                    if (r.hasPos)
                        ImGui::SetItemTooltip("地图 %s  ·  坐标 %.1f, %.1f, %.1f", id, r.x, r.y, r.z);
                    else
                        ImGui::SetItemTooltip("地图 %s", id);
                } else if (r.hasPos) {
                    ImGui::SetItemTooltip("地图 m%02d_%02d  ·  坐标 %.1f, %.1f, %.1f", r.mapArea, r.mapBlock, r.x, r.y, r.z);
                }

                ImGui::TableSetColumnIndex(3);
                std::string bonfire = game.bonfireName(r.bonfire);
                if (bonfire.empty() && r.bonfire > 0) bonfire = "#" + std::to_string(r.bonfire);
                ImGui::TextUnformatted(bonfire.empty() ? "-" : bonfire.c_str());

                ImGui::TableSetColumnIndex(4);
                bool emptyCause = r.cause.empty();
                if (emptyCause) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                std::string causeLabel = (emptyCause ? std::string("设置…") : r.cause) + "##cause";
                if (ImGui::Selectable(causeLabel.c_str())) {
                    editRecordId_ = r.id; editingArea_ = false; editBuffer_ = r.cause; openEditRecord_ = true;
                }
                if (emptyCause) ImGui::PopStyleColor();
                if (!r.untracked && !r.cause.empty() && !r.causeEdited)
                    ImGui::SetItemTooltip("自动检测（点击可修正）");

                ImGui::TableSetColumnIndex(5);
                ImGui::TextUnformatted(r.untracked ? "-" : FormatPlayTime(r.playTimeMs).c_str());

                if (r.untracked) ImGui::PopStyleColor();
                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    }

    if (deleteId) {
        p.deaths.erase(std::remove_if(p.deaths.begin(), p.deaths.end(), [&](const DeathRecord& r) { return r.id == deleteId; }),
                       p.deaths.end());
        store_.Save();
    }
}

void App::UiStatsTable(Profile& p, bool byCause)
{
    std::map<std::string, int> counts;
    int total = 0;
    auto group = GameById(p.game).areaGroup;   // e.g. Elden Ring: open world tiles by region
    for (const auto& r : p.deaths) {
        if (r.untracked) continue;
        std::string key = byCause ? (r.cause.empty() ? "（未设置原因）" : r.cause)
                                  : (r.area.empty() ? "未知" : group ? group(r.area) : r.area);
        ++counts[key];
        ++total;
    }
    if (total == 0) {
        ImGui::Spacing();
        ImGui::TextDisabled("目前还没有包含详细信息的死亡记录。");
        return;
    }
    std::vector<std::pair<std::string, int>> sorted(counts.begin(), counts.end());
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.second > b.second; });

    if (ImGui::BeginTable("stats", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY |
                                      ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn(byCause ? "原因" : "区域", ImGuiTableColumnFlags_WidthStretch, 3.0f);
        ImGui::TableSetupColumn("死亡次数", ImGuiTableColumnFlags_WidthFixed, 70 * dpiScale_);
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthStretch, 2.0f);
        ImGui::TableHeadersRow();
        for (const auto& [name, n] : sorted) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(name.c_str());
            ImGui::TableSetColumnIndex(1);
            ImGui::Text("%d", n);
            ImGui::TableSetColumnIndex(2);
            char pct[16];
            snprintf(pct, sizeof(pct), "%.0f%%", 100.0f * n / total);
            ImGui::ProgressBar((float)n / total, ImVec2(-FLT_MIN, 0), pct);
        }
        ImGui::EndTable();
    }
}

// ---------------------------------------------------------------------------------------------
// Popups

void App::UiPopups()
{
    const float wrap = 460 * dpiScale_;

    if (openEditCount_) { ImGui::OpenPopup("编辑死亡计数"); openEditCount_ = false; }
    ImGui::SetNextWindowSize(ImVec2(wrap + 40 * dpiScale_, 0));
    if (ImGui::BeginPopupModal("编辑死亡计数", nullptr, ImGuiWindowFlags_NoResize)) {
        Profile* p = store_.Find(selectedKey_);
        if (!p) {
            ImGui::CloseCurrentPopup();
        } else {
            ImGui::Text("角色：%s", p->name.c_str());
            ImGui::Text("游戏读取的计数：%d", p->gameDeaths);
            ImGui::SetNextItemWidth(180 * dpiScale_);
            if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
            ImGui::InputInt("新的计数", &editCountValue_);
            editCountValue_ = std::max(0, editCountValue_);
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextDisabled("程序仍会正常读取游戏数据：之后的死亡次数会从你设置的数字开始累加。"
                                "手动调整期间，程序会显示提示，"
                                "悬浮计数会使用“已手动调整”的颜色。");
            ImGui::PopTextWrapPos();
            if (ImGui::Button("保存", ImVec2(120 * dpiScale_, 0)) || ImGui::IsKeyPressed(ImGuiKey_Enter)) {
                p->offset = editCountValue_ - p->gameDeaths;
                p->edited = p->offset != 0;
                store_.Save();
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("取消", ImVec2(120 * dpiScale_, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
                ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (openDeleteProfile_) { ImGui::OpenPopup("删除角色"); openDeleteProfile_ = false; }
    ImGui::SetNextWindowSize(ImVec2(wrap + 40 * dpiScale_, 0));
    if (ImGui::BeginPopupModal("删除角色", nullptr, ImGuiWindowFlags_NoResize)) {
        Profile* p = store_.Find(selectedKey_);
        if (!p) {
            ImGui::CloseCurrentPopup();
        } else {
            ImGui::PushTextWrapPos(0.0f);
            ImGui::Text("确定删除角色“%s”及其全部死亡记录吗？", p->name.c_str());
            ImGui::TextDisabled("这只会删除本程序保存的数据（不会修改游戏存档）。如果再次载入该"
                                "角色，它会重新出现在列表中，但不会恢复历史记录。");
            ImGui::PopTextWrapPos();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.15f, 0.12f, 1));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.72f, 0.20f, 0.15f, 1));
            bool del = ImGui::Button("删除", ImVec2(120 * dpiScale_, 0));
            ImGui::PopStyleColor(2);
            if (del) {
                std::string key = p->key;
                store_.profiles.erase(std::remove_if(store_.profiles.begin(), store_.profiles.end(),
                                                     [&](const Profile& q) { return q.key == key; }),
                                      store_.profiles.end());
                selectedKey_.clear();
                store_.Save();
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("取消", ImVec2(120 * dpiScale_, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
                ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (openEditRecord_) { ImGui::OpenPopup("编辑记录"); openEditRecord_ = false; }
    ImGui::SetNextWindowSize(ImVec2(wrap + 40 * dpiScale_, 0));
    if (ImGui::BeginPopupModal("编辑记录", nullptr, ImGuiWindowFlags_NoResize)) {
        Profile* p = store_.Find(selectedKey_);
        DeathRecord* r = nullptr;
        if (p)
            for (auto& d : p->deaths)
                if (d.id == editRecordId_) r = &d;
        if (!r) {
            ImGui::CloseCurrentPopup();
        } else {
            if (r->gameCount > 0) ImGui::Text(editingArea_ ? "死亡区域 #%d" : "死亡原因 #%d", r->gameCount);
            else ImGui::TextUnformatted(editingArea_ ? "死亡区域" : "死亡原因");
            if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
            ImGui::SetNextItemWidth(-FLT_MIN);
            bool enter = ImGui::InputTextWithHint("##edit", editingArea_ ? "发生在哪里？" : "是什么导致了死亡？", &editBuffer_,
                                                  ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::TextDisabled("建议：");
            ImGui::BeginChild("##sugg", ImVec2(0, 220 * dpiScale_), ImGuiChildFlags_Borders);
            const GameInfo& game = GameById(p->game);
            const auto& list = editingArea_ ? game.allMapNames() : game.causeSuggestions();
            bool exact = std::find(list.begin(), list.end(), editBuffer_) != list.end();
            std::string needle = exact ? std::string() : Lower(editBuffer_);
            for (const auto& sug : list) {
                if (!Contains(sug, needle)) continue;
                if (ImGui::Selectable(sug.c_str(), sug == editBuffer_)) editBuffer_ = sug;
            }
            ImGui::EndChild();
            if (ImGui::Button("保存", ImVec2(120 * dpiScale_, 0)) || enter) {
                if (editingArea_) {
                    r->area = editBuffer_;
                } else {
                    r->cause = editBuffer_;
                    r->causeEdited = true;
                }
                store_.Save();
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("取消", ImVec2(120 * dpiScale_, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape))
                ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void App::UiWelcome()
{
    Settings& s = store_.settings;
    if (s.firstRunDone) return;
    static bool triedDetect = false;
    if (!triedDetect) {
        triedDetect = true;
        if (s.gameExePath.empty()) s.gameExePath = WideToUtf8(FindSteamGameExe());
    }
    if (!ImGui::IsPopupOpen("欢迎")) ImGui::OpenPopup("欢迎");
    ImGui::SetNextWindowSize(ImVec2(640 * dpiScale_, 0));
    if (ImGui::BeginPopupModal("欢迎", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoTitleBar)) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::PushFont(fontTitle_);
        ImGui::TextColored(kAccent, "欢迎使用 DS Death Counter");
        ImGui::PopFont();
        ImGui::Text("它会统计你在 %s 中的死亡次数（每个存档 / 角色单独统计），"
                    "并将计数显示在游戏画面上方。程序只读取游戏内存，不会修改任何内容。", SupportedGamesText().c_str());

        ImGui::SeparatorText("1. 关联游戏");
        if (!s.gameExePath.empty()) {
            ImGui::TextColored(kGreen, "已找到游戏：");
            ImGui::TextDisabled("%s", s.gameExePath.c_str());
        } else {
            ImGui::TextColored(kYellow, "未能自动找到游戏安装位置。");
        }
        if (ImGui::Button("浏览选择 DarkSoulsRemastered.exe…")) {
            std::wstring f = BrowseForExe(hwnd_, Utf8ToWide(s.gameExePath));
            if (!f.empty()) s.gameExePath = WideToUtf8(f);
        }
        ImGui::TextDisabled("此路径仅用于“启动 Dark Souls”按钮；计数器会自动识别"
                            "已经运行的游戏。");

        ImGui::SeparatorText("2. 始终运行");
        ImGui::Checkbox("随 Windows 启动，并最小化到系统托盘（推荐）", &s.startWithWindows);
        ImGui::TextDisabled("这样每次启动支持的游戏时，程序都会自动开始统计死亡次数，"
                            "无需每次手动打开本程序。");

        ImGui::SeparatorText("3. 游戏悬浮显示");
        ImGui::TextUnformatted("计数会显示在游戏画面的角落。请使用窗口模式或无边框窗口模式，"
                               "这两种模式下悬浮显示最稳定（全屏模式下可能无法显示）。"
                               "随时按 Ctrl+Shift+D 显示 / 隐藏悬浮计数。");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        if (ImGui::Button("开始使用", ImVec2(160 * dpiScale_, 0))) {
            s.firstRunDone = true;
            SetAutostart(s.startWithWindows);
            store_.Save();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

// ---------------------------------------------------------------------------------------------
// Settings / diagnostics / about

void App::UiSettingsTab()
{
    Settings& s = store_.settings;
    bool changed = false;
    ImGui::BeginChild("##settings", ImVec2(0, 0));
    ImGui::PushItemWidth(320 * dpiScale_);
    ImGui::PushTextWrapPos(760 * dpiScale_);

    ImGui::SeparatorText("游戏关联");
    ImGui::TextDisabled("游戏（%s）运行时，计数器会自动检测。", SupportedGamesText().c_str());
    std::string path = s.gameExePath.empty() ? std::string("（未设置）") : s.gameExePath;
    ImGui::InputText("游戏可执行文件", &path, ImGuiInputTextFlags_ReadOnly);
    if (ImGui::Button("浏览…")) {
        std::wstring f = BrowseForExe(hwnd_, Utf8ToWide(s.gameExePath));
        if (!f.empty()) { s.gameExePath = WideToUtf8(f); changed = true; }
    }
    ImGui::SameLine();
    if (ImGui::Button("从 Steam 检测")) {
        std::wstring f = FindSteamGameExe();
        if (!f.empty()) { s.gameExePath = WideToUtf8(f); changed = true; }
        statusMessage_ = f.empty() ? "未找到 Steam 游戏安装目录" : "已在 Steam 中找到游戏";
        statusMessageUntil_ = GetTickCount64() + 4000;
    }
    ImGui::SameLine();
    if (ImGui::Button("启动 Dark Souls")) LaunchGame(Utf8ToWide(s.gameExePath));

    if (ImGui::Checkbox("随 Windows 启动（最小化到系统托盘）", &s.startWithWindows)) {
        SetAutostart(s.startWithWindows);
        changed = true;
    }
    changed |= ImGui::Checkbox("关闭窗口后，计数器仍在系统托盘中运行", &s.closeToTray);
    if (ImGui::Checkbox("快捷键 Ctrl+Shift+D 显示 / 隐藏悬浮计数", &s.hotkeyEnabled)) {
        RegisterOverlayHotkey();
        changed = true;
    }

    ImGui::SeparatorText("悬浮计数");
    changed |= ImGui::Checkbox("在游戏画面上显示死亡计数", &s.overlayEnabled);
    changed |= ImGui::Checkbox("仅当游戏处于前台时显示", &s.overlayOnlyWhenFocused);
    changed |= ImGui::Checkbox("在游戏主菜单中隐藏", &s.overlayHideInMenu);
    changed |= ImGui::Checkbox("显示角色名称", &s.overlayShowName);
    changed |= ImGui::InputText("数字前显示的文字", &s.overlayLabel);

    static const char* fonts[] = { "Georgia", "Times New Roman", "Palatino Linotype", "Book Antiqua", "Garamond",
                                   "Segoe UI", "Trebuchet MS", "Arial Black", "Impact", "Consolas" };
    if (ImGui::BeginCombo("字体", s.overlayFont.c_str())) {
        for (const char* f : fonts)
            if (ImGui::Selectable(f, s.overlayFont == f)) { s.overlayFont = f; changed = true; }
        ImGui::EndCombo();
    }
    changed |= ImGui::InputText("其他已安装字体", &s.overlayFont);
    changed |= ImGui::Checkbox("粗体", &s.overlayBold);
    changed |= ImGui::SliderFloat("大小", &s.overlayFontSize, 12.0f, 140.0f, "%.0f px");
    changed |= ImGui::Checkbox("根据游戏分辨率缩放（以 1080p 为基准）", &s.overlayScaleWithGame);
    static const char* anchors[] = { "左上角", "右上角", "左下角",
                                     "右下角" };
    changed |= ImGui::Combo("位置", &s.overlayAnchor, anchors, IM_ARRAYSIZE(anchors));
    changed |= ImGui::SliderInt("水平偏移", &s.overlayOffsetX, 0, 1200, "%d px");
    changed |= ImGui::SliderInt("垂直偏移", &s.overlayOffsetY, 0, 1000, "%d px");
    changed |= ImGui::SliderFloat("描边", &s.overlayOutline, 0.0f, 10.0f, "%.1f px");

    ImGuiColorEditFlags cf = ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf;
    ImVec4 cn = Argb(s.colorNormal), ce = Argb(s.colorEdited), co = Argb(s.colorOutline);
    if (ImGui::ColorEdit4("普通状态颜色", &cn.x, cf)) { s.colorNormal = ToArgb(cn); changed = true; }
    if (ImGui::ColorEdit4("手动调整后的计数颜色", &ce.x, cf)) { s.colorEdited = ToArgb(ce); changed = true; }
    if (ImGui::ColorEdit4("描边颜色", &co.x, cf)) { s.colorOutline = ToArgb(co); changed = true; }

    ImGui::Checkbox("立即预览悬浮计数", &overlayPreview_);
    ImGui::SameLine();
    ImGui::Checkbox("模拟手动调整状态", &previewAsEdited_);
    ImGui::TextDisabled("游戏运行时，预览会显示在游戏窗口上方；游戏未运行时，则显示在当前显示器上。");

    ImGui::SeparatorText("游戏窗口");
    ImGui::TextDisabled("悬浮计数是独立窗口，会显示在游戏上方。游戏使用"
                        "窗口或无边框窗口模式时可正常显示；全屏模式下可能不显示或闪烁，具体取决于 Windows 和显卡驱动。");
    // While the game must not be touched (anti-cheat) the app doesn't change its window either.
    bool passive = reader_.state() == GameReader::State::Passive;
    ImGui::BeginDisabled(!gameHwnd_ || passive);
    if (ImGui::Button("将游戏窗口设为无边框（窗口化全屏）")) {
        bool ok = MakeWindowBorderless(gameHwnd_);
        statusMessage_ = ok ? "已调整游戏窗口" : "无法调整游戏窗口";
        statusMessageUntil_ = GetTickCount64() + 4000;
    }
    ImGui::EndDisabled();
    if (passive)
        ImGui::TextDisabled("程序未访问游戏时此功能不可用（%s）：请在游戏中启用“无边框窗口”"
                            "模式。", reader_.AccessReason().c_str());
    ImGui::TextDisabled("请将游戏设置为与显示器分辨率相同的窗口模式，然后点击上方按钮。"
                        "此操作只调整窗口边框，不会修改游戏内部内容。");

    ImGui::SeparatorText("OBS（直播）");
    ImGui::TextDisabled("OBS 的“游戏采集”和“窗口采集”无法捕获悬浮计数。若要在"
                        "直播中显示计数，程序会将文字写入文件，再由 OBS 的文本源自动读取。");
    changed |= ImGui::Checkbox("将死亡计数写入文本文件供 OBS 使用", &s.obsTextEnabled);
    changed |= ImGui::InputText("OBS 显示文本", &s.obsTextFormat);
    ImGui::TextDisabled("{mortes} 代表死亡次数，{nome} 代表角色名称。");
    std::wstring obsPath = ObsTextPath();
    std::string obsPathUtf8 = WideToUtf8(obsPath);
    ImGui::SetNextItemWidth(560 * dpiScale_);
    ImGui::InputText("文件路径", &obsPathUtf8, ImGuiInputTextFlags_ReadOnly);
    if (ImGui::Button("选择文件…")) {
        std::wstring f = BrowseSaveTxt(hwnd_, obsPath);
        if (f.size() > 4 && _wcsicmp(f.c_str() + f.size() - 4, L".txt") == 0) {
            s.obsTextPath = WideToUtf8(f);
            changed = true;
        } else if (!f.empty()) {
            statusMessage_ = "请选择 .txt 文件";
            statusMessageUntil_ = GetTickCount64() + 4000;
        }
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(s.obsTextPath.empty());
    if (ImGui::Button("使用默认路径")) { s.obsTextPath.clear(); changed = true; }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("打开文件夹")) OpenFolder(obsPath.substr(0, obsPath.find_last_of(L'\\')));
    ImGui::SameLine();
    if (ImGui::Button("复制路径")) ImGui::SetClipboardText(obsPathUtf8.c_str());
    if (!s.obsTextEnabled)
        ImGui::TextDisabled("预览：%s", ObsText().c_str());
    else if (obsWriteFailed_)
        ImGui::TextColored(kRed, "无法写入文件。请检查文件夹是否存在，或选择其他文件。");
    else
        ImGui::TextColored(kGreen, "正在写入：%s", ObsText().c_str());
    ImGui::TextUnformatted("OBS 使用方法：");
    ImGui::TextDisabled("1. 启用上方选项。\n"
                        "2. 在 OBS 的“来源”中点击 +，选择“文本（GDI+）”。\n"
                        "3. 勾选“从文件读取”，选择上方文件（或粘贴复制的路径）。\n"
                        "4. 字体、颜色和描边在 OBS 中调整。每次死亡后，文本都会自动更新。");

    ImGui::SeparatorText("数据");
    if (ImGui::Button("打开数据文件夹")) OpenFolder(GetAppDataDir());
    ImGui::SameLine();
    ImGui::TextDisabled("%s", WideToUtf8(store_.FilePath()).c_str());

    ImGui::PopTextWrapPos();
    ImGui::PopItemWidth();
    ImGui::EndChild();
    if (changed) store_.MarkDirty();
}

void App::UiDiagnosticsTab()
{
    std::string t = reader_.DiagnosticsText();
    char b[512];
    if (tracker_.hasSnapshot()) {
        const GameSnapshot& s = tracker_.snapshot();
        snprintf(b, sizeof(b),
                 "\n角色已载入：%s | 位于游戏世界：%s\n名称：%s | 存档位：%d | 游戏死亡次数：%d | 游戏时间：%s | 周目：%d | 等级：%d\n",
                 s.charLoaded ? "是" : "否", s.inWorld ? "是" : "否", WideToUtf8(s.name).c_str(), s.saveSlot,
                 s.deaths, FormatPlayTime(s.playTimeMs).c_str(), s.ngPlus, s.soulLevel);
        t += b;
        std::string map = !s.areaName.empty() ? s.areaName : s.mapArea >= 0 ? Ds1MapName(s.mapArea, s.mapBlock) : "?";
        snprintf(b, sizeof(b), "地图：0x%08X -> m%02d_%02d (%s)\n最后使用的复活点：%d (%s)\n生命值：%d | 坐标：%s%.2f, %.2f, %.2f\n",
                 s.mapRaw, s.mapArea, s.mapBlock, map.c_str(), s.lastBonfire, GameById(s.game).bonfireName(s.lastBonfire).c_str(),
                 s.hp, s.hasPos ? "" : "（不可用）", s.pos.x, s.pos.y, s.pos.z);
        t += b;
        t += "Boss 血条：";
        for (int i = 0; i < GameSnapshot::kBossSlots; ++i) {
            int id = s.bossNameId[i];
            std::string name = id > 0 ? Ds1BossBarName(id) : std::string();
            snprintf(b, sizeof(b), " [%d] %s%s%s", i, id > 0 ? std::to_string(id).c_str() : "-",
                     name.empty() ? "" : " ", name.c_str());
            t += b;
        }
        t += "\n";
    }
    Profile* p = tracker_.active();
    t += "\n当前角色：" + (p ? p->key : std::string("无")) + "\n";
    t += "数据文件：" + WideToUtf8(store_.FilePath()) + "\n";
    t += std::string("DS Death Counter ") + DSDC_VERSION_STRING + "\n";

    ImGui::TextDisabled("技术信息：用于排查程序问题。");
    ImGui::SameLine();
    if (ImGui::SmallButton("复制")) ImGui::SetClipboardText(t.c_str());
    ImGui::InputTextMultiline("##diag", &t, ImVec2(-FLT_MIN, -FLT_MIN), ImGuiInputTextFlags_ReadOnly);
}

void App::UiAboutTab()
{
    ImGui::BeginChild("##about", ImVec2(0, 0));
    ImGui::PushTextWrapPos(780 * dpiScale_);
    ImGui::PushFont(fontTitle_);
    ImGui::Text("DS Death Counter %s", DSDC_VERSION_STRING);
    ImGui::PopFont();
    ImGui::TextDisabled("适用于 %s 的死亡计数器，支持游戏悬浮显示。开源软件（MIT 许可证）。", SupportedGamesText().c_str());
    if (ImGui::Button("项目 GitHub 页面")) OpenFolder(Utf8ToWide(DSDC_REPO_URL));
    ImGui::SameLine();
    if (ImGui::Button("下载最新版本")) OpenFolder(Utf8ToWide(std::string(DSDC_REPO_URL) + "/releases"));

    ImGui::SeparatorText("AI 辅助开发");
    ImGui::TextUnformatted("创意、需求和游戏内测试：MatheusMuzzi。代码、内存地址研究"
                           "和文档：Claude（Anthropic 的 Claude Opus 5.5），使用 Claude Code 编写。项目页面"
                           "详细介绍了本程序的开发过程。");

    ImGui::SeparatorText("工作原理");
    ImGui::BulletText("程序读取游戏为每个角色保存的死亡计数。因此"
                      "计数不会丢失：关闭游戏后计数暂停，再次启动游戏时会从之前的数值继续。");
    ImGui::BulletText("每个存档 / 角色都有独立的死亡计数和死亡记录。");
    ImGui::BulletText("死亡时，程序会记录时间、所在地图以及最后使用的篝火。"
                      "如果屏幕上出现 Boss 血条，死亡原因会记为该 Boss；如果检测到明显坠落，"
                      "则记为“坠落”。其他原因（普通敌人、陷阱等）可在列表中自行填写。");
    ImGui::BulletText("编辑计数只会改变本程序显示的数字，不会修改游戏内的计数。");

    ImGui::SeparatorText("为什么不容易导致封禁");
    ImGui::BulletText("程序只读取游戏内存，使用的是 LiveSplit 和 DSDeaths 等自动分段工具采用的相同技术，"
                      "社区已使用多年。程序不会写入数据、注入 DLL，也不会修改游戏文件或存档。");
    ImGui::BulletText("悬浮计数是覆盖在游戏上方的独立窗口，不会向游戏内部绘制任何内容。");
    ImGui::BulletText("Dark Souls 的封禁通常与向服务器提交异常角色数据有关，"
                      "本程序不会接触这些数据。");
    ImGui::BulletText("Elden Ring：Easy Anti-Cheat 运行时，程序不会打开游戏进程，也不会读取"
                      "游戏内存。计数来自游戏每次死亡后写入的存档文件（ER0000.sl2）；该文件"
                      "只会被读取，不会被修改。只有在未启动"
                      "Easy Anti-Cheat（离线模式）时，程序才会读取游戏内存，此时计数会立即更新并显示准确的死亡区域。");

    ImGui::SeparatorText("数据");
    ImGui::TextDisabled("%s", WideToUtf8(store_.FilePath()).c_str());
    if (ImGui::Button("打开数据文件夹")) OpenFolder(GetAppDataDir());
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
}

void App::ExportCsv(const Profile& p)
{
    std::string base = p.name.empty() ? "角色" : p.name;
    for (auto& ch : base)
        if (strchr("\\/:*?\"<>|", ch)) ch = '_';
    std::wstring file = BrowseSaveCsv(hwnd_, Utf8ToWide("死亡记录_" + base + ".csv"));
    if (file.empty()) return;

    std::string out = "\xEF\xBB\xBF" "序号;日期时间;区域;最后复活点;死亡原因;游戏时间;x;y;z;是否记录\r\n";
    for (const auto& r : p.deaths) {
        char pos[96] = ";;";
        if (r.hasPos) snprintf(pos, sizeof(pos), "%.2f;%.2f;%.2f", r.x, r.y, r.z);
        out += (r.gameCount > 0 ? std::to_string(r.gameCount) : std::string()) + ";" + CsvField(r.time) + ";" +
               CsvField(r.area) + ";" + CsvField(GameById(p.game).bonfireName(r.bonfire)) + ";" + CsvField(r.cause) + ";" +
               (r.untracked ? std::string() : FormatPlayTime(r.playTimeMs)) + ";" + pos + ";" +
               (r.untracked ? "否" : "是") + "\r\n";
    }
    bool ok = WriteFileAtomic(file, out);
    statusMessage_ = ok ? "CSV 已导出" : "无法保存 CSV 文件";
    statusMessageUntil_ = GetTickCount64() + 4000;
}
