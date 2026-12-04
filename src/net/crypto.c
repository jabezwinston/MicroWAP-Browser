/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 26-Oct-2026
 *
 * MicroWAP Browser - SHA-1, HMAC, the WTLS PRF, RC5-CBC, RSA
 */
#include <string.h>
#include "wap_config.h"
#include "net/crypto.h"

#if FEATURE_WTLS

static uint32_t rotate_left(uint32_t word, int bits)
{
    bits &= 31;
    return bits ? word << bits | word >> (32 - bits) : word;
}

static uint32_t rotate_right(uint32_t word, int bits)
{
    return rotate_left(word, 32 - (bits & 31));
}

static uint32_t get_be32(const uint8_t *at)
{
    return (uint32_t)at[0] << 24 | (uint32_t)at[1] << 16 | (uint32_t)at[2] << 8 | at[3];
}

static uint32_t get_le32(const uint8_t *at)
{
    return (uint32_t)at[3] << 24 | (uint32_t)at[2] << 16 | (uint32_t)at[1] << 8 | at[0];
}

static void put_le32(uint8_t *at, uint32_t word)
{
    for (int idx = 0; idx < 4; idx++)
        at[idx] = (uint8_t)(word >> (8 * idx));
}

/* ---- SHA-1 (RFC 3174: 6 Computing the Message Digest, method 2) ---- */

static void sha1_block(uint32_t *state, const uint8_t *block)
{
    static const uint32_t constants[4] = {
        0x5A827999, 0x6ED9EBA1, 0x8F1BBCDC, 0xCA62C1D6
    };
    uint32_t words[16];
    for (int idx = 0; idx < 16; idx++)
        words[idx] = get_be32(block + 4 * idx);
    uint32_t va = state[0], vb = state[1], vc = state[2], vd = state[3], ve = state[4];
    for (int round = 0; round < 80; round++)
    {
        int slot = round & 15;
        if (round >= 16)
        {
            uint32_t mix = words[(round + 13) & 15] ^ words[(round + 8) & 15] ^
                           words[(round + 2) & 15] ^ words[slot];
            words[slot] = rotate_left(mix, 1);
        }
        uint32_t func;
        if (round < 20)
            func = (vb & vc) | (~vb & vd);
        else if (round >= 40 && round < 60)
            func = (vb & vc) | (vb & vd) | (vc & vd);
        else
            func = vb ^ vc ^ vd;
        uint32_t temp = rotate_left(va, 5) + func + ve + words[slot] + constants[round / 20];
        ve = vd;
        vd = vc;
        vc = rotate_left(vb, 30);
        vb = va;
        va = temp;
    }
    state[0] += va;
    state[1] += vb;
    state[2] += vc;
    state[3] += vd;
    state[4] += ve;
}

void wtls_sha1_init(wtls_sha1_t *ctx)
{
    static const uint32_t initial[5] = {
        0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0
    };
    memcpy(ctx->state, initial, sizeof(initial));
    ctx->count = 0;
}

void wtls_sha1_update(wtls_sha1_t *ctx, const void *data, int len)
{
    const uint8_t *bytes = data;
    while (len > 0)
    {
        int used = (int)(ctx->count & 63);
        int take = 64 - used;
        if (take > len)
            take = len;
        memcpy(ctx->block + used, bytes, (size_t)take);
        ctx->count += (uint32_t)take;
        bytes += take;
        len -= take;
        if (used + take == 64)
            sha1_block(ctx->state, ctx->block);
    }
}

void wtls_sha1_final(wtls_sha1_t *ctx, uint8_t *digest)
{
    uint8_t tail[8];
    uint32_t bits_high = ctx->count >> 29;
    uint32_t bits_low = ctx->count << 3;
    for (int idx = 0; idx < 4; idx++)
    {
        tail[idx] = (uint8_t)(bits_high >> (24 - 8 * idx));
        tail[4 + idx] = (uint8_t)(bits_low >> (24 - 8 * idx));
    }
    static const uint8_t padding[64] = { 0x80 };
    int used = (int)(ctx->count & 63);
    wtls_sha1_update(ctx, padding, used < 56 ? 56 - used : 120 - used);
    wtls_sha1_update(ctx, tail, 8);
    for (int idx = 0; idx < WTLS_SHA1_LEN; idx++)
        digest[idx] = (uint8_t)(ctx->state[idx / 4] >> (24 - 8 * (idx % 4)));
}

