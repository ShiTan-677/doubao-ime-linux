// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef FCITX5_DOUBAO_DOUBAO_H
#define FCITX5_DOUBAO_DOUBAO_H

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <fcitx/addonfactory.h>
#include <fcitx/addoninstance.h>
#include <fcitx/addonmanager.h>
#include <fcitx/inputmethodengine.h>
#include <fcitx/instance.h>

#include "enginehost.h"

namespace doubao {

class DoubaoEngine : public fcitx::InputMethodEngineV2 {
public:
    explicit DoubaoEngine(fcitx::Instance *instance);

    void keyEvent(const fcitx::InputMethodEntry &entry, fcitx::KeyEvent &keyEvent) override;
    void reset(const fcitx::InputMethodEntry &entry, fcitx::InputContextEvent &event) override;
    void deactivate(const fcitx::InputMethodEntry &entry,
                    fcitx::InputContextEvent &event) override;

    // Used by the candidate list for mouse selection and paging.
    void sendKeyLater(fcitx::InputContext *ic, unsigned vk);

private:
    bool sendKey(fcitx::InputContext *ic, unsigned vk);
    void sendPendingKeys();
    void apply(fcitx::InputContext *ic, const Snapshot &snapshot);
    void clear(fcitx::InputContext *ic);
    void commitOutside(fcitx::InputContext *ic, const std::string &text);

    fcitx::Instance *instance_;
    std::unique_ptr<EngineHost> host_;
    std::unique_ptr<fcitx::EventSourceTime> pendingTimer_;
    std::vector<std::pair<fcitx::TrackableObjectReference<fcitx::InputContext>, unsigned>>
        pendingKeys_;
    fcitx::TrackableObjectReference<fcitx::InputContext> owner_;
    bool composing_ = false;
    bool openDoubleQuote_ = true;
};

class DoubaoEngineFactory : public fcitx::AddonFactory {
public:
    fcitx::AddonInstance *create(fcitx::AddonManager *manager) override {
        return new DoubaoEngine(manager->instance());
    }
};

} // namespace doubao

#endif
