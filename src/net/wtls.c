/*
 * Copyright (C) 2026 Jabez Winston
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Date : 26-Oct-2026
 *
 * MicroWAP Browser - WTLS (WAP-261) to the gateway's secure ports
 *
 * Two connections, the connectionless port's and the session port's,
 * share one session: the second resumes it (the abbreviated handshake).
 * Key exchange RSA or RSA_anon, RC5-CBC with SHA MACs, explicit sequence
 * numbers, key refresh.  Each record's keys are derived when it is
 * sealed or opened, so a connection keeps only its master secret.  A
 * handshake works in the buffer it is handed (the reply's), before the
 * request is built.
 */
#include <stdio.h>
#include <string.h>
#include "net/crypto.h"
#include "net/net.h"
#include "net/transport.h"
#include "text/url.h"
#include "wap_scratch.h"

#if FEATURE_WTLS

/* WTLS: 9.2.1 Fragmentation: the record type octet */
#define REC_LEN    0x80
#define REC_SEQ    0x40
#define REC_CIPHER 0x20
#define CT_CCS     1
#define CT_ALERT   2
#define CT_HS      3
#define CT_APP     4
#define REC_HEAD   5                    /* type, sequence number, length */

/* WTLS: 10.5 Handshake Protocol: the messages */
#define HS_HELLO_REQUEST 0
#define HS_CLIENT_HELLO  1
#define HS_SERVER_HELLO  2
#define HS_CERTIFICATE   11
#define HS_SERVER_KEYX   12
#define HS_CERT_REQUEST  13
#define HS_SERVER_DONE   14
#define HS_CLIENT_KEYX   16
#define HS_FINISHED      20
#define HS_HEAD          3              /* type, length */
#define FINISHED_LEN     12

/* WTLS: 10.5.1.2 Client Hello: key exchange suites, Identifier types;
 * bulk ciphers (Table 5), MACs (Table 6) */
#define KX_RSA_ANON     5
#define KX_RSA          8
#define ID_NULL         0
#define ID_TEXT         1
#define ID_KEY_HASH     254
#define BULK_RC5_CBC_56 2
#define BULK_RC5_CBC    3
#define BULK_RC5_CBC_64 10
#define MAC_SHA_80      2
#define MAC_SHA         3
#define SN_EXPLICIT     2
#define WTLS_VERSION    1
#define KEY_REFRESH     3               /* new keys every 8 records */
#define CERT_WTLS       1               /* 10.5.2 CertificateFormat */
#define SIG_RSA_SHA     2
#define KEY_RSA         2
#define PARAM_SET       255             /* a ParameterIndex: the set follows */
#define SECRET_LEN      20              /* 10.5.7.1: version + 19 random bytes */
#define SID_MAX         8

/* WTLS: 10.2 Alert Protocol */
#define AL_WARNING           1
#define AL_CRITICAL          2
#define AL_FATAL             3
#define AD_HANDSHAKE_FAILURE 40
#define AD_DECODE_ERROR      50
#define AD_DECRYPT_ERROR     51
#define AD_USER_CANCELED     90
#define ALERT_LEN            6          /* level, description, checksum */

/* The server's key: 1024 to 2048 bits (Table 5 warns off shorter ones) */
#define RSA_MIN_BITS 1024
#define RSA_MAX_BITS 2048

#define WTLS_MAX_CHAIN  3
#define WTLS_OUT_MAX    384             /* our largest flight */
#define WHO_MAX         40
#define MESSAGE_MAX     96

typedef struct {
    uint8_t  master[20];
    uint8_t  client_random[16];
    uint8_t  server_random[16];
    uint8_t  fin[FINISHED_LEN];         /* our Finished, after a resumption */
    uint8_t  tx_sum[4];                 /* our last record's checksum (10.2) */
    uint32_t rx_window;                 /* the 32 numbers up to rx_top seen */
    uint16_t rx_top;
    uint16_t wseq;
    uint8_t  bulk, mac, key_refresh;
    uint8_t  open;
    uint8_t  fin_pending;               /* CCS + Finished go before the data */
} wtls_conn_t;

/* What a resumption needs (10.5.1) */
typedef struct {
    uint8_t id[SID_MAX];
    uint8_t id_len;
    uint8_t master[20];
} wtls_session_t;

typedef struct {
    const uint8_t *exponent, *modulus;
    uint16_t       exponent_len, modulus_len;
} rsa_key_t;

/* A WTLSCertificate (10.5.2), pointing into the bytes it was read from */
typedef struct {
    const uint8_t *tbs, *issuer, *subject, *signature;
    uint16_t       tbs_len, issuer_len, subject_len, signature_len;
    uint32_t       not_before, not_after;
    rsa_key_t      key;
} cert_t;

/* A handshake, at the end of the buffer it was handed */
typedef struct {
    wtls_sha1_t hash;                   /* the handshake messages so far */
    uint32_t    limbs[WTLS_RSA_SCRATCH_LIMBS(WTLS_RSA_MAX_BYTES)];
    cert_t      chain[WTLS_MAX_CHAIN];
    rsa_key_t   key;                    /* the server's */
    const char *why;                    /* why it is not trusted, NULL trusted */
    uint8_t    *in, *out;               /* the server's datagram, our flight */
    int         in_cap, hello_len;
    uint8_t     sid[SID_MAX], sid_len;
    uint8_t     phase;                  /* 1 the hello flight, 2 Finished */
    uint8_t     kx, cert_request, resumed, hello_seen, has_key;
    uint8_t     rx_sum[4];              /* the server's last record's checksum */
    char        who[WHO_MAX];
    char        message[MESSAGE_MAX];
} handshake_t;

