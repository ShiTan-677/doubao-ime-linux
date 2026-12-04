// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef FCITX5_DOUBAO_ENGINEHOST_H
#define FCITX5_DOUBAO_ENGINEHOST_H

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <fcitx-utils/event.h>
#include <sys/types.h>

namespace doubao {

// One reply of the host's line protocol (see host/doubao-engine-host).
struct Snapshot {
    uint64_t keyResult = 0;
    std::string preedit;
    std::vector<std::string> candidates;
    int selected = 0;
    std::string commit;
};

// Owns the sandboxed original engine process. Startup is asynchronous; once the
// host reports ready, requests are synchronous with a short timeout so key
// handling stays ordered. Any failure retires the process and schedules a
// restart; callers then pass keys through until the engine is ready again.
class EngineHost {
public:
    EngineHost(fcitx::EventLoop &loop, std::string command,
               std::function<void()> onStateChanged);
    ~EngineHost();

    bool ready() const { return ready_; }
    std::optional<Snapshot> key(unsigned vk);
    // Commits candidate `index` of the whole list, whatever page the engine shows.
    std::optional<Snapshot> select(int index);
    std::optional<Snapshot> reset();
    // Sends a settings patch (one line of JSON) to the running engine, which
    // applies it at once. Returns false when the engine could not take it.
    bool updateSettings(const std::string &patch);
    // Stops the engine (letting it exit cleanly) and starts it again at once.
    void restart();

private:
    void start();
    void stop();
    void fail(const char *reason);
    bool onStartupOutput();
    std::optional<Snapshot> request(const std::string &operation, int timeoutMs);
    std::optional<std::string> readLine(int timeoutMs);

    fcitx::EventLoop &loop_;
    std::string command_;
    std::function<void()> onStateChanged_;
    pid_t pid_ = -1;
    int toHost_ = -1;
    int fromHost_ = -1;
    std::string buffer_;
    uint64_t sequence_ = 0;
    bool ready_ = false;
    int failures_ = 0;
    std::unique_ptr<fcitx::EventSourceIO> startupWatch_;
    std::unique_ptr<fcitx::EventSourceTime> restartTimer_;
};

} // namespace doubao

#endif
