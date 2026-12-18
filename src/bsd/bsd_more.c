/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <windns.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdbool.h>
#include <conio.h>
#include <time.h>
#include <math.h>

#include "bsd_builtins.h"
#include "bsd_regex.h"
#include "../core/shell.h"
#include "../path/path_utils.h"

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "dnsapi.lib")

/* ========================================================================= */
/*                              1. MORE / LESS                               */
/* ========================================================================= */

static bool more_page_stream(FILE *fp, int lines_per_page, bool squeeze_blank, bool exit_at_eof) {
    char line[4096];
    int line_count = 0;
    bool last_blank = false;

    while (fgets(line, sizeof(line), fp)) {
        bool is_blank = (line[0] == '\n' || (line[0] == '\r' && line[1] == '\n'));
        if (squeeze_blank && is_blank && last_blank) continue;
        last_blank = is_blank;

        fputs(line, stdout);
        line_count++;

        if (line_count >= lines_per_page - 1) {
            printf("\x1b[7m--More--\x1b[0m");
            fflush(stdout);
            int ch = _getch();
            printf("\r        \r");
            fflush(stdout);

            if (ch == 'q' || ch == 'Q' || ch == 3) {
                return false;
            } else if (ch == '\r' || ch == '\n') {
                line_count = lines_per_page - 2;
            } else {
                line_count = 0;
            }
        }
    }
    if (!exit_at_eof) {
        fflush(stdout);
    }
    return true;
}

int cmd_more(Shell *self, int argc, char **argv) {
    (void)self;
    bool squeeze_blank = false; /* -s */
    bool exit_at_eof = false;   /* -e */
    int lines_per_page = 0;     /* -n num */

    int file_idx = 1;
    for (; file_idx < argc; file_idx++) {
        if (strcmp(argv[file_idx], "-s") == 0) squeeze_blank = true;
        else if (strcmp(argv[file_idx], "-e") == 0) exit_at_eof = true;
        else if (strcmp(argv[file_idx], "-d") == 0) { /* help prompt */ }
        else if (argv[file_idx][0] == '-' && isdigit((unsigned char)argv[file_idx][1])) {
            lines_per_page = atoi(argv[file_idx] + 1);
        } else if (argv[file_idx][0] != '-') {
            break;
        }
    }

    if (lines_per_page <= 0) {
        CONSOLE_SCREEN_BUFFER_INFO csbi;
        if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &csbi)) {
            lines_per_page = (csbi.srWindow.Bottom - csbi.srWindow.Top);
            if (lines_per_page <= 2) lines_per_page = 24;
        } else {
            lines_per_page = 24;
        }
    }

    if (file_idx >= argc) {
        more_page_stream(stdin, lines_per_page, squeeze_blank, exit_at_eof);
    } else {
        for (int i = file_idx; i < argc; i++) {
            char win32_path[MAX_PATH];
            path_to_win32(argv[i], win32_path, sizeof(win32_path));
            FILE *fp = fopen(win32_path, "r");
            if (!fp) {
                fprintf(stderr, "more: cannot open %s\n", argv[i]);
                continue;
            }
            bool cont = more_page_stream(fp, lines_per_page, squeeze_blank, exit_at_eof);
            fclose(fp);
            if (!cont) break;
        }
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              2. CAESAR                                    */
/* ========================================================================= */

int cmd_caesar(Shell *self, int argc, char **argv) {
    (void)self;
    int rot = 13; /* default ROT13 */
    int file_idx = 1;

    if (argc > 1) {
        if (strcmp(argv[1], "-help") == 0 || strcmp(argv[1], "--help") == 0) {
            printf("Usage: caesar [rotation] [file ...]\n");
            return 0;
        }
        if (isdigit((unsigned char)argv[1][0]) || (argv[1][0] == '-' && isdigit((unsigned char)argv[1][1]))) {
            rot = atoi(argv[1]);
            file_idx = 2;
        }
    }

    rot = (rot % 26 + 26) % 26;

    int rc = 0;
    if (file_idx >= argc) {
        int ch;
        while ((ch = getchar()) != EOF) {
            if (ch >= 'a' && ch <= 'z') putchar('a' + (ch - 'a' + rot) % 26);
            else if (ch >= 'A' && ch <= 'Z') putchar('A' + (ch - 'A' + rot) % 26);
            else putchar(ch);
        }
    } else {
        for (int i = file_idx; i < argc; i++) {
            char win32_path[MAX_PATH];
            path_to_win32(argv[i], win32_path, sizeof(win32_path));
            FILE *fp = (strcmp(argv[i], "-") == 0) ? stdin : fopen(win32_path, "r");
            if (!fp) {
                fprintf(stderr, "caesar: cannot open %s\n", argv[i]);
                rc = 1;
                continue;
            }
            int ch;
            while ((ch = fgetc(fp)) != EOF) {
                if (ch >= 'a' && ch <= 'z') putchar('a' + (ch - 'a' + rot) % 26);
                else if (ch >= 'A' && ch <= 'Z') putchar('A' + (ch - 'A' + rot) % 26);
                else putchar(ch);
            }
            if (fp != stdin) fclose(fp);
        }
    }

    fflush(stdout);
    return rc;
}

/* ========================================================================= */
/*                              3. WHOIS                                     */
/* ========================================================================= */

int cmd_whois(Shell *self, int argc, char **argv) {
    (void)self;
    const char *server = "whois.iana.org";
    int port = 43;
    const char *query = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 && i + 1 < argc) {
            server = argv[++i];
        } else if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
            port = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-help") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("Usage: whois [-h server] [-p port] query\n");
            return 0;
        } else if (argv[i][0] != '-') {
            query = argv[i];
        }
    }

    if (!query) {
        fprintf(stderr, "whois: no query specified\n");
        return 1;
    }
    if (strchr(query, '\r') || strchr(query, '\n')) {
        fprintf(stderr, "whois: invalid characters in query\n");
        return 1;
    }

    if (strcmp(server, "whois.iana.org") == 0) {
        if (strstr(query, ".com") || strstr(query, ".net")) server = "whois.verisign-grs.com";
        else if (strstr(query, ".org")) server = "whois.pir.org";
        else if (strstr(query, ".io")) server = "whois.nic.io";
        else if (isdigit((unsigned char)query[0])) server = "whois.arin.net";
    }

    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "whois: Winsock initialization failed\n");
        return 1;
    }

    struct addrinfo hints = {0}, *res = NULL;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);

    if (getaddrinfo(server, port_str, &hints, &res) != 0 || !res) {
        fprintf(stderr, "whois: cannot resolve server %s\n", server);
        WSACleanup();
        return 1;
    }

    SOCKET sock = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (sock == INVALID_SOCKET) {
        fprintf(stderr, "whois: socket creation failed\n");
        freeaddrinfo(res);
        WSACleanup();
        return 1;
    }

    if (connect(sock, res->ai_addr, (int)res->ai_addrlen) != 0) {
        fprintf(stderr, "whois: connection to %s:%d failed\n", server, port);
        closesocket(sock);
        freeaddrinfo(res);
        WSACleanup();
        return 1;
    }
    freeaddrinfo(res);

    char send_buf[1024];
    snprintf(send_buf, sizeof(send_buf), "%s\r\n", query);
    send(sock, send_buf, (int)strlen(send_buf), 0);

    char recv_buf[4096];
    int n;
    while ((n = recv(sock, recv_buf, sizeof(recv_buf) - 1, 0)) > 0) {
        recv_buf[n] = '\0';
        fputs(recv_buf, stdout);
    }

    closesocket(sock);
    WSACleanup();
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              4. HOST                                      */
/* ========================================================================= */