void wtls_sha1(const void *data, int len, uint8_t *digest)
{
    wtls_sha1_t ctx;
    wtls_sha1_init(&ctx);
    wtls_sha1_update(&ctx, data, len);
    wtls_sha1_final(&ctx, digest);
}

/* ---- RFC 2104: 2 Definition of HMAC ---- */

/* A hash begun with the padded key (key XOR pad) as its first block */
static void sha1_keyed(wtls_sha1_t *ctx, const uint8_t *key, int key_len, uint8_t pad)
{
    wtls_sha1_init(ctx);
    for (int idx = 0; idx < 64; idx++)
    {
        uint8_t byte = idx < key_len ? key[idx] : 0;
        ctx->block[idx] = byte ^ pad;
    }
    sha1_block(ctx->state, ctx->block);
    ctx->count = 64;
}

void wtls_hmac_sha1(const uint8_t *key, int key_len, const uint8_t *data, int len,
                    const uint8_t *more, int more_len, uint8_t *digest)
{
    uint8_t hashed_key[WTLS_SHA1_LEN];
    wtls_sha1_t ctx;
    if (key_len > 64)
    {
        wtls_sha1_init(&ctx);
        wtls_sha1_update(&ctx, key, key_len);
        wtls_sha1_final(&ctx, hashed_key);
        key = hashed_key;
        key_len = WTLS_SHA1_LEN;
    }
    sha1_keyed(&ctx, key, key_len, 0x36);
    wtls_sha1_update(&ctx, data, len);
    if (more)
        wtls_sha1_update(&ctx, more, more_len);
    wtls_sha1_final(&ctx, digest);
    sha1_keyed(&ctx, key, key_len, 0x5C);
    wtls_sha1_update(&ctx, digest, WTLS_SHA1_LEN);
    wtls_sha1_final(&ctx, digest);
}

/* WTLS: 11.3.2 Pseudo-random Function: A(i) = HMAC(secret, A(i-1)), the
 * output HMAC(secret, A(i) + seed) for i = 1, 2, ... */
void wtls_prf(const uint8_t *secret, int secret_len, const uint8_t *seed, int seed_len,
              uint8_t *out, int out_len)
{
    uint8_t chain[WTLS_SHA1_LEN];
    uint8_t block[WTLS_SHA1_LEN];
    wtls_hmac_sha1(secret, secret_len, seed, seed_len, NULL, 0, chain);
    while (out_len > 0)
    {
        wtls_hmac_sha1(secret, secret_len, chain, WTLS_SHA1_LEN, seed, seed_len, block);
        int take = out_len < WTLS_SHA1_LEN ? out_len : WTLS_SHA1_LEN;
        memcpy(out, block, (size_t)take);
        out += take;
        out_len -= take;
        if (out_len > 0)
            wtls_hmac_sha1(secret, secret_len, chain, WTLS_SHA1_LEN, NULL, 0, chain);
    }
}

/* ---- RC5 (RFC 2040: 4-7) ---- */

#define RC5_P32 0xB7E15163
#define RC5_Q32 0x9E3779B9

