// SPDX-License-Identifier: GPL-2.0-or-later
#include "doubao.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include <fcitx-config/iniparser.h>
#include <fcitx-utils/capabilityflags.h>
#include <fcitx-utils/i18n.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx-utils/log.h>
#include <fcitx-utils/misc.h>
#include <fcitx-utils/standardpath.h>
#include <fcitx/candidatelist.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputpanel.h>
#include <fcitx/statusarea.h>
#include <fcitx/text.h>
#include <fcitx/userinterface.h>
#include <fcitx/userinterfacemanager.h>

namespace doubao {
namespace {

// Windows virtual-key codes understood by the original engine.
constexpr unsigned kVkBack = 0x08, kVkTab = 0x09, kVkReturn = 0x0D, kVkEscape = 0x1B,
                   kVkSpace = 0x20, kVkPrior = 0x21, kVkNext = 0x22, kVkEnd = 0x23,
                   kVkHome = 0x24, kVkLeft = 0x25, kVkUp = 0x26, kVkRight = 0x27,
                   kVkDown = 0x28, kVkDelete = 0x2E;

// Candidates per page shown in Fcitx. The engine's own pages hold up to six.
constexpr int kPageSize = 6;

constexpr char kConfigFile[] = "conf/doubao.conf";

// Keys the engine handles while a composition is open.
unsigned compositionVk(fcitx::KeySym sym) {
    if (sym >= FcitxKey_0 && sym <= FcitxKey_9) {
        return '0' + (sym - FcitxKey_0);
    }
    switch (sym) {
    case FcitxKey_space: return kVkSpace;
    case FcitxKey_Return: case FcitxKey_KP_Enter: return kVkReturn;
    case FcitxKey_BackSpace: return kVkBack;
    case FcitxKey_Escape: return kVkEscape;
    case FcitxKey_Tab: return kVkTab;
    case FcitxKey_Left: return kVkLeft;
    case FcitxKey_Right: return kVkRight;
    case FcitxKey_Up: return kVkUp;
    case FcitxKey_Down: return kVkDown;
    case FcitxKey_Page_Up: return kVkPrior;
    case FcitxKey_Page_Down: return kVkNext;
    case FcitxKey_Home: return kVkHome;
    case FcitxKey_End: return kVkEnd;
    case FcitxKey_Delete: return kVkDelete;
    default: return 0;
    }
}

// Unshifted punctuation; the engine maps it to Chinese punctuation itself.
unsigned punctuationVk(fcitx::KeySym sym) {
    switch (sym) {
    case FcitxKey_comma: return 0xBC;
    case FcitxKey_period: return 0xBE;
    case FcitxKey_minus: return 0xBD;
    case FcitxKey_equal: return 0xBB;
    case FcitxKey_semicolon: return 0xBA;
    case FcitxKey_apostrophe: return 0xDE;
    case FcitxKey_slash: return 0xBF;
    case FcitxKey_backslash: return 0xDC;
    case FcitxKey_bracketleft: return 0xDB;
    case FcitxKey_bracketright: return 0xDD;
    case FcitxKey_grave: return 0xC0;
    default: return 0;
    }
}

// Shifted punctuation never reaches the engine with its Shift state, so the
// Chinese forms are produced here. Symbols not listed stay ASCII.
const char *shiftedPunctuation(fcitx::KeySym sym, bool &openDouble) {
    switch (sym) {
    case FcitxKey_exclam: return "！";
    case FcitxKey_question: return "？";
    case FcitxKey_colon: return "：";
    case FcitxKey_parenleft: return "（";
    case FcitxKey_parenright: return "）";
    case FcitxKey_less: return "《";
    case FcitxKey_greater: return "》";
    case FcitxKey_underscore: return "——";
    case FcitxKey_asciicircum: return "……";
    case FcitxKey_asciitilde: return "～";
    case FcitxKey_dollar: return "￥";
    case FcitxKey_braceleft: return "「";
    case FcitxKey_braceright: return "」";
    case FcitxKey_quotedbl: return (openDouble = !openDouble) ? "”" : "“";
    default: return nullptr;
    }
}

class DoubaoCandidateWord : public fcitx::CandidateWord {
public:
    DoubaoCandidateWord(DoubaoEngine *engine, std::string text, int index)
        : CandidateWord(fcitx::Text(std::move(text))), engine_(engine), index_(index) {}
    void select(fcitx::InputContext *ic) const override {
        engine_->later(ic, DoubaoEngine::Action::Select, index_);
    }

private:
    DoubaoEngine *engine_;
    int index_;
};

// One page of the engine's candidate list. Paging and cursor moves only change
// what is shown; a chosen candidate is committed by its index in the list.
class DoubaoCandidateList : public fcitx::CandidateList,
                            public fcitx::PageableCandidateList,
                            public fcitx::CursorMovableCandidateList {
public:
    DoubaoCandidateList(DoubaoEngine *engine, fcitx::InputContext *ic,
                        const std::vector<std::string> &candidates, int page, int cursor)
        : engine_(engine), ic_(ic), total_(static_cast<int>(candidates.size())), page_(page),
          cursor_(cursor) {
        setPageable(this);
        setCursorMovable(this);
        for (int i = page_ * kPageSize; i < std::min(total_, (page_ + 1) * kPageSize); ++i) {
            words_.push_back(std::make_unique<DoubaoCandidateWord>(engine, candidates[i], i));
            labels_.emplace_back(std::to_string(i - page_ * kPageSize + 1) + ".");
        }
    }

    const fcitx::Text &label(int idx) const override { return labels_.at(idx); }
    const fcitx::CandidateWord &candidate(int idx) const override { return *words_.at(idx); }
    int size() const override { return static_cast<int>(words_.size()); }
    int cursorIndex() const override { return cursor_; }
    fcitx::CandidateLayoutHint layoutHint() const override {
        return fcitx::CandidateLayoutHint::Horizontal;
    }

    bool hasPrev() const override { return page_ > 0; }
    bool hasNext() const override { return (page_ + 1) * kPageSize < total_; }
    void prev() override { engine_->later(ic_, DoubaoEngine::Action::Page, -1); }
    void next() override { engine_->later(ic_, DoubaoEngine::Action::Page, 1); }
    bool usedNextBefore() const override { return page_ > 0; }

    void prevCandidate() override { engine_->later(ic_, DoubaoEngine::Action::Cursor, -1); }
    void nextCandidate() override { engine_->later(ic_, DoubaoEngine::Action::Cursor, 1); }

private:
    DoubaoEngine *engine_;
    fcitx::InputContext *ic_;
    int total_;
    int page_;
    int cursor_;
    std::vector<std::unique_ptr<DoubaoCandidateWord>> words_;
    std::vector<fcitx::Text> labels_;
};

std::string hostCommand() {
    if (const char *env = std::getenv("DOUBAO_ENGINE_HOST"); env && *env) {
        return env;
    }
    return FCITX5_DOUBAO_HOST;
}

std::string settingsCommand() {
    if (const char *env = std::getenv("DOUBAO_SETTINGS_WINDOW"); env && *env) {
        return env;
    }
    return FCITX5_DOUBAO_SETTINGS;
}

} // namespace

DoubaoEngine::DoubaoEngine(fcitx::Instance *instance) : instance_(instance) {
    // The engine reads the settings file when it starts, so write it first.
    fcitx::readAsIni(config_, kConfigFile);
    writeEngineSettings();
    startedTraditional_ = *config_.traditional;
    settingsAction_.setShortText("豆包输入法设置");
    settingsAction_.setLongText("打开豆包输入法设置");
    settingsAction_.setIcon("preferences-system");
    settingsAction_.connect<fcitx::SimpleAction::Activated>(
        [](fcitx::InputContext *) { fcitx::startProcess({settingsCommand()}); });
    instance_->userInterfaceManager().registerAction("doubao-settings", &settingsAction_);
    pendingTimer_ = instance_->eventLoop().addTimeEvent(
        CLOCK_MONOTONIC, 0, 0, [this](fcitx::EventSourceTime *, uint64_t) {
            runPending();
            return true;
        });
    pendingTimer_->setEnabled(false);
    host_ =std::make_unique<EngineHost>(instance_->eventLoop(), hostCommand(), [this] {
        if (auto *ic = owner_.get(); ic && composing_) {
            clear(ic);
        }
    });
}

void DoubaoEngine::setConfig(const fcitx::RawConfig &raw) {
    config_.load(raw, true);
    fcitx::safeSaveAsIni(config_, kConfigFile);
    reloadConfig();
}

void DoubaoEngine::reloadConfig() {
    fcitx::readAsIni(config_, kConfigFile);
    const bool changed = writeEngineSettings();
    // The settings window asks for a user dictionary restore by leaving a
    // backup for doubao-engine-host, which swaps it in before the next start.
    const bool restore = std::filesystem::exists(settingsDirectory() / "restore-dict.tar.gz");
    if (!changed && !restore) {
        return;
    }
    if (auto *ic = owner_.get(); ic && composing_) {
        clear(ic);
    }
    // The running engine takes changes through its settings pipe, except for
    // traditional output, which it reads only when it starts.
    if (!restore && *config_.traditional == startedTraditional_ &&
        host_->updateSettings(engineSettingsJson(config_))) {
        return;
    }
    startedTraditional_ = *config_.traditional;
    host_->restart();
}

std::filesystem::path DoubaoEngine::settingsDirectory() {
    return std::filesystem::path(fcitx::StandardPath::global().userDirectory(
               fcitx::StandardPath::Type::Config)) /
           "doubao-ime-linux";
}

// Writes the engine's share of the settings where doubao-engine-host merges
// them into the engine's config.json before the engine starts. Returns
// whether they changed.
bool DoubaoEngine::writeEngineSettings() {
    namespace fs = std::filesystem;
    const fs::path dir = settingsDirectory();
    const fs::path file = dir / "engine-settings.json";
    const std::string json = engineSettingsJson(config_);
    std::ifstream in(file);
    if (in && std::string(std::istreambuf_iterator<char>(in), {}) == json) {
        return false;
    }
    std::error_code error;
    fs::create_directories(dir, error);
    const fs::path temp = dir / "engine-settings.json.new";
    {
        std::ofstream out(temp, std::ios::trunc);
        out << json;
        if (!out.flush()) {
            FCITX_WARN() << "doubao: cannot write " << temp;
            return false;
        }
    }
    fs::rename(temp, file, error);
    if (error) {
        FCITX_WARN() << "doubao: cannot write " << file << ": " << error.message();
        return false;
    }
    return true;
}

void DoubaoEngine::keyEvent(const fcitx::InputMethodEntry &, fcitx::KeyEvent &event) {
    auto *ic = event.inputContext();
    const fcitx::Key key = event.key();
    const fcitx::KeySym sym = key.sym();

    // Left Shift switching to English is Fcitx's AltTriggerKeys; Right Shift
    // belongs to other add-ons (vinput's menu), so modifiers alone pass through.
    if (event.isRelease() || !host_->ready()) {
        return;
    }
    if (ic->capabilityFlags().testAny(fcitx::CapabilityFlags{fcitx::CapabilityFlag::Password,
                                                             fcitx::CapabilityFlag::Sensitive})) {
        return;
    }
    if (composing_ && owner_.get() != ic) {
        // A different field got the key; drop the stale composition first.
        if (auto *old = owner_.get()) {
            clear(old);
        }
        host_->reset();
        composing_ = false;
    }
    if (key.states().testAny(fcitx::KeyStates{fcitx::KeyState::Ctrl, fcitx::KeyState::Alt,
                                              fcitx::KeyState::Super})) {
        return;
    }

    if (composing_ && !shown_.candidates.empty() && handleCandidateKey(ic, sym)) {
        event.filterAndAccept();
        return;
    }
    if (sym >= FcitxKey_a && sym <= FcitxKey_z) {
        if (sendKey(ic, 'A' + (sym - FcitxKey_a))) {
            event.filterAndAccept();
        }
        return;
    }
    if (sym >= FcitxKey_A && sym <= FcitxKey_Z) {
        // Uppercase letters are English: finish any composition, then type the letter.
        if (composing_) {
            handleCandidateKey(ic, FcitxKey_space);
            commitOutside(ic, std::string(1, static_cast<char>(sym)));
            event.filterAndAccept();
        }
        return;
    }
    if (const char *punct = shiftedPunctuation(sym, openDoubleQuote_)) {
        if (composing_) {
            handleCandidateKey(ic, FcitxKey_space);
        }
        commitOutside(ic, punct);
        event.filterAndAccept();
        return;
    }
    if (unsigned vk = punctuationVk(sym)) {
        if (sendKey(ic, vk)) {
            event.filterAndAccept();
        }
        return;
    }
    if (composing_) {
        if (unsigned vk = compositionVk(sym)) {
            sendKey(ic, vk);
        }
        // Swallow everything else while composing so it never lands mid-word.
        event.filterAndAccept();
    }
}

// Keys that act on the shown candidates. Returns false for keys the engine
// should get, which includes everything on an unpaged first page that the
// engine handles the same way.
// Page keys: PgUp/PgDn and the arrows, plus the punctuation pairs enabled in
// the settings, which the engine then treats the same way.
bool DoubaoEngine::isPageKey(fcitx::KeySym sym, int &direction) const {
    switch (sym) {
    case FcitxKey_Page_Down: case FcitxKey_Down: direction = 1; return true;
    case FcitxKey_Page_Up: case FcitxKey_Up: direction = -1; return true;
    case FcitxKey_period: direction = 1; return *config_.pageCommaPeriod;
    case FcitxKey_equal: direction = 1; return *config_.pageMinusEqual;
    case FcitxKey_minus: direction = -1; return *config_.pageMinusEqual;
    case FcitxKey_bracketright: direction = 1; return *config_.pageBrackets;
    case FcitxKey_bracketleft: direction = -1; return *config_.pageBrackets;
    default: return false;
    }
}

bool DoubaoEngine::handleCandidateKey(fcitx::InputContext *ic, fcitx::KeySym sym) {
    const int highlighted = page_ * kPageSize + cursor_;
    if (int direction = 0; isPageKey(sym, direction)) {
        turnPage(ic, direction);
        return true;
    }
    switch (sym) {
    case FcitxKey_comma:
        if (!pagedList_ || !*config_.pageCommaPeriod) {
            break;
        }
        turnPage(ic, -1);
        return true;
    case FcitxKey_Left:
        moveCursor(ic, -1);
        return true;
    case FcitxKey_Right:
        moveCursor(ic, 1);
        return true;
    case FcitxKey_space:
        if (highlighted == 0) {
            sendKey(ic, kVkSpace);
        } else {
            select(ic, highlighted);
        }
        return true;
    case FcitxKey_Return: case FcitxKey_KP_Enter:
        if (!paged_) {
            return false;
        }
        select(ic, highlighted);
        return true;
    default:
        break;
    }
    if (sym >= FcitxKey_1 && sym <= FcitxKey_9) {
        const int index = page_ * kPageSize + static_cast<int>(sym - FcitxKey_1);
        const int pageEnd = std::min(static_cast<int>(shown_.candidates.size()), (page_ + 1) * kPageSize);
        if (index < pageEnd) {
            select(ic, index);
            return true;
        }
        // Past the last candidate the engine types the digit, but only on its
        // first page; elsewhere the digit would pick from that page.
        return page_ > 0;
    }
    if (highlighted != 0 && sym != FcitxKey_apostrophe && punctuationVk(sym)) {
        // Punctuation commits the highlighted candidate, not the engine's first.
        select(ic, highlighted);
    }
    return false;
}

bool DoubaoEngine::sendKey(fcitx::InputContext *ic, unsigned vk) {
    return finish(ic, host_->key(vk));
}

bool DoubaoEngine::select(fcitx::InputContext *ic, int index) {
    return finish(ic, host_->select(index));
}

bool DoubaoEngine::finish(fcitx::InputContext *ic, const std::optional<Snapshot> &snapshot) {
    const bool wasComposing = composing_;
    if (!snapshot) {
        clear(ic);
        return wasComposing;
    }
    apply(ic, *snapshot);
    return wasComposing || composing_ || snapshot->keyResult != 0 || !snapshot->commit.empty();
}

void DoubaoEngine::turnPage(fcitx::InputContext *ic, int delta) {
    const int total = static_cast<int>(shown_.candidates.size());
    const int page = std::clamp(page_ + delta, 0, std::max((total - 1) / kPageSize, 0));
    pagedList_ = paged_ = true;
    if (page != page_) {
        page_ = page;
        cursor_ = 0;
        showPanel(ic);
    }
}

void DoubaoEngine::moveCursor(fcitx::InputContext *ic, int delta) {
    const int total = static_cast<int>(shown_.candidates.size());
    const int index = std::clamp(page_ * kPageSize + cursor_ + delta, 0, std::max(total - 1, 0));
    paged_ = true;
    page_ = index / kPageSize;
    cursor_ = index % kPageSize;
    showPanel(ic);
}

void DoubaoEngine::later(fcitx::InputContext *ic, Action action, int value) {
    // Candidate clicks and paging arrive while the UI still uses the current
    // candidate list; replacing it must wait until the event loop runs again.
    pending_.push_back({ic->watch(), action, value});
    pendingTimer_->setTime(fcitx::now(CLOCK_MONOTONIC));
    pendingTimer_->setOneShot();
}

void DoubaoEngine::runPending() {
    auto pending = std::move(pending_);
    pending_.clear();
    for (auto &[ref, action, value] : pending) {
        auto *ic = ref.get();
        if (!ic || !composing_ || owner_.get() != ic) {
            continue;
        }
        switch (action) {
        case Action::Select: select(ic, value); break;
        case Action::Page: turnPage(ic, value); break;
        case Action::Cursor: moveCursor(ic, value); break;
        }
    }
}

void DoubaoEngine::apply(fcitx::InputContext *ic, const Snapshot &snapshot) {
    owner_ = ic->watch();
    if (!snapshot.commit.empty()) {
        ic->commitString(snapshot.commit);
    }
    composing_ = !snapshot.preedit.empty() || !snapshot.candidates.empty();
    if (snapshot.preedit != shown_.preedit || snapshot.candidates != shown_.candidates) {
        page_ = cursor_ = 0;
        pagedList_ = false;
    }
    if (!composing_) {
        paged_ = false;
    }
    shown_ = snapshot;
    showPanel(ic);
}

void DoubaoEngine::showPanel(fcitx::InputContext *ic) {
    auto &panel = ic->inputPanel();
    panel.reset();
    if (!shown_.preedit.empty()) {
        fcitx::Text preedit;
        preedit.append(shown_.preedit, fcitx::TextFormatFlag::Underline);
        preedit.setCursor(static_cast<int>(shown_.preedit.size()));
        if (ic->capabilityFlags().test(fcitx::CapabilityFlag::Preedit)) {
            panel.setClientPreedit(preedit);
        } else {
            panel.setPreedit(preedit);
        }
    }
    if (!shown_.candidates.empty()) {
        panel.setCandidateList(
            std::make_unique<DoubaoCandidateList>(this, ic, shown_.candidates, page_, cursor_));
    }
    ic->updatePreedit();
    ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
}

void DoubaoEngine::clear(fcitx::InputContext *ic) {
    composing_ = false;
    shown_ = Snapshot();
    page_ = cursor_ = 0;
    pagedList_ = paged_ = false;
    ic->inputPanel().reset();
    ic->updatePreedit();
    ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
}

void DoubaoEngine::commitOutside(fcitx::InputContext *ic, const std::string &text) {
    ic->commitString(text);
}

void DoubaoEngine::reset(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &event) {
    if (composing_) {
        host_->reset();
    }
    clear(event.inputContext());
}

void DoubaoEngine::deactivate(const fcitx::InputMethodEntry &entry,
                              fcitx::InputContextEvent &event) {
    auto *ic = event.inputContext();
    if (composing_ && owner_.get() == ic &&
        event.type() == fcitx::EventType::InputContextSwitchInputMethod) {
        // Switching to English keeps the typed letters, like the original client.
        sendKey(ic, kVkReturn);
    }
    reset(entry, event);
}

void DoubaoEngine::activate(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &event) {
    event.inputContext()->statusArea().addAction(fcitx::StatusGroup::InputMethod, &settingsAction_);
}

} // namespace doubao

FCITX_ADDON_FACTORY(doubao::DoubaoEngineFactory);
