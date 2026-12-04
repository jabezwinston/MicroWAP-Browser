/*
 * MicroWAP Browser — the PC network adapter (net_posix.h)
 *
 * BSD sockets (Winsock on Windows) behind a wap_net_t; the simulator
 * registers it with wap_set_net() at start-up.  Built with NET_POSIX_TLS
 * (the Makefile sets it with the mbedTLS it builds), tls_connect gives
 * https:// over mbedTLS, the same library on Linux and Windows.
 */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#endif
#include "wap_config.h"

#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
#include <wincrypt.h>
#else
#include <sys/random.h>
#endif
#ifdef __APPLE__
#include <Security/Security.h>
#endif
#include "sim_socket.h"

#if NET_POSIX_TLS
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>
#endif

#include "net_posix.h"

static int (*g_idle)(void);

void net_posix_set_idle(int (*idle)(void))
{
    g_idle = idle;
}

/* Wait up to timeout_ms for `s` to become readable: 1 readable, 0 timed
 * out, -1 error.  With an idle hook the wait runs in short slices with
 * the hook between them; a nonzero return from it ends the wait. */
#define IDLE_SLICE_MS 20
static int wait_readable(int sock, int timeout_ms)
{
    uint32_t start = wap_millis();

    for (;;)
    {
        int left = timeout_ms - (int)(wap_millis() - start);
        int slice;
        int ready;

        if (left < 0)
            left = 0;
        slice = left;
        if (g_idle && left > IDLE_SLICE_MS)
            slice = IDLE_SLICE_MS;
        ready = sim_socket_wait(sock, slice);
        if (ready != 0)
            return ready;
        if (slice >= left)
            return 0;
        if (g_idle && g_idle())
            return 0;
    }
}

static int posix_resolve(const char *host, uint16_t port, int sock_type,
                         struct sockaddr_in *out)
{
    struct addrinfo hints, *res;
    char port_str[8];

    if (sim_socket_startup() != 0)
        return -1;
    snprintf(port_str, sizeof(port_str), "%u", (unsigned)port);
    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_INET;
    hints.ai_socktype = sock_type;
    if (getaddrinfo(host, port_str, &hints, &res) != 0 || !res)
        return -1;
    memcpy(out, res->ai_addr, sizeof(*out));
    freeaddrinfo(res);
    return 0;
}

static wap_socket_t posix_udp_open(uint16_t local_port)
{
    struct sockaddr_in local;
    int sock;

    if (sim_socket_startup() != 0)
        return -1;
    sock = (int)socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0)
        return -1;
    memset(&local, 0, sizeof(local));
    local.sin_family      = AF_INET;
    local.sin_addr.s_addr = INADDR_ANY;
    local.sin_port        = htons(local_port);
    if (bind(sock, (struct sockaddr *)&local, sizeof(local)) < 0)
    {
        sim_socket_close(sock);
        return -1;
    }
    return sock;
}

static int posix_udp_send(wap_socket_t sock,
                          const char *host, uint16_t port,
                          const uint8_t *buf, int len)
{
    struct sockaddr_in dst;
    int sent;

    if (posix_resolve(host, port, SOCK_DGRAM, &dst) != 0)
        return -1;
    sent = (int)sendto(sock, (const char *)buf, len, 0,
                       (struct sockaddr *)&dst, sizeof(dst));
    if (sent < 0)
        return -1;
    return sent;
}

static int posix_udp_recv(wap_socket_t sock, uint8_t *buf, int max_len,
                          int timeout_ms)
{
    int ready = wait_readable(sock, timeout_ms);
    int got;

    if (ready <= 0)
        return ready;
    got = (int)recvfrom(sock, (char *)buf, max_len, 0, NULL, NULL);
    if (got < 0)
        return -1;
    return got;
}

static void posix_udp_close(wap_socket_t sock)
{
    if (sock >= 0)
        sim_socket_close(sock);
}

/* Send and receive time out after timeout_ms */
static void set_timeouts(int sock, int timeout_ms)
{
#ifdef _WIN32
    DWORD wait = (DWORD)timeout_ms;

    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&wait, sizeof(wait));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (const char *)&wait, sizeof(wait));
