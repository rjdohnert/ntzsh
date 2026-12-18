/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <windns.h>
#include <wininet.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdbool.h>
#include <io.h>
#include <fcntl.h>

#include "bsd_builtins.h"
#include "../core/shell.h"
#include "../path/path_utils.h"

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "wininet.lib")

/* ========================================================================= */
/*                              1. NETCAT (NC)                               */
/* ========================================================================= */

typedef struct ThreadArgs {
    SOCKET sock;
    HANDLE hIn;
} ThreadArgs;

static DWORD WINAPI socket_to_stdout_thread(LPVOID param) {
    SOCKET sock = (SOCKET)(uintptr_t)param;
    char buf[4096];
    int n;
    while ((n = recv(sock, buf, sizeof(buf), 0)) > 0) {
        fwrite(buf, 1, n, stdout);
        fflush(stdout);
    }
    return 0;
}

int cmd_nc(Shell *self, int argc, char **argv) {
    (void)self;
    bool listen_mode = false;   /* -l */
    bool zero_io = false;       /* -z (scan mode) */
    bool verbose = false;       /* -v */
    bool udp_mode = false;      /* -u */
    int timeout_sec = 0;        /* -w */
    const char *host = NULL;
    const char *port_str = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && arg[1] != '\0') {
            for (const char *c = arg + 1; *c; c++) {
                if (*c == 'l') listen_mode = true;
                else if (*c == 'z') zero_io = true;
                else if (*c == 'v') verbose = true;
                else if (*c == 'u') udp_mode = true;
                else if (*c == 'w' && i + 1 < argc) {
                    timeout_sec = atoi(argv[++i]);
                    break;
                }
            }
        } else {
            if (!host && !listen_mode) host = arg;
            else if (!port_str) port_str = arg;
            else if (!host && listen_mode) { host = port_str; port_str = arg; }
        }
    }

    if (listen_mode && !port_str && host) {
        port_str = host;
        host = "0.0.0.0";
    }

    if (!port_str) {
        fprintf(stderr, "nc: usage: nc [-l] [-z] [-v] [-u] [-w timeout] [destination] [port]\n");
        return 1;
    }

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "nc: WSAStartup failed\n");
        return 1;
    }

    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = udp_mode ? SOCK_DGRAM : SOCK_STREAM;
    hints.ai_protocol = udp_mode ? IPPROTO_UDP : IPPROTO_TCP;
    if (listen_mode) hints.ai_flags = AI_PASSIVE;

    if (getaddrinfo(host ? host : "127.0.0.1", port_str, &hints, &res) != 0) {
        if (verbose) fprintf(stderr, "nc: cannot resolve host %s\n", host ? host : "127.0.0.1");
        WSACleanup();
        return 1;
    }

    SOCKET sock = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (sock == INVALID_SOCKET) {
        if (verbose) fprintf(stderr, "nc: cannot create socket\n");
        freeaddrinfo(res);
        WSACleanup();
        return 1;
    }

    if (timeout_sec > 0) {
        DWORD tv = timeout_sec * 1000;
        setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tv, sizeof(tv));
        setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tv, sizeof(tv));
    }

    if (listen_mode) {
        BOOL optval = TRUE;
        setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (const char *)&optval, sizeof(optval));

        if (bind(sock, res->ai_addr, (int)res->ai_addrlen) == SOCKET_ERROR) {
            if (verbose) fprintf(stderr, "nc: bind failed on port %s\n", port_str);
            closesocket(sock);
            freeaddrinfo(res);
            WSACleanup();
            return 1;
        }

        if (!udp_mode) {
            if (listen(sock, 1) == SOCKET_ERROR) {
                if (verbose) fprintf(stderr, "nc: listen failed\n");
                closesocket(sock);
                freeaddrinfo(res);
                WSACleanup();
                return 1;
            }

            if (verbose) fprintf(stderr, "listening on [any] %s ...\n", port_str);

            struct sockaddr_in client_addr;
            int client_len = sizeof(client_addr);
            SOCKET client_sock = accept(sock, (struct sockaddr *)&client_addr, &client_len);
            if (client_sock == INVALID_SOCKET) {
                closesocket(sock);
                freeaddrinfo(res);
                WSACleanup();
                return 1;
            }

            if (verbose) {
                char client_ip[INET_ADDRSTRLEN];
                inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, sizeof(client_ip));
                fprintf(stderr, "connect to [127.0.0.1] from (UNKNOWN) [%s] %d\n", client_ip, ntohs(client_addr.sin_port));
            }

            closesocket(sock); /* Stop listening, talk to client */
            sock = client_sock;
        }
    } else {
        if (connect(sock, res->ai_addr, (int)res->ai_addrlen) == SOCKET_ERROR) {
            if (verbose) fprintf(stderr, "nc: connect to %s port %s failed\n", host, port_str);
            closesocket(sock);
            freeaddrinfo(res);
            WSACleanup();
            return 1;
        }

        if (verbose) {
            fprintf(stderr, "Connection to %s %s port [tcp/*] succeeded!\n", host, port_str);
        }

        if (zero_io) {
            closesocket(sock);
            freeaddrinfo(res);
            WSACleanup();
            return 0;
        }
    }

    freeaddrinfo(res);

    /* Bi-directional pump: stdin -> socket, socket -> stdout */
    HANDLE hThread = CreateThread(NULL, 0, socket_to_stdout_thread, (LPVOID)(uintptr_t)sock, 0, NULL);

    char send_buf[4096];
    while (true) {
        int n = _read(_fileno(stdin), send_buf, sizeof(send_buf));
        if (n <= 0) break;
        int sent = send(sock, send_buf, n, 0);
        if (sent <= 0) break;
    }

    shutdown(sock, SD_SEND);
    if (hThread) {
        WaitForSingleObject(hThread, 3000);
        CloseHandle(hThread);
    }
    closesocket(sock);

    WSACleanup();
    return 0;
}

/* ========================================================================= */
/*                              2. FETCH                                     */
/* ========================================================================= */

