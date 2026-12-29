// Cilpa (alpha) for Linux: the line between the plug-in and its window program.
// Each message is a four-byte length and then that many bytes; the first byte says what it is.
#pragma once
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <string>
#include <sys/socket.h>

namespace cilpa {

enum : char {
    kRunScript = 'J',   // to the window: a script for the page
    kResize = 'S',      // to the window: "width height"
    kFromPage = 'M',    // to the plug-in: a message from the page
    kScriptDone = 'K',  // to the plug-in: the last script has run
};

class Wire {
public:
    explicit Wire(int fd = -1) : fd_(fd) {}
    void reset(int fd) { fd_ = fd; in_.clear(); out_.clear(); }
    bool send(char kind, const std::string& body) { // never waits: what does not fit now goes with the next flush()
        uint32_t n = uint32_t(body.size() + 1); char head[5]; memcpy(head, &n, 4); head[4] = kind;
        out_.append(head, 5); out_ += body; return flush();
    }
    bool flush() {
        while (!out_.empty()) {
            ssize_t n = ::send(fd_, out_.data(), out_.size(), MSG_NOSIGNAL | MSG_DONTWAIT);
            if (n > 0) { out_.erase(0, size_t(n)); continue; }
            if (n < 0 && errno == EINTR) continue;
            return n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK);
        }
        return true;
    }
    bool waiting() const { return !out_.empty(); }
    bool fill() { // reads what has arrived; false when the other side is gone
        char b[16384];
        for (;;) {
            ssize_t n = ::recv(fd_, b, sizeof b, MSG_DONTWAIT);
            if (n > 0) { in_.append(b, size_t(n)); continue; }
            if (n < 0 && errno == EINTR) continue;
            return n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK);
        }
    }
    bool next(char& kind, std::string& body) {
        uint32_t n; if (in_.size() < 5) return false;
        memcpy(&n, in_.data(), 4); if (n < 1 || in_.size() - 4 < n) return false;
        kind = in_[4]; body.assign(in_, 5, n - 1); in_.erase(0, 4 + size_t(n)); return true;
    }
private:
    int fd_; std::string in_, out_;
};

} // namespace cilpa