#else
    struct timeval wait;

    wait.tv_sec  = timeout_ms / 1000;
    wait.tv_usec = (timeout_ms % 1000) * 1000;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof(wait));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof(wait));
#endif
}

static wap_socket_t posix_tcp_connect(const char *host, uint16_t port,
                                      int timeout_ms)
{
    struct sockaddr_in dst;
    int sock;

    if (posix_resolve(host, port, SOCK_STREAM, &dst) != 0)
        return -1;
    sock = (int)socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0)
        return -1;
    set_timeouts(sock, timeout_ms);
    if (connect(sock, (struct sockaddr *)&dst, sizeof(dst)) < 0)
    {
        sim_socket_close(sock);
        return -1;
    }
    return sock;
}

/* The system's CSPRNG: 0, -1 */
static int system_random(uint8_t *buf, size_t len)
{
#ifdef _WIN32
    static HCRYPTPROV provider;

    if (!provider &&
        !CryptAcquireContextA(&provider, NULL, NULL, PROV_RSA_FULL,
                              CRYPT_VERIFYCONTEXT | CRYPT_SILENT))
        return -1;
    if (!CryptGenRandom(provider, (DWORD)len, buf))
        return -1;
    return 0;
#elif defined(__APPLE__)
    /* getentropy: at most 256 bytes a call */
    while (len > 0)
    {
        size_t part = len < 256 ? len : 256;
        if (getentropy(buf, part) != 0)
            return -1;
        buf += part;
        len -= part;
    }
    return 0;
#else
    while (len > 0)
    {
        ssize_t got = getrandom(buf, len, 0);
        if (got <= 0)
            return -1;
        buf += got;
        len -= (size_t)got;
    }
    return 0;
#endif
}

#if NET_POSIX_TLS
/* ================================================================
 *  TLS (mbedTLS): one connection at a time, like the TCP one.  Its
 *  handle is its socket, so tcp_send / tcp_recv / tcp_close find it.
 * ================================================================ */
static char                     tls_ca[512];    /* PEM file of trusted CAs, "" = system */
static int                      tls_ca_loaded;
static int                      tls_inited;
static mbedtls_entropy_context  tls_entropy;
static mbedtls_ctr_drbg_context tls_drbg;
static mbedtls_x509_crt         tls_cas;
static mbedtls_ssl_config       tls_conf;
static mbedtls_ssl_context      tls_ssl;
static int                      tls_fd = -1;

/* The library's entropy (built with MBEDTLS_ENTROPY_HARDWARE_ALT and
 * no platform entropy: CryptGenRandom on XP, which has no BCrypt) */
int mbedtls_hardware_poll(void *data, unsigned char *output, size_t len, size_t *olen)
{
    (void)data;
    if (system_random(output, len) != 0)
    {
        *olen = 0;
        return -1;
    }
    *olen = len;
    return 0;
}

/* Built with MBEDTLS_PLATFORM_GMTIME_R_ALT: XP's C library has no
 * gmtime_s, which mbedTLS would use there */
struct tm *mbedtls_platform_gmtime_r(const mbedtls_time_t *tt, struct tm *tm_buf)
{
    time_t when = (time_t)*tt;
    struct tm *utc = gmtime(&when);

    if (!utc)
        return NULL;
    *tm_buf = *utc;
    return tm_buf;
}

void net_posix_set_tls_ca(const char *pem_path)
{
    snprintf(tls_ca, sizeof(tls_ca), "%s", pem_path ? pem_path : "");
    tls_ca_loaded = 0;                      /* reloaded on the next use */
}

/* A file's bytes and a NUL (the PEM parser wants one), or NULL */
static unsigned char *read_file(const char *path, size_t *len)
{
    FILE *file = fopen(path, "rb");
    unsigned char *data;
    long size;

    if (!file)
        return NULL;
    if (fseek(file, 0, SEEK_END) != 0 || (size = ftell(file)) < 0 ||
        fseek(file, 0, SEEK_SET) != 0)
    {
        fclose(file);
        return NULL;
    }
    data = malloc((size_t)size + 1);
    if (data && fread(data, 1, (size_t)size, file) != (size_t)size)
    {
        free(data);
        data = NULL;
    }
    fclose(file);
    if (!data)
        return NULL;
    data[size] = 0;
    *len = (size_t)size + 1;
    return data;
}

