/* bm_anet.c — Pi4000 v1.43: the Amiga's network (see bm_hd.h, struct bmhd_net).
 *
 * The Amiga has an Ethernet card (uaenet.device, tools/bmhd/net.c) whose
 * frames land here. Pi4000 plays the rest of a small network for it, the
 * way WinUAE's slirp does, with WinUAE's addresses:
 *   10.0.2.15  the Amiga (handed out by DHCP)
 *   10.0.2.2   the gateway (this code)
 *   10.0.2.3   the name server (this code passes the questions on)
 * Everything else goes out through the Pi's WLAN with the Pi's own address
 * (NAPT): the source port is swapped for one of ours, and the answers that
 * come back to that port are swapped back and handed to the Amiga. A WLAN
 * client cannot bridge a second Ethernet address into the home network,
 * so the Amiga reaches out, but nothing reaches in uninvited - as in WinUAE.
 *
 * v1.47, amiganet=lan ("own address in the home network", issue #17): the
 * Amiga is a machine of its own in the home network, as a real Amiga with a
 * network card. A WLAN client may only send with its own Ethernet address,
 * so its frames go out with the Pi's (in the frame and in ARP), and what
 * comes in for the Amiga's address is handed on with the Amiga's again. Its
 * DHCP goes to the home router as it is (with the "answer by broadcast"
 * flag, as relayd does): the Amiga gets its own address there, its own
 * lease (the router tells it from the Pi by the hardware address inside
 * DHCP). Broadcasts and multicasts (discovery, games) reach both.
 *
 * Runs on core 2, inside the lwIP loop of bm_net.c (NO_SYS).
 *
 * SPDX-License-Identifier: MIT
 */
#include "bm_hd.h"
#include <stdint.h>
#include <string.h>
#ifndef BM_ANET_HOST_TEST
#include <support.h>
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/dns.h"
#include "lwip/ip4_addr.h"
#else
#include "anet_host.h"
#endif

#define NET_A     10u
#define GUEST_IP  0x0A00020Fu         /* 10.0.2.15 */
#define GW_IP     0x0A000202u         /* 10.0.2.2  */
#define DNS_IP    0x0A000203u         /* 10.0.2.3  */
#define NETMASK   0xFFFFFF00u
static const uint8_t gw_mac[6] = { 0x52, 0x54, 0x00, 0x12, 0x35, 0x02 };   /* slirp's */
static const uint8_t bcast[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };

static volatile struct bmhd_net *ring;
static uint8_t guest_mac[6];
static uint32_t guest_ip = GUEST_IP;
volatile int bm_anet_lan;             /* bm-amiga.ini amiganet=lan (bm_cfg.c, F11 WLAN) */
static int lan_mode;                  /* the mode in use: a change starts it afresh */
static uint32_t lan_ip;               /* lan: the Amiga's address in the home network, 0 = none yet */
int bm_wlan_tx(const uint8_t *eth, uint32_t len);
const uint8_t *bm_wlan_mac(void);
/* F11: the Amiga's address in the home network, 0 = none (or not that mode) */
uint32_t bm_anet_lan_ip(void) { return lan_mode ? lan_ip : 0; }

uint32_t bm_wlan_ms(void);
struct netif *bm_net_nif(void);       /* bm_net.c: the WLAN, when it has an address */

/* ---- small helpers ---------------------------------------------------- */

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }

static uint16_t csum(const uint8_t *d, uint32_t n, uint32_t sum)
{
    for (uint32_t i = 0; i + 1 < n; i += 2) sum += (uint32_t)(d[i] << 8 | d[i + 1]);
    if (n & 1) sum += (uint32_t)d[n - 1] << 8;
    while (sum >> 16) sum = (sum & 0xffff) + (sum >> 16);
    return (uint16_t)~sum;
}
/* RFC 1624: a 16-bit field of a checksummed area changed from o to n */
static void adj16(uint8_t *ck, uint16_t o, uint16_t n)
{
    uint32_t s = (uint16_t)~rd16(ck);
    s += (uint16_t)~o;
    s += n;
    while (s >> 16) s = (s & 0xffff) + (s >> 16);
    wr16(ck, (uint16_t)~s);
}
static void adj32(uint8_t *ck, uint32_t o, uint32_t n) { adj16(ck, (uint16_t)(o >> 16), (uint16_t)(n >> 16)); adj16(ck, (uint16_t)o, (uint16_t)n); }