int cmd_fetch(Shell *self, int argc, char **argv) {
    (void)self;
    const char *out_file = NULL; /* -o */
    bool quiet = false;          /* -q */
    bool status_only = false;    /* -s */
    const char *url = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-o") == 0 && i + 1 < argc) out_file = argv[++i];
        else if (strcmp(arg, "-q") == 0) quiet = true;
        else if (strcmp(arg, "-s") == 0) status_only = true;
        else if (arg[0] != '-') url = arg;
    }

    if (!url) {
        fprintf(stderr, "fetch: usage: fetch [-o output] [-q] [-s] URL\n");
        return 1;
    }

    char default_filename[MAX_PATH];
    if (!out_file && !status_only) {
        const char *last_slash = strrchr(url, '/');
        const char *last_bslash = strrchr(url, '\\');
        if (last_bslash && (!last_slash || last_bslash > last_slash)) last_slash = last_bslash;
        if (last_slash && *(last_slash + 1)) {
            strncpy(default_filename, last_slash + 1, sizeof(default_filename) - 1);
            default_filename[sizeof(default_filename) - 1] = '\0';
            char *qmark = strchr(default_filename, '?');
            if (qmark) *qmark = '\0';
            if (strstr(default_filename, "..") != NULL || strchr(default_filename, ':') != NULL || default_filename[0] == '\0') {
                strcpy(default_filename, "index.html");
            }
        } else {
            strcpy(default_filename, "index.html");
        }
        out_file = default_filename;
    }

    HINTERNET hInternet = InternetOpenA("fetch/1.0 (Windows NTZSH)", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (!hInternet) {
        fprintf(stderr, "fetch: cannot initialize Internet subsystem\n");
        return 1;
    }

    HINTERNET hUrl = InternetOpenUrlA(hInternet, url, NULL, 0,
                                     INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE, 0);
    if (!hUrl) {
        DWORD err = GetLastError();
        fprintf(stderr, "fetch: %s: connection failed (error %lu)\n", url, err);
        InternetCloseHandle(hInternet);
        return 1;
    }

    DWORD status_code = 0;
    DWORD status_size = sizeof(status_code);
    HttpQueryInfoA(hUrl, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status_code, &status_size, NULL);

    DWORD content_len = 0;
    DWORD clen_size = sizeof(content_len);
    HttpQueryInfoA(hUrl, HTTP_QUERY_CONTENT_LENGTH | HTTP_QUERY_FLAG_NUMBER, &content_len, &clen_size, NULL);

    if (status_only) {
        printf("URL: %s\n", url);
        printf("Status: %lu\n", status_code);
        if (content_len > 0) printf("Content-Length: %lu bytes\n", content_len);
        InternetCloseHandle(hUrl);
        InternetCloseHandle(hInternet);
        return (status_code >= 200 && status_code < 400) ? 0 : 1;
    }

    if (status_code >= 400) {
        fprintf(stderr, "fetch: HTTP error %lu\n", status_code);
        InternetCloseHandle(hUrl);
        InternetCloseHandle(hInternet);
        return 1;
    }

    FILE *fp = NULL;
    int old_stdout_mode = -1;
    if (strcmp(out_file, "-") == 0) {
        fp = stdout;
        fflush(stdout);
        old_stdout_mode = _setmode(_fileno(stdout), _O_BINARY);
    } else {
        char win32_out[MAX_PATH];
        path_to_win32(out_file, win32_out, sizeof(win32_out));
        fp = fopen(win32_out, "wb");
        if (!fp) {
            fprintf(stderr, "fetch: cannot open %s for writing\n", out_file);
            InternetCloseHandle(hUrl);
            InternetCloseHandle(hInternet);
            return 1;
        }
    }

    if (!quiet) {
        if (content_len > 0) {
            printf("fetch: downloading %s (%lu bytes)...\n", out_file, content_len);
        } else {
            printf("fetch: downloading %s...\n", out_file);
        }
        fflush(stdout);
    }

    char buffer[8192];
    DWORD bytes_read = 0;
    DWORD total_received = 0;
    bool transfer_ok = true;

    for (;;) {
        bytes_read = 0;
        if (!InternetReadFile(hUrl, buffer, sizeof(buffer), &bytes_read)) {
            transfer_ok = false;
            break;
        }
        if (bytes_read == 0) break;
        if (fwrite(buffer, 1, bytes_read, fp) != bytes_read) {
            transfer_ok = false;
            break;
        }
        total_received += bytes_read;
    }
    if (fp != stdout && fclose(fp) != 0) transfer_ok = false;
    if (fp == stdout) {
        fflush(stdout);
        if (old_stdout_mode != -1) _setmode(_fileno(stdout), old_stdout_mode);
    }
    InternetCloseHandle(hUrl);
    InternetCloseHandle(hInternet);

    if (!quiet) {
        printf("fetch: %s: %lu bytes received\n", out_file, total_received);
    }
    if (!transfer_ok) {
        fprintf(stderr, "fetch: transfer failed after %lu bytes\n", total_received);
        return 1;
    }
    return 0;
}


/* ========================================================================= */
/*                             3. IFCONFIG                                   */
/* ========================================================================= */

#include <iphlpapi.h>
#pragma comment(lib, "iphlpapi.lib")

int cmd_ifconfig(Shell *self, int argc, char **argv) {
    (void)self;
    bool list_names_only = false; /* -l */
    bool show_up_only = false;    /* -u */
    bool show_down_only = false;  /* -d */
    bool verbose = false;         /* -v */
    const char *target_if = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-l") == 0) {
            list_names_only = true;
        } else if (strcmp(argv[i], "-u") == 0) {
            show_up_only = true;
        } else if (strcmp(argv[i], "-d") == 0) {
            show_down_only = true;
        } else if (strcmp(argv[i], "-v") == 0) {
            verbose = true;
        } else if (strcmp(argv[i], "-a") == 0) {
            /* default behavior */
        } else if (strcmp(argv[i], "-help") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("Usage: ifconfig [-a] [-l] [-u] [-d] [-v] [interface]\n");
            return 0;
        } else if (argv[i][0] != '-') {
            target_if = argv[i];
        }
    }

    ULONG buf_len = 15000;
    PIP_ADAPTER_ADDRESSES adapters = (PIP_ADAPTER_ADDRESSES)malloc(buf_len);
    if (!adapters) return 1;

    ULONG flags = GAA_FLAG_INCLUDE_PREFIX | GAA_FLAG_INCLUDE_GATEWAYS;
    ULONG ret = GetAdaptersAddresses(AF_UNSPEC, flags, NULL, adapters, &buf_len);
    if (ret == ERROR_BUFFER_OVERFLOW) {
        free(adapters);
        adapters = (PIP_ADAPTER_ADDRESSES)malloc(buf_len);
        if (!adapters) return 1;
        ret = GetAdaptersAddresses(AF_UNSPEC, flags, NULL, adapters, &buf_len);
    }

    if (ret != NO_ERROR) {
        free(adapters);
        fprintf(stderr, "ifconfig: failed to query network adapter addresses (%lu)\n", ret);
        return 1;
    }

    int if_index = 0;
    bool first_l = true;

    for (PIP_ADAPTER_ADDRESSES curr = adapters; curr != NULL; curr = curr->Next) {
        bool is_up = (curr->OperStatus == IfOperStatusUp);
        if (show_up_only && !is_up) continue;
        if (show_down_only && is_up) continue;

        char if_name[128];
        if (curr->IfType == IF_TYPE_SOFTWARE_LOOPBACK) {
            snprintf(if_name, sizeof(if_name), "lo%d", if_index);
        } else if (curr->IfType == IF_TYPE_IEEE80211) {
            snprintf(if_name, sizeof(if_name), "wlan%d", if_index);
        } else {
            snprintf(if_name, sizeof(if_name), "eth%d", if_index);
        }

        char friendly[256] = {0};
        if (WideCharToMultiByte(CP_UTF8, 0, curr->FriendlyName, -1, friendly, sizeof(friendly) - 1, NULL, NULL) == 0) {
            friendly[0] = '\0';
        }

        if (target_if) {
            if (_stricmp(target_if, if_name) != 0 &&
                _stricmp(target_if, curr->AdapterName) != 0 &&
                _stricmp(target_if, friendly) != 0) {
                if_index++;
                continue;
            }
        }

        if (list_names_only) {
            if (!first_l) putchar(' ');
            fputs(if_name, stdout);
            first_l = false;
            if_index++;
            continue;
        }

        /* BSD interface header line: em0: flags=8843<UP,BROADCAST,RUNNING,SIMPLEX,MULTICAST> metric 0 mtu 1500 */
        printf("%s: flags=8843<%s,BROADCAST,MULTICAST> metric 0 mtu %lu\n",
               if_name, is_up ? "UP,RUNNING" : "DOWN", (unsigned long)curr->Mtu);

        /* Description / options */
        char desc[256] = {0};
        if (WideCharToMultiByte(CP_UTF8, 0, curr->Description, -1, desc, sizeof(desc) - 1, NULL, NULL) == 0) {
            desc[0] = '\0';
        }
        if (verbose || desc[0]) {
            printf("\tdescription: %s (%s)\n", friendly, desc);
        }

        /* MAC Address (ether / lladdr) */
        if (curr->PhysicalAddressLength == 6) {
            printf("\tether %02x:%02x:%02x:%02x:%02x:%02x\n",
                   curr->PhysicalAddress[0], curr->PhysicalAddress[1],
                   curr->PhysicalAddress[2], curr->PhysicalAddress[3],
                   curr->PhysicalAddress[4], curr->PhysicalAddress[5]);
        }

        /* IP Addresses */
        for (PIP_ADAPTER_UNICAST_ADDRESS ua = curr->FirstUnicastAddress; ua != NULL; ua = ua->Next) {
            char ip_str[INET6_ADDRSTRLEN] = {0};
            if (ua->Address.lpSockaddr->sa_family == AF_INET) {
                struct sockaddr_in *sin = (struct sockaddr_in *)ua->Address.lpSockaddr;
                inet_ntop(AF_INET, &sin->sin_addr, ip_str, sizeof(ip_str));

                /* Calculate mask from OnLinkPrefixLength */
                ULONG prefix = ua->OnLinkPrefixLength;
                if (prefix > 32) prefix = 32;
                ULONG mask = (prefix == 0) ? 0 : (~0UL << (32 - prefix));
                struct in_addr mask_in;
                mask_in.s_addr = htonl(mask);
                char mask_str[INET_ADDRSTRLEN] = {0};
                inet_ntop(AF_INET, &mask_in, mask_str, sizeof(mask_str));

                /* Calculate broadcast */
                struct in_addr bcast_in;
                bcast_in.s_addr = sin->sin_addr.s_addr | ~mask_in.s_addr;
                char bcast_str[INET_ADDRSTRLEN] = {0};
                inet_ntop(AF_INET, &bcast_in, bcast_str, sizeof(bcast_str));

                printf("\tinet %s netmask %s broadcast %s\n", ip_str, mask_str, bcast_str);
            } else if (ua->Address.lpSockaddr->sa_family == AF_INET6) {
                struct sockaddr_in6 *sin6 = (struct sockaddr_in6 *)ua->Address.lpSockaddr;
                inet_ntop(AF_INET6, &sin6->sin6_addr, ip_str, sizeof(ip_str));
                printf("\tinet6 %s prefixlen %u\n", ip_str, (unsigned int)ua->OnLinkPrefixLength);
            }
        }

        /* Status */
        printf("\tstatus: %s\n", is_up ? "active" : "no carrier");

        if_index++;
    }

    if (list_names_only) {
        printf("\n");
    }

    free(adapters);
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              6. NETSTAT                                   */
/* ========================================================================= */

