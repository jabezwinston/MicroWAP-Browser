# MicroWAP Browser: secure connections

## WTLS

WTLS (WAP-261-WTLS-20010406-a) secures the link to the WAP gateway on its
secure ports, 9202 (connectionless) and 9203 (sessions).  `https://` URLs
always go over it; the gateway menu's **Security** switch
(`wap_set_gateway_secure()`) sends every gateway fetch over it.  A secure
fetch is never retried in the clear.

- Offered: RSA and RSA_anon key exchange (server keys of 1024-2048 bits),
  RC5_CBC / RC5_CBC_64 / RC5_CBC_56 with SHA_80 or SHA MACs, explicit
  sequence numbers, key refresh, the abbreviated handshake (the second
  port resumes the first one's session).  The 40-bit RC5_CBC_40 and NULL
  encryption are not offered.
- Certificates: WTLS server certificates, chains up to 3, `T=ca` on
  intermediate CAs, the validity period when the host has a clock, the
  commonname against the gateway's address.  Trusted CAs come from the
  host: `wap_set_wtls_cas()` (WTLSCertificates).  A server that can't be verified (unknown CA, wrong
  name, expired, RSA_anon) is shown to the user, who may accept it for
  the session.  The question is a dialog, so it needs the host's
  await-key function (`MicroWAP` answers it through `cfg.poll`);
  without one the answer is no.  `MicroWAP` takes the CAs and the
  switch's start-up state in `cfg.wtls_cas` / `wtls_ca_count` /
  `gateway_secure`.
- The host gives `wap_net_t` a `rand_bytes` source (WTLS refuses to start
  without one) and optionally `unix_time`.
- Over WTLS a page has a padlock at the end of the title bar.

The spec and Kannel (the one open WTLS gateway) read three encodings
differently; the client follows the spec, so a Kannel gateway may not
work: the ClientKeyExchange ciphertext carries its 2-byte length (WTLS: 8.7)
and records always carry their length field.

## HTTPS

Direct HTTP fetches `https://` URLs (port 443 by default) over the host's
TLS: `wap_net_t.tls_connect(host, port, timeout, verify)` connects,
handshakes with the host name as SNI and, with `verify`, checks the
server's chain against the host's trusted CAs and its name against the
host.  The handle it returns goes to `tcp_send` / `tcp_recv` /
`tcp_close`.  A server it can't verify (`WAP_TLS_UNTRUSTED`,
`WAP_TLS_NAME_MISMATCH`, `WAP_TLS_EXPIRED`) gets the same prompt as WTLS,
"Unknown certificate: host, Continue?".  Accept connects again with
`verify` 0 and trusts that host unverified until the network module
stops; Cancel ends the load.  A page that came over TLS has the padlock.

Images come over `https://` too.  Each image is a request of its own, so
each one costs a TLS handshake: about 1 s on an ESP32.  Once the user
has accepted a server, its images load without asking again.

In gateway mode `https://` goes over WTLS first, and direct over HTTPS
when the gateway's secure port doesn't answer; a refused certificate is
never retried another way.

On ESP32:

```cpp
#include <WiFiClientSecure.h>
#include <MicroWAPHttps.h>      // links the TLS client in
WiFiClientSecure https;
...
cfg.https = wapHttps(https, ca_pem);   // PEM CAs; nullptr = ask for every server
cfg.poll  = [] { scanKeypad(); };      // also answers the prompt
```

The handshake needs ~57 KB of heap while it runs; certificate dates are
checked once the clock is set (`configTime`).  `MicroWAPHttps.h` is
built for arduino-esp32 3.x, whose `setCACert` undoes an earlier
`setInsecure`.
