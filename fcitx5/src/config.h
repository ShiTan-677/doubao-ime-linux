// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef FCITX5_DOUBAO_CONFIG_H
#define FCITX5_DOUBAO_CONFIG_H

#include <string>

#include <fcitx-config/configuration.h>
#include <fcitx-config/enum.h>
#include <fcitx-config/option.h>

namespace doubao {

// Settings shown in Fcitx5's configuration tool. They are handed to the
// original engine through its settings pipe while it runs and through its
// config.json when it starts (see engineSettingsJson), and the defaults are
// the engine's defaults.

enum class InputScheme { Pinyin, Xiaohe, Ziranma, Wubi86 };
FCITX_CONFIG_ENUM_NAME(InputScheme, "全拼", "小鹤双拼", "自然码双拼", "五笔86");

FCITX_CONFIGURATION(
    FuzzyConfig,
    fcitx::Option<bool> enabled{this, "Enabled", "启用模糊音", false};
    fcitx::Option<bool> zZh{this, "Z_Zh", "z ↔ zh", true};
    fcitx::Option<bool> cCh{this, "C_Ch", "c ↔ ch", true};
    fcitx::Option<bool> sSh{this, "S_Sh", "s ↔ sh", true};
    fcitx::Option<bool> lN{this, "L_N", "l ↔ n", false};
    fcitx::Option<bool> fH{this, "F_H", "f ↔ h", false};
    fcitx::Option<bool> rL{this, "R_L", "r ↔ l", false};
    fcitx::Option<bool> anAng{this, "An_Ang", "an ↔ ang", true};
    fcitx::Option<bool> enEng{this, "En_Eng", "en ↔ eng", true};
    fcitx::Option<bool> inIng{this, "In_Ing", "in ↔ ing", true};
    fcitx::Option<bool> ianIang{this, "Ian_Iang", "ian ↔ iang", false};
    fcitx::Option<bool> uanUang{this, "Uan_Uang", "uan ↔ uang", false};
    fcitx::Option<bool> engOng{this, "Eng_Ong", "eng ↔ ong", false};
    fcitx::Option<bool> unOng{this, "Un_Ong", "un ↔ ong", false};
    fcitx::Option<bool> huiFei{this, "Hui_Fei", "hui ↔ fei", false};
    fcitx::Option<bool> huangWang{this, "Huang_Wang", "huang ↔ wang", false};);

FCITX_CONFIGURATION(
    DoubaoConfig,
    fcitx::ExternalOption settingsWindow{this, "SettingsWindow", "打开豆包输入法设置…",
                                         FCITX5_DOUBAO_SETTINGS};
    fcitx::Option<InputScheme> scheme{this, "Scheme", "输入方案", InputScheme::Pinyin};
    fcitx::Option<FuzzyConfig> fuzzy{this, "Fuzzy", "模糊音"};
    fcitx::Option<bool> smartFuzzy{this, "SmartFuzzy", "智能模糊音（自动纠正常见的音近输入）", true};
    fcitx::Option<bool> pageCommaPeriod{this, "PageCommaPeriod", "用逗号、句号翻页", true};
    fcitx::Option<bool> pageMinusEqual{this, "PageMinusEqual", "用减号、等号翻页", true};
    fcitx::Option<bool> pageBrackets{this, "PageBrackets", "用方括号翻页", true};
    fcitx::Option<bool> emoji{this, "Emoji", "Emoji 推荐", true};
    fcitx::Option<bool> kaomoji{this, "Kaomoji", "颜文字推荐", true};
    fcitx::Option<bool> traditional{this, "Traditional", "输出繁体字", false};);

// The engine's config.json "keyboard" entries for these settings, as one line
// of JSON. The same object is the patch sent to the running engine.
std::string engineSettingsJson(const DoubaoConfig &config);

} // namespace doubao

#endif