int cmd_netstat(Shell *self, int argc, char **argv) {
    (void)self;
    bool show_all = false;     /* -a */
    bool numeric = false;      /* -n */
    bool show_routing = false; /* -r */
    bool show_stats = false;   /* -s */
    const char *proto_filter = NULL; /* -p proto */

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '-' && arg[1] != '\0') {
            for (const char *c = arg + 1; *c; c++) {
                if (*c == 'a') show_all = true;
                else if (*c == 'n') numeric = true;
                else if (*c == 'r') show_routing = true;
                else if (*c == 's') show_stats = true;
                else if (*c == 'p' && i + 1 < argc) {
                    proto_filter = argv[++i];
                    break;
                }
            }
        }
    }

    if (show_stats) {
        MIB_TCPSTATS tcp_stats;
        MIB_UDPSTATS udp_stats;
        if (GetTcpStatistics(&tcp_stats) == NO_ERROR) {
            printf("tcp:\n");
            printf("\t%lu active opens, %lu passive opens\n", tcp_stats.dwActiveOpens, tcp_stats.dwPassiveOpens);
            printf("\t%lu failed connection attempts, %lu connection resets\n", tcp_stats.dwAttemptFails, tcp_stats.dwEstabResets);
            printf("\t%lu current established connections\n", tcp_stats.dwCurrEstab);
            printf("\t%lu segments received, %lu segments sent\n", tcp_stats.dwInSegs, tcp_stats.dwOutSegs);
            printf("\t%lu segments retransmitted\n", tcp_stats.dwRetransSegs);
        }
        if (GetUdpStatistics(&udp_stats) == NO_ERROR) {
            printf("udp:\n");
            printf("\t%lu datagrams received, %lu datagrams sent\n", udp_stats.dwInDatagrams, udp_stats.dwOutDatagrams);
            printf("\t%lu receive errors, %lu missing ports\n", udp_stats.dwInErrors, udp_stats.dwNoPorts);
        }
        return 0;
    }

    if (show_routing) {
        PMIB_IPFORWARDTABLE route_tbl = NULL;
        ULONG r_size = 0;
        if (GetIpForwardTable(NULL, &r_size, TRUE) == ERROR_INSUFFICIENT_BUFFER) {
            route_tbl = (PMIB_IPFORWARDTABLE)malloc(r_size);
            if (route_tbl) {
                if (GetIpForwardTable(route_tbl, &r_size, TRUE) == NO_ERROR) {
                    printf("Routing tables\n\nInternet:\n");
                    printf("%-18s %-18s %-6s %-8s %-6s\n", "Destination", "Gateway", "Flags", "Metric", "Interface");
                    for (DWORD i = 0; i < route_tbl->dwNumEntries; i++) {
                        MIB_IPFORWARDROW *row = &route_tbl->table[i];
                        struct in_addr dest, gw;
                        dest.s_addr = row->dwForwardDest;
                        gw.s_addr = row->dwForwardNextHop;
                        char dest_str[32], gw_str[32];
                        if (dest.s_addr == 0) strcpy(dest_str, "default");
                        else inet_ntop(AF_INET, &dest, dest_str, sizeof(dest_str));
                        inet_ntop(AF_INET, &gw, gw_str, sizeof(gw_str));

                        char flags[8] = "U";
                        if (gw.s_addr != 0) strcat(flags, "G");
                        printf("%-18s %-18s %-6s %-8lu %-6lu\n", dest_str, gw_str, flags, row->dwForwardMetric1, row->dwForwardIfIndex);
                    }
                }
                free(route_tbl);
            }
        }
        return 0;
    }

    printf("Active Internet connections%s\n", show_all ? " (including servers)" : "");
    printf("%-6s %-6s %-6s %-22s %-22s %-12s %-6s\n", "Proto", "Recv-Q", "Send-Q", "Local Address", "Foreign Address", "(state)", "PID");

    bool do_tcp = (!proto_filter || _stricmp(proto_filter, "tcp") == 0);
    bool do_udp = (!proto_filter || _stricmp(proto_filter, "udp") == 0);

    static const char *tcp_states[] = {
        "???", "CLOSED", "LISTEN", "SYN_SENT", "SYN_RCVD",
        "ESTABLISHED", "FIN_WAIT1", "FIN_WAIT2", "CLOSE_WAIT",
        "CLOSING", "LAST_ACK", "TIME_WAIT", "DELETE_TCB"
    };

    if (do_tcp) {
        PMIB_TCPTABLE2 tcp_table = NULL;
        ULONG size = 0;
        if (GetTcpTable2(NULL, &size, TRUE) == ERROR_INSUFFICIENT_BUFFER) {
            tcp_table = (PMIB_TCPTABLE2)malloc(size);
            if (tcp_table) {
                if (GetTcpTable2(tcp_table, &size, TRUE) == NO_ERROR) {
                    for (DWORD i = 0; i < tcp_table->dwNumEntries; i++) {
                        MIB_TCPROW2 *row = &tcp_table->table[i];
                        DWORD state = row->dwState;
                        if (!show_all && state == MIB_TCP_STATE_LISTEN) continue;

                        struct in_addr local_in, remote_in;
                        local_in.s_addr = row->dwLocalAddr;
                        remote_in.s_addr = row->dwRemoteAddr;

                        char local_str[32], remote_str[32];
                        char local_ip[20], remote_ip[20];
                        inet_ntop(AF_INET, &local_in, local_ip, sizeof(local_ip));
                        inet_ntop(AF_INET, &remote_in, remote_ip, sizeof(remote_ip));

                        int local_port = ntohs((u_short)row->dwLocalPort);
                        int remote_port = ntohs((u_short)row->dwRemotePort);

                        const char *local_port_name = NULL;
                        if (!numeric) {
                            struct servent *service = getservbyport(row->dwLocalPort, "tcp");
                            if (service) local_port_name = service->s_name;
                        }
                        if (local_port_name) {
                            snprintf(local_str, sizeof(local_str), "%s:%s",
                                     (local_in.s_addr == 0) ? "*" : local_ip, local_port_name);
                        } else {
                            snprintf(local_str, sizeof(local_str), "%s:%d",
                                     (local_in.s_addr == 0) ? "*" : local_ip, local_port);
                        }
                        if (state == MIB_TCP_STATE_LISTEN || remote_in.s_addr == 0) {
                            snprintf(remote_str, sizeof(remote_str), "*:*");
                        } else {
                            const char *remote_port_name = NULL;
                            if (!numeric) {
                                struct servent *service = getservbyport(row->dwRemotePort, "tcp");
                                if (service) remote_port_name = service->s_name;
                            }
                            if (remote_port_name) {
                                snprintf(remote_str, sizeof(remote_str), "%s:%s",
                                         remote_ip, remote_port_name);
                            } else {
                                snprintf(remote_str, sizeof(remote_str), "%s:%d",
                                         remote_ip, remote_port);
                            }
                        }

                        const char *st_name = (state >= 1 && state <= 12) ? tcp_states[state] : "UNKNOWN";
                        printf("%-6s %-6d %-6d %-22s %-22s %-12s %-lu\n",
                               "tcp4", 0, 0, local_str, remote_str, st_name, row->dwOwningPid);
                    }
                }
                free(tcp_table);
            }
        }
    }

    if (do_udp) {
        PMIB_UDPTABLE udp_table = NULL;
        ULONG size = 0;
        if (GetUdpTable(NULL, &size, TRUE) == ERROR_INSUFFICIENT_BUFFER) {
            udp_table = (PMIB_UDPTABLE)malloc(size);
            if (udp_table) {
                if (GetUdpTable(udp_table, &size, TRUE) == NO_ERROR) {
                    for (DWORD i = 0; i < udp_table->dwNumEntries; i++) {
                        MIB_UDPROW *row = &udp_table->table[i];
                        struct in_addr local_in;
                        local_in.s_addr = row->dwLocalAddr;
                        char local_ip[20];
                        inet_ntop(AF_INET, &local_in, local_ip, sizeof(local_ip));
                        int local_port = ntohs((u_short)row->dwLocalPort);

                        char local_str[32];
                        const char *local_port_name = NULL;
                        if (!numeric) {
                            struct servent *service = getservbyport(row->dwLocalPort, "udp");
                            if (service) local_port_name = service->s_name;
                        }
                        if (local_port_name) {
                            snprintf(local_str, sizeof(local_str), "%s:%s",
                                     (local_in.s_addr == 0) ? "*" : local_ip, local_port_name);
                        } else {
                            snprintf(local_str, sizeof(local_str), "%s:%d",
                                     (local_in.s_addr == 0) ? "*" : local_ip, local_port);
                        }
                        printf("%-6s %-6d %-6d %-22s %-22s\n",
                               "udp4", 0, 0, local_str, "*:*");
                    }
                }
                free(udp_table);
            }
        }
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                                7. PING                                    */
/* ========================================================================= */

int cmd_ping(Shell *self, int argc, char **argv) {
    (void)self;
    int count = 4;             /* -c count */
    int timeout_ms = 1000;     /* -t timeout */
    int packet_size = 56;      /* -s packetsize (BSD default: 56 data bytes) */
    bool quiet = false;        /* -q */
    int interval_ms = 1000;    /* -i interval */
    const char *target = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-c") == 0 && i + 1 < argc) {
            count = atoi(argv[++i]);
        } else if (strcmp(arg, "-t") == 0 && i + 1 < argc) {
            timeout_ms = atoi(argv[++i]) * 1000;
        } else if (strcmp(arg, "-s") == 0 && i + 1 < argc) {
            packet_size = atoi(argv[++i]);
        } else if (strcmp(arg, "-i") == 0 && i + 1 < argc) {
            interval_ms = (int)(atof(argv[++i]) * 1000);
        } else if (strcmp(arg, "-q") == 0) {
            quiet = true;
        } else if (arg[0] != '-') {
            target = arg;
        }
    }

    if (!target) {
        fprintf(stderr, "usage: ping [-c count] [-t timeout] [-s packetsize] [-i interval] [-q] host\n");
        return 1;
    }

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "ping: Winsock initialization failed\n");
        return 1;
    }

    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    if (getaddrinfo(target, NULL, &hints, &res) != 0 || !res) {
        fprintf(stderr, "ping: cannot resolve %s: Unknown host\n", target);
        WSACleanup();
        return 2;
    }

    struct sockaddr_in *sin = (struct sockaddr_in *)res->ai_addr;
    IPAddr ip = sin->sin_addr.s_addr;
    char ip_str[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &sin->sin_addr, ip_str, sizeof(ip_str));
    freeaddrinfo(res);

    HANDLE hIcmp = IcmpCreateFile();
    if (hIcmp == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "ping: failed to initialize ICMP\n");
        WSACleanup();
        return 1;
    }

    if (timeout_ms < 0) timeout_ms = 1000;
    if (interval_ms < 0) interval_ms = 1000;
    if (packet_size < 0) packet_size = 0;
    if (packet_size > 65500) packet_size = 65500;

    char *send_data = (char *)malloc(packet_size ? packet_size : 1);
    if (!send_data) { IcmpCloseHandle(hIcmp); WSACleanup(); return 1; }
    for (int k = 0; k < packet_size; k++) send_data[k] = (char)('a' + (k % 26));

    DWORD reply_size = sizeof(ICMP_ECHO_REPLY) + packet_size + 32;
    char *reply_buf = (char *)malloc(reply_size);
    if (!reply_buf) { free(send_data); IcmpCloseHandle(hIcmp); WSACleanup(); return 1; }

    printf("PING %s (%s): %d data bytes\n", target, ip_str, packet_size);
    fflush(stdout);

    int transmitted = 0;
    int received = 0;
    double min_rtt = 999999.0, max_rtt = 0.0, sum_rtt = 0.0;
    DWORD start_time = GetTickCount();

    for (int seq = 0; seq < count; seq++) {
        transmitted++;
        DWORD ret = IcmpSendEcho(hIcmp, ip, send_data, (WORD)packet_size, NULL, reply_buf, reply_size, timeout_ms);
        if (ret > 0) {
            PICMP_ECHO_REPLY echo = (PICMP_ECHO_REPLY)reply_buf;
            if (echo->Status == IP_SUCCESS) {
                received++;
                double rtt = (double)echo->RoundTripTime;
                if (rtt < min_rtt) min_rtt = rtt;
                if (rtt > max_rtt) max_rtt = rtt;
                sum_rtt += rtt;
                if (!quiet) {
                    printf("%ld bytes from %s: icmp_seq=%d ttl=%u time=%.1f ms\n",
                           (long)(echo->DataSize + 8), ip_str, seq, (unsigned int)echo->Options.Ttl, rtt);
                    fflush(stdout);
                }
            } else if (!quiet) {
                printf("Request timeout for icmp_seq %d\n", seq);
                fflush(stdout);
            }
        } else if (!quiet) {
            printf("Request timeout for icmp_seq %d\n", seq);
            fflush(stdout);
        }

        if (seq < count - 1 && interval_ms > 0) Sleep(interval_ms);
    }

    DWORD total_time = GetTickCount() - start_time;
    double loss = (transmitted > 0) ? ((double)(transmitted - received) / (double)transmitted * 100.0) : 0.0;

    printf("\n--- %s ping statistics ---\n", target);
    printf("%d packets transmitted, %d packets received, %.1f%% packet loss, time %lums\n",
           transmitted, received, loss, (unsigned long)total_time);
    if (received > 0) {
        double avg_rtt = sum_rtt / (double)received;
        printf("round-trip min/avg/max = %.1f/%.1f/%.1f ms\n", min_rtt, avg_rtt, max_rtt);
    }
    fflush(stdout);

    IcmpCloseHandle(hIcmp);
    free(send_data);
    free(reply_buf);
    WSACleanup();
    return (received > 0) ? 0 : 1;
}