/* A record of a datagram */
typedef struct {
    uint8_t *raw, *data;
    int      raw_len, len;
    uint16_t seq;
    uint8_t  type;                      /* the whole type octet */
} record_t;

_Static_assert(WAP_MAX_BODY >= sizeof(handshake_t) + WTLS_OUT_MAX + 1024 + 8,
               "a handshake fits the reply's buffer");

static wtls_conn_t          conns[2];
static wtls_session_t       session;
static const wap_wtls_ca_t *trusted_cas;
static int                  trusted_count;

void wap_set_wtls_cas(const wap_wtls_ca_t *cas, int count)
{
    trusted_cas = cas;
    trusted_count = count;
}

static uint16_t get16(const uint8_t *at)
{
    return (uint16_t)(at[0] << 8 | at[1]);
}

static uint32_t get32(const uint8_t *at)
{
    return (uint32_t)get16(at) << 16 | get16(at + 2);
}

static void put16(uint8_t *at, uint32_t val)
{
    at[0] = (uint8_t)(val >> 8);
    at[1] = (uint8_t)val;
}

/* Table 5: the key material of a bulk cipher (0: not one we offer) */
static int bulk_key_len(int bulk)
{
    switch (bulk)
    {
    case BULK_RC5_CBC_56:
        return 7;
    case BULK_RC5_CBC_64:
        return 8;
    case BULK_RC5_CBC:
        return 16;
    default:
        return 0;
    }
}

/* Table 6: the MAC's length (0: not one we offer) */
static int mac_len(int mac)
{
    if (mac == MAC_SHA)
        return 20;
    return mac == MAC_SHA_80 ? 10 : 0;
}

/* "client" or "server" and the rest of a label: its length */
static int put_label(uint8_t *seed, int server, const char *rest)
{
    memcpy(seed, server ? "server" : "client", 6);
    int len = (int)strlen(rest);
    memcpy(seed + 6, rest, (size_t)len);
    return 6 + len;
}

static int put_randoms(uint8_t *seed, const wtls_conn_t *conn, int server_first)
{
    memcpy(seed, server_first ? conn->server_random : conn->client_random, 16);
    memcpy(seed + 16, server_first ? conn->client_random : conn->server_random, 16);
    return 32;
}

/* ---- Records (WTLS: 9.2.3 Record Payload Protection) ---- */

/* A record's keys, in the phase scratch: they live while it is sealed
 * or opened */
typedef struct {
    uint8_t    mac_key[20];
    uint8_t    iv[8];
    wtls_rc5_t rc5;
} record_keys_t;

_Static_assert(sizeof(record_keys_t) <= sizeof(wap_scratch.net), "a record's keys fit");

/* 11.2 Key Calculation: the keys of one direction for record seq.  The
 * key block is made where the RC5 table goes, which takes the key in
 * before it is written. */
WAP_NOINLINE
static record_keys_t *record_keys(const wtls_conn_t *conn, int server, uint16_t seq)
{
    record_keys_t *keys = (record_keys_t *)(void *)wap_scratch.net;
    uint8_t *block = (uint8_t *)keys->rc5.table;
    uint8_t *key = block + 20;
    uint8_t seed[50];
    uint16_t epoch = 0;
    if (conn->key_refresh < 16)
        epoch = (uint16_t)(seq & ~((1u << conn->key_refresh) - 1));
    int material = bulk_key_len(conn->bulk);
    int len = put_label(seed, server, " expansion");
    put16(seed + len, epoch);
    len += 2;
    len += put_randoms(seed + len, conn, 1);
    wtls_prf(conn->master, 20, seed, len, block, 20 + material + 8);
    memcpy(keys->mac_key, block, 20);
    memcpy(keys->iv, key + material, 8);
    if (conn->bulk != BULK_RC5_CBC)
    {
        /* 11.2: an exportable cipher's key and IV */
        uint8_t *export_key = key + WTLS_RC5_KEY_LEN;
        len = put_label(seed, server, " write key");
        len += put_randoms(seed + len, conn, 0);
        wtls_prf(key, material, seed, len, export_key, WTLS_RC5_KEY_LEN);
        key = export_key;
        len = put_label(seed, server, " write IV");
        put16(seed + len, epoch);
        len += 2;
        len += put_randoms(seed + len, conn, 0);
        wtls_prf(NULL, 0, seed, len, keys->iv, 8);
    }
    /* 9.2.3.3: the record's IV: the sequence number XORed in */
    for (int idx = 0; idx < 8; idx++)
        keys->iv[idx] ^= (uint8_t)(idx % 2 ? seq : seq >> 8);
    wtls_rc5_setup(&keys->rc5, key, conn->bulk == BULK_RC5_CBC ? 16 : 12);
    return keys;
}

/* 9.2.3.2 the MAC: over the sequence number, type octet, length, data */
static void record_mac(const uint8_t *mac_key, uint16_t seq, uint8_t type, const uint8_t *data,
                       int len, uint8_t *mac)
{
    uint8_t head[REC_HEAD];
    put16(head, seq);
    head[2] = type;
    put16(head + 3, (uint32_t)len);
    wtls_hmac_sha1(mac_key, 20, head, REC_HEAD, data, len, mac);
}

/* The data at rec + REC_HEAD (len bytes, room for the MAC and padding
 * past it) sealed into a record of type ct: the record's length */
