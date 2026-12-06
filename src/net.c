/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#include "net.h"

#include <stdio.h>
#include <string.h>

#ifndef _WIN32
#include <sys/un.h>
#include <sys/stat.h>
#include <fcntl.h>
#endif

int nc_net_global_init(void)
{
#ifdef _WIN32
    WSADATA wsa;
    return WSAStartup(MAKEWORD(2, 2), &wsa) == 0 ? 0 : -1;
#else
    return 0;
#endif
}

void nc_net_global_cleanup(void)
{
#ifdef _WIN32
    WSACleanup();
#endif
}

nc_socket nc_net_listen_tcp(const char *host, int port, int *actual)
{
    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);

    struct addrinfo hints;
    struct addrinfo *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
    if (getaddrinfo(host, port_str, &hints, &res) != 0 || !res) return NC_INVALID;

    nc_socket ls = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (ls == NC_INVALID) {
        freeaddrinfo(res);
        return NC_INVALID;
    }
#ifdef _WIN32
    int exclusive = 1;
    setsockopt(ls, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&exclusive, sizeof(exclusive));
#else
    int yes = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
#endif
    if (bind(ls, res->ai_addr, (int)res->ai_addrlen) != 0 || listen(ls, 32) != 0) {
        nc_close_socket(ls);
        freeaddrinfo(res);
        return NC_INVALID;
    }
    freeaddrinfo(res);

    if (actual) {
        *actual = port;
        struct sockaddr_in bound;
        memset(&bound, 0, sizeof(bound));
        socklen_t blen = (socklen_t)sizeof(bound);
        if (getsockname(ls, (struct sockaddr *)&bound, &blen) == 0) {
            *actual = ntohs(bound.sin_port);
        }
    }
    return ls;
}

nc_socket nc_net_listen_unix(NcArena *a, const char *path, char **err)
{
    if (err) *err = NULL;
#ifdef _WIN32
    (void)path;
    if (err) *err = nc_arena_strdup(a, "unix sockets are not supported on Windows; use --port");
    return NC_INVALID;
#else
    if (!path || !path[0]) {
        if (err) *err = nc_arena_strdup(a, "socket path is empty");
        return NC_INVALID;
    }

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    if (strlen(path) >= sizeof(addr.sun_path)) {
        if (err) *err = nc_arena_strdup(a, "socket path is too long");
        return NC_INVALID;
    }
    strncpy(addr.sun_path, path, sizeof(addr.sun_path) - 1);

    nc_socket probe = socket(AF_UNIX, SOCK_STREAM, 0);
    if (probe != NC_INVALID) {
        if (connect(probe, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
            nc_close_socket(probe);
            if (err) *err = nc_arena_strdup(a, "another NomenCode daemon is already using this socket");
            return NC_INVALID;
        }
        nc_close_socket(probe);
    }
    unlink(path);

    nc_socket ls = socket(AF_UNIX, SOCK_STREAM, 0);
    if (ls == NC_INVALID) {
        if (err) *err = nc_arena_printf(a, "cannot create socket: %s", strerror(errno));
        return NC_INVALID;
    }
    if (bind(ls, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        if (err) *err = nc_arena_printf(a, "cannot bind %s: %s", path, strerror(errno));
        nc_close_socket(ls);
        return NC_INVALID;
    }
    chmod(path, 0660);
    if (listen(ls, 32) != 0) {
        if (err) *err = nc_arena_printf(a, "cannot listen on %s: %s", path, strerror(errno));
        nc_close_socket(ls);
        unlink(path);
        return NC_INVALID;
    }
    return ls;
#endif
}

int nc_net_set_nonblocking(nc_socket s, int on)
{
#ifdef _WIN32
    u_long mode = on ? 1 : 0;
    return ioctlsocket(s, FIONBIO, &mode) == 0 ? 0 : -1;
#else
    int flags = fcntl(s, F_GETFL, 0);
    if (flags < 0) return -1;
    if (on) flags |= O_NONBLOCK;
    else flags &= ~O_NONBLOCK;
    return fcntl(s, F_SETFL, flags) == 0 ? 0 : -1;
#endif
}

int nc_net_set_timeout_ms(nc_socket s, int ms)
{
#ifdef _WIN32
    DWORD tv = (DWORD)ms;
    int rc = setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tv, sizeof(tv));
    if (rc == 0) rc = setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tv, sizeof(tv));
    return rc == 0 ? 0 : -1;
#else
    struct timeval tv;
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    int rc = setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    if (rc == 0) rc = setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    return rc == 0 ? 0 : -1;
#endif
}

int nc_net_set_nodelay(nc_socket s)
{
#ifdef _WIN32
    BOOL on = TRUE;
    return setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&on, sizeof(on)) == 0 ? 0 : -1;
#else
    int on = 1;
    return setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on)) == 0 ? 0 : -1;
#endif
}

int nc_net_send_all(nc_socket s, const void *data, size_t len){
    const char *p = (const char *)data;
    size_t off = 0;
    while (off < len) {
        int n = (int)send(s, p + off, (int)(len - off), 0);
        if (n <= 0) return -1;
        off += (size_t)n;
    }
    return 0;
}

int nc_net_recv_all(nc_socket s, void *data, size_t len)
{
    char *p = (char *)data;
    size_t off = 0;
    while (off < len) {
        int n = (int)recv(s, p + off, (int)(len - off), 0);
        if (n <= 0) return -1;
        off += (size_t)n;
    }
    return 0;
}
