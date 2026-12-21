#pragma once
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include <QDeadlineTimer>
#include <algorithm>

namespace Network {
// One nonblocking, loopback-only connection per request. All waits share a budget.
class LoopbackTcp final {
#ifdef _WIN32
    struct Winsock {
        WSADATA data{};
        bool ready = WSAStartup(MAKEWORD(2, 2), &data) == 0;
        ~Winsock() { if (ready) WSACleanup(); }
    };
    using Handle = SOCKET;
    static constexpr Handle invalid = INVALID_SOCKET;
    static int error() { return WSAGetLastError(); }
    static bool interrupted(int code) { return code == WSAEINTR; }
    static bool blocked(int code) { return code == WSAEWOULDBLOCK; }
#else
    using Handle = int;
    static constexpr Handle invalid = -1;
    static int error() { return errno; }
    static bool interrupted(int code) { return code == EINTR; }
    static bool blocked(int code) { return code == EAGAIN || code == EWOULDBLOCK; }
#endif
    Handle fd = invalid;
    QDeadlineTimer deadline;

    bool wait(short events, QDeadlineTimer until) const {
        while (!until.hasExpired()) {
#ifdef _WIN32
            WSAPOLLFD item{fd, events, 0};
            const int n = WSAPoll(&item, 1, int(until.remainingTime()));
#else
            pollfd item{fd, events, 0};
            const int n = ::poll(&item, 1, int(until.remainingTime()));
#endif
            if (n < 0 && interrupted(error())) continue;
            // A FIN may accompany the last bytes. Let recv consume those first.
            return n > 0 && (item.revents & (events | POLLERR | POLLHUP));
        }
        return false;
    }

public:
    explicit LoopbackTcp(int budgetMs) : deadline(budgetMs) {}
    LoopbackTcp(const LoopbackTcp &) = delete;
    LoopbackTcp &operator=(const LoopbackTcp &) = delete;
    ~LoopbackTcp() {
        if (fd == invalid) return;
#ifdef _WIN32
        closesocket(fd);
#else
        ::close(fd);
#endif
    }

    bool expired() const { return deadline.hasExpired(); }
    bool open(int port) {
        if (port < 1 || port > 65535 || fd != invalid || expired()) return false;
#ifdef _WIN32
        static Winsock runtime;
        if (!runtime.ready) return false;
        fd = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        u_long on = 1;
        if (fd == invalid || ioctlsocket(fd, FIONBIO, &on)) return false;
#else
        fd = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, IPPROTO_TCP);
        if (fd == invalid) return false;
#endif
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(static_cast<unsigned short>(port));
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0) return true;
#ifdef _WIN32
        if (!blocked(error())) return false;
        int len = sizeof(int);
#else
        if (error() != EINPROGRESS) return false;
        socklen_t len = sizeof(int);
#endif
        if (!wait(POLLOUT, std::min(deadline, QDeadlineTimer(300)))) return false;
        int status = 0;
        return ::getsockopt(fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&status), &len) == 0
               && status == 0;
    }

    bool sendAll(const char *data, qsizetype left) {
        while (left > 0 && !expired()) {
            const int size = int(std::min<qsizetype>(left, 65536));
#ifdef _WIN32
            const int n = ::send(fd, data, size, 0);
#else
            const auto n = ::send(fd, data, size, MSG_NOSIGNAL);
#endif
            if (n > 0) { data += n; left -= n; continue; }
            if (n == 0) return false;
            const int code = error();
            if (interrupted(code)) continue;
            if (!blocked(code) || !wait(POLLOUT, deadline)) return false;
        }
        return left == 0;
    }

    int receive(char *data, int capacity) {
        while (!expired()) {
            const auto n = ::recv(fd, data, capacity, 0);
            if (n >= 0) return int(n);
            const int code = error();
            if (interrupted(code)) continue;
            if (!blocked(code) || !wait(POLLIN, deadline)) break;
        }
        return -1;
    }
};
} // namespace Network
