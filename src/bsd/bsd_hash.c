/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#define _CRT_SECURE_NO_WARNINGS
#include "bsd_builtins.h"
#include "../core/shell.h"
#include "../path/path_utils.h"

#include <windows.h>
#include <wincrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#pragma comment(lib, "advapi32.lib")

static bool calc_crypto_hash(ALG_ID alg, FILE *fp, const char *str_data, unsigned char *out_hash, DWORD *out_len) {
    HCRYPTPROV hProv = 0;
    HCRYPTHASH hHash = 0;
    if (!CryptAcquireContextA(&hProv, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) {
        if (!CryptAcquireContextA(&hProv, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) {
            return false;
        }
    }

    if (!CryptCreateHash(hProv, alg, 0, 0, &hHash)) {
        CryptReleaseContext(hProv, 0);
        return false;
    }

    bool hash_ok = true;
    if (str_data) {
        if (!CryptHashData(hHash, (const BYTE *)str_data, (DWORD)strlen(str_data), 0)) {
            hash_ok = false;
        }
    } else if (fp) {
        BYTE buf[8192];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
            if (!CryptHashData(hHash, buf, (DWORD)n, 0)) {
                hash_ok = false;
                break;
            }
        }
        if (ferror(fp)) hash_ok = false;
    }

    DWORD len = *out_len;
    bool ok = hash_ok && CryptGetHashParam(hHash, HP_HASHVAL, out_hash, &len, 0);
    *out_len = len;

    CryptDestroyHash(hHash);
    CryptReleaseContext(hProv, 0);
    return ok;
}

static void print_hex_digest(const unsigned char *hash, DWORD len) {
    for (DWORD i = 0; i < len; i++) printf("%02x", hash[i]);
}

int cmd_md5(Shell *self, int argc, char **argv) {
    (void)self;
    bool quiet = false;
    bool check_mode = false;
    const char *str_input = NULL;

    char *files[64];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-q") == 0) quiet = true;
        else if (strcmp(arg, "-c") == 0) check_mode = true;
        else if (strcmp(arg, "-s") == 0 && i + 1 < argc) str_input = argv[++i];
        else if (argv[i][0] != '-' || strcmp(argv[i], "-") == 0) {
            if (file_count < 64) files[file_count++] = argv[i];
        }
    }

    if (check_mode) {
        fprintf(stderr, "md5: checksum verification (-c) is unsupported\n");
        return 2;
    }

    if (str_input) {
        unsigned char digest[16];
        DWORD dlen = sizeof(digest);
        if (calc_crypto_hash(CALG_MD5, NULL, str_input, digest, &dlen)) {
            if (quiet) { print_hex_digest(digest, dlen); printf("\n"); }
            else { printf("MD5 (\"%s\") = ", str_input); print_hex_digest(digest, dlen); printf("\n"); }
        }
        return 0;
    }

    if (file_count == 0) files[file_count++] = "-";

    int rc = 0;
    for (int f = 0; f < file_count; f++) {
        FILE *fp = (strcmp(files[f], "-") == 0) ? stdin : NULL;
        if (!fp) {
            char win32_path[MAX_PATH];
            path_to_win32(files[f], win32_path, sizeof(win32_path));
            fp = fopen(win32_path, "rb");
            if (!fp) {
                fprintf(stderr, "md5: %s: No such file or directory\n", files[f]);
                rc = 1;
                continue;
            }
        }

        unsigned char digest[16];
        DWORD dlen = sizeof(digest);
        if (calc_crypto_hash(CALG_MD5, fp, NULL, digest, &dlen)) {
            if (quiet) {
                print_hex_digest(digest, dlen);
                printf("\n");
            } else if (strcmp(files[f], "-") == 0) {
                print_hex_digest(digest, dlen);
                printf("\n");
            } else {
                printf("MD5 (%s) = ", files[f]);
                print_hex_digest(digest, dlen);
                printf("\n");
            }
        } else {
            rc = 1;
        }
        if (fp != stdin) fclose(fp);
    }

    fflush(stdout);
    return rc;
}