static int rec_seal(const wtls_conn_t *conn, uint8_t *rec, int ct, uint16_t seq, int len)
{
    uint8_t mac[20];
    uint8_t type = (uint8_t)(REC_LEN | REC_SEQ | REC_CIPHER | ct);
    uint8_t *body = rec + REC_HEAD;
    int mac_size = mac_len(conn->mac);
    record_keys_t *keys = record_keys(conn, 0, seq);
    record_mac(keys->mac_key, seq, type, body, len, mac);
    memcpy(body + len, mac, (size_t)mac_size);
    len += mac_size;
    int pad = (8 - (len + 1) % 8) % 8;
    memset(body + len, pad, (size_t)pad + 1);
    len += pad + 1;
    wtls_rc5_cbc_encrypt(&keys->rc5, keys->iv, body, len);
    rec[0] = type;
    put16(rec + 1, seq);
    put16(rec + 3, (uint32_t)len);
    return REC_HEAD + len;
}

/* A server record's data opened in place: its length, or -1 */
static int rec_open(const wtls_conn_t *conn, uint8_t type, uint16_t seq, uint8_t *data, int len)
{
    uint8_t mac[20];
    int mac_size = mac_len(conn->mac);
    if (len <= 0 || len % 8)
        return -1;
    record_keys_t *keys = record_keys(conn, 1, seq);
    wtls_rc5_cbc_decrypt(&keys->rc5, keys->iv, data, len);
    int pad = data[len - 1];
    int plain = len - 1 - pad - mac_size;
    if (plain < 0)
        return -1;
    int diff = 0;
    for (int idx = plain + mac_size; idx < len; idx++)
        diff |= data[idx] ^ pad;
    record_mac(keys->mac_key, seq, type, data, plain, mac);
    for (int idx = 0; idx < mac_size; idx++)
        diff |= data[plain + idx] ^ mac[idx];
    return diff ? -1 : plain;
}

/* 9.2.3.1 Explicit Sequence Numbering: a record seen before, or more
 * than 31 behind the newest, is dropped */
static int rec_seen(const wtls_conn_t *conn, uint16_t seq)
{
    if (seq > conn->rx_top)
        return 0;
    int behind = conn->rx_top - seq;
    return behind >= 32 || (conn->rx_window >> behind & 1);
}

static void rec_accept(wtls_conn_t *conn, uint16_t seq)
{
    if (seq > conn->rx_top)
    {
        int ahead = seq - conn->rx_top;
        conn->rx_window = ahead < 32 ? conn->rx_window << ahead : 0;
        conn->rx_top = seq;
    }
    int behind = conn->rx_top - seq;
    if (behind < 32)
        conn->rx_window |= 1u << behind;
}

/* 10.2: a record's checksum, its bytes XORed in 4-byte blocks */
static void rec_sum(uint8_t *sum, const uint8_t *rec, int len)
{
    memset(sum, 0, 4);
    for (int idx = 0; idx < len; idx++)
        sum[idx % 4] ^= rec[idx];
}

/* The datagram's next record from *pos: 0, or -1 (none, or broken) */
static int next_record(uint8_t *buf, int end, int *pos, record_t *rec)
{
    int at = *pos;
    if (at >= end)
        return -1;
    rec->raw = buf + at;
    rec->type = buf[at++];
    if (!(rec->type & REC_SEQ) || at + 2 > end)
        return -1;
    rec->seq = get16(buf + at);
    at += 2;
    int len = end - at;
    if (rec->type & REC_LEN)
    {
        if (at + 2 > end)
            return -1;
        len = get16(buf + at);
        at += 2;
        if (len > end - at)
            return -1;
    }
    rec->data = buf + at;
    rec->len = len;
    at += len;
    rec->raw_len = at - *pos;
    *pos = at;
    return 0;
}

/* A record around data already at rec + REC_HEAD, in the clear */
static int plain_record(uint8_t *rec, int ct, uint16_t seq, int len)
{
    rec[0] = (uint8_t)(REC_LEN | REC_SEQ | ct);
    put16(rec + 1, seq);
    put16(rec + 3, (uint32_t)len);
    return REC_HEAD + len;
}

/* 10.2: an alert counts with our last record's checksum, or zeros */
static int alert_ours(const wtls_conn_t *conn, const uint8_t *alert, int len)
{
    static const uint8_t zeros[4];
    if (len != ALERT_LEN)
        return 0;
    return !memcmp(alert + 2, conn->tx_sum, 4) || !memcmp(alert + 2, zeros, 4);
}

/* An alert that ends the connection (critical or fatal)? */
static int alert_closes(const wtls_conn_t *conn, const uint8_t *alert, int len)
{
    return alert_ours(conn, alert, len) && alert[0] >= AL_CRITICAL;
}

/* ---- Certificates (WTLS: 10.5.2 Server Certificate) ---- */

typedef struct {
    const uint8_t *data;
    int            pos, end;
    int            bad;
} reader_t;

static int read_u8(reader_t *rd)
{
    if (rd->pos + 1 > rd->end)
    {
        rd->bad = 1;
        return 0;
    }
    return rd->data[rd->pos++];
}

static uint32_t read_u32(reader_t *rd)
{
    if (rd->pos + 4 > rd->end)
    {
        rd->bad = 1;
        return 0;
    }
    rd->pos += 4;
    return get32(rd->data + rd->pos - 4);
}

/* A vector<..2^16-1>: its data, *len its length */
static const uint8_t *read_vec16(reader_t *rd, uint16_t *len)
{
    *len = 0;
    if (rd->pos + 2 > rd->end || get16(rd->data + rd->pos) > rd->end - rd->pos - 2)
    {
        rd->bad = 1;
        return rd->data;
    }
    *len = get16(rd->data + rd->pos);
    rd->pos += 2 + *len;
    return rd->data + rd->pos - *len;
}