/* The CAs in a PEM file: how many were read */
static int load_pem(const char *path)
{
    size_t len = 0;
    unsigned char *data = read_file(path, &len);
    int before = 0;
    int after = 0;

    if (!data)
        return 0;
    for (const mbedtls_x509_crt *crt = &tls_cas; crt && crt->raw.len; crt = crt->next)
        before++;
    mbedtls_x509_crt_parse(&tls_cas, data, len);    /* > 0: some skipped */
    free(data);
    for (const mbedtls_x509_crt *crt = &tls_cas; crt && crt->raw.len; crt = crt->next)
        after++;
    return after - before;
}

/* The system's trusted CAs: Windows' root store, the Mac's anchor
 * certificates, else the distribution's bundle */
static int load_system_cas(void)
{
#ifdef _WIN32
    HCERTSTORE store = CertOpenSystemStoreA(0, "ROOT");
    PCCERT_CONTEXT cert = NULL;
    int count = 0;

    if (!store)
        return 0;
    while ((cert = CertEnumCertificatesInStore(store, cert)) != NULL)
    {
        if (mbedtls_x509_crt_parse_der(&tls_cas, cert->pbCertEncoded,
                                       cert->cbCertEncoded) == 0)
            count++;
    }
    CertCloseStore(store, 0);
    return count;
#elif defined(__APPLE__)
    CFArrayRef anchors = NULL;
    int count = 0;

    if (SecTrustCopyAnchorCertificates(&anchors) != errSecSuccess || !anchors)
        return load_pem("/etc/ssl/cert.pem");
    for (CFIndex idx = 0; idx < CFArrayGetCount(anchors); idx++)
    {
        SecCertificateRef cert = (SecCertificateRef)CFArrayGetValueAtIndex(anchors, idx);
        CFDataRef der = SecCertificateCopyData(cert);
        if (!der)
            continue;
        if (mbedtls_x509_crt_parse_der(&tls_cas, CFDataGetBytePtr(der),
                                       (size_t)CFDataGetLength(der)) == 0)
            count++;
        CFRelease(der);
    }
    CFRelease(anchors);
    if (count == 0)
        count = load_pem("/etc/ssl/cert.pem");
    return count;
#else
    static const char *const bundles[] = {
        "/etc/ssl/certs/ca-certificates.crt",               /* Debian, Ubuntu, Arch */
        "/etc/pki/tls/certs/ca-bundle.crt",                 /* Fedora, RHEL */
        "/etc/ssl/ca-bundle.pem",                           /* openSUSE */
        "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",
        "/etc/ssl/cert.pem",                                /* Alpine */
        NULL
    };
    for (int idx = 0; bundles[idx]; idx++)
    {
        int count = load_pem(bundles[idx]);
        if (count > 0)
            return count;
    }
    return 0;
#endif
}

static void load_cas(void)
{
    int count;

    mbedtls_x509_crt_free(&tls_cas);
    mbedtls_x509_crt_init(&tls_cas);
    if (tls_ca[0])
        count = load_pem(tls_ca);
    else
        count = load_system_cas();
    if (count == 0)
        fprintf(stderr, "net_posix: can't load CAs from %s\n",
                tls_ca[0] ? tls_ca : "the system store");
    mbedtls_ssl_conf_ca_chain(&tls_conf, &tls_cas, NULL);
    tls_ca_loaded = 1;
}

