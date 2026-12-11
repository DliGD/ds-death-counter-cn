#include "games/sekiro_data.h"

// Map ids match the Sculptor's Idol event flags (1AABNNNN -> mAA_0B), e.g. the idols of
// Ashina Castle use 1111000x and those of Ashina Reservoir 1112000x.
std::string SekiroMapName(int area, int block)
{
    switch (area * 10 + block) {
        case 100: return "平田宅邸";
        case 110: return "苇名城城邑";
        case 111: return "苇名城";
        case 112: return "苇名城贮水城区";
        case 130: return "地牢";
        case 150: return "苇名之底（隐秘森林 / 水生村）";
        case 170: return "坠落之谷 / 苇名之底";
        case 200: return "金刚山仙峰寺";
        case 250: return "源之宫";
    }
    return {};
}

std::string SekiroIdolArea(int id)
{
    if (id < 1000000 || id > 9999999) return {};
    return SekiroMapName(id / 100000, id / 10000 % 10);
}

const std::vector<std::string>& SekiroCauseSuggestions()
{
    static const std::vector<std::string> list = {
        "坠落", "中毒", "灼烧", "恐惧", "雷电", "普通敌人", "埋伏 / 敌群",
        "Boss：鬼形部", "Boss：蝴蝶夫人", "Boss：苇名弦一郎", "Boss：屏风猿猴",
        "Boss：狮子猿", "Boss：双狮子猿", "Boss：破戒僧", "Boss：大忍者猫头鹰",
        "Boss：真·破戒僧", "Boss：樱龙", "Boss：猫头鹰（义父）", "Boss：怨恨之鬼",
        "Boss：剑圣苇名一心", "Boss：永真 / 苇名一心", "Boss：巴流苇名弦一郎",
        "苇名七本枪", "赤鬼", "武士大将 山内典膳", "火牛",
        "苇名流 佐濑甚助", "蚺蛇重藏", "忍者猎人 弥山院圆真",
        "孤影众 太刀足", "孤影众 槌足", "孤影众 忌手",
        "苇名七本枪 鬼庭主马雅次", "苇名七本枪 山内式部利胜",
        "长枪足轻", "长手百足 仙云", "长手百足 麒麟", "蛇眼 白藤",
        "蛇眼 白秋", "宫之樱牛", "无首", "七面武士", "水生的凛",
        "雾隐贵人", "苇名流 水生氏成", "赤备重吉", "淤加美长老 静",
        "大色鲤", "巨型白蛇",
    };
    return list;
}

const std::vector<std::string>& SekiroAllMapNames()
{
    static const std::vector<std::string> list = [] {
        std::vector<std::string> v;
        for (int area = 10; area <= 25; ++area)
            for (int block = 0; block <= 2; ++block) {
                std::string n = SekiroMapName(area, block);
                if (!n.empty()) v.push_back(n);
            }
        return v;
    }();
    return list;
}