/* 10.5.1.2 an Identifier's length (0: its head is cut off) */
static int identifier_len(const uint8_t *id, int avail)
{
    if (avail < 1)
        return 0;
    if (id[0] == ID_NULL)
        return 1;
    if (id[0] == ID_KEY_HASH)
        return 1 + WTLS_SHA1_LEN;
    if (id[0] == ID_TEXT)
        return avail >= 4 ? 4 + id[3] : 0;
    return avail >= 2 ? 2 + id[1] : 0;     /* binary, x509_name */
}

/* An Identifier: where it starts, *len its length */
static const uint8_t *read_identifier(reader_t *rd, uint16_t *len)
{
    const uint8_t *id = rd->data + rd->pos;
    int need = identifier_len(id, rd->end - rd->pos);
    if (!need || need > rd->end - rd->pos)
    {
        rd->bad = 1;
        need = 0;
    }
    rd->pos += need;
    *len = (uint16_t)need;
    return id;
}

/* 10.5.2 a ParameterSpecifier, then an RSAPublicKey */
static void read_rsa_key(reader_t *rd, rsa_key_t *key)
{
    if (read_u8(rd) == PARAM_SET)
    {
        uint16_t skip;
        read_vec16(rd, &skip);
    }
    key->exponent = read_vec16(rd, &key->exponent_len);
    key->modulus = read_vec16(rd, &key->modulus_len);
}

/* buf[0..len) as a WTLSCertificate: the bytes it took, or -1 */
static int parse_cert(const uint8_t *buf, int len, cert_t *cert)
{
    reader_t rd = { buf, 0, len, 0 };
    int version = read_u8(&rd);
    int algorithm = read_u8(&rd);
    cert->issuer = read_identifier(&rd, &cert->issuer_len);
    cert->not_before = read_u32(&rd);
    cert->not_after = read_u32(&rd);
    cert->subject = read_identifier(&rd, &cert->subject_len);
    int key_type = read_u8(&rd);
    read_rsa_key(&rd, &cert->key);
    cert->tbs = buf;
    cert->tbs_len = (uint16_t)rd.pos;
    cert->signature = read_vec16(&rd, &cert->signature_len);
    if (rd.bad || version != 1 || algorithm != SIG_RSA_SHA || key_type != KEY_RSA)
        return -1;
    return rd.pos;
}

/* Field `index` of a text Identifier ("a; b; c", ";;" a literal ';')
 * into out (cut to cap): its length, or -1 when there is none */
static int id_field(const uint8_t *id, int index, char *out, int cap)
{
    if (id[0] != ID_TEXT)
        return -1;
    const uint8_t *name = id + 4;
    int len = id[3];
    int pos = 0;
    for (int field = 0; field < index; )
    {
        if (pos >= len)
            return -1;
        if (name[pos] == ';' && pos + 1 < len && name[pos + 1] == ';')
            pos++;
        else if (name[pos] == ';')
            field++;
        pos++;
    }
    while (pos < len && name[pos] == ' ')
        pos++;
    int count = 0, copied = 0;
    while (pos < len)
    {
        char ch = (char)name[pos++];
        if (ch == ';' && pos < len && name[pos] == ';')
            pos++;
        else if (ch == ';')
            break;
        if (copied < cap - 1)
            out[copied++] = ch;
        count++;
    }
    out[copied] = '\0';
    return count;
}

static int same_bytes(const uint8_t *one, int one_len, const uint8_t *two, int two_len)
{
    return one_len == two_len && !memcmp(one, two, (size_t)one_len);
}

static int cert_signed_by(const cert_t *cert, const rsa_key_t *key, uint32_t *limbs)
{
    uint8_t hash[WTLS_SHA1_LEN];
    if (cert->signature_len != key->modulus_len)
        return 0;
    wtls_sha1(cert->tbs, cert->tbs_len, hash);
    return wtls_rsa_verify(key->modulus, key->modulus_len, key->exponent, key->exponent_len,
                           cert->signature, hash, limbs);
}

/* Is cert the issuer's (its name, and its signature)? */
static int issued_by(const cert_t *cert, const cert_t *issuer, uint32_t *limbs)
{
    return same_bytes(cert->issuer, cert->issuer_len, issuer->subject, issuer->subject_len) &&
           cert_signed_by(cert, &issuer->key, limbs);
}

/* A CA: a self-signed root, or a "T=ca" field (WTLS-C-210) */
static int is_ca(const cert_t *cert, uint32_t *limbs)
{
    char field[8];
    for (int index = 4; ; index++)
    {
        int len = id_field(cert->subject, index, field, sizeof(field));
        if (len < 0)
            break;
        if (len == 4 && !strcmp(field, "T=ca"))
            return 1;
    }
    return issued_by(cert, cert, limbs);
}

/* Is cert one of the trusted CAs, or issued by one? */
static int anchored(const cert_t *cert, uint32_t *limbs)
{
    cert_t ca;
    for (int idx = 0; idx < trusted_count; idx++)
    {
        if (parse_cert(trusted_cas[idx].cert, trusted_cas[idx].len, &ca) < 0)
            continue;
        int same_name = same_bytes(cert->subject, cert->subject_len, ca.subject,
                                   ca.subject_len);
        int same_key = same_bytes(cert->key.modulus, cert->key.modulus_len, ca.key.modulus,
                                  ca.key.modulus_len);
        if ((same_name && same_key) || issued_by(cert, &ca, limbs))
            return 1;
    }
    return 0;
}