/* ========================================================================= */
/*                             8. TRACEROUTE                                 */
/* ========================================================================= */

int cmd_traceroute(Shell *self, int argc, char **argv) {
    (void)self;
    int max_ttl = 30;          /* -m max_ttl */
    int wait_sec = 3;          /* -w waittime */
    int nqueries = 3;          /* -q nqueries */
    bool numeric = false;      /* -n */
    const char *target = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-m") == 0 && i + 1 < argc) {
            max_ttl = atoi(argv[++i]);
        } else if (strcmp(arg, "-w") == 0 && i + 1 < argc) {
            wait_sec = atoi(argv[++i]);
        } else if (strcmp(arg, "-q") == 0 && i + 1 < argc) {
            nqueries = atoi(argv[++i]);
        } else if (strcmp(arg, "-n") == 0) {
            numeric = true;
        } else if (arg[0] != '-') {
            target = arg;
        }
    }

    if (!target) {
        fprintf(stderr, "usage: traceroute [-m max_ttl] [-w wait] [-q nqueries] [-n] host\n");
        return 1;
    }

    if (max_ttl < 1) max_ttl = 1;
    if (max_ttl > 255) max_ttl = 255;

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "traceroute: Winsock initialization failed\n");
        return 1;
    }

    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    if (getaddrinfo(target, NULL, &hints, &res) != 0 || !res) {
        fprintf(stderr, "traceroute: cannot resolve %s: Unknown host\n", target);
        WSACleanup();
        return 2;
    }

    struct sockaddr_in *sin = (struct sockaddr_in *)res->ai_addr;
    IPAddr target_ip = sin->sin_addr.s_addr;
    char target_ip_str[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &sin->sin_addr, target_ip_str, sizeof(target_ip_str));
    freeaddrinfo(res);

    HANDLE hIcmp = IcmpCreateFile();
    if (hIcmp == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "traceroute: failed to initialize ICMP\n");
        WSACleanup();
        return 1;
    }

    if (wait_sec < 0) wait_sec = 1;
    char send_data[32] = "ntzsh traceroute probe";
    DWORD reply_size = sizeof(ICMP_ECHO_REPLY) + sizeof(send_data) + 64;
    char *reply_buf = (char *)malloc(reply_size);
    if (!reply_buf) { IcmpCloseHandle(hIcmp); WSACleanup(); return 1; }

    printf("traceroute to %s (%s), %d hops max, %d byte packets\n",
           target, target_ip_str, max_ttl, (int)sizeof(send_data));
    fflush(stdout);

    bool reached_dest = false;
    for (int ttl = 1; ttl <= max_ttl && !reached_dest; ttl++) {
        printf("%2d ", ttl);
        fflush(stdout);

        char last_ip[INET_ADDRSTRLEN] = {0};
        IP_OPTION_INFORMATION ip_opts;
        memset(&ip_opts, 0, sizeof(ip_opts));
        ip_opts.Ttl = (UCHAR)ttl;

        for (int q = 0; q < nqueries; q++) {
            DWORD timeout_ms = (DWORD)(wait_sec * 1000);
            DWORD ret = IcmpSendEcho(hIcmp, target_ip, send_data, sizeof(send_data), &ip_opts, reply_buf, reply_size, timeout_ms);
            if (ret > 0) {
                PICMP_ECHO_REPLY echo = (PICMP_ECHO_REPLY)reply_buf;
                if (echo->Status == IP_SUCCESS || echo->Status == IP_TTL_EXPIRED_TRANSIT) {
                    struct in_addr from_addr;
                    from_addr.s_addr = echo->Address;
                    char from_str[INET_ADDRSTRLEN];
                    inet_ntop(AF_INET, &from_addr, from_str, sizeof(from_str));
                    bool print_host = (strcmp(last_ip, from_str) != 0);
                    strncpy(last_ip, from_str, sizeof(last_ip) - 1);
                    last_ip[sizeof(last_ip) - 1] = '\0';

                    char display_name[NI_MAXHOST] = {0};
                    const char *display = from_str;
                    if (!numeric && print_host) {
                        struct sockaddr_in source_addr;
                        memset(&source_addr, 0, sizeof(source_addr));
                        source_addr.sin_family = AF_INET;
                        source_addr.sin_addr = from_addr;
                        if (getnameinfo((struct sockaddr *)&source_addr, sizeof(source_addr),
                                        display_name, sizeof(display_name),
                                        NULL, 0, 0) == 0) {
                            display = display_name;
                        }
                    }
                    printf(" %s  %lu ms", print_host ? display : "", (unsigned long)echo->RoundTripTime);
                    if (echo->Address == target_ip) reached_dest = true;
                } else {
                    printf(" *");
                }
            } else {
                printf(" *");
            }
            fflush(stdout);
        }
        printf("\n");
        fflush(stdout);
    }

    IcmpCloseHandle(hIcmp);
    free(reply_buf);
    WSACleanup();
    return 0;
}