/* ---- to the Amiga ------------------------------------------------------ */

static void to_guest(const uint8_t *eth, uint32_t n)
{
    volatile struct bmhd_net *r = ring;
    if (!r || n > BMHD_NET_FRAME || n < 14) return;
    uint32_t h = r->rx_head;
    if (h - r->rx_tail >= BMHD_NET_RX) { r->rx_drop++; return; }
    volatile struct bmhd_netslot *s = &r->rx[h % BMHD_NET_RX];
    memcpy((void *)s->d, eth, n);
    s->len = n;
    __asm__ volatile("dmb ish" ::: "memory");
    r->rx_head = h + 1;
}

/* an IPv4 packet (ip, n bytes) to the Amiga, in a frame from the gateway */
static uint8_t obuf[BMHD_NET_FRAME];
static void ip_to_guest(const uint8_t *ip, uint32_t n)
{
    if (n + 14 > sizeof obuf) return;
    memcpy(obuf, guest_mac, 6);
    memcpy(obuf + 6, gw_mac, 6);
    wr16(obuf + 12, 0x0800);
    memcpy(obuf + 14, ip, n);
    to_guest(obuf, n + 14);
}

/* builds IPv4 + UDP around payload in obuf (from src to dst), sends it */
static void udp_to_guest(uint32_t src, uint16_t sport, uint32_t dst, uint16_t dport,
                         const uint8_t *pay, uint32_t plen, const uint8_t *dmac)
{
    uint8_t *e = obuf, *ip = obuf + 14, *u = ip + 20;
    if (plen + 42 > sizeof obuf) return;
    memcpy(e, dmac, 6); memcpy(e + 6, gw_mac, 6); wr16(e + 12, 0x0800);
    memset(ip, 0, 20);
    ip[0] = 0x45; wr16(ip + 2, (uint16_t)(28 + plen)); ip[8] = 64; ip[9] = 17;
    wr32(ip + 12, src); wr32(ip + 16, dst);
    wr16(ip + 10, csum(ip, 20, 0));
    wr16(u, sport); wr16(u + 2, dport); wr16(u + 4, (uint16_t)(8 + plen)); wr16(u + 6, 0);
    memmove(u + 8, pay, plen);
    to_guest(obuf, 42 + plen);
}

/* ---- DHCP: the Amiga is always 10.0.2.15 -------------------------------- */

static void dhcp(const uint8_t *eth, const uint8_t *b, uint32_t n)
{
    if (n < 240 || b[0] != 1 || rd32(b + 236) != 0x63825363u) return;
    int type = 0;
    for (uint32_t i = 240; i + 1 < n && b[i] != 255; ) {
        if (b[i] == 0) { i++; continue; }
        if (b[i] == 53 && b[i + 1] >= 1 && i + 2 < n) type = b[i + 2];
        i += 2u + b[i + 1];
    }
    if (type != 1 && type != 3) return;                  /* DISCOVER, REQUEST */
    memcpy(guest_mac, eth + 6, 6);
    static uint8_t r[300];
    memset(r, 0, sizeof r);
    r[0] = 2; r[1] = 1; r[2] = 6;
    memcpy(r + 4, b + 4, 4);                            /* xid */
    memcpy(r + 10, b + 10, 2);                          /* flags */
    wr32(r + 16, guest_ip);                             /* yiaddr */
    wr32(r + 20, GW_IP);                                /* siaddr */
    memcpy(r + 28, b + 28, 16);                         /* chaddr */
    wr32(r + 236, 0x63825363u);
    uint8_t *o = r + 240;
    *o++ = 53; *o++ = 1; *o++ = (uint8_t)(type == 1 ? 2 : 5);   /* OFFER / ACK */
    *o++ = 54; *o++ = 4; wr32(o, GW_IP); o += 4;
    *o++ = 51; *o++ = 4; wr32(o, 86400); o += 4;
    *o++ = 1;  *o++ = 4; wr32(o, NETMASK); o += 4;
    *o++ = 3;  *o++ = 4; wr32(o, GW_IP); o += 4;
    *o++ = 6;  *o++ = 4; wr32(o, DNS_IP); o += 4;
    *o++ = 255;
    udp_to_guest(GW_IP, 67, 0xFFFFFFFFu, 68, r, (uint32_t)(o - r), bcast);
    kprintf("[ANET] DHCP %s: the Amiga is 10.0.2.15\n", type == 1 ? "offer" : "ack");
}