/* The chain the server sent, its own first: NULL when it is trusted,
 * else why not.  The commonname (the fourth field) is the gateway's
 * address. */
WAP_NOINLINE
static const char *verify_chain(const cert_t *chain, int count, uint32_t *limbs)
{
    const wap_net_t *net = wap_net();
    uint32_t now = net && net->unix_time ? net->unix_time() : 0;
    for (int idx = 0; idx < count; idx++)
    {
        const cert_t *cert = &chain[idx];
        if (now && (now < cert->not_before || now > cert->not_after))
            return "Certificate expired";
        if (idx > 0 && !is_ca(cert, limbs))
            return "Bad certificate chain";
        if (idx + 1 < count && !issued_by(cert, &chain[idx + 1], limbs))
            return "Bad certificate chain";
        if (idx + 1 == count && !anchored(cert, limbs))
            return "Unknown certificate";
    }
    char name[WAP_MAX_HOST];
    const char *host = wap_gateway_host();
    int host_len = (int)strlen(host);
    int len = id_field(chain[0].subject, 3, name, sizeof(name));
    if (len != host_len || !ascii_case_equal(name, host, host_len))
        return "Name mismatch";
    return NULL;
}

/* ---- The handshake (WTLS: 10.5 Handshake Protocol) ---- */

/* 10.2: tell the server why the handshake ends */
static void send_alert(int conn_id, handshake_t *hs, int desc)
{
    uint8_t *rec = hs->out;
    rec[REC_HEAD] = AL_FATAL;
    rec[REC_HEAD + 1] = (uint8_t)desc;
    memcpy(rec + REC_HEAD + 2, hs->rx_sum, 4);
    gateway_send(conn_id, rec, plain_record(rec, CT_ALERT, 0, ALERT_LEN));
}

/* A handshake message: its header in front of body_len bytes at msg + HS_HEAD, hashed */
static int put_message(handshake_t *hs, uint8_t *msg, int type, int body_len)
{
    msg[0] = (uint8_t)type;
    put16(msg + 1, (uint32_t)body_len);
    wtls_sha1_update(&hs->hash, msg, HS_HEAD + body_len);
    return HS_HEAD + body_len;
}

/* 10.5.9 Finished: PRF(master, label, SHA-1 of the handshake so far) */
WAP_NOINLINE
static void finished_data(const wtls_conn_t *conn, const handshake_t *hs, int server,
                          uint8_t *out)
{
    uint8_t seed[15 + WTLS_SHA1_LEN];
    wtls_sha1_t copy = hs->hash;
    int len = put_label(seed, server, " finished");
    wtls_sha1_final(&copy, seed + len);
    wtls_prf(conn->master, 20, seed, len + WTLS_SHA1_LEN, out, FINISHED_LEN);
}

/* 10.5.1.2 Client Hello: the record in hs->out; its length */
static int client_hello(const wtls_conn_t *conn, handshake_t *hs)
{
    static const uint8_t tail[] = {
        0, 6, KX_RSA, 0, ID_NULL, KX_RSA_ANON, 0, ID_NULL,        /* client_key_ids */
        0, 0,                                                       /* trusted_key_ids */
        12, BULK_RC5_CBC, MAC_SHA, BULK_RC5_CBC, MAC_SHA_80,        /* cipher_suites */
        BULK_RC5_CBC_64, MAC_SHA, BULK_RC5_CBC_64, MAC_SHA_80,
        BULK_RC5_CBC_56, MAC_SHA, BULK_RC5_CBC_56, MAC_SHA_80,
        1, 0,                                                       /* compression: null */
        SN_EXPLICIT, KEY_REFRESH,
    };
    uint8_t *msg = hs->out + REC_HEAD;
    uint8_t *body = msg + HS_HEAD;
    int len = 0;
    body[len++] = WTLS_VERSION;
    memcpy(body + len, conn->client_random, 16);
    len += 16;
    body[len++] = session.id_len;
    memcpy(body + len, session.id, session.id_len);
    len += session.id_len;
    memcpy(body + len, tail, sizeof(tail));
    len += (int)sizeof(tail);
    return plain_record(hs->out, CT_HS, 0, put_message(hs, msg, HS_CLIENT_HELLO, len));
}

/* 10.5.1.3 Server Hello: > 0, or -WAP_ERR_* */
static int server_hello(wtls_conn_t *conn, handshake_t *hs, const uint8_t *body, int len)
{
    if (len < 18 || body[0] < WTLS_VERSION)
        return -WAP_ERR_SECURITY;
    int sid_len = body[17];
    if (sid_len > SID_MAX || len < 18 + sid_len + 6)
        return -WAP_ERR_SECURITY;
    const uint8_t *rest = body + 18 + sid_len;
    memcpy(conn->server_random, body + 1, 16);
    memcpy(hs->sid, body + 18, (size_t)sid_len);
    hs->sid_len = (uint8_t)sid_len;
    conn->bulk = rest[1];
    conn->mac = rest[2];
    conn->key_refresh = rest[5];
    if (!bulk_key_len(rest[1]) || !mac_len(rest[2]) || rest[3] != 0 || rest[4] != SN_EXPLICIT)
        return -WAP_ERR_SECURITY;
    hs->hello_seen = 1;
    hs->resumed = session.id_len && same_bytes(hs->sid, sid_len, session.id, session.id_len);
    if (hs->resumed)
    {
        memcpy(conn->master, session.master, 20);
        return 1;
    }
    if (rest[0] == 1)
        hs->kx = KX_RSA;
    else if (rest[0] == 2)
        hs->kx = KX_RSA_ANON;
    else
        return -WAP_ERR_SECURITY;
    return 1;
}

