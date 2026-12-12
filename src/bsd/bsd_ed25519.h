/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_BSD_ED25519_H
#define NTZSH_BSD_ED25519_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void bsd_sha512_3(const uint8_t *a, size_t alen,
                  const uint8_t *b, size_t blen,
                  const uint8_t *c, size_t clen,
                  uint8_t out[64]);

void ed25519_derive_public(const uint8_t seed[32], uint8_t pk[32]);
void ed25519_sign(const uint8_t *msg, size_t mlen,
                  const uint8_t seed[32], const uint8_t pk[32],
                  uint8_t sig[64]);
bool ed25519_verify(const uint8_t *msg, size_t mlen,
                    const uint8_t pk[32], const uint8_t sig[64]);

#endif /* NTZSH_BSD_ED25519_H */