void wtls_rc5_setup(wtls_rc5_t *rc5, const uint8_t *key, int rounds)
{
    uint32_t key_words[WTLS_RC5_KEY_LEN / 4];
    int count = 2 * rounds + 2;
    for (int idx = 0; idx < WTLS_RC5_KEY_LEN / 4; idx++)
        key_words[idx] = get_le32(key + 4 * idx);
    rc5->rounds = rounds;
    rc5->table[0] = RC5_P32;
    for (int idx = 1; idx < count; idx++)
        rc5->table[idx] = rc5->table[idx - 1] + RC5_Q32;
    uint32_t mix_a = 0, mix_b = 0;
    int slot = 0, word = 0;
    for (int step = 0; step < 3 * count; step++)
    {
        mix_a = rotate_left(rc5->table[slot] + mix_a + mix_b, 3);
        rc5->table[slot] = mix_a;
        mix_b = rotate_left(key_words[word] + mix_a + mix_b, (int)(mix_a + mix_b));
        key_words[word] = mix_b;
        slot = (slot + 1) % count;
        word = (word + 1) % (WTLS_RC5_KEY_LEN / 4);
    }
}

void wtls_rc5_cbc_encrypt(const wtls_rc5_t *rc5, const uint8_t *iv, uint8_t *buf, int len)
{
    const uint32_t *table = rc5->table;
    const uint8_t *prev = iv;
    for (int pos = 0; pos + 8 <= len; pos += 8)
    {
        uint8_t *block = buf + pos;
        for (int idx = 0; idx < 8; idx++)
            block[idx] ^= prev[idx];
        uint32_t half_a = get_le32(block) + table[0];
        uint32_t half_b = get_le32(block + 4) + table[1];
        for (int round = 1; round <= rc5->rounds; round++)
        {
            half_a = rotate_left(half_a ^ half_b, (int)half_b) + table[2 * round];
            half_b = rotate_left(half_b ^ half_a, (int)half_a) + table[2 * round + 1];
        }
        put_le32(block, half_a);
        put_le32(block + 4, half_b);
        prev = block;
    }
}

void wtls_rc5_cbc_decrypt(const wtls_rc5_t *rc5, const uint8_t *iv, uint8_t *buf, int len)
{
    const uint32_t *table = rc5->table;
    uint8_t prev[8], cipher[8];
    memcpy(prev, iv, 8);
    for (int pos = 0; pos + 8 <= len; pos += 8)
    {
        uint8_t *block = buf + pos;
        memcpy(cipher, block, 8);
        uint32_t half_a = get_le32(block);
        uint32_t half_b = get_le32(block + 4);
        for (int round = rc5->rounds; round >= 1; round--)
        {
            half_b = rotate_right(half_b - table[2 * round + 1], (int)half_a) ^ half_a;
            half_a = rotate_right(half_a - table[2 * round], (int)half_b) ^ half_b;
        }
        put_le32(block, half_a - table[0]);
        put_le32(block + 4, half_b - table[1]);
        for (int idx = 0; idx < 8; idx++)
            block[idx] ^= prev[idx];
        memcpy(prev, cipher, 8);
    }
}

/* ---- RSA: Montgomery multiplication on 32-bit limbs, least first ---- */

typedef struct {
    uint32_t *mod, *base, *acc, *tmp;   /* tmp: count + 2 limbs */
    int       count;
    uint32_t  inverse;                  /* -mod^-1 mod 2^32 */
} mont_t;

/* Big-endian bytes into count limbs: 0, or -1 when they do not fit */
static int limbs_read(uint32_t *limbs, int count, const uint8_t *bytes, int len)
{
    memset(limbs, 0, (size_t)count * 4);
    for (int idx = 0; idx < len; idx++)
    {
        int from_low = len - 1 - idx;
        uint8_t byte = bytes[idx];
        if (from_low >= count * 4)
        {
            if (byte)
                return -1;
            continue;
        }
        limbs[from_low / 4] |= (uint32_t)byte << (8 * (from_low % 4));
    }
    return 0;
}

static void limbs_write(const uint32_t *limbs, int count, uint8_t *bytes, int len)
{
    for (int idx = 0; idx < len; idx++)
    {
        int from_low = len - 1 - idx;
        uint8_t byte = 0;
        if (from_low < count * 4)
            byte = (uint8_t)(limbs[from_low / 4] >> (8 * (from_low % 4)));
        bytes[idx] = byte;
    }
}

/* a >= b? */
static int limbs_at_least(const uint32_t *num_a, const uint32_t *num_b, int count)
{
    for (int idx = count - 1; idx >= 0; idx--)
        if (num_a[idx] != num_b[idx])
            return num_a[idx] > num_b[idx];
    return 1;
}