/* 10.5.2 the server's Certificate: the chain, whether it is trusted */
static int server_certificates(handshake_t *hs, const uint8_t *body, int len)
{
    if (hs->kx != KX_RSA || len < 2 || get16(body) != len - 2)
        return -WAP_ERR_SECURITY;
    int count = 0;
    for (int pos = 2; pos < len; count++)
    {
        if (count == WTLS_MAX_CHAIN || body[pos] != CERT_WTLS)
            return -WAP_ERR_SECURITY;
        int used = parse_cert(body + pos + 1, len - pos - 1, &hs->chain[count]);
        if (used < 0)
            return -WAP_ERR_SECURITY;
        pos += 1 + used;
    }
    if (!count)
        return -WAP_ERR_SECURITY;
    hs->key = hs->chain[0].key;
    hs->has_key = 1;
    hs->why = verify_chain(hs->chain, count, hs->limbs);
    const uint8_t *subject = hs->chain[0].subject;
    if (id_field(subject, 1, hs->who, WHO_MAX) <= 0)
        id_field(subject, 0, hs->who, WHO_MAX);
    return 1;
}

/* Is the server's key one to use (its size)? */
static int key_usable(const handshake_t *hs)
{
    const uint8_t *mod = hs->key.modulus;
    int len = hs->key.modulus_len;
    while (len > 0 && !*mod)
    {
        mod++;
        len--;
    }
    int bits = 8 * len;
    if (len)
    {
        for (uint8_t top = mod[0]; !(top & 0x80); top = (uint8_t)(top << 1))
            bits--;
    }
    return hs->has_key && bits >= RSA_MIN_BITS && bits <= RSA_MAX_BITS;
}

/* One handshake message of the server's: > 0 go on, 0 the flight is
 * whole (Server Hello Done), or -WAP_ERR_* */
static int server_message(wtls_conn_t *conn, handshake_t *hs, int type, const uint8_t *body,
                          int len)
{
    if (type != HS_SERVER_HELLO && !hs->hello_seen)
        return -WAP_ERR_SECURITY;
    switch (type)
    {
    case HS_SERVER_HELLO:
        return server_hello(conn, hs, body, len);
    case HS_CERTIFICATE:
        return server_certificates(hs, body, len);
    case HS_SERVER_KEYX:
    {
        /* 10.5.3 RSA_anon: a ParameterSpecifier, the RSAPublicKey */
        reader_t rd = { body, 0, len, 0 };
        read_rsa_key(&rd, &hs->key);
        if (hs->kx != KX_RSA_ANON || rd.bad)
            return -WAP_ERR_SECURITY;
        hs->has_key = 1;
        hs->why = "Server not verified";
        return 1;
    }
    case HS_CERT_REQUEST:
        hs->cert_request = 1;
        return 1;
    case HS_SERVER_DONE:
        return key_usable(hs) ? 0 : -WAP_ERR_SECURITY;
    case HS_HELLO_REQUEST:
        return 1;
    default:
        return -WAP_ERR_SECURITY;
    }
}

/* A handshake record in the clear: its messages, hashed */
WAP_NOINLINE
static int server_messages(wtls_conn_t *conn, handshake_t *hs, const uint8_t *data, int len)
{
    int status = 1;
    for (int pos = 0; pos + HS_HEAD <= len && status > 0; )
    {
        int body_len = get16(data + pos + 1);
        if (pos + HS_HEAD + body_len > len)
            return -WAP_ERR_SECURITY;
        wtls_sha1_update(&hs->hash, data + pos, HS_HEAD + body_len);
        status = server_message(conn, hs, data[pos], data + pos + HS_HEAD, body_len);
        pos += HS_HEAD + body_len;
    }
    return status;
}

/* The server's Finished (sealed): 0 it is right, > 0 not this */
static int server_finished(wtls_conn_t *conn, handshake_t *hs, const record_t *rec)
{
    uint8_t want[FINISHED_LEN];
    int len = rec_open(conn, rec->type, rec->seq, rec->data, rec->len);
    if (len != HS_HEAD + FINISHED_LEN || rec->data[0] != HS_FINISHED)
        return 1;
    finished_data(conn, hs, 1, want);
    if (memcmp(rec->data + HS_HEAD, want, FINISHED_LEN))
        return 1;
    rec_accept(conn, rec->seq);
    if (hs->resumed)
    {
        /* 10.5.1: ours goes with the first data, until the server answers */
        wtls_sha1_update(&hs->hash, rec->data, len);
        finished_data(conn, hs, 0, conn->fin);
        conn->fin_pending = 1;
        conn->wseq = 1;
    }
    return 0;
}

/* The server's datagram answering our flight: 0 the handshake may go
 * on, > 0 it is not the answer, -WAP_ERR_* */
static int read_answer(wtls_conn_t *conn, handshake_t *hs, int len)
{
    if (hs->phase == 1)
    {
        /* the hash again: the ClientHello, then this flight */
        wtls_sha1_init(&hs->hash);
        wtls_sha1_update(&hs->hash, hs->out + REC_HEAD, hs->hello_len - REC_HEAD);
        hs->hello_seen = 0;
        hs->has_key = 0;
        hs->cert_request = 0;
        hs->why = NULL;
    }
    record_t rec;
    int pos = 0;
    while (next_record(hs->in, len, &pos, &rec) == 0)
    {
        int ct = rec.type & 0x0F;
        int status = 1;
        rec_sum(hs->rx_sum, rec.raw, rec.raw_len);
        if (ct == CT_ALERT && !(rec.type & REC_CIPHER))
        {
            if (alert_closes(conn, rec.data, rec.len))
                return -WAP_ERR_SECURITY;
        }
        else if (ct == CT_HS && (rec.type & REC_CIPHER))
        {
            if (hs->phase == 2 || hs->resumed)
                status = server_finished(conn, hs, &rec);
        }
        else if (ct == CT_HS && hs->phase == 1)
        {
            status = server_messages(conn, hs, rec.data, rec.len);
        }
        if (status <= 0)
            return status;
    }
    return 1;
}

