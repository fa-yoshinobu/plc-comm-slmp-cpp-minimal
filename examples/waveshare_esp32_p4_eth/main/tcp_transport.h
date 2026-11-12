#pragma once

#include <cerrno>
#include <fcntl.h>
#include "lwip/sockets.h"
#include "esp_timer.h"
#include "slmp_minimal.h"

// Example-local IPv4 transport. Connection and legacy writes are bounded to 3 s.
class TcpTransport final : public slmp::ITransport {
public:
    ~TcpTransport() override { close(); }
    TcpTransport() = default;
    TcpTransport(const TcpTransport&) = delete;
    TcpTransport& operator=(const TcpTransport&) = delete;

    bool connect(const char* host, uint16_t port) override {
        close();
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);
        if (!host || !port || inet_pton(AF_INET, host, &address.sin_addr) != 1) return false;
        fd_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (fd_ < 0) return false;
        const int flags = fcntl(fd_, F_GETFL, 0);
        const int enabled = 1, idle = 30;
        if (flags < 0 || fcntl(fd_, F_SETFL, flags | O_NONBLOCK) < 0 ||
            setsockopt(fd_, SOL_SOCKET, SO_KEEPALIVE, &enabled, sizeof(enabled)) < 0 ||
            setsockopt(fd_, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle)) < 0) {
            close();
            return false;
        }
        if (::connect(fd_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0) {
            if (errno != EINPROGRESS || !waitWritable(3000)) {
                close();
                return false;
            }
            int error = 0;
            socklen_t size = sizeof(error);
            if (getsockopt(fd_, SOL_SOCKET, SO_ERROR, &error, &size) < 0 || error != 0) {
                close();
                return false;
            }
        }
        return true;
    }
    void close() override {
        if (fd_ >= 0) ::close(fd_);
        fd_ = -1;
    }
    bool connected() const override { return fd_ >= 0; }
    size_t maximumRequestFrameSize() const override { return static_cast<size_t>(-1); }
    bool currentDatagramBytesRemaining(size_t&) const override { return false; }

    size_t write(const uint8_t* data, size_t length) override {
        if (!connected() || !data || !length) return 0;
        return result(send(fd_, data, length, 0));
    }
    size_t read(uint8_t* data, size_t length) override {
        if (!connected() || !data || !length) return 0;
        return result(recv(fd_, data, length, 0));
    }
    size_t available() override {
        if (!connected()) return 0;
        // Peek detects orderly close even when FIONREAD would return zero.
        uint8_t byte;
        const int peeked = recv(fd_, &byte, 1, MSG_PEEK);
        if (peeked <= 0) { result(peeked); return 0; }
        int count = 0;
        if (ioctl(fd_, FIONREAD, &count) < 0) { close(); return 0; }
        return static_cast<size_t>(count);
    }
    void cooperativeWait(uint32_t maximum_wait_ms) override {
        if (!maximum_wait_ms) return;
        timeval delay{0, static_cast<long>(maximum_wait_ms > 1 ? 1000 : maximum_wait_ms * 1000)};
        select(0, nullptr, nullptr, nullptr, &delay);
    }
    bool writeAll(const uint8_t* data, size_t length) override {
        return transfer(const_cast<uint8_t*>(data), length, 3000, true);
    }
    bool readExact(uint8_t* data, size_t length, uint32_t timeout_ms) override {
        return transfer(data, length, timeout_ms, false);
    }

private:
    size_t result(int count) {
        if (count > 0) return static_cast<size_t>(count);
        if (count == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) close();
        return 0;
    }
    bool waitWritable(uint32_t timeout_ms) {
        fd_set writable;
        FD_ZERO(&writable);
        FD_SET(fd_, &writable);
        timeval timeout{static_cast<long>(timeout_ms / 1000), static_cast<long>((timeout_ms % 1000) * 1000)};
        return select(fd_ + 1, nullptr, &writable, nullptr, &timeout) > 0;
    }
    bool transfer(uint8_t* data, size_t length, uint32_t timeout_ms, bool sending) {
        if (!data || !connected()) return false;
        const int64_t deadline = esp_timer_get_time() + static_cast<int64_t>(timeout_ms) * 1000;
        size_t offset = 0;
        while (offset < length && connected() && esp_timer_get_time() < deadline) {
            offset += sending ? write(data + offset, length - offset) : read(data + offset, length - offset);
            if (offset < length) cooperativeWait(1);
        }
        if (offset == length) return true;
        close();
        return false;
    }
    int fd_ = -1;
};