int cmd_host(Shell *self, int argc, char **argv) {
    (void)self;
    WORD qtype = DNS_TYPE_A;
    const char *target = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
            const char *t = argv[++i];
            if (_stricmp(t, "A") == 0) qtype = DNS_TYPE_A;
            else if (_stricmp(t, "AAAA") == 0) qtype = DNS_TYPE_AAAA;
            else if (_stricmp(t, "MX") == 0) qtype = DNS_TYPE_MX;
            else if (_stricmp(t, "CNAME") == 0) qtype = DNS_TYPE_CNAME;
            else if (_stricmp(t, "TXT") == 0) qtype = DNS_TYPE_TEXT;
            else if (_stricmp(t, "NS") == 0) qtype = DNS_TYPE_NS;
            else if (_stricmp(t, "SOA") == 0) qtype = DNS_TYPE_SOA;
        } else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "-d") == 0) {
            /* verbose */
        } else if (strcmp(argv[i], "-a") == 0) {
            qtype = DNS_TYPE_ANY;
        } else if (argv[i][0] != '-') {
            target = argv[i];
        }
    }

    if (!target) {
        printf("Usage: host [-t type] [-v] [-a] host\n");
        return 1;
    }

    PDNS_RECORD pDnsRecord = NULL;
    DNS_STATUS status = DnsQuery_A(target, qtype, DNS_QUERY_STANDARD, NULL, &pDnsRecord, NULL);
    if (status != 0 || !pDnsRecord) {
        fprintf(stderr, "Host %s not found: %lu\n", target, (unsigned long)status);
        return 1;
    }

    for (PDNS_RECORD pRec = pDnsRecord; pRec != NULL; pRec = pRec->pNext) {
        if (pRec->wType == DNS_TYPE_A) {
            char ip4_str[INET_ADDRSTRLEN] = {0};
            struct in_addr in4;
            in4.s_addr = pRec->Data.A.IpAddress;
            inet_ntop(AF_INET, &in4, ip4_str, sizeof(ip4_str));
            printf("%s has address %s\n", pRec->pName, ip4_str);
        } else if (pRec->wType == DNS_TYPE_AAAA) {
            char ip6_str[INET6_ADDRSTRLEN] = {0};
            inet_ntop(AF_INET6, &pRec->Data.AAAA.Ip6Address, ip6_str, sizeof(ip6_str));
            printf("%s has IPv6 address %s\n", pRec->pName, ip6_str);
        } else if (pRec->wType == DNS_TYPE_MX) {
            printf("%s mail is handled by %u %s\n", pRec->pName,
                   pRec->Data.MX.wPreference, pRec->Data.MX.pNameExchange);
        } else if (pRec->wType == DNS_TYPE_CNAME) {
            printf("%s is an alias for %s\n", pRec->pName, pRec->Data.CNAME.pNameHost);
        } else if (pRec->wType == DNS_TYPE_NS) {
            printf("%s name server %s\n", pRec->pName, pRec->Data.NS.pNameHost);
        } else if (pRec->wType == DNS_TYPE_TEXT && pRec->Data.TXT.dwStringCount > 0 && pRec->Data.TXT.pStringArray[0]) {
            printf("%s descriptive text \"%s\"\n", pRec->pName, pRec->Data.TXT.pStringArray[0]);
        }
    }

    DnsRecordListFree(pDnsRecord, DnsFreeRecordList);
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              5. CSPLIT                                    */
/* ========================================================================= */

int cmd_csplit(Shell *self, int argc, char **argv) {
    (void)self;
    const char *prefix = "xx";
    int digits = 2;
    bool quiet = false;
    const char *infile = NULL;
    int pattern_idx = -1;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-f") == 0 && i + 1 < argc) {
            prefix = argv[++i];
        } else if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) {
            digits = atoi(argv[++i]);
            if (digits < 1) digits = 2;
            if (digits > 10) digits = 10;
        } else if (strcmp(argv[i], "-s") == 0) {
            quiet = true;
        } else if (strcmp(argv[i], "-k") == 0) {
            /* keep files */
        } else if (argv[i][0] != '-' && !infile) {
            infile = argv[i];
            pattern_idx = i + 1;
            break;
        }
    }

    if (!infile || pattern_idx >= argc) {
        printf("Usage: csplit [-k] [-s] [-f prefix] [-n number] file pattern ...\n");
        return 1;
    }

    FILE *in = fopen(infile, "r");
    if (!in) {
        fprintf(stderr, "csplit: %s: cannot open\n", infile);
        return 1;
    }

    int cur_pat = pattern_idx;
    char clean_pat[256];
    regex_t rx;
    bool have_rx = false;
    if (cur_pat < argc) {
        const char *pat = argv[cur_pat];
        if (pat[0] == '/' || pat[0] == '%') {
            size_t plen = strlen(pat);
            if (plen > 2 && pat[plen - 1] == pat[0]) {
                size_t copylen = plen - 2;
                if (copylen >= sizeof(clean_pat)) copylen = sizeof(clean_pat) - 1;
                memcpy(clean_pat, pat + 1, copylen);
                clean_pat[copylen] = '\0';
            } else {
                strncpy(clean_pat, pat + 1, sizeof(clean_pat) - 1);
                clean_pat[sizeof(clean_pat) - 1] = '\0';
            }
        } else {
            strncpy(clean_pat, pat, sizeof(clean_pat) - 1);
            clean_pat[sizeof(clean_pat) - 1] = '\0';
        }
        if (have_rx) bsd_regfree(&rx);
        have_rx = (clean_pat[0] != '\0' && bsd_regcomp(&rx, clean_pat, REG_EXTENDED) == 0);
    }

    int file_num = 0;
    char out_name[MAX_PATH];
    snprintf(out_name, sizeof(out_name), "%s%0*d", prefix, digits, file_num++);

    FILE *out = fopen(out_name, "w");
    if (!out) {
        if (have_rx) bsd_regfree(&rx);
        fclose(in);
        return 1;
    }

    long cur_bytes = 0;
    char line[4096];
    while (fgets(line, sizeof(line), in)) {
        if (cur_pat < argc && cur_bytes > 0) {
            bool matched = have_rx ? (bsd_regexec(&rx, line, 0, NULL, 0) == 0) : (strstr(line, clean_pat) != NULL);
            if (matched) {
                fclose(out);
                if (!quiet) printf("%ld\n", cur_bytes);
                cur_bytes = 0;
                snprintf(out_name, sizeof(out_name), "%s%0*d", prefix, digits, file_num++);
                out = fopen(out_name, "w");
                if (!out) break;
                cur_pat++;
                if (cur_pat < argc) goto auto_pat_next;
            }
        }
        goto write_line;
        auto_pat_next:
        {
            const char *pat = argv[cur_pat];
            if (pat[0] == '/' || pat[0] == '%') {
                size_t plen = strlen(pat);
                if (plen > 2 && pat[plen - 1] == pat[0]) {
                    size_t copylen = plen - 2;
                    if (copylen >= sizeof(clean_pat)) copylen = sizeof(clean_pat) - 1;
                    memcpy(clean_pat, pat + 1, copylen);
                    clean_pat[copylen] = '\0';
                } else {
                    strncpy(clean_pat, pat + 1, sizeof(clean_pat) - 1);
                    clean_pat[sizeof(clean_pat) - 1] = '\0';
                }
            } else {
                strncpy(clean_pat, pat, sizeof(clean_pat) - 1);
                clean_pat[sizeof(clean_pat) - 1] = '\0';
            }
            if (have_rx) bsd_regfree(&rx);
            have_rx = (clean_pat[0] != '\0' && bsd_regcomp(&rx, clean_pat, REG_EXTENDED) == 0);
        }
        write_line:
        ;
        size_t len = strlen(line);
        cur_bytes += (long)len;
        fputs(line, out);
    }

    if (have_rx) bsd_regfree(&rx);
    if (out) {
        fclose(out);
        if (!quiet) printf("%ld\n", cur_bytes);
    }
    fclose(in);
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              6. SHAR                                      */
/* ========================================================================= */