/* The library, the random generator and the client settings, once */
static int tls_setup(void)
{
    static const unsigned char personal[] = "microwap-sim";

    if (!tls_inited)
    {
        int tls13 = psa_crypto_init() == PSA_SUCCESS;
        mbedtls_entropy_init(&tls_entropy);
        mbedtls_ctr_drbg_init(&tls_drbg);
        mbedtls_x509_crt_init(&tls_cas);
        mbedtls_ssl_config_init(&tls_conf);
        if (mbedtls_ctr_drbg_seed(&tls_drbg, mbedtls_entropy_func, &tls_entropy,
                                  personal, sizeof(personal) - 1) != 0 ||
            mbedtls_ssl_config_defaults(&tls_conf, MBEDTLS_SSL_IS_CLIENT,
                                        MBEDTLS_SSL_TRANSPORT_STREAM,
                                        MBEDTLS_SSL_PRESET_DEFAULT) != 0)
        {
            fprintf(stderr, "net_posix: TLS set-up failed\n");
            return -1;
        }
        mbedtls_ssl_conf_rng(&tls_conf, mbedtls_ctr_drbg_random, &tls_drbg);
        /* The chain is judged after the handshake, so a failure can say
         * why (net/net.h) */
        mbedtls_ssl_conf_authmode(&tls_conf, MBEDTLS_SSL_VERIFY_OPTIONAL);
        mbedtls_ssl_conf_min_tls_version(&tls_conf, MBEDTLS_SSL_VERSION_TLS1_2);
        if (!tls13)
            mbedtls_ssl_conf_max_tls_version(&tls_conf, MBEDTLS_SSL_VERSION_TLS1_2);
        tls_inited = 1;
    }
    if (!tls_ca_loaded)
        load_cas();
    return 0;
}

static int bio_send(void *ctx, const unsigned char *buf, size_t len)
{
    int sock = *(int *)ctx;
    int sent = (int)send(sock, (const char *)buf, (int)len, 0);

    if (sent < 0)
        return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
    return sent;
}

/* The socket's own timeout bounds a read (a stall is an error) */
static int bio_recv(void *ctx, unsigned char *buf, size_t len)
{
    int sock = *(int *)ctx;
    int got = (int)recv(sock, (char *)buf, (int)len, 0);

    if (got < 0)
        return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
    return got;                             /* 0: the peer closed */
}

static void tls_drop(void)
{
    mbedtls_ssl_free(&tls_ssl);
    tls_fd = -1;
}

/* Why a chain was not trusted (WAP_TLS_*) */
static int verify_error(uint32_t flags)
{
    uint32_t dates = MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE;

    if (flags & ~(dates | MBEDTLS_X509_BADCERT_CN_MISMATCH))
        return WAP_TLS_UNTRUSTED;
    if (flags & dates)
        return WAP_TLS_EXPIRED;
    return WAP_TLS_NAME_MISMATCH;
}

/* The handshake runs on the blocking socket (its SO_RCVTIMEO /
 * SO_SNDTIMEO bound it).  With verify, the chain and the name are
 * checked afterwards so a failure can say why (net/net.h). */
static wap_socket_t posix_tls_connect(const char *host, uint16_t port,
                                      int timeout_ms, int verify)
{
    int sock;
    int ret;

    if (tls_setup() != 0 || tls_fd >= 0)
        return -1;
    sock = posix_tcp_connect(host, port, timeout_ms);
    if (sock < 0)
        return -1;
    tls_fd = sock;
    mbedtls_ssl_init(&tls_ssl);
    if (mbedtls_ssl_setup(&tls_ssl, &tls_conf) != 0 ||
        mbedtls_ssl_set_hostname(&tls_ssl, host) != 0)  /* SNI, the name checked */
    {
        tls_drop();
        sim_socket_close(sock);
        return -1;
    }
    mbedtls_ssl_set_bio(&tls_ssl, &tls_fd, bio_send, bio_recv, NULL);

    do
        ret = mbedtls_ssl_handshake(&tls_ssl);
    while (ret == MBEDTLS_ERR_SSL_WANT_READ || ret == MBEDTLS_ERR_SSL_WANT_WRITE);
    if (ret != 0)
    {
        fprintf(stderr, "net_posix: TLS handshake with %s:%u failed (-0x%04x)\n",
                host, (unsigned)port, (unsigned)-ret);
        tls_drop();
        sim_socket_close(sock);
        return -1;
    }
    if (verify)
    {
        uint32_t flags = mbedtls_ssl_get_verify_result(&tls_ssl);
        if (flags)
        {
            char why[256];
            mbedtls_x509_crt_verify_info(why, sizeof(why), "", flags);
            fprintf(stderr, "net_posix: %s: %s", host, why);
            mbedtls_ssl_close_notify(&tls_ssl);
            tls_drop();
            sim_socket_close(sock);
            return verify_error(flags);
        }
    }
    return sock;
}