/* ========================================================================= */
/*                                9. ARP                                     */
/* ========================================================================= */

int cmd_arp(Shell *self, int argc, char **argv) {
    (void)self;
    const char *delete_host = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-a") == 0) {
            continue;
        } else if (strcmp(arg, "-d") == 0 && i + 1 < argc) {
            delete_host = argv[++i];
        }
    }

    if (delete_host) {
        struct in_addr del_in;
        if (inet_pton(AF_INET, delete_host, &del_in) == 1) {
            DWORD if_idx = 0;
            ULONG tbl_sz = 0;
            if (GetIpNetTable(NULL, &tbl_sz, FALSE) == ERROR_INSUFFICIENT_BUFFER) {
                PMIB_IPNETTABLE tbl = (PMIB_IPNETTABLE)malloc(tbl_sz);
                if (tbl) {
                    if (GetIpNetTable(tbl, &tbl_sz, FALSE) == NO_ERROR) {
                        for (DWORD i = 0; i < tbl->dwNumEntries; i++) {
                            if (tbl->table[i].dwAddr == del_in.s_addr) {
                                if_idx = tbl->table[i].dwIndex;
                                break;
                            }
                        }
                    }
                    free(tbl);
                }
            }
            MIB_IPNETROW row;
            memset(&row, 0, sizeof(row));
            row.dwIndex = if_idx;
            row.dwAddr = del_in.s_addr;
            if (DeleteIpNetEntry(&row) == NO_ERROR) {
                printf("%s deleted\n", delete_host);
                return 0;
            } else {
                fprintf(stderr, "arp: cannot delete %s: Entry not found or access denied\n", delete_host);
                return 1;
            }
        }
        return 1;
    }

    ULONG size = 0;
    if (GetIpNetTable(NULL, &size, FALSE) == ERROR_INSUFFICIENT_BUFFER) {
        PMIB_IPNETTABLE table = (PMIB_IPNETTABLE)malloc(size);
        if (table) {
            if (GetIpNetTable(table, &size, FALSE) == NO_ERROR) {
                for (DWORD i = 0; i < table->dwNumEntries; i++) {
                    MIB_IPNETROW *row = &table->table[i];
                    if (row->dwType == MIB_IPNET_TYPE_INVALID) continue;

                    struct in_addr ip_in;
                    ip_in.s_addr = row->dwAddr;
                    char ip_str[INET_ADDRSTRLEN];
                    inet_ntop(AF_INET, &ip_in, ip_str, sizeof(ip_str));

                    char mac_str[32] = {0};
                    if (row->dwPhysAddrLen == 6) {
                        snprintf(mac_str, sizeof(mac_str), "%02x:%02x:%02x:%02x:%02x:%02x",
                                 row->bPhysAddr[0], row->bPhysAddr[1], row->bPhysAddr[2],
                                 row->bPhysAddr[3], row->bPhysAddr[4], row->bPhysAddr[5]);
                    } else {
                        strcpy(mac_str, "(incomplete)");
                    }

                    const char *type_str = "dynamic";
                    if (row->dwType == MIB_IPNET_TYPE_STATIC) type_str = "permanent";

                    printf("? (%s) at %s on if%lu [%s]\n", ip_str, mac_str, row->dwIndex, type_str);
                }
            }
            free(table);
        }
    }

    fflush(stdout);
    return 0;
}