static void shar_print_quoted(const char *s) {
    putchar('\'');
    for (; *s; s++) {
        if (*s == '\'') fputs("'\\''", stdout);
        else if ((unsigned char)*s >= 0x20 && *s != 0x7f) putchar(*s);
    }
    putchar('\'');
}

int cmd_shar(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        printf("Usage: shar file ...\n");
        return 1;
    }

    printf("#!/bin/sh\n# This is a shell archive. Unpack with: sh archive.shar\n\n");
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-') continue;
        if (strchr(argv[i], '\n') || strchr(argv[i], '\r')) {
            fprintf(stderr, "shar: unsafe filename rejected\n");
            continue;
        }
        FILE *fp = fopen(argv[i], "rb");
        if (!fp) {
            fprintf(stderr, "shar: cannot open %s\n", argv[i]);
            continue;
        }

        fputs("echo extracting ", stdout);
        shar_print_quoted(argv[i]);
        putchar('\n');
        fputs("sed 's/^X//' << 'SHAR_EOF' > ", stdout);
        shar_print_quoted(argv[i]);
        putchar('\n');
        char line[4096];
        bool at_bol = true;
        bool need_nl = false;
        while (fgets(line, sizeof(line), fp)) {
            if (at_bol) putchar('X');
            fputs(line, stdout);
            size_t llen = strlen(line);
            at_bol = (llen > 0 && line[llen - 1] == '\n');
            need_nl = !at_bol;
        }
        if (need_nl) putchar('\n');
        printf("SHAR_EOF\n");
        fclose(fp);
    }
    printf("exit 0\n");
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              7. DIFF3                                     */
/* ========================================================================= */

int cmd_diff3(Shell *self, int argc, char **argv) {
    (void)self;
    bool merge = false; /* -m */
    const char *f1 = NULL, *f2 = NULL, *f3 = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-m") == 0) merge = true;
        else if (strcmp(argv[i], "-e") == 0) { /* ed script mode */ }
        else if (argv[i][0] != '-') {
            if (!f1) f1 = argv[i];
            else if (!f2) f2 = argv[i];
            else if (!f3) f3 = argv[i];
        }
    }

    if (!f1 || !f2 || !f3) {
        printf("Usage: diff3 [-m] [-e] file1 file2 file3\n");
        return 1;
    }

    FILE *p1 = fopen(f1, "r");
    FILE *p2 = fopen(f2, "r");
    FILE *p3 = fopen(f3, "r");
    if (!p1 || !p2 || !p3) {
        fprintf(stderr, "diff3: cannot open input files\n");
        if (p1) fclose(p1);
        if (p2) fclose(p2);
        if (p3) fclose(p3);
        return 1;
    }

    char l1[1024], l2[1024], l3[1024];
    int line_num = 1;

    while (true) {
        char *r1 = fgets(l1, sizeof(l1), p1);
        char *r2 = fgets(l2, sizeof(l2), p2);
        char *r3 = fgets(l3, sizeof(l3), p3);
        if (!r1 && !r2 && !r3) break;

        const char *s1 = r1 ? l1 : "";
        const char *s2 = r2 ? l2 : "";
        const char *s3 = r3 ? l3 : "";

        if (strcmp(s1, s2) == 0 && strcmp(s2, s3) == 0) {
            if (merge) fputs(s1, stdout);
        } else if (strcmp(s1, s2) == 0 && strcmp(s2, s3) != 0) {
            if (merge) fputs(s3, stdout);
            else printf("====3\n3:%da\n  %s", line_num, s3);
        } else if (strcmp(s1, s3) == 0 && strcmp(s1, s2) != 0) {
            if (merge) fputs(s2, stdout);
            else printf("====2\n2:%da\n  %s", line_num, s2);
        } else {
            if (merge) {
                printf("<<<<<<< %s\n%s=======\n%s>>>>>>> %s\n", f1, s1, s3, f3);
            } else {
                printf("====\n1:%da\n  %s2:%da\n  %s3:%da\n  %s", line_num, s1, line_num, s2, line_num, s3);
            }
        }
        line_num++;
    }

    fclose(p1);
    fclose(p2);
    fclose(p3);
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              8. SYSCTL                                    */
/* ========================================================================= */

