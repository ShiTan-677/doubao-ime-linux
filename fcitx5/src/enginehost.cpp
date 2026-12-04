// SPDX-License-Identifier: GPL-2.0-or-later
#include "enginehost.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <map>
#include <utility>

#include <fcitx-utils/log.h>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace doubao {
namespace {

constexpr int kKeyTimeoutMs = 800;
// Selecting may page the engine and walk its highlight, a few keys in a row.
constexpr int kSelectTimeoutMs = 2000;
constexpr int kWarmupTimeoutMs = 5000;
// The bridge waits up to 2 s for the settings pipe, then 5 s for its reply.
constexpr int kSettingsTimeoutMs = 8000;
constexpr size_t kMaxLine = 128 * 1024;

uint64_t nowUsec() { return fcitx::now(CLOCK_MONOTONIC); }

void appendUtf8(std::string &out, unsigned code) {
    if (code < 0x80) {
        out += static_cast<char>(code);
    } else if (code < 0x800) {
        out += static_cast<char>(0xC0 | (code >> 6));
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else {
        out += static_cast<char>(0xE0 | (code >> 12));
        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    }
}

// The host emits flat JSON objects whose values are strings, integers or
// booleans. Parse exactly that shape; anything else is a protocol error.
std::optional<std::map<std::string, std::string>> parseFlatJson(const std::string &line) {
    std::map<std::string, std::string> fields;
    size_t i = 0;
    auto skipSpace = [&] {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) {
            ++i;
        }
    };
    auto parseString = [&]() -> std::optional<std::string> {
        if (i >= line.size() || line[i] != '"') {
            return std::nullopt;
        }
        std::string out;
        for (++i; i < line.size(); ++i) {
            char c = line[i];
            if (c == '"') {
                ++i;
                return out;
            }
            if (c != '\\') {
                out += c;
                continue;
            }
            if (++i >= line.size()) {
                return std::nullopt;
            }
            switch (line[i]) {
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                if (i + 4 >= line.size()) {
                    return std::nullopt;
                }
                appendUtf8(out, std::strtoul(line.substr(i + 1, 4).c_str(), nullptr, 16));
                i += 4;
                break;
            }
            default: out += line[i]; break;
            }
        }
        return std::nullopt;
    };

    skipSpace();
    if (i >= line.size() || line[i++] != '{') {
        return std::nullopt;
    }
    while (true) {
        skipSpace();
        auto key = parseString();
        skipSpace();
        if (!key || i >= line.size() || line[i++] != ':') {
            return std::nullopt;
        }
        skipSpace();
        std::string value;
        if (i < line.size() && line[i] == '"') {
            auto text = parseString();
            if (!text) {
                return std::nullopt;
            }
            value = std::move(*text);
        } else {
            size_t end = line.find_first_of(",}", i);
            if (end == std::string::npos) {
                return std::nullopt;
            }
            value = line.substr(i, end - i);
            i = end;
        }
        fields[*key] = std::move(value);
        skipSpace();
        if (i < line.size() && line[i] == ',') {
            ++i;
            continue;
        }
        if (i < line.size() && line[i] == '}') {
            return fields;
        }
        return std::nullopt;
    }
}

std::vector<std::string> splitLines(const std::string &text) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            end = text.size();
        }
        std::string line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (!line.empty()) {
            lines.push_back(std::move(line));
        }
        start = end + 1;
    }
    return lines;
}

} // namespace

EngineHost::EngineHost(fcitx::EventLoop &loop, std::string command,
                       std::function<void()> onStateChanged)
    : loop_(loop), command_(std::move(command)), onStateChanged_(std::move(onStateChanged)) {
    restartTimer_ = loop_.addTimeEvent(CLOCK_MONOTONIC, 0, 0,
                                       [this](fcitx::EventSourceTime *, uint64_t) {
                                           start();
                                           return true;
                                       });
    restartTimer_->setEnabled(false);
    start();
}

EngineHost::~EngineHost() { stop(); }

void EngineHost::restart() {
    stop();
    restartTimer_->setEnabled(false);
    failures_ = 0;
    start();
}