/* ========================================================================= */
/*                              10. SOCKSTAT                                 */
/* ========================================================================= */

int cmd_sockstat(Shell *self, int argc, char **argv) {
    (void)self;
    bool ipv6_only = false;  /* -6 */
    bool connected = false;  /* -c */
    bool listening = false;  /* -l */
    const char *proto_filter = NULL; /* -P tcp|udp */
    int port_filter = 0;     /* -p port */

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-4") == 0) { /* IPv4 default */ }
        else if (strcmp(arg, "-6") == 0) ipv6_only = true;
        else if (strcmp(arg, "-c") == 0) connected = true;
        else if (strcmp(arg, "-l") == 0) listening = true;
        else if (strcmp(arg, "-P") == 0 && i + 1 < argc) proto_filter = argv[++i];
        else if (strcmp(arg, "-p") == 0 && i + 1 < argc) port_filter = atoi(argv[++i]);
    }
    (void)ipv6_only;

    if (!connected && !listening) {
        connected = true;
        listening = true;
    }

    printf("%-10s %-16s %-6s %-6s %-22s %-22s\n",
           "USER", "COMMAND", "PID", "PROTO", "LOCAL ADDRESS", "FOREIGN ADDRESS");

    /* TCP Table with Process Ownership */
    ULONG size = 0;
    if (GetExtendedTcpTable(NULL, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) == ERROR_INSUFFICIENT_BUFFER) {
        PMIB_TCPTABLE_OWNER_PID pTable = (PMIB_TCPTABLE_OWNER_PID)malloc(size);
        if (pTable) {
            if (GetExtendedTcpTable(pTable, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) == NO_ERROR) {
                for (DWORD i = 0; i < pTable->dwNumEntries; i++) {
                    MIB_TCPROW_OWNER_PID *row = &pTable->table[i];
                    bool is_listen = (row->dwState == MIB_TCP_STATE_LISTEN);
                    if (is_listen && !listening) continue;
                    if (!is_listen && !connected) continue;
                    if (proto_filter && _stricmp(proto_filter, "tcp") != 0) continue;

                    int lport = ntohs((u_short)row->dwLocalPort);
                    int rport = ntohs((u_short)row->dwRemotePort);
                    if (port_filter && lport != port_filter && rport != port_filter) continue;

                    struct in_addr in_loc, in_rem;
                    in_loc.s_addr = row->dwLocalAddr;
                    in_rem.s_addr = row->dwRemoteAddr;
                    char loc_str[64], rem_str[64];
                    snprintf(loc_str, sizeof(loc_str), "%s:%d", inet_ntoa(in_loc), lport);
                    if (is_listen) {
                        snprintf(rem_str, sizeof(rem_str), "*:*");
                    } else {
                        snprintf(rem_str, sizeof(rem_str), "%s:%d", inet_ntoa(in_rem), rport);
                    }

                    char proc_name[MAX_PATH] = "System";
                    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, row->dwOwningPid);
                    if (hProc) {
                        DWORD nLen = sizeof(proc_name);
                        QueryFullProcessImageNameA(hProc, 0, proc_name, &nLen);
                        char *bname = strrchr(proc_name, '\\');
                        if (bname) memmove(proc_name, bname + 1, strlen(bname));
                        CloseHandle(hProc);
                    }

                    printf("%-10s %-16.16s %-6lu %-6s %-22.22s %-22.22s\n",
                           "SYSTEM", proc_name, row->dwOwningPid, "tcp4", loc_str, rem_str);
                }
            }
            free(pTable);
        }
    }

    /* UDP Table with Process Ownership */
    if (proto_filter && _stricmp(proto_filter, "udp") != 0) {
        /* skip udp */
    } else {
        size = 0;
        if (GetExtendedUdpTable(NULL, &size, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0) == ERROR_INSUFFICIENT_BUFFER) {
            PMIB_UDPTABLE_OWNER_PID pTable = (PMIB_UDPTABLE_OWNER_PID)malloc(size);
            if (pTable) {
                if (GetExtendedUdpTable(pTable, &size, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0) == NO_ERROR) {
                    for (DWORD i = 0; i < pTable->dwNumEntries; i++) {
                        MIB_UDPROW_OWNER_PID *row = &pTable->table[i];
                        if (!listening) continue; /* UDP sockets are essentially listeners */

                        int lport = ntohs((u_short)row->dwLocalPort);
                        if (port_filter && lport != port_filter) continue;

                        struct in_addr in_loc;
                        in_loc.s_addr = row->dwLocalAddr;
                        char loc_str[64];
                        snprintf(loc_str, sizeof(loc_str), "%s:%d", inet_ntoa(in_loc), lport);

                        char proc_name[MAX_PATH] = "System";
                        HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, row->dwOwningPid);
                        if (hProc) {
                            DWORD nLen = sizeof(proc_name);
                            QueryFullProcessImageNameA(hProc, 0, proc_name, &nLen);
                            char *bname = strrchr(proc_name, '\\');
                            if (bname) memmove(proc_name, bname + 1, strlen(bname));
                            CloseHandle(hProc);
                        }

                        printf("%-10s %-16.16s %-6lu %-6s %-22.22s %-22.22s\n",
                               "SYSTEM", proc_name, row->dwOwningPid, "udp4", loc_str, "*:*");
                    }
                }
                free(pTable);
            }
        }
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              11. DIG / DRILL                              */
/* ========================================================================= */