/* 10.4 Handshake Reliability over Datagrams: our flight hs->out[0..len)
 * again on each timeout, until the server answers it: 0, or -WAP_ERR_* */
static int run_flight(int conn_id, handshake_t *hs, int len)
{
    wtls_conn_t *conn = &conns[conn_id];
    uint32_t deadline = wap_millis() + WAP_TOTAL_TIMEOUT_MS;
    for (int attempt = 0; attempt < WAP_MAX_RETRIES; attempt++)
    {
        if (gateway_send(conn_id, hs->out, len) < 0)
            return -WAP_ERR_CONNECT;
        for (;;)
        {
            if (wap_loading_cancelled())
                return -WAP_ERR_CANCELLED;
            int32_t left = (int32_t)(deadline - wap_millis());
            if (left <= 0)
                return -WAP_ERR_TIMEOUT;
            int wait = left < WAP_RECV_TIMEOUT_MS ? (int)left : WAP_RECV_TIMEOUT_MS;
            int got = gateway_recv(hs->in, hs->in_cap, wait);
            if (got < 0)
                return -WAP_ERR_CONNECT;
            if (got == 0)
                break;                  /* again */
            int status = read_answer(conn, hs, got);
            if (status <= 0)
                return status;
        }
    }
    return -WAP_ERR_TIMEOUT;
}

/* 10.5.7.1 the master secret, from the pre-master secret (the secret,
 * the server's RSAPublicKey).  That is longer than an HMAC block, so
 * the PRF's key is its hash (RFC 2104: 2), made in place */
WAP_NOINLINE
static void master_secret(wtls_conn_t *conn, const handshake_t *hs, const uint8_t *secret)
{
    uint8_t key[WTLS_SHA1_LEN];
    uint8_t seed[13 + 32];
    wtls_sha1_t ctx;
    const uint8_t *public_key = hs->key.exponent - 2;
    int key_len = (int)(hs->key.modulus + hs->key.modulus_len - public_key);
    wtls_sha1_init(&ctx);
    wtls_sha1_update(&ctx, secret, SECRET_LEN);
    wtls_sha1_update(&ctx, public_key, key_len);
    wtls_sha1_final(&ctx, key);
    memcpy(seed, "master secret", 13);
    put_randoms(seed + 13, conn, 0);
    wtls_prf(key, WTLS_SHA1_LEN, seed, sizeof(seed), conn->master, 20);
}

/* Our flight of a full handshake in hs->out: [Certificate]
 * ClientKeyExchange ChangeCipherSpec Finished.  Its length, or -1 */
WAP_NOINLINE
static int key_exchange_flight(wtls_conn_t *conn, handshake_t *hs)
{
    const wap_net_t *net = wap_net();
    uint8_t *out = hs->out;
    int pos = 0;
    uint16_t seq = 1;
    if (hs->cert_request)
    {
        /* 10.5.6: no certificate of ours, an empty list */
        uint8_t *msg = out + REC_HEAD;
        put16(msg + HS_HEAD, 0);
        pos += plain_record(out, CT_HS, seq++, put_message(hs, msg, HS_CERTIFICATE, 2));
    }
    uint8_t secret[SECRET_LEN];
    if (net->rand_bytes(secret, SECRET_LEN))
        return -1;
    secret[0] = WTLS_VERSION;
    uint8_t *msg = out + pos + REC_HEAD;
    int enc_len = wtls_rsa_encrypt(hs->key.modulus, hs->key.modulus_len, hs->key.exponent,
                                   hs->key.exponent_len, secret, SECRET_LEN,
                                   msg + HS_HEAD + 2, net->rand_bytes, hs->limbs);
    if (enc_len < 0)
        return -1;
    put16(msg + HS_HEAD, (uint32_t)enc_len);
    pos += plain_record(out + pos, CT_HS, seq++, put_message(hs, msg, HS_CLIENT_KEYX, enc_len + 2));
    master_secret(conn, hs, secret);
    out[pos + REC_HEAD] = 1;
    pos += plain_record(out + pos, CT_CCS, seq, 1);
    msg = out + pos + REC_HEAD;
    finished_data(conn, hs, 0, msg + HS_HEAD);
    put_message(hs, msg, HS_FINISHED, FINISHED_LEN);
    int fin_len = rec_seal(conn, out + pos, CT_HS, 0, HS_HEAD + FINISHED_LEN);
    rec_sum(conn->tx_sum, out + pos, fin_len);
    conn->wseq = 1;
    return pos + fin_len;
}

/* The rest of a full handshake: the user's word on a server not
 * trusted, our flight, the server's Finished; the session kept */