void EngineHost::start() {
    int in[2], out[2];
    if (pipe2(in, O_CLOEXEC) != 0) {
        fail("pipe");
        return;
    }
    if (pipe2(out, O_CLOEXEC) != 0) {
        close(in[0]);
        close(in[1]);
        fail("pipe");
        return;
    }
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, in[0], STDIN_FILENO);
    posix_spawn_file_actions_adddup2(&actions, out[1], STDOUT_FILENO);
    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSID);
    const char *argv[] = {command_.c_str(), nullptr};
    int rc = posix_spawn(&pid_, command_.c_str(), &actions, &attr,
                         const_cast<char **>(argv), environ);
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attr);
    close(in[0]);
    close(out[1]);
    toHost_ = in[1];
    fromHost_ = out[0];
    if (rc != 0) {
        pid_ = -1;
        fail("spawn");
        return;
    }
    fcntl(fromHost_, F_SETFL, fcntl(fromHost_, F_GETFL) | O_NONBLOCK);
    FCITX_INFO() << "doubao: starting engine host " << command_ << " pid " << pid_;
    startupWatch_ = loop_.addIOEvent(
        fromHost_, {fcitx::IOEventFlag::In, fcitx::IOEventFlag::Hup, fcitx::IOEventFlag::Err},
        [this](fcitx::EventSourceIO *, int, fcitx::IOEventFlags) { return onStartupOutput(); });
}

bool EngineHost::onStartupOutput() {
    while (auto line = readLine(0)) {
        if (line->find("\"event\":\"ready\"") == std::string::npos) {
            continue;
        }
        startupWatch_->setEnabled(false);
        // The first keys after start load dictionaries and take up to a second;
        // absorb that here instead of on the user's first keystroke.
        if (!request("FOCUS", kWarmupTimeoutMs) || !request("KEY 65 0", kWarmupTimeoutMs) ||
            !request("RESET", kWarmupTimeoutMs)) {
            return true;
        }
        ready_ = true;
        failures_ = 0;
        FCITX_INFO() << "doubao: engine ready";
        onStateChanged_();
        return true;
    }
    return true;
}

std::optional<std::string> EngineHost::readLine(int timeoutMs) {
    const uint64_t deadline = nowUsec() + static_cast<uint64_t>(timeoutMs) * 1000;
    while (true) {
        size_t newline = buffer_.find('\n');
        if (newline != std::string::npos) {
            std::string line = buffer_.substr(0, newline);
            buffer_.erase(0, newline + 1);
            return line;
        }
        char chunk[8192];
        ssize_t n = read(fromHost_, chunk, sizeof(chunk));
        if (n > 0) {
            buffer_.append(chunk, n);
            if (buffer_.size() > kMaxLine) {
                fail("oversized reply");
                return std::nullopt;
            }
            continue;
        }
        if (n == 0) {
            fail("host exited");
            return std::nullopt;
        }
        if (errno != EAGAIN && errno != EINTR) {
            fail("read error");
            return std::nullopt;
        }
        const uint64_t now = nowUsec();
        if (timeoutMs <= 0 || now >= deadline) {
            if (timeoutMs > 0) {
                fail("timeout");
            }
            return std::nullopt;
        }
        pollfd pfd{fromHost_, POLLIN, 0};
        poll(&pfd, 1, static_cast<int>((deadline - now + 999) / 1000));
    }
}

std::optional<Snapshot> EngineHost::request(const std::string &operation, int timeoutMs) {
    if (toHost_ < 0) {
        return std::nullopt;
    }
    const uint64_t id = ++sequence_;
    const std::string line = std::to_string(id) + " " + operation + "\n";
    if (write(toHost_, line.data(), line.size()) != static_cast<ssize_t>(line.size())) {
        fail("write error");
        return std::nullopt;
    }
    while (auto reply = readLine(timeoutMs)) {
        if (reply->empty() || (*reply)[0] != '{') {
            continue;
        }
        auto fields = parseFlatJson(*reply);
        if (!fields || (*fields)["id"] != std::to_string(id) || (*fields)["ok"] != "true") {
            fail("bad reply");
            return std::nullopt;
        }
        Snapshot snapshot;
        snapshot.keyResult = std::strtoull((*fields)["key_result"].c_str(), nullptr, 10);
        snapshot.preedit = (*fields)["preedit"];
        snapshot.candidates = splitLines((*fields)["candidates_text"]);
        snapshot.selected = std::atoi((*fields)["selected"].c_str());
        snapshot.commit = (*fields)["commit"];
        return snapshot;
    }
    return std::nullopt;
}