int cmd_sha1(Shell *self, int argc, char **argv) {
    (void)self;
    bool quiet = false;
    const char *str_input = NULL;
    char *files[64];
    int file_count = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-q") == 0) quiet = true;
        else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) str_input = argv[++i];
        else if (argv[i][0] != '-' || strcmp(argv[i], "-") == 0) {
            if (file_count < 64) files[file_count++] = argv[i];
        }
    }

    if (str_input) {
        unsigned char digest[20];
        DWORD dlen = sizeof(digest);
        if (calc_crypto_hash(CALG_SHA1, NULL, str_input, digest, &dlen)) {
            if (quiet) { print_hex_digest(digest, dlen); printf("\n"); }
            else { printf("SHA1 (\"%s\") = ", str_input); print_hex_digest(digest, dlen); printf("\n"); }
        }
        return 0;
    }

    if (file_count == 0) files[file_count++] = "-";

    int rc = 0;
    for (int f = 0; f < file_count; f++) {
        FILE *fp = (strcmp(files[f], "-") == 0) ? stdin : NULL;
        if (!fp) {
            char win32_path[MAX_PATH];
            path_to_win32(files[f], win32_path, sizeof(win32_path));
            fp = fopen(win32_path, "rb");
            if (!fp) {
                fprintf(stderr, "sha1: %s: No such file or directory\n", files[f]);
                rc = 1;
                continue;
            }
        }
        unsigned char digest[20];
        DWORD dlen = sizeof(digest);
        if (calc_crypto_hash(CALG_SHA1, fp, NULL, digest, &dlen)) {
            if (quiet) { print_hex_digest(digest, dlen); printf("\n"); }
            else {
                printf("SHA1 (%s) = ", files[f]);
                print_hex_digest(digest, dlen);
                printf("\n");
            }
        } else {
            rc = 1;
        }
        if (fp != stdin) fclose(fp);
    }
    fflush(stdout);
    return rc;
}

int cmd_sha256(Shell *self, int argc, char **argv) {
    (void)self;
    bool quiet = false;
    const char *str_input = NULL;
    char *files[64];
    int file_count = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-q") == 0) quiet = true;
        else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) str_input = argv[++i];
        else if (argv[i][0] != '-' || strcmp(argv[i], "-") == 0) {
            if (file_count < 64) files[file_count++] = argv[i];
        }
    }

    if (str_input) {
        unsigned char digest[32];
        DWORD dlen = sizeof(digest);
        if (calc_crypto_hash(CALG_SHA_256, NULL, str_input, digest, &dlen)) {
            if (quiet) { print_hex_digest(digest, dlen); printf("\n"); }
            else { printf("SHA256 (\"%s\") = ", str_input); print_hex_digest(digest, dlen); printf("\n"); }
        }
        return 0;
    }

    if (file_count == 0) files[file_count++] = "-";

    int rc = 0;
    for (int f = 0; f < file_count; f++) {
        FILE *fp = (strcmp(files[f], "-") == 0) ? stdin : NULL;
        if (!fp) {
            char win32_path[MAX_PATH];
            path_to_win32(files[f], win32_path, sizeof(win32_path));
            fp = fopen(win32_path, "rb");
            if (!fp) {
                fprintf(stderr, "sha256: %s: No such file or directory\n", files[f]);
                rc = 1;
                continue;
            }
        }
        unsigned char digest[32];
        DWORD dlen = sizeof(digest);
        if (calc_crypto_hash(CALG_SHA_256, fp, NULL, digest, &dlen)) {
            if (quiet) { print_hex_digest(digest, dlen); printf("\n"); }
            else {
                printf("SHA256 (%s) = ", files[f]);
                print_hex_digest(digest, dlen);
                printf("\n");
            }
        } else {
            rc = 1;
        }
        if (fp != stdin) fclose(fp);
    }
    fflush(stdout);
    return rc;
}

static uint32_t crc32_tab[256];
static bool crc_tab_inited = false;

static void init_crc32(void) {
    if (crc_tab_inited) return;
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i << 24;
        for (int j = 0; j < 8; j++) {
            c = (c & 0x80000000) ? ((c << 1) ^ 0x04C11DB7) : (c << 1);
        }
        crc32_tab[i] = c;
    }
    crc_tab_inited = true;
}