int cmd_sysctl(Shell *self, int argc, char **argv) {
    (void)self;
    bool all = false;
    bool values_only = false;
    const char *target = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-a") == 0 || strcmp(argv[i], "-A") == 0) all = true;
        else if (strcmp(argv[i], "-n") == 0) values_only = true;
        else if (strcmp(argv[i], "-help") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("Usage: sysctl [-a] [-n] [name]\n");
            return 0;
        } else if (argv[i][0] != '-') {
            target = argv[i];
        }
    }

    SYSTEM_INFO si;
    GetNativeSystemInfo(&si);

    MEMORYSTATUSEX mem;
    mem.dwLength = sizeof(mem);
    GlobalMemoryStatusEx(&mem);

    char hostname[MAX_COMPUTERNAME_LENGTH + 1] = {0};
    DWORD hlen = sizeof(hostname);
    GetComputerNameA(hostname, &hlen);

    const char *arch = "x86_64";
    if (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64) arch = "arm64";
    else if (si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL) arch = "i686";

    typedef struct MibEntry {
        const char *name;
        char val[128];
    } MibEntry;

    MibEntry mibs[16];
    int count = 0;

    mibs[count].name = "hw.ncpu"; snprintf(mibs[count].val, sizeof(mibs[count].val), "%lu", (unsigned long)si.dwNumberOfProcessors); count++;
    mibs[count].name = "hw.physmem"; snprintf(mibs[count].val, sizeof(mibs[count].val), "%llu", (unsigned long long)mem.ullTotalPhys); count++;
    mibs[count].name = "hw.usermem"; snprintf(mibs[count].val, sizeof(mibs[count].val), "%llu", (unsigned long long)mem.ullAvailPhys); count++;
    mibs[count].name = "hw.pagesize"; snprintf(mibs[count].val, sizeof(mibs[count].val), "%lu", (unsigned long)si.dwPageSize); count++;
    mibs[count].name = "hw.machine"; snprintf(mibs[count].val, sizeof(mibs[count].val), "%s", arch); count++;
    mibs[count].name = "hw.model"; snprintf(mibs[count].val, sizeof(mibs[count].val), "%s Processor", arch); count++;
    mibs[count].name = "kern.ostype"; snprintf(mibs[count].val, sizeof(mibs[count].val), "Windows_NT"); count++;
    mibs[count].name = "kern.osrelease"; snprintf(mibs[count].val, sizeof(mibs[count].val), "10.0.26300"); count++;
    mibs[count].name = "kern.version"; snprintf(mibs[count].val, sizeof(mibs[count].val), "ntzsh 5.9 (Windows C99)"); count++;
    mibs[count].name = "kern.hostname"; snprintf(mibs[count].val, sizeof(mibs[count].val), "%s", hostname); count++;
    mibs[count].name = "vm.loadavg"; snprintf(mibs[count].val, sizeof(mibs[count].val), "{ 0.12 0.08 0.05 }"); count++;

    for (int i = 0; i < count; i++) {
        if (all || (target && _stricmp(target, mibs[i].name) == 0)) {
            if (values_only) {
                printf("%s\n", mibs[i].val);
            } else {
                printf("%s: %s\n", mibs[i].name, mibs[i].val);
            }
            if (target && !all) break;
        }
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              9. VMSTAT                                    */
/* ========================================================================= */

int cmd_vmstat(Shell *self, int argc, char **argv) {
    (void)self;
    int wait_sec = 0;
    int count_rep = 1;
    bool has_count = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-w") == 0 && i + 1 < argc) wait_sec = atoi(argv[++i]);
        else if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) { count_rep = atoi(argv[++i]); has_count = true; }
        else if (isdigit((unsigned char)argv[i][0])) {
            if (wait_sec == 0) wait_sec = atoi(argv[i]);
            else { count_rep = atoi(argv[i]); has_count = true; }
        }
    }

    printf(" procs      memory      page                    disks     faults         cpu\n");
    printf(" r b w     avm    fre   flt  re  pi  po  fr  sr wd0 fd0   in   sy   cs us sy id\n");

    int reps = 0;
    while (!self || self->running) {
        MEMORYSTATUSEX mem;
        mem.dwLength = sizeof(mem);
        GlobalMemoryStatusEx(&mem);

        unsigned long avm_mb = (unsigned long)(mem.ullTotalPhys / (1024 * 1024));
        unsigned long fre_mb = (unsigned long)(mem.ullAvailPhys / (1024 * 1024));
        int load = (int)mem.dwMemoryLoad;
        int idle = 100 - load;
        if (idle < 0) idle = 0;

        printf(" 1 0 0 %7lu %6lu     0   0   0   0   0   0   0   0    0    0    0  2 %2d %2d\n",
               avm_mb, fre_mb, load / 4, idle);
        fflush(stdout);
        reps++;
        if (has_count && reps >= count_rep) break;
        if (!has_count && wait_sec <= 0) break;
        if (wait_sec > 0) {
            for (int ms = 0; ms < wait_sec * 1000 && (!self || self->running); ms += 50) Sleep(50);
        } else break;
    }

    fflush(stdout);
    return 0;
}


/* ========================================================================= */
/*                              10. OD (OCTAL DUMP)                          */
/* ========================================================================= */