/* ---- NAPT --------------------------------------------------------------- */

#define NAT_N     512
#define PORT_LO   20000u
#define PORT_N    10000u
struct nat { uint8_t used, proto, closing; uint16_t gport, nport; uint32_t seen; };
static struct nat nat[NAT_N];
static uint16_t next_port;

static uint32_t nat_life(const struct nat *e)
{
    if (e->proto == 6) return e->closing ? 30000u : 7200000u;
    if (e->proto == 17) return 180000u;
    return 30000u;
}

/* v1.47: ports below 1024 stay as the Amiga chose them (LPD printers take
   only those), unless the Pi's own services answer there */
static int pi_port(uint16_t p)
{
    return p == 53 || p == 67 || p == 68 || p == 80 || p == 123 || p == 137 || p == 138 || p == 139 || p == 445;
}
static int port_free(uint8_t proto, uint16_t p, const struct nat *self)
{
    for (int i = 0; i < NAT_N; i++)
        if (nat[i].used && &nat[i] != self && nat[i].proto == proto && nat[i].nport == p) return 0;
    return 1;
}
static struct nat *nat_out(uint8_t proto, uint16_t gport, uint32_t now)
{
    struct nat *free_e = 0, *old = 0;
    for (int i = 0; i < NAT_N; i++) {
        struct nat *e = &nat[i];
        if (e->used && now - e->seen > nat_life(e)) e->used = 0;
        if (!e->used) { if (!free_e) free_e = e; continue; }
        if (e->proto == proto && e->gport == gport) return e;
        if (!old || now - e->seen > now - old->seen) old = e;
    }
    struct nat *e = free_e ? free_e : old;
    if (!e) return 0;
    if (proto != 1 && gport && gport < 1024 && !pi_port(gport) && port_free(proto, gport, e)) {
        e->used = 1; e->proto = proto; e->gport = gport; e->nport = gport; e->closing = 0; e->seen = now;
        return e;
    }
    for (uint32_t k = 0; k < PORT_N; k++) {               /* a port no entry has */
        uint16_t p = (uint16_t)(PORT_LO + (next_port++ % PORT_N));
        if (port_free(proto, p, e)) {
            e->used = 1; e->proto = proto; e->gport = gport; e->nport = p; e->closing = 0; e->seen = now;
            return e;
        }
    }
    return 0;
}

static struct nat *nat_in(uint8_t proto, uint16_t nport)
{
    for (int i = 0; i < NAT_N; i++)
        if (nat[i].used && nat[i].proto == proto && nat[i].nport == nport) return &nat[i];
    return 0;
}

static uint32_t wlan_ip(struct netif *nf) { return lwip_ntohl(ip4_addr_get_u32(netif_ip4_addr(nf))); }