int cmd_cksum(Shell *self, int argc, char **argv) {
    (void)self;
    init_crc32();
    char *files[64];
    int file_count = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] != '-' || strcmp(argv[i], "-") == 0) {
            if (file_count < 64) files[file_count++] = argv[i];
        }
    }
    if (file_count == 0) files[file_count++] = "-";

    int rc = 0;
    for (int f = 0; f < file_count; f++) {
        FILE *fp = (strcmp(files[f], "-") == 0) ? stdin : NULL;
        if (!fp) {
            char win32_path[MAX_PATH];
            path_to_win32(files[f], win32_path, sizeof(win32_path));
            fp = fopen(win32_path, "rb");
            if (!fp) {
                fprintf(stderr, "cksum: %s: No such file or directory\n", files[f]);
                rc = 1;
                continue;
            }
        }

        uint32_t crc = 0;
        unsigned long long len = 0;
        int ch;
        while ((ch = fgetc(fp)) != EOF) {
            crc = (crc << 8) ^ crc32_tab[((crc >> 24) ^ ch) & 0xFF];
            len++;
        }
        if (ferror(fp)) {
            fprintf(stderr, "cksum: %s: read error\n", files[f]);
            if (fp != stdin) fclose(fp);
            rc = 1;
            continue;
        }

        for (unsigned long long l = len; l != 0; l >>= 8) {
            crc = (crc << 8) ^ crc32_tab[((crc >> 24) ^ l) & 0xFF];
        }
        crc = ~crc;

        if (strcmp(files[f], "-") == 0) printf("%u %llu\n", crc, len);
        else printf("%u %llu %s\n", crc, len, files[f]);

        if (fp != stdin) fclose(fp);
    }
    fflush(stdout);
    return rc;
}


/* ========================================================================= */
/*                          SHA-512 / SHA-384 IMPLEMENTATION                 */
/* ========================================================================= */

typedef struct SHA512_CTX {
    uint64_t state[8];
    uint64_t count[2];
    uint8_t buffer[128];
} SHA512_CTX;

static const uint64_t sha512_k[80] = {
    0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL, 0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL,
    0x3956c25bf348b538ULL, 0x59f111f1b605d019ULL, 0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL,
    0xd807aa98a3030242ULL, 0x12835b0145706fbeULL, 0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL,
    0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL, 0x9bdc06a725c71235ULL, 0xc19bf174cf692694ULL,
    0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL, 0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
    0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL, 0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL,
    0x983e5152ee66dfabULL, 0xa831c66d2db43210ULL, 0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL,
    0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL, 0x06ca6351e003826fULL, 0x142929670a0e6e70ULL,
    0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL, 0x4d2c6dfc5ac42aedULL, 0x53380d139d95b3dfULL,
    0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL, 0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
    0x9c30d532fce493b1ULL, 0xab0a1838b7640349ULL, 0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL,
    0xca273eceea26619cULL, 0xd186b8c721c0c207ULL, 0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL,
    0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL, 0x113f9804bef90daeULL, 0x1b710b35131c471bULL,
    0x28db77f523047d84ULL, 0x32caab7b40c72493ULL, 0x3c9ebe0a15c9bebcULL, 0x431d67c49c100d4cULL,
    0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL, 0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL,
};

#define ROR64(x, n) (((x) >> (n)) | ((x) << (64 - (n))))
#define Ch(x, y, z) (((x) & (y)) ^ (~(x) & (z)))
#define Maj(x, y, z) (((x) & (y)) ^ ((x) & (z)) ^ ((y) & (z)))
#define Sigma0_512(x) (ROR64(x, 28) ^ ROR64(x, 34) ^ ROR64(x, 39))
#define Sigma1_512(x) (ROR64(x, 14) ^ ROR64(x, 18) ^ ROR64(x, 41))
#define sigma0_512(x) (ROR64(x, 1) ^ ROR64(x, 8) ^ ((x) >> 7))
#define sigma1_512(x) (ROR64(x, 19) ^ ROR64(x, 61) ^ ((x) >> 6))