std::optional<Snapshot> EngineHost::key(unsigned vk) {
    if (!ready_) {
        return std::nullopt;
    }
    return request("KEY " + std::to_string(vk) + " 0", kKeyTimeoutMs);
}

std::optional<Snapshot> EngineHost::select(int index) {
    if (!ready_) {
        return std::nullopt;
    }
    return request("SELECT " + std::to_string(index), kSelectTimeoutMs);
}

std::optional<Snapshot> EngineHost::reset() {
    if (!ready_) {
        return std::nullopt;
    }
    return request("RESET", kKeyTimeoutMs);
}

bool EngineHost::updateSettings(const std::string &patch) {
    if (!ready_ || toHost_ < 0 || patch.find('\n') != std::string::npos) {
        return false;
    }
    const uint64_t id = ++sequence_;
    const std::string line = std::to_string(id) + " SETTINGS " + patch + "\n";
    if (write(toHost_, line.data(), line.size()) != static_cast<ssize_t>(line.size())) {
        fail("write error");
        return false;
    }
    while (auto reply = readLine(kSettingsTimeoutMs)) {
        if (reply->empty() || (*reply)[0] != '{') {
            continue;
        }
        auto fields = parseFlatJson(*reply);
        if (!fields || (*fields)["id"] != std::to_string(id)) {
            fail("bad reply");
            return false;
        }
        // A refused patch leaves the engine running; the caller restarts it.
        if ((*fields)["ok"] != "true") {
            FCITX_WARN() << "doubao: engine refused settings, status " << (*fields)["settings_status"];
            return false;
        }
        return true;
    }
    return false;
}

void EngineHost::stop() {
    startupWatch_.reset();
    ready_ = false;
    if (toHost_ >= 0) {
        const std::string quit = std::to_string(++sequence_) + " QUIT\n";
        (void)!write(toHost_, quit.data(), quit.size());
        close(toHost_);
        toHost_ = -1;
    }
    if (fromHost_ >= 0) {
        close(fromHost_);
        fromHost_ = -1;
    }
    if (pid_ > 0) {
        // Give the host time to let the original service flush its data.
        for (int i = 0; i < 150; ++i) {
            if (waitpid(pid_, nullptr, WNOHANG) == pid_) {
                pid_ = -1;
                break;
            }
            usleep(20000);
        }
        if (pid_ > 0) {
            kill(-pid_, SIGTERM);
            waitpid(pid_, nullptr, 0);
            pid_ = -1;
        }
    }
    buffer_.clear();
}

void EngineHost::fail(const char *reason) {
    FCITX_WARN() << "doubao: engine host failed: " << reason;
    const bool wasReady = ready_;
    ready_ = false;
    if (startupWatch_) {
        startupWatch_->setEnabled(false);
    }
    if (toHost_ >= 0) {
        close(toHost_);
        toHost_ = -1;
    }
    if (fromHost_ >= 0) {
        close(fromHost_);
        fromHost_ = -1;
    }
    if (pid_ > 0) {
        kill(-pid_, SIGTERM);
        waitpid(pid_, nullptr, 0);
        pid_ = -1;
    }
    buffer_.clear();
    const uint64_t delay = std::min<uint64_t>(30, 1ULL << std::min(failures_, 5)) * 1000000;
    ++failures_;
    restartTimer_->setTime(nowUsec() + delay);
    restartTimer_->setOneShot();
    if (wasReady) {
        onStateChanged_();
    }
}

} // namespace doubao