static void limbs_sub(uint32_t *num, const uint32_t *sub, int count)
{
    uint64_t borrow = 0;
    for (int idx = 0; idx < count; idx++)
    {
        uint64_t diff = (uint64_t)num[idx] - sub[idx] - borrow;
        num[idx] = (uint32_t)diff;
        borrow = (diff >> 32) & 1;
    }
}

/* out = a * b / R mod n (CIOS); out may be a or b */
static void mont_mul(const mont_t *mont, uint32_t *out, const uint32_t *num_a,
                     const uint32_t *num_b)
{
    int count = mont->count;
    uint32_t *tmp = mont->tmp;
    const uint32_t *mod = mont->mod;
    memset(tmp, 0, (size_t)(count + 2) * 4);
    for (int outer = 0; outer < count; outer++)
    {
        uint64_t carry = 0;
        for (int idx = 0; idx < count; idx++)
        {
            carry += tmp[idx] + (uint64_t)num_a[idx] * num_b[outer];
            tmp[idx] = (uint32_t)carry;
            carry >>= 32;
        }
        carry += tmp[count];
        tmp[count] = (uint32_t)carry;
        tmp[count + 1] = (uint32_t)(carry >> 32);
        uint32_t factor = tmp[0] * mont->inverse;
        carry = (tmp[0] + (uint64_t)factor * mod[0]) >> 32;
        for (int idx = 1; idx < count; idx++)
        {
            carry += tmp[idx] + (uint64_t)factor * mod[idx];
            tmp[idx - 1] = (uint32_t)carry;
            carry >>= 32;
        }
        carry += tmp[count];
        tmp[count - 1] = (uint32_t)carry;
        tmp[count] = tmp[count + 1] + (uint32_t)(carry >> 32);
    }
    if (tmp[count] || limbs_at_least(tmp, mod, count))
        limbs_sub(tmp, mod, count);
    memcpy(out, tmp, (size_t)count * 4);
}

/* num * R mod n by doubling (num < n) */
static void to_montgomery(const mont_t *mont, uint32_t *num)
{
    int count = mont->count;
    for (int step = 0; step < 32 * count; step++)
    {
        uint32_t carry = 0;
        for (int idx = 0; idx < count; idx++)
        {
            uint32_t next = num[idx] >> 31;
            num[idx] = num[idx] << 1 | carry;
            carry = next;
        }
        if (carry || limbs_at_least(num, mont->mod, count))
            limbs_sub(num, mont->mod, count);
    }
}

/* mont->acc = in ^ exp mod n; mod_len counts no leading zero: 0, or -1 */
static int rsa_power(mont_t *mont, const uint8_t *mod, int mod_len, const uint8_t *exp,
                     int exp_len, const uint8_t *in, int in_len, uint32_t *scratch)
{
    int count = (mod_len + 3) / 4;
    if (mod_len <= 0 || mod_len > WTLS_RSA_MAX_BYTES || !(mod[mod_len - 1] & 1))
        return -1;
    mont->count = count;
    mont->mod = scratch;
    mont->base = scratch + count;
    mont->acc = scratch + 2 * count;
    mont->tmp = scratch + 3 * count;
    limbs_read(mont->mod, count, mod, mod_len);
    if (limbs_read(mont->base, count, in, in_len) ||
        limbs_at_least(mont->base, mont->mod, count))
        return -1;
    /* Newton's iteration: each step doubles the bits of the inverse */
    uint32_t inverse = mont->mod[0];
    for (int step = 0; step < 4; step++)
        inverse *= 2 - mont->mod[0] * inverse;
    mont->inverse = 0 - inverse;
    to_montgomery(mont, mont->base);
    int started = 0;
    for (int idx = 0; idx < exp_len * 8; idx++)
    {
        int bit = exp[idx / 8] >> (7 - idx % 8) & 1;
        if (started)
            mont_mul(mont, mont->acc, mont->acc, mont->acc);
        if (bit && started)
            mont_mul(mont, mont->acc, mont->acc, mont->base);
        if (bit && !started)
            memcpy(mont->acc, mont->base, (size_t)count * 4);
        started |= bit;
    }
    if (!started)
        return -1;
    /* out of the Montgomery form: times 1 */
    memset(mont->base, 0, (size_t)count * 4);
    mont->base[0] = 1;
    mont_mul(mont, mont->acc, mont->acc, mont->base);
    return 0;
}

