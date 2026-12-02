// SPDX-License-Identifier: GPL-2.0-or-later
#include "config.h"

#include <utility>
#include <vector>

namespace doubao {

std::string engineSettingsJson(const DoubaoConfig &config) {
    std::string keyboardType = "pinyin";
    std::string extra;
    switch (*config.scheme) {
    case InputScheme::Pinyin: break;
    case InputScheme::Xiaohe:
        keyboardType = "shuangpin";
        extra = ",\n    \"shuangpinScheme_v3\": \"xiaohe\"";
        break;
    case InputScheme::Ziranma:
        keyboardType = "shuangpin";
        extra = ",\n    \"shuangpinScheme_v3\": \"ziranma\"";
        break;
    case InputScheme::Wubi86:
        keyboardType = "wubi";
        extra = ",\n    \"wubiScheme\": \"86\"";
        break;
    }

    // Bit values used by the engine's fuzzyFlags.
    const FuzzyConfig &fuzzy = *config.fuzzy;
    const std::pair<bool, int> bits[] = {
        {*fuzzy.zZh, 1},          {*fuzzy.cCh, 2},       {*fuzzy.sSh, 4},
        {*fuzzy.lN, 8},           {*fuzzy.fH, 16},       {*fuzzy.rL, 32},
        {*fuzzy.anAng, 64},       {*fuzzy.enEng, 128},   {*fuzzy.inIng, 256},
        {*fuzzy.ianIang, 512},    {*fuzzy.uanUang, 1024}, {*fuzzy.unOng, 2048},
        {*fuzzy.huiFei, 4096},    {*fuzzy.huangWang, 8192}, {*fuzzy.engOng, 16384},
    };
    int fuzzyFlags = 0;
    for (const auto &[on, bit] : bits) {
        if (on) {
            fuzzyFlags |= bit;
        }
    }

    std::vector<std::string> pageKeys;
    if (*config.pageCommaPeriod) {
        pageKeys.emplace_back("comma_period");
    }
    if (*config.pageMinusEqual) {
        pageKeys.emplace_back("minus_equal");
    }
    if (*config.pageBrackets) {
        pageKeys.emplace_back("brackets");
    }
    std::string pageKeyList;
    for (const auto &key : pageKeys) {
        pageKeyList += (pageKeyList.empty() ? "\"" : ", \"") + key + "\"";
    }

    auto flag = [](bool on) { return on ? "true" : "false"; };
    return std::string("{\n  \"keyboard\": {\n") +
           "    \"keyboardType_v3\": \"" + keyboardType + "\"" + extra + ",\n" +
           "    \"enableFuzzy\": " + flag(*fuzzy.enabled) + ",\n" +
           "    \"fuzzyFlags\": " + std::to_string(fuzzyFlags) + ",\n" +
           "    \"enableSmartFuzzy\": " + flag(*config.smartFuzzy) + ",\n" +
           "    \"turnPageKeys\": [" + pageKeyList + "],\n" +
           "    \"defaultTraditional\": " + flag(*config.traditional) + "\n  }\n}\n";
}

} // namespace doubao