/* an IPv4 packet from the Amiga to the world */
static void nat_send(uint8_t *ip, uint32_t n)
{
    struct netif *nf = bm_net_nif();
    if (!nf) return;
    uint32_t hl = (ip[0] & 15u) * 4u, me = wlan_ip(nf), src = rd32(ip + 12), dst = rd32(ip + 16);
    uint8_t pr = ip[9];
    if (rd16(ip + 6) & 0x3fff) return;                   /* fragments: not here */
    if (hl < 20 || n < hl + 8) return;
    uint8_t *l4 = ip + hl;
    uint16_t gport;
    if (pr == 6 || pr == 17) gport = rd16(l4);
    else if (pr == 1 && l4[0] == 8) gport = rd16(l4 + 4);   /* echo request: its id */
    else return;
    if (dst == DNS_IP) {                                  /* the name server: the real one */
        const ip_addr_t *d = dns_getserver(0);
        if (!d || ip_addr_isany(d)) return;
        dst = lwip_ntohl(ip4_addr_get_u32(ip_2_ip4(d)));
        uint32_t o = rd32(ip + 16);
        wr32(ip + 16, dst); adj32(ip + 10, o, dst);
        if (pr == 6) adj32(l4 + 16, o, dst);
        else if (pr == 17 && rd16(l4 + 6)) adj32(l4 + 6, o, dst);
    }
    uint32_t now = bm_wlan_ms();
    struct nat *e = nat_out(pr, gport, now);
    if (!e) return;
    e->seen = now;
    if (pr == 6 && (l4[13] & 0x05)) e->closing = 1;       /* FIN or RST */
    wr32(ip + 12, me); adj32(ip + 10, src, me);
    if (pr == 6) { adj32(l4 + 16, src, me); wr16(l4, e->nport); adj16(l4 + 16, gport, e->nport); }
    else if (pr == 17) {
        uint16_t c = rd16(l4 + 6);
        wr16(l4, e->nport);
        if (c) { adj32(l4 + 6, src, me); adj16(l4 + 6, gport, e->nport); if (!rd16(l4 + 6)) wr16(l4 + 6, 0xffff); }
    } else { wr16(l4 + 4, e->nport); adj16(l4 + 2, gport, e->nport); }
    if (ip[8] <= 1) return;
    uint16_t o8 = rd16(ip + 8);
    ip[8]--; adj16(ip + 10, o8, rd16(ip + 8));
    struct pbuf *p = pbuf_alloc(PBUF_IP, (u16_t)n, PBUF_RAM);
    if (!p) return;
    pbuf_take(p, ip, (u16_t)n);
    ip4_addr_t da;
    ip4_addr_set_u32(&da, lwip_htonl(dst));
    nf->output(nf, p, &da);
    pbuf_free(p);
}

/* ---- amiganet=lan: the Amiga's own address in the home network --------- */

static int dhcp_type(const uint8_t *b, uint32_t n)
{
    for (uint32_t i = 240; i + 2 < n && b[i] != 255; ) {
        if (b[i] == 0) { i++; continue; }
        if (b[i] == 53 && b[i + 1] >= 1) return b[i + 2];
        i += 2u + b[i + 1];
    }
    return 0;
}

/* a frame of the home network: 1 = the Amiga's alone, 0 = (also) the Pi's */
static int lan_from_wlan(const uint8_t *e, uint32_t n)
{
    static uint8_t b[BMHD_NET_FRAME];
    const uint8_t *pm = bm_wlan_mac();
    if (!ring || !pm || n < 42 || n > sizeof b) return 0;
    if (!memcmp(e + 6, pm, 6)) return 0;                  /* the Pi's or the Amiga's own, back from the access point */
    int many = e[0] & 1;                                  /* broadcast, multicast */
    uint16_t et = rd16(e + 12);
    if (et == 0x0806) {
        if (!lan_ip || rd32(e + 38) != lan_ip) return 0;  /* not about the Amiga */
        memcpy(b, e, n);
        if (!many) memcpy(b, guest_mac, 6);
        if (rd16(b + 20) == 2 && !memcmp(b + 32, pm, 6)) memcpy(b + 32, guest_mac, 6);
        to_guest(b, n);
        return 1;
    }
    if (et != 0x0800) return 0;
    const uint8_t *ip = e + 14;
    uint32_t hl = (ip[0] & 15u) * 4u, dst = rd32(ip + 16), src = rd32(ip + 12);
    if (hl < 20 || n < 14 + hl + 8) return 0;
    const uint8_t *l4 = ip + hl;
    if (ip[9] == 17 && rd16(l4) == 67 && rd16(l4 + 2) == 68 && n >= 14 + hl + 8 + 241) {
        const uint8_t *d = l4 + 8;
        if (memcmp(d + 28, guest_mac, 6)) return 0;       /* the Pi's own lease */
        int t = dhcp_type(d, n - 14 - hl - 8);
        struct netif *nf = bm_net_nif();
        if ((t == 2 || t == 5) && nf && rd32(d + 16) == wlan_ip(nf)) {
            /* v1.50: the router offers the Amiga the Pi's own address - it
               cannot tell the two apart. Not passed on: the Pi stays reachable. */
            static int told;
            if (!told++) kprintf("[ANET] home network: the router offers the Amiga the Pi's own address - not taken\n");
            return 1;
        }
        if (t == 5 && rd32(d + 16) != lan_ip) {
            lan_ip = rd32(d + 16);
            kprintf("[ANET] home network: the Amiga is %u.%u.%u.%u\n", d[16], d[17], d[18], d[19]);
        }
        if (t == 6) lan_ip = 0;                           /* NAK */
        memcpy(b, e, n);
        if (!many) memcpy(b, guest_mac, 6);
        to_guest(b, n);
        return 1;
    }
    if (lan_ip && dst == lan_ip) {
        memcpy(b, e, n);
        memcpy(b, guest_mac, 6);
        to_guest(b, n);
        return 1;
    }
    if (many && src != lan_ip) to_guest(e, n);            /* discovery, games: the Pi gets it too */
    return 0;
}

