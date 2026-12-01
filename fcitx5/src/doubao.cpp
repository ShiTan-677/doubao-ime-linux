// SPDX-License-Identifier: GPL-2.0-or-later
#include "doubao.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include <fcitx-utils/capabilityflags.h>
#include <fcitx-utils/i18n.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx-utils/log.h>
#include <fcitx/candidatelist.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputpanel.h>
#include <fcitx/text.h>
#include <fcitx/userinterface.h>

namespace doubao {
namespace {

// Windows virtual-key codes understood by the original engine.
constexpr unsigned kVkBack = 0x08, kVkTab = 0x09, kVkReturn = 0x0D, kVkEscape = 0x1B,
                   kVkSpace = 0x20, kVkPrior = 0x21, kVkNext = 0x22, kVkEnd = 0x23,
                   kVkHome = 0x24, kVkLeft = 0x25, kVkUp = 0x26, kVkRight = 0x27,
                   kVkDown = 0x28, kVkDelete = 0x2E;

// The engine pages its candidate list in steps of six.
constexpr int kPageSize = 6;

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
    DoubaoCandidateWord(DoubaoEngine *engine, std::string text, int indexInPage)
        : CandidateWord(fcitx::Text(std::move(text))), engine_(engine),
          indexInPage_(indexInPage) {}
    void select(fcitx::InputContext *ic) const override {
        engine_->sendKeyLater(ic, '1' + indexInPage_);
    }

private:
    DoubaoEngine *engine_;
    int indexInPage_;
};

// Shows the engine's current page; paging and cursor moves are sent back to the
// engine so its own state stays authoritative.
class DoubaoCandidateList : public fcitx::CandidateList,
                            public fcitx::PageableCandidateList,
                            public fcitx::CursorMovableCandidateList {
public:
    DoubaoCandidateList(DoubaoEngine *engine, fcitx::InputContext *ic, const Snapshot &snapshot)
        : engine_(engine), ic_(ic), total_(static_cast<int>(snapshot.candidates.size())) {
        setPageable(this);
        setCursorMovable(this);
        const int selected = std::clamp(snapshot.selected, 0, std::max(total_ - 1, 0));
        page_ = selected / kPageSize;
        cursor_ = selected % kPageSize;
        for (int i = page_ * kPageSize; i < std::min(total_, (page_ + 1) * kPageSize); ++i) {
            const int index = i - page_ * kPageSize;
            words_.push_back(
                std::make_unique<DoubaoCandidateWord>(engine, snapshot.candidates[i], index));
            labels_.emplace_back(std::to_string(index + 1) + ".");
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
    void prev() override { engine_->sendKeyLater(ic_, kVkPrior); }
    void next() override { engine_->sendKeyLater(ic_, kVkNext); }
    bool usedNextBefore() const override { return page_ > 0; }

    void prevCandidate() override { engine_->sendKeyLater(ic_, kVkLeft); }
    void nextCandidate() override { engine_->sendKeyLater(ic_, kVkRight); }

private:
    DoubaoEngine *engine_;
    fcitx::InputContext *ic_;
    int total_;
    int page_ = 0;
    int cursor_ = 0;
    std::vector<std::unique_ptr<DoubaoCandidateWord>> words_;
    std::vector<fcitx::Text> labels_;
};

std::string hostCommand() {
    if (const char *env = std::getenv("DOUBAO_ENGINE_HOST"); env && *env) {
        return env;
    }
    return FCITX5_DOUBAO_HOST;
}

} // namespace

DoubaoEngine::DoubaoEngine(fcitx::Instance *instance) : instance_(instance) {
    pendingTimer_ = instance_->eventLoop().addTimeEvent(
        CLOCK_MONOTONIC, 0, 0, [this](fcitx::EventSourceTime *, uint64_t) {
            sendPendingKeys();
            return true;
        });
    pendingTimer_->setEnabled(false);
    host_ =std::make_unique<EngineHost>(instance_->eventLoop(), hostCommand(), [this] {
        if (auto *ic = owner_.get(); ic && composing_) {
            clear(ic);
        }
    });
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

    if (sym >= FcitxKey_a && sym <= FcitxKey_z) {
        if (sendKey(ic, 'A' + (sym - FcitxKey_a))) {
            event.filterAndAccept();
        }
        return;
    }
    if (sym >= FcitxKey_A && sym <= FcitxKey_Z) {
        // Uppercase letters are English: finish any composition, then type the letter.
        if (composing_) {
            sendKey(ic, kVkSpace);
            commitOutside(ic, std::string(1, static_cast<char>(sym)));
            event.filterAndAccept();
        }
        return;
    }
    if (const char *punct = shiftedPunctuation(sym, openDoubleQuote_)) {
        if (composing_) {
            sendKey(ic, kVkSpace);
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

bool DoubaoEngine::sendKey(fcitx::InputContext *ic, unsigned vk) {
    const bool wasComposing = composing_;
    auto snapshot = host_->key(vk);
    if (!snapshot) {
        clear(ic);
        return wasComposing;
    }
    apply(ic, *snapshot);
    return wasComposing || composing_ || snapshot->keyResult != 0 || !snapshot->commit.empty();
}

void DoubaoEngine::sendKeyLater(fcitx::InputContext *ic, unsigned vk) {
    // Candidate clicks and paging arrive while the UI still uses the current
    // candidate list; replacing it must wait until the event loop runs again.
    pendingKeys_.emplace_back(ic->watch(), vk);
    pendingTimer_->setTime(fcitx::now(CLOCK_MONOTONIC));
    pendingTimer_->setOneShot();
}

void DoubaoEngine::sendPendingKeys() {
    auto pending = std::move(pendingKeys_);
    pendingKeys_.clear();
    for (auto &[ref, vk] : pending) {
        if (auto *ic = ref.get()) {
            sendKey(ic, vk);
        }
    }
}

void DoubaoEngine::apply(fcitx::InputContext *ic, const Snapshot &snapshot) {
    owner_ = ic->watch();
    if (!snapshot.commit.empty()) {
        ic->commitString(snapshot.commit);
    }
    composing_ = !snapshot.preedit.empty() || !snapshot.candidates.empty();
    auto &panel = ic->inputPanel();
    panel.reset();
    if (!snapshot.preedit.empty()) {
        fcitx::Text preedit;
        preedit.append(snapshot.preedit, fcitx::TextFormatFlag::Underline);
        preedit.setCursor(static_cast<int>(snapshot.preedit.size()));
        if (ic->capabilityFlags().test(fcitx::CapabilityFlag::Preedit)) {
            panel.setClientPreedit(preedit);
        } else {
            panel.setPreedit(preedit);
        }
    }
    if (!snapshot.candidates.empty()) {
        panel.setCandidateList(std::make_unique<DoubaoCandidateList>(this, ic, snapshot));
    }
    ic->updatePreedit();
    ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
}

void DoubaoEngine::clear(fcitx::InputContext *ic) {
    composing_ = false;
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

} // namespace doubao

FCITX_ADDON_FACTORY(doubao::DoubaoEngineFactory);
