/* SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only */

#ifndef NC_NET_H
#define NC_NET_H

#include <stddef.h>

#include "util.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
typedef SOCKET nc_socket;
#define NC_INVALID INVALID_SOCKET
#define nc_close_socket closesocket
#else
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/select.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <netdb.h>
#include <errno.h>
typedef int nc_socket;
#define NC_INVALID (-1)
#define nc_close_socket close
#endif

int nc_net_global_init(void);
void nc_net_global_cleanup(void);

/* TCP listener on host:port. *actual receives the bound port. */
nc_socket nc_net_listen_tcp(const char *host, int port, int *actual);

/* Unix domain socket listener. Windows builds report the error through err. */
nc_socket nc_net_listen_unix(NcArena *a, const char *path, char **err);

int nc_net_set_nonblocking(nc_socket s, int on);
int nc_net_set_timeout_ms(nc_socket s, int ms);
int nc_net_set_nodelay(nc_socket s);

int nc_net_send_all(nc_socket s, const void *data, size_t len);
int nc_net_recv_all(nc_socket s, void *data, size_t len);

#endif