static int finish_full(int conn_id, handshake_t *hs)
{
    wtls_conn_t *conn = &conns[conn_id];
    const char *who = hs->kx == KX_RSA ? hs->who : NULL;
    if (hs->why && !wap_cert_confirm(hs->why, who, hs->message, MESSAGE_MAX))
    {
        send_alert(conn_id, hs, AD_USER_CANCELED);
        return -WAP_ERR_CANCELLED;
    }
    int len = key_exchange_flight(conn, hs);
    if (len < 0)
        return -WAP_ERR_SECURITY;
    hs->phase = 2;
    int status = run_flight(conn_id, hs, len);
    if (status == 0 && hs->sid_len)
    {
        memcpy(session.id, hs->sid, hs->sid_len);
        session.id_len = hs->sid_len;
        memcpy(session.master, conn->master, 20);
    }
    return status;
}

int wtls_open(int conn_id, uint8_t *work, int cap)
{
    wtls_conn_t *conn = &conns[conn_id];
    const wap_net_t *net = wap_net();
    if (conn->open)
        return 0;
    uintptr_t at = ((uintptr_t)(work + cap) - sizeof(handshake_t)) & ~(uintptr_t)7;
    handshake_t *hs = (handshake_t *)at;
    if (!net || !net->rand_bytes || (uint8_t *)hs < work + WTLS_OUT_MAX + 1024)
        return -WAP_ERR_SECURITY;
    memset(conn, 0, sizeof(*conn));
    memset(hs, 0, sizeof(*hs));
    hs->in = work;
    hs->out = (uint8_t *)hs - WTLS_OUT_MAX;
    hs->in_cap = (int)(hs->out - work);
    hs->phase = 1;
    /* 10.5.1.2 Random: the time, then random bytes */
    if (net->rand_bytes(conn->client_random, 16))
        return -WAP_ERR_SECURITY;
    if (net->unix_time)
    {
        uint32_t now = net->unix_time();
        put16(conn->client_random, now >> 16);
        put16(conn->client_random + 2, now);
    }
    hs->hello_len = client_hello(conn, hs);
    rec_sum(conn->tx_sum, hs->out, hs->hello_len);
    int status = run_flight(conn_id, hs, hs->hello_len);
    if (status == -WAP_ERR_SECURITY && hs->hello_seen)
        send_alert(conn_id, hs, AD_HANDSHAKE_FAILURE);
    if (status == 0 && !hs->resumed)
        status = finish_full(conn_id, hs);
    if (status)
    {
        memset(conn, 0, sizeof(*conn));
        return status;
    }
    conn->open = 1;
    return 0;
}

int wtls_is_open(int conn_id)
{
    return conns[conn_id].open;
}

void wtls_reset(void)
{
    memset(conns, 0, sizeof(conns));
    memset(&session, 0, sizeof(session));
}

/* ---- Application data (WTLS: 9 Record Protocol) ---- */

int wtls_send(int conn_id, const uint8_t *data, int len, uint8_t *out, int cap)
{
    wtls_conn_t *conn = &conns[conn_id];
    int pos = 0;
    if (!conn->open)
        return -1;
    if (conn->wseq == 0xFFFF)
    {
        conn->open = 0;                 /* 9.2.3.1: the numbers ran out */
        return -1;
    }
    int need = len + WTLS_RECORD_OVERHEAD;
    if (conn->fin_pending)
        need = len + WTLS_SEND_OVERHEAD;
    if (need > cap)
        return -1;
    if (conn->fin_pending)
    {
        out[REC_HEAD] = 1;
        pos = plain_record(out, CT_CCS, 1, 1);
        uint8_t *msg = out + pos + REC_HEAD;
        msg[0] = HS_FINISHED;
        put16(msg + 1, FINISHED_LEN);
        memcpy(msg + HS_HEAD, conn->fin, FINISHED_LEN);
        pos += rec_seal(conn, out + pos, CT_HS, 0, HS_HEAD + FINISHED_LEN);
    }
    memmove(out + pos + REC_HEAD, data, (size_t)len);
    int rec_len = rec_seal(conn, out + pos, CT_APP, conn->wseq++, len);
    rec_sum(conn->tx_sum, out + pos, rec_len);
    return gateway_send(conn_id, out, pos + rec_len) < 0 ? -1 : len;
}

/* A datagram on an open connection: its first application data moved
 * to buf (its length), 0 none, -1 an alert closed the connection */
static int read_datagram(wtls_conn_t *conn, uint8_t *buf, int len)
{
    record_t rec;
    int pos = 0;
    while (next_record(buf, len, &pos, &rec) == 0)
    {
        int ct = rec.type & 0x0F;
        int data_len = rec.len;
        if (rec.type & REC_CIPHER)
        {
            if (rec_seen(conn, rec.seq))
                continue;
            data_len = rec_open(conn, rec.type, rec.seq, rec.data, rec.len);
            if (data_len < 0)
                continue;
            rec_accept(conn, rec.seq);
            conn->fin_pending = 0;      /* the server has our Finished */
        }
        else if (ct != CT_ALERT)
        {
            continue;
        }
        if (ct == CT_ALERT && alert_closes(conn, rec.data, data_len))
        {
            conn->open = 0;
            return -1;
        }
        if (ct == CT_APP && data_len > 0)
        {
            memmove(buf, rec.data, (size_t)data_len);
            return data_len;
        }
    }
    return 0;
}

int wtls_recv(int conn_id, uint8_t *buf, int max, int timeout_ms)
{
    wtls_conn_t *conn = &conns[conn_id];
    uint32_t deadline = wap_millis() + (uint32_t)timeout_ms;
    while (conn->open)
    {
        int32_t left = (int32_t)(deadline - wap_millis());
        if (left <= 0)
            return 0;
        int got = gateway_recv(buf, max, (int)left);
        if (got <= 0)
            return got;
        int status = read_datagram(conn, buf, got);
        if (status)
            return status;
    }
    return -1;
}

#endif /* FEATURE_WTLS */
