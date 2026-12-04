/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 26-Oct-2026
 *
 * MicroWAP Browser - The cryptography WTLS needs: SHA-1, HMAC, the WTLS PRF,
 * RC5-32 in CBC mode and RSA (PKCS #1 v1.5)
 */
#ifndef WAP_CRYPTO_H
#define WAP_CRYPTO_H

#include <stdint.h>

/* ---- SHA-1 (RFC 3174) ---- */

#define WTLS_SHA1_LEN 20

typedef struct {
    uint32_t state[5];
    uint32_t count;                     /* bytes so far */
    uint8_t  block[64];
} wtls_sha1_t;

void wtls_sha1_init(wtls_sha1_t *ctx);
void wtls_sha1_update(wtls_sha1_t *ctx, const void *data, int len);
void wtls_sha1_final(wtls_sha1_t *ctx, uint8_t *digest);
void wtls_sha1(const void *data, int len, uint8_t *digest);

/* HMAC-SHA-1 (RFC 2104) of data followed by more (NULL: none) */
void wtls_hmac_sha1(const uint8_t *key, int key_len, const uint8_t *data, int len,
                    const uint8_t *more, int more_len, uint8_t *digest);

/* WTLS: 11.3.2 Pseudo-random Function: P_SHA-1(secret, seed), seed being
 * the label and the seed one after the other */
void wtls_prf(const uint8_t *secret, int secret_len, const uint8_t *seed, int seed_len,
              uint8_t *out, int out_len);

/* ---- RC5-32/r/16 (RFC 2040) ---- */

#define WTLS_RC5_KEY_LEN    16
#define WTLS_RC5_MAX_ROUNDS 16

typedef struct {
    uint32_t table[2 * WTLS_RC5_MAX_ROUNDS + 2];
    int      rounds;
} wtls_rc5_t;

void wtls_rc5_setup(wtls_rc5_t *rc5, const uint8_t *key, int rounds);
/* buf[0..len) (whole blocks) in place, from iv */
void wtls_rc5_cbc_encrypt(const wtls_rc5_t *rc5, const uint8_t *iv, uint8_t *buf, int len);
void wtls_rc5_cbc_decrypt(const wtls_rc5_t *rc5, const uint8_t *iv, uint8_t *buf, int len);

/* ---- RSA ---- */

#define WTLS_RSA_MAX_BYTES 256          /* 2048 bits */
/* The scratch a modulus of `bytes` needs, in 32-bit words */
#define WTLS_RSA_SCRATCH_LIMBS(bytes) (4 * (((bytes) + 3) / 4) + 2)

/* out = in ^ exp mod mod, in and out mod_len big-endian bytes (out may
 * be in): 0, or -1 (an even or too long modulus, in >= mod) */
int wtls_rsa_exp(const uint8_t *mod, int mod_len, const uint8_t *exp, int exp_len,
                 const uint8_t *in, uint8_t *out, uint32_t *scratch);

/* RFC 3447: 7.2 RSAES-PKCS1-v1_5: msg encrypted into out; the
 * ciphertext's length (the modulus's), or -1 */
int wtls_rsa_encrypt(const uint8_t *mod, int mod_len, const uint8_t *exp, int exp_len,
                     const uint8_t *msg, int msg_len, uint8_t *out,
                     int (*random)(uint8_t *buf, int len), uint32_t *scratch);

/* Is sig (mod_len bytes) a PKCS #1 block type 1 signature of the SHA-1
 * hash, bare (WTLS: 11.1.1) or in a DigestInfo (RFC 3447: 9.2)? */
int wtls_rsa_verify(const uint8_t *mod, int mod_len, const uint8_t *exp, int exp_len,
                    const uint8_t *sig, const uint8_t *hash, uint32_t *scratch);

#endif /* WAP_CRYPTO_H */