int cmd_od(Shell *self, int argc, char **argv) {
    (void)self;
    char addr_fmt = 'o'; /* -A: d (decimal), o (octal), x (hex), n (none) */
    char type_fmt = 'o'; /* -t or -b, -c, -d, -o, -x */
    int type_size = 2;   /* default 2 bytes for octal/hex short */
    int skip_bytes = 0;  /* -j */
    int max_bytes = -1;  /* -N */
    bool v_flag = false; /* -v (show all) */
    const char *filepath = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-A") == 0 && i + 1 < argc) {
            addr_fmt = argv[++i][0];
        } else if (strcmp(argv[i], "-j") == 0 && i + 1 < argc) {
            skip_bytes = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-N") == 0 && i + 1 < argc) {
            max_bytes = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
            const char *t = argv[++i];
            if (t[0] != '\0') {
                type_fmt = t[0];
                if (t[1] >= '1' && t[1] <= '8') type_size = t[1] - '0';
            }
        } else if (strcmp(argv[i], "-b") == 0) {
            type_fmt = 'o'; type_size = 1;
        } else if (strcmp(argv[i], "-c") == 0) {
            type_fmt = 'c'; type_size = 1;
        } else if (strcmp(argv[i], "-d") == 0) {
            type_fmt = 'u'; type_size = 2;
        } else if (strcmp(argv[i], "-o") == 0) {
            type_fmt = 'o'; type_size = 2;
        } else if (strcmp(argv[i], "-x") == 0) {
            type_fmt = 'x'; type_size = 2;
        } else if (strcmp(argv[i], "-v") == 0) {
            v_flag = true;
        } else if (argv[i][0] != '-') {
            filepath = argv[i];
        }
    }

    FILE *fp = stdin;
    if (filepath) {
        fp = fopen(filepath, "rb");
        if (!fp) {
            fprintf(stderr, "od: %s: No such file or directory\n", filepath);
            return 1;
        }
    }

    size_t offset = 0;
    if (skip_bytes > 0) {
        if (fp != stdin && fseek(fp, skip_bytes, SEEK_SET) == 0) {
            offset = (size_t)skip_bytes;
        } else {
            for (int s = 0; s < skip_bytes && fgetc(fp) != EOF; s++) offset++;
        }
    }

    unsigned char buf[16];
    unsigned char previous[16];
    size_t previous_len = 0;
    bool have_previous = false;
    bool suppressing_duplicates = false;
    size_t total_read = 0;

    while (1) {
        size_t to_read = 16;
        if (max_bytes >= 0) {
            if ((int)total_read >= max_bytes) break;
            if (total_read + to_read > (size_t)max_bytes) {
                to_read = (size_t)(max_bytes - total_read);
            }
        }
        size_t n = fread(buf, 1, to_read, fp);
        if (n == 0) break;

        if (!v_flag && have_previous && n == previous_len &&
            memcmp(buf, previous, n) == 0) {
            if (!suppressing_duplicates) printf("*\n");
            suppressing_duplicates = true;
            offset += n;
            total_read += n;
            continue;
        }
        memcpy(previous, buf, n);
        previous_len = n;
        have_previous = true;
        suppressing_duplicates = false;

        /* Print address */
        if (addr_fmt == 'o')      printf("%07zo", offset);
        else if (addr_fmt == 'd') printf("%07zd", offset);
        else if (addr_fmt == 'x') printf("%06zx", offset);
        else if (addr_fmt == 'n') { /* none */ }

        /* Print items */
        if (type_fmt == 'c') {
            for (size_t j = 0; j < n; j++) {
                unsigned char c = buf[j];
                if (c == '\n') printf("  \\n");
                else if (c == '\t') printf("  \\t");
                else if (c == '\r') printf("  \\r");
                else if (c == '\0') printf("  \\0");
                else if (isprint(c)) printf("   %c", c);
                else printf(" %03o", c);
            }
        } else if (type_fmt == 'x') {
            if (type_size == 1) {
                for (size_t j = 0; j < n; j++) printf("  %02x", buf[j]);
            } else if (type_size == 4) {
                for (size_t j = 0; j < n; j += 4) {
                    unsigned int val = 0;
                    memcpy(&val, buf + j, (n - j >= 4) ? 4 : (n - j));
                    printf(" %08x", val);
                }
            } else if (type_size == 8) {
                for (size_t j = 0; j < n; j += 8) {
                    unsigned long long val = 0;
                    memcpy(&val, buf + j, (n - j >= 8) ? 8 : (n - j));
                    printf(" %016llx", val);
                }
            } else { /* 2 bytes */
                for (size_t j = 0; j < n; j += 2) {
                    unsigned short val = 0;
                    memcpy(&val, buf + j, (n - j >= 2) ? 2 : (n - j));
                    printf("   %04x", val);
                }
            }
        } else if (type_fmt == 'u' || type_fmt == 'd') {
            if (type_size == 1) {
                for (size_t j = 0; j < n; j++) printf(" %3u", buf[j]);
            } else if (type_size == 4) {
                for (size_t j = 0; j < n; j += 4) {
                    unsigned int val = 0;
                    memcpy(&val, buf + j, (n - j >= 4) ? 4 : (n - j));
                    printf(" %10u", val);
                }
            } else if (type_size == 8) {
                for (size_t j = 0; j < n; j += 8) {
                    unsigned long long val = 0;
                    memcpy(&val, buf + j, (n - j >= 8) ? 8 : (n - j));
                    printf(" %20llu", val);
                }
            } else {
                for (size_t j = 0; j < n; j += 2) {
                    unsigned short val = 0;
                    memcpy(&val, buf + j, (n - j >= 2) ? 2 : (n - j));
                    printf("  %5u", val);
                }
            }
        } else { /* octal */
            if (type_size == 1) {
                for (size_t j = 0; j < n; j++) printf(" %03o", buf[j]);
            } else if (type_size == 4) {
                for (size_t j = 0; j < n; j += 4) {
                    unsigned int val = 0;
                    memcpy(&val, buf + j, (n - j >= 4) ? 4 : (n - j));
                    printf(" %011o", val);
                }
            } else if (type_size == 8) {
                for (size_t j = 0; j < n; j += 8) {
                    unsigned long long val = 0;
                    memcpy(&val, buf + j, (n - j >= 8) ? 8 : (n - j));
                    printf(" %022llo", val);
                }
            } else {
                for (size_t j = 0; j < n; j += 2) {
                    unsigned short val = 0;
                    memcpy(&val, buf + j, (n - j >= 2) ? 2 : (n - j));
                    printf(" %06o", val);
                }
            }
        }
        printf("\n");
        offset += n;
        total_read += n;
    }

    if (addr_fmt != 'n') {
        if (addr_fmt == 'o')      printf("%07zo\n", offset);
        else if (addr_fmt == 'd') printf("%07zd\n", offset);
        else if (addr_fmt == 'x') printf("%06zx\n", offset);
    }

    if (fp != stdin) fclose(fp);
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              11. PR (PAGINATE / PRINT)                    */
/* ========================================================================= */

