// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef FCITX5_DOUBAO_DOUBAO_H
#define FCITX5_DOUBAO_DOUBAO_H

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <fcitx/action.h>
#include <fcitx/addonfactory.h>
#include <fcitx/addoninstance.h>
#include <fcitx/addonmanager.h>
#include <fcitx/inputmethodengine.h>
#include <fcitx/instance.h>

#include "config.h"
#include "enginehost.h"

namespace doubao {

class DoubaoEngine : public fcitx::InputMethodEngineV2 {
public:
    explicit DoubaoEngine(fcitx::Instance *instance);

    void keyEvent(const fcitx::InputMethodEntry &entry, fcitx::KeyEvent &keyEvent) override;
    void reset(const fcitx::InputMethodEntry &entry, fcitx::InputContextEvent &event) override;
    void deactivate(const fcitx::InputMethodEntry &entry,
                    fcitx::InputContextEvent &event) override;
    void activate(const fcitx::InputMethodEntry &entry,
                  fcitx::InputContextEvent &event) override;

    const fcitx::Configuration *getConfig() const override { return &config_; }
    void setConfig(const fcitx::RawConfig &raw) override;
    void reloadConfig() override;

    // Used by the candidate list for mouse selection, paging and cursor moves.
    enum class Action { Select, Page, Cursor };
    void later(fcitx::InputContext *ic, Action action, int value);

private:
    bool sendKey(fcitx::InputContext *ic, unsigned vk);
    bool select(fcitx::InputContext *ic, int index);
    void turnPage(fcitx::InputContext *ic, int delta);
    void moveCursor(fcitx::InputContext *ic, int delta);
    bool handleCandidateKey(fcitx::InputContext *ic, fcitx::KeySym sym);
    void runPending();
    bool finish(fcitx::InputContext *ic, const std::optional<Snapshot> &snapshot);
    void apply(fcitx::InputContext *ic, const Snapshot &snapshot);
    void showPanel(fcitx::InputContext *ic);
    void clear(fcitx::InputContext *ic);
    void commitOutside(fcitx::InputContext *ic, const std::string &text);
    bool writeEngineSettings();
    // ~/.config/doubao-ime-linux, shared with doubao-engine-host.
    static std::filesystem::path settingsDirectory();
    bool isPageKey(fcitx::KeySym sym, int &direction) const;

    struct Pending {
        fcitx::TrackableObjectReference<fcitx::InputContext> ic;
        Action action;
        int value;
    };

    fcitx::Instance *instance_;
    DoubaoConfig config_;
    // "设置" in the input method menu; opens the settings window.
    fcitx::SimpleAction settingsAction_;
    // Traditional output as of the engine's start; the engine reads it only then.
    bool startedTraditional_ = false;
    std::unique_ptr<EngineHost> host_;
    std::unique_ptr<fcitx::EventSourceTime> pendingTimer_;
    std::vector<Pending> pending_;
    fcitx::TrackableObjectReference<fcitx::InputContext> owner_;
    bool composing_ = false;
    bool openDoubleQuote_ = true;
    // The candidate list is paged here, six per page; the engine stays on its
    // first page and is asked to commit candidates by their index.
    Snapshot shown_;
    int page_ = 0;
    int cursor_ = 0;
    // The engine's own rules after paging: a comma pages back until the
    // candidate list changes, and Enter commits the highlighted candidate
    // instead of the letters until the composition ends.
    bool pagedList_ = false;
    bool paged_ = false;
};

class DoubaoEngineFactory : public fcitx::AddonFactory {
public:
    fcitx::AddonInstance *create(fcitx::AddonManager *manager) override {
        return new DoubaoEngine(manager->instance());
    }
};

} // namespace doubao

#endif