/* a frame of the Amiga into the home network, with the Pi's Ethernet address */
static void lan_from_guest(uint8_t *e, uint32_t n)
{
    const uint8_t *pm = bm_wlan_mac();
    struct netif *nf = bm_net_nif();
    if (!pm || !nf) return;                               /* no WLAN yet */
    uint16_t et = rd16(e + 12);
    memcpy(guest_mac, e + 6, 6);
    uint32_t me = wlan_ip(nf);
    if (et == 0x0806) {
        if (n < 42 || rd16(e + 16) != 0x0800) return;
        if (!memcmp(e + 22, guest_mac, 6)) memcpy(e + 22, pm, 6);
        uint32_t spa = rd32(e + 28);
        if (spa && spa != me) lan_ip = spa;               /* also a fixed address set on the Amiga */
    } else if (et == 0x0800) {
        if (n < 34) return;
        uint8_t *ip = e + 14;
        uint32_t hl = (ip[0] & 15u) * 4u, len = rd16(ip + 2), src = rd32(ip + 12);
        if ((ip[0] >> 4) != 4 || hl < 20 || len < hl || len > n - 14) return;
        if (src == me) return;                            /* never with the Pi's address */
        if (src) lan_ip = src;
        uint8_t *l4 = ip + hl;
        if (ip[9] == 17 && len >= hl + 8 + 240 && rd16(l4 + 2) == 67) {
            uint16_t of = rd16(l4 + 8 + 10), nf2 = (uint16_t)(of | 0x8000u);   /* answer by broadcast */
            wr16(l4 + 8 + 10, nf2);
            if (rd16(l4 + 6)) { adj16(l4 + 6, of, nf2); if (!rd16(l4 + 6)) wr16(l4 + 6, 0xffff); }
        }
    } else return;                                        /* IPv6 and the rest: not passed on */
    memcpy(e + 6, pm, 6);
    bm_wlan_tx(e, n);
}