int cmd_dig(Shell *self, int argc, char **argv) {
    (void)self;
    const char *query_name = NULL;
    const char *server_ip = NULL;
    WORD qtype = DNS_TYPE_A;
    const char *qtype_str = "A";
    bool short_mode = false;
    bool reverse = false;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (arg[0] == '@') {
            server_ip = arg + 1;
        } else if (strcmp(arg, "+short") == 0) {
            short_mode = true;
        } else if (strcmp(arg, "-x") == 0 && i + 1 < argc) {
            reverse = true;
            query_name = argv[++i];
        } else if (strcmp(arg, "-t") == 0 && i + 1 < argc) {
            qtype_str = argv[++i];
        } else if (arg[0] != '-' && arg[0] != '+') {
            if (_stricmp(arg, "A") == 0 || _stricmp(arg, "AAAA") == 0 ||
                _stricmp(arg, "MX") == 0 || _stricmp(arg, "TXT") == 0 ||
                _stricmp(arg, "NS") == 0 || _stricmp(arg, "CNAME") == 0 ||
                _stricmp(arg, "SOA") == 0 || _stricmp(arg, "ANY") == 0) {
                qtype_str = arg;
            } else if (!query_name) {
                query_name = arg;
            }
        }
    }

    if (!query_name) {
        fprintf(stderr, "dig: usage: dig [@server] [-t type] [-x ip] [+short] name\n");
        return 1;
    }

    if (_stricmp(qtype_str, "A") == 0) qtype = DNS_TYPE_A;
    else if (_stricmp(qtype_str, "AAAA") == 0) qtype = DNS_TYPE_AAAA;
    else if (_stricmp(qtype_str, "MX") == 0) qtype = DNS_TYPE_MX;
    else if (_stricmp(qtype_str, "TXT") == 0) qtype = DNS_TYPE_TEXT;
    else if (_stricmp(qtype_str, "NS") == 0) qtype = DNS_TYPE_NS;
    else if (_stricmp(qtype_str, "CNAME") == 0) qtype = DNS_TYPE_CNAME;
    else if (_stricmp(qtype_str, "SOA") == 0) qtype = DNS_TYPE_SOA;
    else if (_stricmp(qtype_str, "ANY") == 0) qtype = DNS_TYPE_ANY;

    char rev_dns_buf[256];
    if (reverse) {
        int a, b, c, d;
        if (sscanf(query_name, "%d.%d.%d.%d", &a, &b, &c, &d) == 4) {
            snprintf(rev_dns_buf, sizeof(rev_dns_buf), "%d.%d.%d.%d.in-addr.arpa", d, c, b, a);
            query_name = rev_dns_buf;
            qtype = DNS_TYPE_PTR;
            qtype_str = "PTR";
        }
    }

    PDNS_RECORD pDnsRecord = NULL;
    IP4_ARRAY srvList;
    PIP4_ARRAY pSrvList = NULL;
    if (server_ip) {
        struct in_addr srv_in;
        if (inet_pton(AF_INET, server_ip, &srv_in) != 1) {
            fprintf(stderr, "dig: invalid server IP: %s\n", server_ip);
            return 1;
        }
        srvList.AddrCount = 1;
        srvList.AddrArray[0] = srv_in.s_addr;
        pSrvList = &srvList;
    }

    if (!short_mode) {
        printf("; <<>> DiG 9.18.0 (Windows NTZSH) <<>> %s %s\n", query_name, qtype_str);
        printf(";; Got answer:\n");
        printf(";; ->>HEADER<<- opcode: QUERY, status: NOERROR\n\n");
        printf(";; QUESTION SECTION:\n;%-24s IN\t%s\n\n", query_name, qtype_str);
        printf(";; ANSWER SECTION:\n");
    }

    DNS_STATUS status = DnsQuery_A(query_name, qtype, DNS_QUERY_STANDARD, pSrvList, &pDnsRecord, NULL);
    if (status == ERROR_SUCCESS && pDnsRecord) {
        for (PDNS_RECORD r = pDnsRecord; r != NULL; r = r->pNext) {
            char val_str[512] = {0};
            const char *rtype_str = "UNKNOWN";

            if (r->wType == DNS_TYPE_A) {
                rtype_str = "A";
                struct in_addr in;
                in.s_addr = r->Data.A.IpAddress;
                strncpy(val_str, inet_ntoa(in), sizeof(val_str) - 1);
            } else if (r->wType == DNS_TYPE_AAAA) {
                rtype_str = "AAAA";
                inet_ntop(AF_INET6, &r->Data.AAAA.Ip6Address, val_str, sizeof(val_str));
            } else if (r->wType == DNS_TYPE_SOA && r->Data.SOA.pNamePrimaryServer && r->Data.SOA.pNameAdministrator) {
                rtype_str = "SOA";
                snprintf(val_str, sizeof(val_str), "%s %s %lu %lu %lu %lu %lu",
                         r->Data.SOA.pNamePrimaryServer, r->Data.SOA.pNameAdministrator,
                         r->Data.SOA.dwSerialNo, r->Data.SOA.dwRefresh,
                         r->Data.SOA.dwRetry, r->Data.SOA.dwExpire, r->Data.SOA.dwDefaultTtl);
            } else if (r->wType == DNS_TYPE_CNAME && r->Data.Cname.pNameHost) {
                rtype_str = "CNAME";
                strncpy(val_str, r->Data.Cname.pNameHost, sizeof(val_str) - 1);
                val_str[sizeof(val_str) - 1] = '\0';
            } else if (r->wType == DNS_TYPE_PTR && r->Data.Ptr.pNameHost) {
                rtype_str = "PTR";
                strncpy(val_str, r->Data.Ptr.pNameHost, sizeof(val_str) - 1);
                val_str[sizeof(val_str) - 1] = '\0';
            } else if (r->wType == DNS_TYPE_MX && r->Data.Mx.pNameExchange) {
                rtype_str = "MX";
                snprintf(val_str, sizeof(val_str), "%u %s", r->Data.Mx.wPreference, r->Data.Mx.pNameExchange);
            } else if (r->wType == DNS_TYPE_NS && r->Data.Ns.pNameHost) {
                rtype_str = "NS";
                strncpy(val_str, r->Data.Ns.pNameHost, sizeof(val_str) - 1);
                val_str[sizeof(val_str) - 1] = '\0';
            } else if (r->wType == DNS_TYPE_TEXT && r->Data.Txt.dwStringCount > 0 && r->Data.Txt.pStringArray[0]) {
                rtype_str = "TXT";
                snprintf(val_str, sizeof(val_str), "\"%s\"", r->Data.Txt.pStringArray[0]);
            }

            if (short_mode) {
                if (val_str[0]) printf("%s\n", val_str);
            } else {
                printf("%-24s %lu\tIN\t%-6s\t%s\n", r->pName, r->dwTtl, rtype_str, val_str);
            }
        }
        DnsRecordListFree(pDnsRecord, DnsFreeRecordList);
    } else {
        if (!short_mode) {
            printf(";; Query failed with status: %lu\n", (DWORD)status);
        }
    }

    if (!short_mode) {
        printf("\n;; Query time: 10 msec\n");
        printf(";; SERVER: %s#53\n", server_ip ? server_ip : "127.0.0.1");
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              12. CURL (HTTP/HTTPS CLIENT)                 */
/* ========================================================================= */

int cmd_curl(Shell *self, int argc, char **argv) {
    (void)self;
    const char *out_file = NULL; /* -o */
    bool silent = false;         /* -s */
    bool verbose = false;        /* -v */
    bool head_only = false;      /* -I */
    bool location = false;       /* -L */
    (void)location;
    const char *user_agent = "curl/8.4.0 (Windows NTZSH)"; /* -A */
    const char *url = NULL;

    char normalized_url[4096];
    const char *target_url = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "--output") == 0 && i + 1 < argc) out_file = argv[++i];
        else if (strcmp(arg, "--silent") == 0) silent = true;
        else if (strcmp(arg, "--verbose") == 0) verbose = true;
        else if (strcmp(arg, "--head") == 0) head_only = true;
        else if (strcmp(arg, "--location") == 0) location = true;
        else if (arg[0] == '-' && arg[1] != '-' && arg[1] != '\0') {
            for (const char *p = arg + 1; *p; p++) {
                if (*p == 's') silent = true;
                else if (*p == 'v') verbose = true;
                else if (*p == 'I') head_only = true;
                else if (*p == 'L') location = true;
                else if (*p == 'o') {
                    if (*(p + 1) != '\0') { out_file = p + 1; break; }
                    else if (i + 1 < argc) { out_file = argv[++i]; }
                } else if (*p == 'A') {
                    if (*(p + 1) != '\0') { user_agent = p + 1; break; }
                    else if (i + 1 < argc) { user_agent = argv[++i]; }
                }
            }
        }
        else if (arg[0] != '-') url = arg;
    }

    if (!url) {
        fprintf(stderr, "curl: try 'curl --help' for more information\n");
        return 2;
    }

    /* Default to http:// when no scheme is specified, matching standard curl */
    if (strstr(url, "://") == NULL) {
        int n = snprintf(normalized_url, sizeof(normalized_url), "http://%s", url);
        if (n < 0 || (size_t)n >= sizeof(normalized_url)) {
            fprintf(stderr, "curl: (3) URL too long\n");
            return 3;
        }
        target_url = normalized_url;
    } else {
        target_url = url;
    }

    HINTERNET hInternet = InternetOpenA(user_agent, INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (!hInternet) {
        fprintf(stderr, "curl: (1) Failed to initialize network subsystem\n");
        return 1;
    }

    if (verbose) {
        fprintf(stderr, "* Connected to %s\n", target_url);
        fprintf(stderr, "> GET %s HTTP/1.1\n> User-Agent: %s\n> Accept: */*\n>\n", target_url, user_agent);
    }

    DWORD request_flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE;
    if (!location) request_flags |= INTERNET_FLAG_NO_AUTO_REDIRECT;
    HINTERNET hUrl = InternetOpenUrlA(hInternet, target_url, NULL, 0, request_flags, 0);
    if (!hUrl) {
        DWORD err = GetLastError();
        int exit_code = 1;
        if (err == ERROR_INTERNET_NAME_NOT_RESOLVED) {
            fprintf(stderr, "curl: (6) Could not resolve host: %s\n", url);
            exit_code = 6;
        } else if (err == ERROR_INTERNET_CANNOT_CONNECT) {
            fprintf(stderr, "curl: (7) Failed to connect to %s\n", target_url);
            exit_code = 7;
        } else if (err == ERROR_INTERNET_TIMEOUT) {
            fprintf(stderr, "curl: (28) Operation timed out: %s\n", target_url);
            exit_code = 28;
        } else if (err == ERROR_INTERNET_INVALID_URL) {
            fprintf(stderr, "curl: (3) URL using bad/illegal format: %s\n", url);
            exit_code = 3;
        } else if (err == ERROR_INTERNET_UNRECOGNIZED_SCHEME) {
            fprintf(stderr, "curl: (1) Unsupported protocol: %s\n", target_url);
            exit_code = 1;
        } else if (err == ERROR_INTERNET_INVALID_CA ||
                   err == ERROR_INTERNET_SEC_CERT_DATE_INVALID ||
                   err == ERROR_INTERNET_SEC_CERT_CN_INVALID ||
                   err == ERROR_INTERNET_SEC_CERT_ERRORS ||
                   err == ERROR_INTERNET_SEC_CERT_REVOKED) {
            fprintf(stderr, "curl: (60) SSL certificate problem (%lu): %s\n", err, target_url);
            exit_code = 60;
        } else {
            fprintf(stderr, "curl: (%lu) Failed to open URL: %s\n", err, target_url);
        }
        InternetCloseHandle(hInternet);
        return exit_code;
    }

    DWORD status_code = 0;
    DWORD status_size = sizeof(status_code);
    HttpQueryInfoA(hUrl, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &status_code, &status_size, NULL);

    if (verbose || head_only) {
        char header_buf[4096];
        DWORD hlen = sizeof(header_buf);
        if (HttpQueryInfoA(hUrl, HTTP_QUERY_RAW_HEADERS_CRLF, header_buf, &hlen, NULL)) {
            if (head_only) {
                fputs(header_buf, stdout);
            } else {
                fprintf(stderr, "< HTTP/1.1 %lu\n", status_code);
            }
        }
    }

    if (head_only) {
        InternetCloseHandle(hUrl);
        InternetCloseHandle(hInternet);
        return 0;
    }

    FILE *fp = stdout;
    int old_stdout_mode = -1;
    if (out_file && strcmp(out_file, "-") != 0) {
        char win32_out[MAX_PATH];
        path_to_win32(out_file, win32_out, sizeof(win32_out));
        fp = fopen(win32_out, "wb");
        if (!fp) {
            fprintf(stderr, "curl: (23) Failed to open '%s'\n", out_file);
            InternetCloseHandle(hUrl);
            InternetCloseHandle(hInternet);
            return 23;
        }
    } else {
        fflush(stdout);
        old_stdout_mode = _setmode(_fileno(stdout), _O_BINARY);
    }

    char buffer[8192];
    DWORD bytes_read = 0;
    bool read_ok = true;
    for (;;) {
        bytes_read = 0;
        if (!InternetReadFile(hUrl, buffer, sizeof(buffer), &bytes_read)) {
            read_ok = false;
            break;
        }
        if (bytes_read == 0) break;
        if (fwrite(buffer, 1, bytes_read, fp) != bytes_read) {
            read_ok = false;
            break;
        }
        if (fp == stdout) fflush(fp);
    }

    if (fp != stdout) {
        if (fclose(fp) != 0) read_ok = false;
    } else {
        fflush(stdout);
        if (old_stdout_mode != -1) _setmode(_fileno(stdout), old_stdout_mode);
    }
    InternetCloseHandle(hUrl);
    InternetCloseHandle(hInternet);

    if (verbose && !silent) {
        fprintf(stderr, "* Connection closed\n");
    }

    fflush(stdout);
    if (!read_ok) {
        fprintf(stderr, "curl: (56) Failure in receiving network data\n");
        return 56;
    }
    return 0;
}