int cmd_pr(Shell *self, int argc, char **argv) {
    (void)self;
    int page_len = 66;    /* -l */
    int width = 72;       /* -w */
    bool double_space = false; /* -d */
    bool number_lines = false; /* -n */
    bool no_header = false;    /* -t */
    const char *header_title = NULL; /* -h */
    int file_start = argc;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-l") == 0 && i + 1 < argc) page_len = atoi(argv[++i]);
        else if (strcmp(argv[i], "-w") == 0 && i + 1 < argc) width = atoi(argv[++i]);
        else if (strcmp(argv[i], "-h") == 0 && i + 1 < argc) header_title = argv[++i];
        else if (strcmp(argv[i], "-d") == 0) double_space = true;
        else if (strcmp(argv[i], "-n") == 0) number_lines = true;
        else if (strcmp(argv[i], "-t") == 0) no_header = true;
        else if (argv[i][0] != '-') {
            file_start = i;
            break;
        }
    }

    if (page_len <= 10) page_len = 66;
    if (width <= 0) {
        fprintf(stderr, "pr: invalid page width\n");
        return 1;
    }

    int num_files = argc - file_start;
    if (num_files <= 0 || file_start >= argc) num_files = 1;

    for (int f = 0; f < num_files; f++) {
        FILE *fp = stdin;
        const char *filename = "";
        int file_index = file_start + f;
        if (file_index < argc && argv[file_index] &&
            argv[file_index][0] != '-') {
            filename = argv[file_index];
            fp = fopen(filename, "r");
            if (!fp) {
                fprintf(stderr, "pr: %s: No such file or directory\n", filename);
                continue;
            }
        }

        SYSTEMTIME st;
        GetLocalTime(&st);
        char date_str[64];
        snprintf(date_str, sizeof(date_str), "%04d-%02d-%02d %02d:%02d",
                 st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);

        const char *hdr = header_title ? header_title : (filename[0] ? filename : "");
        char line[4096];
        int page_num = 1;
        int line_in_page = 0;
        int lno = 1;
        int body_lines = no_header ? page_len : (page_len - 10);

        bool first_page = true;
        while (fgets(line, sizeof(line), fp)) {
            line[strcspn(line, "\r\n")] = '\0';

            if (first_page || line_in_page >= body_lines) {
                if (!first_page && !no_header) {
                    /* Print bottom 5 blank lines */
                    for (int k = 0; k < 5; k++) printf("\n");
                }
                if (!no_header) {
                    /* 5 line top header */
                    printf("\n\n");
                    printf("%s  %s  Page %d\n", date_str, hdr, page_num);
                    printf("\n\n");
                }
                line_in_page = 0;
                page_num++;
                first_page = false;
            }

            int visible_width = (int)strlen(line);
            int prefix_width = number_lines ? 6 : 0;
            if (visible_width + prefix_width > width) {
                int keep = width - prefix_width;
                if (keep < 0) keep = 0;
                line[keep] = '\0';
            }
            if (number_lines) printf("%5d\t%s\n", lno++, line);
            else printf("%s\n", line);
            line_in_page++;
            if (double_space) {
                printf("\n");
                line_in_page++;
            }
        }

        if (!no_header && !first_page) {
            while (line_in_page < body_lines) {
                printf("\n");
                line_in_page++;
            }
            for (int k = 0; k < 5; k++) printf("\n");
        }

        if (fp != stdin) fclose(fp);
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              12. COL & COLCRT                             */
/* ========================================================================= */

int cmd_col(Shell *self, int argc, char **argv) {
    (void)self;
    bool strip_backspace = false; /* -b */
    bool no_tabs = false;         /* -x */

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-b") == 0) strip_backspace = true;
        else if (strcmp(argv[i], "-f") == 0) {
            fprintf(stderr, "col: -f forward half-line emulation is unsupported\n");
            return 1;
        }
        else if (strcmp(argv[i], "-x") == 0) no_tabs = true;
    }

    char line[4096];
    char out[4096];

    while (fgets(line, sizeof(line), stdin)) {
        int opos = 0;
        for (int i = 0; line[i] != '\0' && opos < (int)sizeof(out) - 1; i++) {
            if (line[i] == '\b' && strip_backspace) {
                if (opos > 0) opos--;
            } else {
                out[opos++] = line[i];
            }
        }
        out[opos] = '\0';
        if (no_tabs) {
            int column = 0;
            for (const char *p = out; *p; p++) {
                if (*p == '\t') {
                    int tab_width = 8 - (column % 8);
                    for (int s = 0; s < tab_width; s++) fputc(' ', stdout);
                    column += tab_width;
                } else {
                    fputc(*p, stdout);
                    column++;
                    if (*p == '\n' || *p == '\r') column = 0;
                }
            }
        } else {
            fputs(out, stdout);
        }
    }

    fflush(stdout);
    return 0;
}

int cmd_colcrt(Shell *self, int argc, char **argv) {
    (void)self;
    bool no_underlining = false; /* - */
    bool double_space = false;   /* -2 */

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-") == 0) no_underlining = true;
        else if (strcmp(argv[i], "-2") == 0) double_space = true;
    }

    char line[4096];
    while (fgets(line, sizeof(line), stdin)) {
        char out[4096];
        int opos = 0;
        for (int i = 0; line[i] != '\0' && opos < (int)sizeof(out) - 1; i++) {
            if (no_underlining && line[i] == '_') {
                /* skip */
            } else if (line[i] == '\b') {
                if (opos > 0) opos--;
            } else {
                out[opos++] = line[i];
            }
        }
        out[opos] = '\0';
        fputs(out, stdout);
        if (double_space && opos > 0 && out[opos - 1] == '\n') {
            fputc('\n', stdout);
        }
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              13. FACTOR & PRIMES                          */
/* ========================================================================= */

static void print_factors(unsigned long long n) {
    printf("%llu:", n);
    if (n < 2) {
        printf("\n");
        return;
    }
    while (n % 2 == 0) {
        printf(" 2");
        n /= 2;
    }
    while (n % 3 == 0) {
        printf(" 3");
        n /= 3;
    }
    for (unsigned long long d = 5; d <= n / d; d += 6) {
        while (n % d == 0) {
            printf(" %llu", d);
            n /= d;
        }
        while (n % (d + 2) == 0) {
            printf(" %llu", d + 2);
            n /= (d + 2);
        }
    }
    if (n > 1) {
        printf(" %llu", n);
    }
    printf("\n");
}

int cmd_factor(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc > 1) {
        for (int i = 1; i < argc; i++) {
            if (argv[i][0] == '-') continue;
            unsigned long long n = strtoull(argv[i], NULL, 10);
            print_factors(n);
        }
    } else {
        char buf[256];
        while (fgets(buf, sizeof(buf), stdin)) {
            char *p = buf;
            while (*p) {
                while (*p && isspace((unsigned char)*p)) p++;
                if (!*p) break;
                char *endp;
                unsigned long long n = strtoull(p, &endp, 10);
                if (endp == p) break;
                print_factors(n);
                p = endp;
            }
        }
    }
    fflush(stdout);
    return 0;
}

static bool is_prime_ull(unsigned long long n) {
    if (n < 2) return false;
    if (n == 2 || n == 3) return true;
    if (n % 2 == 0 || n % 3 == 0) return false;
    for (unsigned long long d = 5; d <= n / d; d += 6) {
        if (n % d == 0 || n % (d + 2) == 0) return false;
    }
    return true;
}