/* core 2: a frame from the WLAN. 1 = an answer for the Amiga, taken. */
int bm_anet_from_wlan(const uint8_t *e, uint32_t n)
{
    if (lan_mode) return lan_from_wlan(e, n);
    if (!ring || n < 34 || rd16(e + 12) != 0x0800) return 0;
    struct netif *nf = bm_net_nif();
    if (!nf) return 0;
    const uint8_t *ip0 = e + 14;
    uint32_t hl = (ip0[0] & 15u) * 4u, me = wlan_ip(nf);
    uint8_t pr = ip0[9];
    if (rd32(ip0 + 16) != me || hl < 20 || n < 14 + hl + 8) return 0;
    if (rd16(ip0 + 6) & 0x3fff) return 0;
    const uint8_t *l40 = ip0 + hl;
    uint16_t nport;
    if (pr == 6 || pr == 17) nport = rd16(l40 + 2);
    else if (pr == 1 && l40[0] == 0) nport = rd16(l40 + 4);  /* echo reply */
    else return 0;
    if ((nport < PORT_LO || nport >= PORT_LO + PORT_N) && (nport >= 1024 || pr == 1 || pi_port(nport))) return 0;
    struct nat *en = nat_in(pr, nport);
    if (!en) return 0;
    static uint8_t b[BMHD_NET_FRAME];
    uint32_t len = rd16(ip0 + 2);
    if (len > n - 14) len = n - 14;
    if (len + 14 > sizeof b) return 1;
    memcpy(b, ip0, len);
    uint8_t *ip = b, *l4 = b + hl;
    en->seen = bm_wlan_ms();
    if (pr == 6 && (l4[13] & 0x05)) en->closing = 1;
    uint32_t src = rd32(ip + 12);
    wr32(ip + 16, guest_ip); adj32(ip + 10, me, guest_ip);
    if (pr == 6) { adj32(l4 + 16, me, guest_ip); wr16(l4 + 2, en->gport); adj16(l4 + 16, nport, en->gport); }
    else if (pr == 17) {
        uint16_t c = rd16(l4 + 6);
        wr16(l4 + 2, en->gport);
        if (c) { adj32(l4 + 6, me, guest_ip); adj16(l4 + 6, nport, en->gport); if (!rd16(l4 + 6)) wr16(l4 + 6, 0xffff); }
        const ip_addr_t *d = dns_getserver(0);       /* the name server's answer: from 10.0.2.3 */
        if (rd16(l4) == 53 && d && lwip_ntohl(ip4_addr_get_u32(ip_2_ip4(d))) == src) {
            wr32(ip + 12, DNS_IP); adj32(ip + 10, src, DNS_IP);
            if (rd16(l4 + 6)) { adj32(l4 + 6, src, DNS_IP); if (!rd16(l4 + 6)) wr16(l4 + 6, 0xffff); }
        }
    } else { wr16(l4 + 4, en->gport); adj16(l4 + 2, nport, en->gport); }
    ip_to_guest(b, len);
    return 1;
}

/* ---- frames from the Amiga ---------------------------------------------- */

static void arp(const uint8_t *e, uint32_t n)
{
    if (n < 42 || rd16(e + 14) != 1 || rd16(e + 16) != 0x0800 || rd16(e + 20) != 1) return;
    uint32_t spa = rd32(e + 28), tpa = rd32(e + 38);
    if ((tpa & NETMASK) != (GW_IP & NETMASK) || tpa == spa) return;   /* not ours, or an announcement */
    if (spa == 0) return;          /* an address probe (RFC 5227): answering it would be a conflict */
    if ((spa & NETMASK) == (GW_IP & NETMASK)) guest_ip = spa;
    if (tpa == guest_ip) return;   /* the Amiga's own address is the Amiga's */
    memcpy(guest_mac, e + 22, 6);
    uint8_t r[42];
    memcpy(r, e + 6, 6); memcpy(r + 6, gw_mac, 6); wr16(r + 12, 0x0806);
    wr16(r + 14, 1); wr16(r + 16, 0x0800); r[18] = 6; r[19] = 4; wr16(r + 20, 2);
    memcpy(r + 22, gw_mac, 6); wr32(r + 28, tpa);
    memcpy(r + 32, e + 22, 6); wr32(r + 38, spa);
    to_guest(r, 42);
}