/* Like tcp_recv: > 0 bytes, 0 at EOF or the timeout, -1 on error */
static int tls_recv(uint8_t *buf, int max_len, int timeout_ms)
{
    uint32_t start = wap_millis();

    for (;;)
    {
        int got;

        if (!mbedtls_ssl_check_pending(&tls_ssl))
        {
            int left = timeout_ms - (int)(wap_millis() - start);
            int ready = wait_readable(tls_fd, left > 0 ? left : 0);
            if (ready <= 0)
                return ready;
        }
        got = mbedtls_ssl_read(&tls_ssl, buf, (size_t)max_len);
        if (got > 0)
            return got;
        switch (got)
        {
        case MBEDTLS_ERR_SSL_WANT_READ:             /* a partial record */
        case MBEDTLS_ERR_SSL_WANT_WRITE:
#ifdef MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET
        case MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET:   /* TLS 1.3 */
#endif
            if ((int)(wap_millis() - start) >= timeout_ms)
                return 0;
            continue;
        case 0:                                     /* the peer closed */
        case MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY:
        case MBEDTLS_ERR_SSL_CONN_EOF:
        case MBEDTLS_ERR_SSL_INTERNAL_ERROR:        /* closed without close_notify */
            return 0;
        default:
            return -1;
        }
    }
}
#else
void net_posix_set_tls_ca(const char *pem_path)
{
    (void)pem_path;
}
#endif /* NET_POSIX_TLS */

static int posix_tcp_send(wap_socket_t sock, const uint8_t *buf, int len)
{
    int sent;

#if NET_POSIX_TLS
    if (tls_fd >= 0 && sock == tls_fd)
    {
        int done = 0;
        while (done < len)
        {
            int wrote = mbedtls_ssl_write(&tls_ssl, buf + done, (size_t)(len - done));
            if (wrote == MBEDTLS_ERR_SSL_WANT_WRITE || wrote == MBEDTLS_ERR_SSL_WANT_READ)
                continue;
            if (wrote <= 0)
                return -1;
            done += wrote;
        }
        return done;
    }
#endif
    sent = (int)send(sock, (const char *)buf, len, 0);
    if (sent < 0)
        return -1;
    return sent;
}

static int posix_tcp_recv(wap_socket_t sock, uint8_t *buf, int max_len,
                          int timeout_ms)
{
    int ready;
    int got;

#if NET_POSIX_TLS
    if (tls_fd >= 0 && sock == tls_fd)
        return tls_recv(buf, max_len, timeout_ms);
#endif
    ready = wait_readable(sock, timeout_ms);
    if (ready <= 0)
        return ready;
    got = (int)recv(sock, (char *)buf, max_len, 0);
    if (got < 0)
        return -1;
    return got;   /* 0 = peer closed */
}

static void posix_tcp_close(wap_socket_t sock)
{
#if NET_POSIX_TLS
    if (tls_fd >= 0 && sock == tls_fd)
    {
        mbedtls_ssl_close_notify(&tls_ssl); /* our close_notify; no wait */
        tls_drop();
    }
#endif
    if (sock >= 0)
        sim_socket_close(sock);
}

static int posix_rand_bytes(uint8_t *buf, int len)
{
    return system_random(buf, (size_t)len);
}

static uint32_t posix_unix_time(void)
{
    return (uint32_t)time(NULL);
}

const wap_net_t posix_net = {
    .udp_open    = posix_udp_open,
    .udp_send    = posix_udp_send,
    .udp_recv    = posix_udp_recv,
    .udp_close   = posix_udp_close,
    .tcp_connect = posix_tcp_connect,
    .tcp_send    = posix_tcp_send,
    .tcp_recv    = posix_tcp_recv,
    .tcp_close   = posix_tcp_close,
    .rand_bytes  = posix_rand_bytes,
    .unix_time   = posix_unix_time,
#if NET_POSIX_TLS
    .tls_connect = posix_tls_connect,
#endif
};
