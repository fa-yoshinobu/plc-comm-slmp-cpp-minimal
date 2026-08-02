#ifndef SLMP_TEST_LWIP_SOCKETS_H
#define SLMP_TEST_LWIP_SOCKETS_H

#include <stddef.h>

#ifndef _SSIZE_T_DEFINED
using ssize_t = long long;
#define _SSIZE_T_DEFINED
#endif

constexpr int SOL_SOCKET = 1;
constexpr int SO_KEEPALIVE = 2;
constexpr int IPPROTO_TCP = 6;
constexpr int TCP_KEEPIDLE = 4;
constexpr int MSG_DONTWAIT = 0x40;

inline ssize_t send(int, const void*, size_t length, int) {
    return static_cast<ssize_t>(length);
}

#endif