/* The leading zero octets of a modulus (a length-prefixed field may
 * carry one) */
static int leading_zeros(const uint8_t *mod, int mod_len)
{
    int zeros = 0;
    while (zeros < mod_len && !mod[zeros])
        zeros++;
    return zeros;
}

int wtls_rsa_exp(const uint8_t *mod, int mod_len, const uint8_t *exp, int exp_len,
                 const uint8_t *in, uint8_t *out, uint32_t *scratch)
{
    mont_t mont;
    int zeros = leading_zeros(mod, mod_len);
    if (rsa_power(&mont, mod + zeros, mod_len - zeros, exp, exp_len, in, mod_len, scratch))
        return -1;
    limbs_write(mont.acc, mont.count, out, mod_len);
    return 0;
}

int wtls_rsa_encrypt(const uint8_t *mod, int mod_len, const uint8_t *exp, int exp_len,
                     const uint8_t *msg, int msg_len, uint8_t *out,
                     int (*random)(uint8_t *buf, int len), uint32_t *scratch)
{
    int zeros = leading_zeros(mod, mod_len);
    mod += zeros;
    mod_len -= zeros;
    int pad_len = mod_len - 3 - msg_len;
    if (pad_len < 8 || random(out + 2, pad_len))
        return -1;
    /* EM = 0x00 0x02 PS (nonzero) 0x00 M */
    for (int idx = 2; idx < 2 + pad_len; idx++)
    {
        while (!out[idx])
        {
            if (random(out + idx, 1))
                return -1;
        }
    }
    out[0] = 0x00;
    out[1] = 0x02;
    out[2 + pad_len] = 0x00;
    memcpy(out + 3 + pad_len, msg, (size_t)msg_len);
    if (wtls_rsa_exp(mod, mod_len, exp, exp_len, out, out, scratch))
        return -1;
    return mod_len;
}

int wtls_rsa_verify(const uint8_t *mod, int mod_len, const uint8_t *exp, int exp_len,
                    const uint8_t *sig, const uint8_t *hash, uint32_t *scratch)
{
    /* RFC 3447: 9.2 EMSA-PKCS1-v1_5, note 1: the DigestInfo of a SHA-1 hash */
    static const uint8_t digest_info[15] = {
        0x30, 0x21, 0x30, 0x09, 0x06, 0x05, 0x2B, 0x0E, 0x03, 0x02, 0x1A, 0x05, 0x00,
        0x04, 0x14
    };
    mont_t mont;
    int zeros = leading_zeros(mod, mod_len);
    int len = mod_len - zeros;
    if (len < 46 || rsa_power(&mont, mod + zeros, len, exp, exp_len, sig, mod_len, scratch))
        return 0;
    /* EM = 0x00 0x01 0xFF.. 0x00 T, written where tmp was */
    uint8_t *block = (uint8_t *)mont.tmp;
    limbs_write(mont.acc, mont.count, block, len);
    int tail = WTLS_SHA1_LEN;
    if (!block[len - 36] && !memcmp(block + len - 35, digest_info, sizeof(digest_info)))
        tail += (int)sizeof(digest_info);
    int pad_end = len - tail - 1;
    int ok = block[0] == 0x00 && block[1] == 0x01 && block[pad_end] == 0x00;
    for (int idx = 2; idx < pad_end; idx++)
        ok &= block[idx] == 0xFF;
    return ok && !memcmp(block + len - WTLS_SHA1_LEN, hash, WTLS_SHA1_LEN);
}

#endif /* FEATURE_WTLS */
