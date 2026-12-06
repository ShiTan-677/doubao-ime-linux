// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef FCITX5_DOUBAO_CONFIG_H
#define FCITX5_DOUBAO_CONFIG_H

#include <string>

#include <fcitx-config/configuration.h>
#include <fcitx-config/enum.h>
#include <fcitx-config/option.h>

namespace doubao {

// Settings shared with the 豆包输入法设置 window. Fcitx5's own configuration
// tool shows only the button that opens that window (settingsWindow); the rest
// are hidden there but still saved in ~/.config/fcitx5/conf/doubao.conf, which
// is the one copy both the window and the engine read. They reach the original
// engine through its settings pipe while it runs and through its config.json
// when it starts (see engineSettingsJson), and the defaults are the engine's
// defaults.

enum class InputScheme { Pinyin, Xiaohe, Ziranma, Wubi86 };
FCITX_CONFIG_ENUM_NAME(InputScheme, "全拼", "小鹤双拼", "自然码双拼", "五笔86");

FCITX_CONFIGURATION(
    FuzzyConfig,
    fcitx::HiddenOption<bool> enabled{this, "Enabled", "启用模糊音", false};
    fcitx::HiddenOption<bool> zZh{this, "Z_Zh", "z ↔ zh", true};
    fcitx::HiddenOption<bool> cCh{this, "C_Ch", "c ↔ ch", true};
    fcitx::HiddenOption<bool> sSh{this, "S_Sh", "s ↔ sh", true};
    fcitx::HiddenOption<bool> lN{this, "L_N", "l ↔ n", false};
    fcitx::HiddenOption<bool> fH{this, "F_H", "f ↔ h", false};
    fcitx::HiddenOption<bool> rL{this, "R_L", "r ↔ l", false};
    fcitx::HiddenOption<bool> anAng{this, "An_Ang", "an ↔ ang", true};
    fcitx::HiddenOption<bool> enEng{this, "En_Eng", "en ↔ eng", true};
    fcitx::HiddenOption<bool> inIng{this, "In_Ing", "in ↔ ing", true};
    fcitx::HiddenOption<bool> ianIang{this, "Ian_Iang", "ian ↔ iang", false};
    fcitx::HiddenOption<bool> uanUang{this, "Uan_Uang", "uan ↔ uang", false};
    fcitx::HiddenOption<bool> engOng{this, "Eng_Ong", "eng ↔ ong", false};
    fcitx::HiddenOption<bool> unOng{this, "Un_Ong", "un ↔ ong", false};
    fcitx::HiddenOption<bool> huiFei{this, "Hui_Fei", "hui ↔ fei", false};
    fcitx::HiddenOption<bool> huangWang{this, "Huang_Wang", "huang ↔ wang", false};);

FCITX_CONFIGURATION(
    DoubaoConfig,
    fcitx::ExternalOption settingsWindow{this, "SettingsWindow", "打开豆包输入法设置…",
                                         FCITX5_DOUBAO_SETTINGS};
    fcitx::HiddenOption<InputScheme> scheme{this, "Scheme", "输入方案", InputScheme::Pinyin};
    fcitx::HiddenOption<FuzzyConfig> fuzzy{this, "Fuzzy", "模糊音"};
    fcitx::HiddenOption<bool> smartFuzzy{this, "SmartFuzzy", "智能模糊音（自动纠正常见的音近输入）", true};
    fcitx::HiddenOption<bool> pageCommaPeriod{this, "PageCommaPeriod", "用逗号、句号翻页", true};
    fcitx::HiddenOption<bool> pageMinusEqual{this, "PageMinusEqual", "用减号、等号翻页", true};
    fcitx::HiddenOption<bool> pageBrackets{this, "PageBrackets", "用方括号翻页", true};
    fcitx::HiddenOption<bool> emoji{this, "Emoji", "Emoji 推荐", true};
    fcitx::HiddenOption<bool> kaomoji{this, "Kaomoji", "颜文字推荐", true};
    fcitx::HiddenOption<bool> traditional{this, "Traditional", "输出繁体字", false};);

// The engine's config.json "keyboard" entries for these settings, as one line
// of JSON. The same object is the patch sent to the running engine.
std::string engineSettingsJson(const DoubaoConfig &config);

} // namespace doubao

#endif
