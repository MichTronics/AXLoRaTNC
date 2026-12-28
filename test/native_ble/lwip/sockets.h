#pragma once
#include <stddef.h>
#define SOL_SOCKET 1
#define SO_KEEPALIVE 2
#define IPPROTO_TCP 3
#define TCP_KEEPIDLE 4
#define TCP_KEEPINTVL 5
#define TCP_KEEPCNT 6
#define MSG_PEEK 1
#define MSG_DONTWAIT 2
inline int setsockopt(int, int, int, const void*, size_t) { return 0; }
inline int recv(int, void*, size_t, int) { return 0; }
inline int send(int, const void*, size_t, int) { return -1; }