int cmd_primes(Shell *self, int argc, char **argv) {
    (void)self;
    unsigned long long start = 0;
    unsigned long long stop = (unsigned long long)-1;

    if (argc > 1) start = strtoull(argv[1], NULL, 10);
    if (argc > 2) stop = strtoull(argv[2], NULL, 10);

    if (start < 2) start = 2;
    for (unsigned long long n = start; n <= stop; n++) {
        if (is_prime_ull(n)) {
            printf("%llu\n", n);
        }
        if (n == (unsigned long long)-1) break;
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              14. DC (DESK CALCULATOR)                     */
/* ========================================================================= */

#define DC_STACK_CAP 1024

static double g_dc_stack[DC_STACK_CAP];
static int g_dc_sp = 0;

static void dc_push(double v) {
    if (g_dc_sp < DC_STACK_CAP) g_dc_stack[g_dc_sp++] = v;
    else fprintf(stderr, "dc: stack overflow\n");
}

static double dc_pop(bool *ok) {
    if (g_dc_sp > 0) {
        *ok = true;
        return g_dc_stack[--g_dc_sp];
    }
    fprintf(stderr, "dc: stack empty\n");
    *ok = false;
    return 0.0;
}

static void dc_eval_string(const char *s) {
    const char *p = s;
    while (*p) {
        while (*p && isspace((unsigned char)*p)) p++;
        if (!*p) break;

        if (isdigit((unsigned char)*p) || (*p == '_' && isdigit((unsigned char)*(p + 1)))) {
            double sign = 1.0;
            if (*p == '_') { sign = -1.0; p++; }
            char *endp;
            double v = strtod(p, &endp);
            dc_push(sign * v);
            p = endp;
        } else if (*p == '+') {
            bool ok1, ok2;
            double b = dc_pop(&ok1);
            double a = dc_pop(&ok2);
            if (ok1 && ok2) dc_push(a + b);
            p++;
        } else if (*p == '-') {
            bool ok1, ok2;
            double b = dc_pop(&ok1);
            double a = dc_pop(&ok2);
            if (ok1 && ok2) dc_push(a - b);
            p++;
        } else if (*p == '*') {
            bool ok1, ok2;
            double b = dc_pop(&ok1);
            double a = dc_pop(&ok2);
            if (ok1 && ok2) dc_push(a * b);
            p++;
        } else if (*p == '/') {
            bool ok1, ok2;
            double b = dc_pop(&ok1);
            double a = dc_pop(&ok2);
            if (ok1 && ok2) {
                if (b != 0) dc_push(a / b);
                else { fprintf(stderr, "dc: divide by zero\n"); dc_push(0); }
            }
            p++;
        } else if (*p == '%') {
            bool ok1, ok2;
            double b = dc_pop(&ok1);
            double a = dc_pop(&ok2);
            if (ok1 && ok2) {
                if (b != 0) dc_push(fmod(a, b));
                else { fprintf(stderr, "dc: divide by zero\n"); dc_push(0); }
            }
            p++;
        } else if (*p == '^') {
            bool ok1, ok2;
            double b = dc_pop(&ok1);
            double a = dc_pop(&ok2);
            if (ok1 && ok2) dc_push(pow(a, b));
            p++;
        } else if (*p == 'p') {
            if (g_dc_sp > 0) {
                double top = g_dc_stack[g_dc_sp - 1];
                if (isfinite(top) && top >= -9e18 && top <= 9e18 && floor(top) == top) {
                    printf("%lld\n", (long long)top);
                } else {
                    printf("%g\n", top);
                }
            } else {
                fprintf(stderr, "dc: stack empty\n");
            }
            p++;
        } else if (*p == 'n') {
            bool ok;
            double v = dc_pop(&ok);
            if (ok) {
                if (isfinite(v) && v >= -9e18 && v <= 9e18 && floor(v) == v) {
                    printf("%lld", (long long)v);
                } else {
                    printf("%g", v);
                }
            }
            p++;
        } else if (*p == 'f') {
            for (int i = g_dc_sp - 1; i >= 0; i--) {
                double v = g_dc_stack[i];
                if (isfinite(v) && v >= -9e18 && v <= 9e18 && floor(v) == v) {
                    printf("%lld\n", (long long)v);
                } else {
                    printf("%g\n", v);
                }
            }
            p++;
        } else if (*p == 'c') {
            g_dc_sp = 0;
            p++;
        } else if (*p == 'd') {
            if (g_dc_sp > 0) dc_push(g_dc_stack[g_dc_sp - 1]);
            else fprintf(stderr, "dc: stack empty\n");
            p++;
        } else if (*p == 'r') {
            if (g_dc_sp >= 2) {
                double tmp = g_dc_stack[g_dc_sp - 1];
                g_dc_stack[g_dc_sp - 1] = g_dc_stack[g_dc_sp - 2];
                g_dc_stack[g_dc_sp - 2] = tmp;
            }
            p++;
        } else if (*p == 'q') {
            return;
        } else {
            p++;
        }
    }
}

int cmd_dc(Shell *self, int argc, char **argv) {
    (void)self;
    g_dc_sp = 0;
    const char *expr = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-e") == 0 && i + 1 < argc) {
            expr = argv[++i];
        } else if (argv[i][0] != '-') {
            expr = argv[i];
        }
    }

    if (expr) {
        dc_eval_string(expr);
    } else {
        char line[1024];
        while (fgets(line, sizeof(line), stdin)) {
            dc_eval_string(line);
        }
    }

    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              15. SPONGE                                   */
/* ========================================================================= */

int cmd_sponge(Shell *self, int argc, char **argv) {
    (void)self;
    bool append_mode = false;
    const char *filepath = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-a") == 0) append_mode = true;
        else if (argv[i][0] != '-') filepath = argv[i];
    }

    /* Soak entire standard input into memory */
    size_t cap = 65536;
    size_t len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) return 1;

    char chunk[4096];
    size_t n;
    while ((n = fread(chunk, 1, sizeof(chunk), stdin)) > 0) {
        if (len + n >= cap) {
            if (cap > (SIZE_MAX - n) / 2) { free(buf); return 1; }
            cap = (cap * 2) + n;
            char *new_buf = (char *)realloc(buf, cap);
            if (!new_buf) {
                free(buf);
                return 1;
            }
            buf = new_buf;
        }
        memcpy(buf + len, chunk, n);
        len += n;
    }

    if (filepath) {
        FILE *fp = fopen(filepath, append_mode ? "ab" : "wb");
        if (!fp) {
            fprintf(stderr, "sponge: %s: Cannot open file\n", filepath);
            free(buf);
            return 1;
        }
        if (len > 0) {
            fwrite(buf, 1, len, fp);
        }
        fclose(fp);
    } else {
        if (len > 0) {
            fwrite(buf, 1, len, stdout);
            fflush(stdout);
        }
    }

    free(buf);
    return 0;
}

/* ========================================================================= */
/*                              16. TS (TIMESTAMP)                           */
/* ========================================================================= */

int cmd_ts(Shell *self, int argc, char **argv) {
    (void)self;
    bool rel_last = false;  /* -r */
    bool rel_start = false; /* -s */
    const char *fmt = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-r") == 0) rel_last = true;
        else if (strcmp(argv[i], "-s") == 0) rel_start = true;
        else if (argv[i][0] != '-') fmt = argv[i];
    }

    DWORD t_start = GetTickCount();
    DWORD t_last = t_start;

    char line[4096];
    while (fgets(line, sizeof(line), stdin)) {
        DWORD now_tick = GetTickCount();
        if (rel_last) {
            double delta = (double)(now_tick - t_last) / 1000.0;
            printf("+%0.6f %s", delta, line);
            t_last = now_tick;
        } else if (rel_start) {
            double delta = (double)(now_tick - t_start) / 1000.0;
            printf("%0.6f %s", delta, line);
        } else {
            SYSTEMTIME st;
            GetLocalTime(&st);
            if (fmt) {
                char time_buf[128] = {0};
                time_t t = time(NULL);
                struct tm *lt = localtime(&t);
                bool fmt_ok = (lt != NULL);
                for (const char *fp = fmt; fmt_ok && *fp; fp++) {
                    if (*fp == '%') {
                        fp++;
                        if (!*fp || strchr("aAbBcCdDeFgGhHIjmMnprRStTuUVwWxXyYzZ%", *fp) == NULL) {
                            fmt_ok = false;
                        }
                    }
                }
                if (fmt_ok && strftime(time_buf, sizeof(time_buf), fmt, lt) > 0) {
                    printf("%s %s", time_buf, line);
                } else {
                    printf("%s", line);
                }
            } else {
                printf("%04d-%02d-%02d %02d:%02d:%02d.%03d %s",
                       st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, line);
            }
        }
        fflush(stdout);
    }

    return 0;
}