static void from_guest(uint8_t *e, uint32_t n)
{
    if (lan_mode) { lan_from_guest(e, n); return; }
    uint16_t et = rd16(e + 12);
    if (et == 0x0806) { arp(e, n); return; }
    if (et != 0x0800 || n < 34) return;
    uint8_t *ip = e + 14;
    uint32_t hl = (ip[0] & 15u) * 4u, len = rd16(ip + 2), dst = rd32(ip + 16), src = rd32(ip + 12);
    if ((ip[0] >> 4) != 4 || hl < 20 || len < hl || len > n - 14) return;
    uint8_t *l4 = ip + hl;
    if (ip[9] == 17 && len >= hl + 8 && rd16(l4 + 2) == 67) { dhcp(e, l4 + 8, len - hl - 8); return; }
    memcpy(guest_mac, e + 6, 6);
    if ((src & NETMASK) == (GW_IP & NETMASK)) guest_ip = src;
    if (dst == GW_IP || (dst == DNS_IP && ip[9] == 1)) {  /* ping the gateway: an answer */
        if (ip[9] == 1 && len >= hl + 8 && l4[0] == 8) {
            static uint8_t r[BMHD_NET_FRAME];
            memcpy(r, ip, len);
            wr32(r + 12, dst); wr32(r + 16, src);
            r[8] = 64; wr16(r + 10, 0); wr16(r + 10, csum(r, hl, 0));
            r[hl] = 0; wr16(r + hl + 2, 0); wr16(r + hl + 2, csum(r + hl, len - hl, 0));
            ip_to_guest(r, len);
        }
        return;
    }
    if ((dst & NETMASK) == (GW_IP & NETMASK) && dst != DNS_IP) return;   /* nobody else in 10.0.2.x */
    if ((dst >> 28) >= 14 || dst == 0xFFFFFFFFu) return;                 /* multicast, broadcast */
    nat_send(ip, len);
}

/* ---- the outside --------------------------------------------------------- */

void bm_anet_attach(volatile struct bmhd_net *r)
{
    /* v1.50 (issue #21): from the board's serial number. It came from the
       WLAN chip's address, which is not known yet this early: every Amiga
       was 02:50:00:00:00:00, and a FritzBox would not take a fixed address
       for that. Locally administered (02), the same at every start. */
    extern uint32_t bm_board_serial(void);
    extern const uint8_t *bm_wlan_mac(void);
    uint32_t ser = bm_board_serial();
    const uint8_t *m = bm_wlan_mac();
    guest_mac[0] = 0x02;
    guest_mac[1] = 0x50;
    for (int i = 2; i < 6; i++)
        guest_mac[i] = ser ? (uint8_t)(ser >> (8 * (5 - i))) : m ? m[i] : (uint8_t)(0x40 + i);
    if (!(guest_mac[2] | guest_mac[3] | guest_mac[4] | guest_mac[5])) guest_mac[5] = 1;
    kprintf("[ANET] the Amiga's Ethernet address %02x:%02x:%02x:%02x:%02x:%02x\n",
            guest_mac[0], guest_mac[1], guest_mac[2], guest_mac[3], guest_mac[4], guest_mac[5]);
    for (int i = 0; i < 6; i++) r->mac[i] = guest_mac[i];
    r->rx_head = r->rx_tail = r->tx_head = r->tx_tail = 0;
    r->link = 0;
    __asm__ volatile("dmb ish" ::: "memory");
    r->magic = BMHD_NET_MAGIC;
    ring = r;
}

void bm_anet_poll(void)
{
    volatile struct bmhd_net *r = ring;
    if (!r) return;
    r->link = bm_net_nif() ? 1u : 0u;
    if (lan_mode != (bm_anet_lan != 0)) {                 /* the F11 setting changed: start afresh */
        lan_mode = bm_anet_lan != 0;
        lan_ip = 0;
        guest_ip = GUEST_IP;
        memset(nat, 0, sizeof nat);
        kprintf("[ANET] the Amiga's network: %s\n", lan_mode ? "own address in the home network" : "behind the Pi (10.0.2.15)");
    }
    static uint8_t f[BMHD_NET_FRAME];
    for (int k = 0; k < 8; k++) {                       /* a few a round: the rest waits */
        uint32_t t = r->tx_tail;
        if (t == r->tx_head) return;
        __asm__ volatile("dmb ish" ::: "memory");
        volatile struct bmhd_netslot *s = &r->tx[t % BMHD_NET_TX];
        uint32_t n = s->len;
        if (n >= 14 && n <= BMHD_NET_FRAME) {
            memcpy(f, (const void *)s->d, n);
            __asm__ volatile("dmb ish" ::: "memory");
            r->tx_tail = t + 1;
            from_guest(f, n);
        } else r->tx_tail = t + 1;
    }
}
