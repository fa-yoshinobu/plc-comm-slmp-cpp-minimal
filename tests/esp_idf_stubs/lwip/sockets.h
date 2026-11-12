#pragma once
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstring>

constexpr int AF_INET = 2, SOCK_STREAM = 1, IPPROTO_TCP = 6;
constexpr int SOL_SOCKET = 1, SO_KEEPALIVE = 2, TCP_KEEPIDLE = 3, SO_ERROR = 4;
constexpr int MSG_PEEK = 2, FIONREAD = 5;
using socklen_t = unsigned;
struct sockaddr {};
struct sockaddr_in { int sin_family; uint16_t sin_port; uint32_t sin_addr; };
struct fd_set {};
struct timeval { long tv_sec; long tv_usec; };
#define FD_ZERO(set) ((void)(set))
#define FD_SET(fd, set) ((void)(fd), (void)(set))
inline int test_connect_error = 0, test_socket_error = 0, test_close_count = 0;
inline int test_receive_count = -1, test_send_limit = 2;
inline bool test_eof = false, test_writable = true;
inline uint16_t htons(uint16_t port) { return port; }
inline int inet_pton(int, const char* host, void*) { return std::strcmp(host, "192.0.2.1") == 0; }
inline int socket(int, int, int) { return 7; }
inline int setsockopt(int, int, int, const void*, socklen_t) { return 0; }
inline int connect(int, const sockaddr*, socklen_t) { errno = test_connect_error; return test_connect_error ? -1 : 0; }
inline int close(int) { ++test_close_count; return 0; }
inline int select(int, fd_set*, fd_set*, fd_set*, timeval*) { return test_writable ? 1 : 0; }
inline int getsockopt(int, int, int, void* value, socklen_t*) {
    *static_cast<int*>(value) = test_socket_error; return 0;
}
inline int send(int, const void*, size_t length, int) {
    if (!test_send_limit) { errno = EAGAIN; return -1; }
    return length < static_cast<size_t>(test_send_limit) ? static_cast<int>(length) : test_send_limit;
}
inline int recv(int, void* data, size_t length, int flags) {
    if (test_eof) return 0;
    if (test_receive_count <= 0) { errno = EAGAIN; return -1; }
    const int count = length < static_cast<size_t>(test_receive_count) ? static_cast<int>(length) : test_receive_count;
    std::memset(data, 0x42, count);
    if (!(flags & MSG_PEEK)) test_receive_count -= count;
    return count;
}
inline int ioctl(int, int, int* count) { *count = test_receive_count; return 0; }