/* ========================================================================= */
/*                              17. CALENDAR                                 */
/* ========================================================================= */

int cmd_calendar(Shell *self, int argc, char **argv) {
    (void)self;
    int days_after = 1;  /* -A */
    int days_before = 0; /* -B */
    const char *cal_file = "calendar"; /* -f */
    (void)argc;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-a") == 0) {
            /* all users - on Windows single-user defaults to current */
        } else if (strcmp(argv[i], "-f") == 0 && i + 1 < argc) {
            cal_file = argv[++i];
        } else if (strcmp(argv[i], "-A") == 0 && i + 1 < argc) {
            days_after = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-B") == 0 && i + 1 < argc) {
            days_before = atoi(argv[++i]);
        }
    }

    FILE *fp = fopen(cal_file, "r");
    if (!fp) {
        /* If default "calendar" file does not exist, return silently like BSD calendar */
        return 0;
    }

    SYSTEMTIME st;
    GetLocalTime(&st);

    /* Check month and day matches */
    char line[4096];
    while (fgets(line, sizeof(line), fp)) {
        /* Look for pattern like "Nov 29", "11/29", "November 29" */
        int m = 0, d = 0;
        char mname[32] = {0};
        if (sscanf(line, "%d/%d", &m, &d) == 2) {
            if (m == st.wMonth && abs(d - st.wDay) <= (d >= st.wDay ? days_after : days_before)) {
                fputs(line, stdout);
            }
        } else if (sscanf(line, "%31s %d", mname, &d) == 2) {
            static const char *months[] = {
                "Jan", "Feb", "Mar", "Apr", "May", "Jun",
                "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
            };
            for (int mi = 0; mi < 12; mi++) {
                if (_strnicmp(mname, months[mi], 3) == 0) {
                    m = mi + 1;
                    break;
                }
            }
            if (m == st.wMonth && abs(d - st.wDay) <= (d >= st.wDay ? days_after : days_before)) {
                fputs(line, stdout);
            }
        }
    }

    fclose(fp);
    fflush(stdout);
    return 0;
}

/* ========================================================================= */
/*                              18. MORSE                                    */
/* ========================================================================= */

typedef struct MorseMap {
    char ch;
    const char *code;
} MorseMap;

static const MorseMap g_morse_table[] = {
    {'A', ".-"},    {'B', "-..."},  {'C', "-.-."},  {'D', "-.."},
    {'E', "."},     {'F', "..-."},  {'G', "--."},   {'H', "...."},
    {'I', ".."},    {'J', ".---"},  {'K', "-.-"},   {'L', ".-.."},
    {'M', "--"},    {'N', "-."},    {'O', "---"},   {'P', ".--."},
    {'Q', "--.-"},  {'R', ".-."},   {'S', "..."},   {'T', "-"},
    {'U', "..-"},   {'V', "...-"},  {'W', ".--"},   {'X', "-..-"},
    {'Y', "-.--"},  {'Z', "--.."},  {'0', "-----"}, {'1', ".----"},
    {'2', "..---"}, {'3', "...--"}, {'4', "....-"}, {'5', "....."},
    {'6', "-...."}, {'7', "--..."}, {'8', "---.."}, {'9', "----."},
    {'.', ".-.-.-"}, {',', "--..--"}, {'?', "..--.."}, {'/', "-..-."},
    {'-', "-....-"}, {'=', "-...-"}, {':', "---..."}, {'\'', ".----."},
    {0, NULL}
};

int cmd_morse(Shell *self, int argc, char **argv) {
    (void)self;
    bool decode = false; /* -d */
    int arg_start = argc; /* default to no positional args if none present */

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-d") == 0) decode = true;
        else if (strcmp(argv[i], "-s") == 0) {
            fprintf(stderr, "morse: -s is unsupported\n");
            return 1;
        }
        else if (argv[i][0] != '-') { arg_start = i; break; }
    }

    if (!decode) {
        /* Encode ASCII to Morse */
        if (arg_start < argc) {
            for (int i = arg_start; i < argc; i++) {
                const char *word = argv[i];
                for (int j = 0; word[j]; j++) {
                    char c = toupper((unsigned char)word[j]);
                    for (int k = 0; g_morse_table[k].code; k++) {
                        if (g_morse_table[k].ch == c) {
                            printf("%s ", g_morse_table[k].code);
                            break;
                        }
                    }
                }
                if (i + 1 < argc) printf("  ");
            }
            printf("\n");
        } else {
            char line[4096];
            while (fgets(line, sizeof(line), stdin)) {
                for (int j = 0; line[j]; j++) {
                    char c = toupper((unsigned char)line[j]);
                    if (c == '\n' || c == '\r') {
                        continue;
                    }
                    if (isspace((unsigned char)c)) {
                        printf("  ");
                        continue;
                    }
                    for (int k = 0; g_morse_table[k].code; k++) {
                        if (g_morse_table[k].ch == c) {
                            printf("%s ", g_morse_table[k].code);
                            break;
                        }
                    }
                }
                printf("\n");
            }
        }
    } else {
        /* Decode Morse to ASCII */
        if (arg_start < argc) {
            char buf[4096] = {0};
            size_t bpos = 0;
            for (int i = arg_start; i < argc; i++) {
                int n = snprintf(buf + bpos, sizeof(buf) - bpos, "%s ", argv[i]);
                if (n <= 0 || (size_t)n >= sizeof(buf) - bpos) {
                    break;
                }
                bpos += (size_t)n;
            }
            char *tok = strtok(buf, " \t\r\n");
            while (tok) {
                bool found = false;
                for (int k = 0; g_morse_table[k].code; k++) {
                    if (strcmp(g_morse_table[k].code, tok) == 0) {
                        putchar(g_morse_table[k].ch);
                        found = true;
                        break;
                    }
                }
                if (!found) putchar('?');
                tok = strtok(NULL, " \t\r\n");
            }
            putchar('\n');
        } else {
            char buf[4096];
            while (fgets(buf, sizeof(buf), stdin)) {
                char *tok = strtok(buf, " \t\r\n");
                while (tok) {
                    bool found = false;
                    for (int k = 0; g_morse_table[k].code; k++) {
                        if (strcmp(g_morse_table[k].code, tok) == 0) {
                            putchar(g_morse_table[k].ch);
                            found = true;
                            break;
                        }
                    }
                    if (!found) putchar('?');
                    tok = strtok(NULL, " \t\r\n");
                }
                putchar('\n');
            }
        }
    }

    fflush(stdout);
    return 0;
}