static void sha512_transform(SHA512_CTX *ctx, const uint8_t *data) {
    uint64_t w[80];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint64_t)data[i * 8 + 0] << 56) |
               ((uint64_t)data[i * 8 + 1] << 48) |
               ((uint64_t)data[i * 8 + 2] << 40) |
               ((uint64_t)data[i * 8 + 3] << 32) |
               ((uint64_t)data[i * 8 + 4] << 24) |
               ((uint64_t)data[i * 8 + 5] << 16) |
               ((uint64_t)data[i * 8 + 6] << 8)  |
               ((uint64_t)data[i * 8 + 7]);
    }
    for (int i = 16; i < 80; i++) {
        w[i] = sigma1_512(w[i - 2]) + w[i - 7] + sigma0_512(w[i - 15]) + w[i - 16];
    }
    uint64_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    uint64_t e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];
    for (int i = 0; i < 80; i++) {
        uint64_t t1 = h + Sigma1_512(e) + Ch(e, f, g) + sha512_k[i] + w[i];
        uint64_t t2 = Sigma0_512(a) + Maj(a, b, c);
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

static void sha512_init(SHA512_CTX *ctx) {
    ctx->state[0] = 0x6a09e667f3bcc908ULL;
    ctx->state[1] = 0xbb67ae8584caa73bULL;
    ctx->state[2] = 0x3c6ef372fe94f82bULL;
    ctx->state[3] = 0xa54ff53a5f1d36f1ULL;
    ctx->state[4] = 0x510e527fade682d1ULL;
    ctx->state[5] = 0x9b05688c2b3e6c1fULL;
    ctx->state[6] = 0x1f83d9abfb41bd6bULL;
    ctx->state[7] = 0x5be0cd19137e2179ULL;
    ctx->count[0] = ctx->count[1] = 0;
}

static void sha384_init(SHA512_CTX *ctx) {
    ctx->state[0] = 0xcbbb9d5dc1059ed8ULL;
    ctx->state[1] = 0x629a292a367cd507ULL;
    ctx->state[2] = 0x9159015a3070dd17ULL;
    ctx->state[3] = 0x152fecd8f70e5939ULL;
    ctx->state[4] = 0x67332667ffc00b31ULL;
    ctx->state[5] = 0x8eb44a8768581511ULL;
    ctx->state[6] = 0xdb0c2e0d64f98fa7ULL;
    ctx->state[7] = 0x47b5481dbefa4fa4ULL;
    ctx->count[0] = ctx->count[1] = 0;
}

static void sha512_update(SHA512_CTX *ctx, const uint8_t *data, size_t len) {
    size_t i = 0;
    size_t index = (ctx->count[0] >> 3) & 0x7f;
    ctx->count[0] += (len << 3);
    if (ctx->count[0] < (len << 3)) ctx->count[1]++;
    ctx->count[1] += (len >> 61);
    size_t partLen = 128 - index;
    if (len >= partLen) {
        memcpy(&ctx->buffer[index], data, partLen);
        sha512_transform(ctx, ctx->buffer);
        for (i = partLen; i + 127 < len; i += 128) {
            sha512_transform(ctx, &data[i]);
        }
        index = 0;
    }
    memcpy(&ctx->buffer[index], &data[i], len - i);
}

static void sha512_final(SHA512_CTX *ctx, uint8_t *digest) {
    uint8_t bits[16];
    for (int i = 0; i < 8; i++) bits[i] = (uint8_t)((ctx->count[1] >> ((7 - i) * 8)) & 0xff);
    for (int i = 0; i < 8; i++) bits[8 + i] = (uint8_t)((ctx->count[0] >> ((7 - i) * 8)) & 0xff);
    size_t index = (ctx->count[0] >> 3) & 0x7f;
    size_t padLen = (index < 112) ? (112 - index) : (240 - index);
    static const uint8_t padding[128] = { 0x80 };
    sha512_update(ctx, padding, padLen);
    sha512_update(ctx, bits, 16);
    for (int i = 0; i < 8; i++) {
        for (int j = 0; j < 8; j++) {
            digest[i * 8 + j] = (uint8_t)((ctx->state[i] >> ((7 - j) * 8)) & 0xff);
        }
    }
}

static void sha384_final(SHA512_CTX *ctx, uint8_t *digest) {
    uint8_t full[64];
    sha512_final(ctx, full);
    memcpy(digest, full, 48);
}

void bsd_sha512_3(const uint8_t *a, size_t alen,
                  const uint8_t *b, size_t blen,
                  const uint8_t *c, size_t clen,
                  uint8_t out[64]) {
    SHA512_CTX ctx;
    sha512_init(&ctx);
    if (a && alen) sha512_update(&ctx, a, alen);
    if (b && blen) sha512_update(&ctx, b, blen);
    if (c && clen) sha512_update(&ctx, c, clen);
    sha512_final(&ctx, out);
}

static int run_sha_algo(Shell *self, int argc, char **argv, const char *algo_name, int digest_bytes, bool is_384) {
    (void)self;
    bool quiet = false;
    bool reverse = false;
    const char *str_input = NULL;
    char *files[64];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-q") == 0) quiet = true;
        else if (strcmp(arg, "-r") == 0) reverse = true;
        else if (strcmp(arg, "-s") == 0 && i + 1 < argc) str_input = argv[++i];
        else if (argv[i][0] != '-' || strcmp(argv[i], "-") == 0) {
            if (file_count < 64) files[file_count++] = argv[i];
        }
    }

    if (str_input) {
        SHA512_CTX ctx;
        if (is_384) sha384_init(&ctx); else sha512_init(&ctx);
        sha512_update(&ctx, (const uint8_t *)str_input, strlen(str_input));
        uint8_t digest[64];
        if (is_384) sha384_final(&ctx, digest); else sha512_final(&ctx, digest);

        if (quiet) {
            print_hex_digest(digest, digest_bytes); printf("\n");
        } else if (reverse) {
            print_hex_digest(digest, digest_bytes); printf(" *\"%s\"\n", str_input);
        } else {
            printf("%s (\"%s\") = ", algo_name, str_input);
            print_hex_digest(digest, digest_bytes);
            printf("\n");
        }
        return 0;
    }

    if (file_count == 0) files[file_count++] = "-";

    int rc = 0;
    for (int f = 0; f < file_count; f++) {
        FILE *fp = (strcmp(files[f], "-") == 0) ? stdin : NULL;
        if (!fp) {
            char win32_path[MAX_PATH];
            path_to_win32(files[f], win32_path, sizeof(win32_path));
            fp = fopen(win32_path, "rb");
            if (!fp) {
                fprintf(stderr, "%s: %s: No such file or directory\n", algo_name, files[f]);
                rc = 1;
                continue;
            }
        }

        SHA512_CTX ctx;
        if (is_384) sha384_init(&ctx); else sha512_init(&ctx);
        uint8_t buf[8192];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
            sha512_update(&ctx, buf, n);
        }
        if (ferror(fp)) {
            fprintf(stderr, "%s: %s: read error\n", algo_name, files[f]);
            if (fp != stdin) fclose(fp);
            rc = 1;
            continue;
        }
        uint8_t digest[64];
        if (is_384) sha384_final(&ctx, digest); else sha512_final(&ctx, digest);

        if (quiet) {
            print_hex_digest(digest, digest_bytes);
            printf("\n");
        } else if (reverse) {
            print_hex_digest(digest, digest_bytes);
            printf(" %s\n", files[f]);
        } else {
            printf("%s (%s) = ", algo_name, files[f]);
            print_hex_digest(digest, digest_bytes);
            printf("\n");
        }

        if (fp != stdin) fclose(fp);
    }
    fflush(stdout);
    return rc;
}

int cmd_sha512(Shell *self, int argc, char **argv) {
    return run_sha_algo(self, argc, argv, "SHA512", 64, false);
}

int cmd_sha384(Shell *self, int argc, char **argv) {
    return run_sha_algo(self, argc, argv, "SHA384", 48, true);
}
