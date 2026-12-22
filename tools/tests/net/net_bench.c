/* net_bench.c — Pi4000 v1.43: the Amiga's network end to end.
 * The real uaenet.device (68k, in bmhd.device, on Musashi) is driven like
 * a TCP/IP stack drives it (SANA-II); the real kernel router (bm_anet.c)
 * sits behind it; this file plays the Pi's WLAN and the internet beyond.
 * Every packet is checked: addresses, ports and all checksums.
 * Run: ./run.sh
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include "m68k.h"
#include "bm_hd.h"
#include "anet_host.h"

#define MEMSZ   (32u << 20)
#define EXEC    0x10000u
#define STOPPC  0x7000u
#define LOADAT  0x100000u
#define PAGE    0x200000u
#define HEAP    0x600000u
#define COPYFN  0x7100u

static uint8_t *mem;
static uint32_t heap = HEAP, fails, oks, n_reply, n_cause, n_intsrv, devbase;
static int done;

static uint32_t rd(uint32_t a, int n) { uint32_t v = 0; for (int i = 0; i < n; i++) v = v << 8 | (a + i < MEMSZ ? mem[a + i] : 0); return v; }
static void wr(uint32_t a, uint32_t v, int n)
{
    if (a == 0xdeadbeef && n == 1) { putchar((int)v); return; }
    for (int i = n - 1; i >= 0; i--, v >>= 8) if (a + i < MEMSZ) mem[a + i] = (uint8_t)v;
}
unsigned int m68k_read_memory_8(unsigned int a) { return rd(a, 1); }
unsigned int m68k_read_memory_16(unsigned int a) { return rd(a, 2); }
unsigned int m68k_read_memory_32(unsigned int a) { return rd(a, 4); }
unsigned int m68k_read_disassembler_16(unsigned int a) { return rd(a, 2); }
unsigned int m68k_read_disassembler_32(unsigned int a) { return rd(a, 4); }
void m68k_write_memory_8(unsigned int a, unsigned int v) { wr(a, v, 1); }
void m68k_write_memory_16(unsigned int a, unsigned int v) { wr(a, v, 2); }
void m68k_write_memory_32(unsigned int a, unsigned int v) { wr(a, v, 4); }
#define R(r) m68k_get_reg(NULL, r)
#define S(r, v) m68k_set_reg(r, v)
static uint32_t alloc(uint32_t n) { uint32_t a = heap; heap = (heap + n + 7) & ~7u; memset(mem + a, 0, n); return a; }

/* ---- the page: big-endian in 68k memory, the kernel's view in host order -- */
static struct bmhd_net hnet;                   /* the kernel's (host order) */
#define NOFF offsetof(struct bmhd_shared, net)
#define F(x) (PAGE + NOFF + offsetof(struct bmhd_net, x))
static void sync_to68k(void)                   /* kernel -> page */
{
    wr(F(magic), hnet.magic, 4); wr(F(link), hnet.link, 4);
    wr(F(rx_head), hnet.rx_head, 4); wr(F(tx_tail), hnet.tx_tail, 4);
    wr(F(rx_drop), hnet.rx_drop, 4);
    for (int i = 0; i < 6; i++) wr(F(mac) + i, hnet.mac[i], 1);
    for (int s = 0; s < (int)BMHD_NET_RX; s++) {
        uint32_t o = F(rx) + s * sizeof(struct bmhd_netslot);
        wr(o, hnet.rx[s].len, 4); memcpy(mem + o + 4, hnet.rx[s].d, BMHD_NET_FRAME);
    }
}
static void sync_from68k(void)                 /* page -> kernel */
{
    hnet.rx_tail = rd(F(rx_tail), 4); hnet.tx_head = rd(F(tx_head), 4);
    for (int s = 0; s < (int)BMHD_NET_TX; s++) {
        uint32_t o = F(tx) + s * sizeof(struct bmhd_netslot);
        hnet.tx[s].len = rd(o, 4); memcpy(hnet.tx[s].d, mem + o + 4, BMHD_NET_FRAME);
    }
}

/* ---- the WLAN and the internet ------------------------------------------ */
#define ME   0xC0A80132u                        /* 192.168.1.50: the Pi */
#define DNS  0xC0A80101u                        /* 192.168.1.1 */
static struct netif wlan;
static int wlan_up = 1;
static ip4_addr_t dns_a = { 0 };
static uint8_t sent[2048]; static uint32_t sent_n, sent_dst, n_sent;
struct netif *bm_net_nif(void) { return wlan_up ? &wlan : 0; }
uint32_t bm_wlan_ms(void) { static uint32_t t; return t += 10; }
uint32_t bm_board_serial(void) { return 0x10a1b2c3u; }   /* v1.50: the Amiga's address comes from it */
const uint8_t *bm_wlan_mac(void) { static const uint8_t m[6] = { 0xdc, 0xa6, 0x32, 0x11, 0x22, 0x33 }; return m; }
const ip_addr_t *dns_getserver(int i) { (void)i; return &dns_a; }
static uint8_t txf[2048]; static uint32_t txn, n_tx;           /* v1.47: raw frames into the WLAN */
int bm_wlan_tx(const uint8_t *e, uint32_t n) { memcpy(txf, e, n); txn = n; n_tx++; return 0; }
extern volatile int bm_anet_lan;
uint32_t bm_anet_lan_ip(void);
struct pbuf *pbuf_alloc(int l, u16_t n, int t) { (void)l; (void)t; struct pbuf *p = calloc(1, sizeof *p); p->payload = malloc(n); p->len = p->tot_len = n; return p; }
void pbuf_take(struct pbuf *p, const void *d, u16_t n) { memcpy(p->payload, d, n); }
void pbuf_free(struct pbuf *p) { free(p->payload); free(p); }
static err_t wlan_out(struct netif *nf, struct pbuf *p, const ip4_addr_t *a)
{
    (void)nf; memcpy(sent, p->payload, p->tot_len); sent_n = p->tot_len; sent_dst = ntohl(a->addr); n_sent++;
    return 0;
}

static uint32_t g32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint16_t g16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static void p32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void p16(uint8_t *p, uint16_t v) { p[0] = v >> 8; p[1] = v; }
static uint32_t sum(const uint8_t *d, uint32_t n, uint32_t s) { for (uint32_t i = 0; i + 1 < n; i += 2) s += g16(d + i); if (n & 1) s += d[n - 1] << 8; return s; }
static uint16_t fold(uint32_t s) { while (s >> 16) s = (s & 0xffff) + (s >> 16); return (uint16_t)~s; }
/* 1 = the IP header and its TCP/UDP/ICMP checksums are right */
static int ip_ok(const uint8_t *ip)
{
    uint32_t hl = (ip[0] & 15) * 4, len = g16(ip + 2);
    if (fold(sum(ip, hl, 0)) != 0) { printf("    IP checksum wrong\n"); return 0; }
    const uint8_t *l = ip + hl; uint32_t ll = len - hl;
    if (ip[9] == 1) { if (fold(sum(l, ll, 0))) { printf("    ICMP checksum wrong\n"); return 0; } return 1; }
    if (ip[9] == 17 && g16(l + 6) == 0) return 1;
    uint32_t ps = sum(ip + 12, 8, 0) + ip[9] + ll;
    if (fold(sum(l, ll, ps))) { printf("    %s checksum wrong\n", ip[9] == 6 ? "TCP" : "UDP"); return 0; }
    return 1;
}
/* builds an IPv4 packet with a right checksum in b; returns its length */
static uint32_t mk_ip(uint8_t *b, uint8_t pr, uint32_t src, uint32_t dst, const uint8_t *l4, uint32_t ll)
{
    memset(b, 0, 20); b[0] = 0x45; p16(b + 2, (uint16_t)(20 + ll)); b[8] = 64; b[9] = pr; p32(b + 12, src); p32(b + 16, dst);
    p16(b + 10, fold(sum(b, 20, 0)));
    memcpy(b + 20, l4, ll);
    uint8_t *l = b + 20;
    if (pr == 1) { p16(l + 2, 0); p16(l + 2, fold(sum(l, ll, 0))); }
    else { int o = pr == 6 ? 16 : 6; p16(l + o, 0); p16(l + o, fold(sum(l, ll, sum(b + 12, 8, 0) + pr + ll))); }
    return 20 + ll;
}

/* ---- exec ---------------------------------------------------------------- */
static int illg(int op)
{
    uint32_t pc = R(M68K_REG_PC) - 2;
    if (pc == STOPPC) { done = 1; m68k_end_timeslice(); return 1; }
    if (getenv("NTRACE")) printf("    illg pc %08x op %04x\n", pc, op);
    if (pc > EXEC - 1024 && pc < EXEC) {
        int lvo = (int)pc - (int)EXEC;
        switch (lvo) {
        case -84: {                                    /* MakeLibrary */
            uint32_t v = R(M68K_REG_A0), n = 0;
            while (rd(v + 4 * n, 4) != 0xffffffffu) n++;
            uint32_t neg = n * 6, base = alloc(neg + R(M68K_REG_D0)) + neg;
            for (uint32_t i = 0; i < n; i++) { wr(base - 6 * (i + 1), 0x4ef9, 2); wr(base - 6 * (i + 1) + 2, rd(v + 4 * i, 4), 4); }
            S(M68K_REG_D0, base); return 1; }
        case -432: devbase = R(M68K_REG_A1); return 1;                      /* AddDevice */
        case -198: S(M68K_REG_D0, alloc(R(M68K_REG_D0))); return 1;        /* AllocMem */
        case -210: return 1;
        case -246: { uint32_t l = R(M68K_REG_A0), n = R(M68K_REG_A1), tp = rd(l + 8, 4);
            wr(n, l + 4, 4); wr(n + 4, tp, 4); wr(tp, n, 4); wr(l + 8, n, 4); return 1; }
        case -252: { uint32_t n = R(M68K_REG_A1), s = rd(n, 4), p = rd(n + 4, 4); wr(p, s, 4); wr(s + 4, p, 4); return 1; }
        case -168: n_intsrv++; return 1;
        case -180: n_cause++; return 1;
        case -378: n_reply++; wr(R(M68K_REG_A1) + 8, 7, 1); return 1;     /* ReplyMsg: NT_REPLYMSG */
        case -132: case -138: case -120: case -126: return 1;
        }
        printf("!! exec LVO %d not in the bench\n", lvo); fails++; done = 1; m68k_end_timeslice(); return 1;
    }
    printf("!! illegal %04x at %08x\n", op, pc); fails++; done = 1; m68k_end_timeslice(); return 1;
}
static uint32_t R0[16] = { 0, 0, 0xd2d2d2d2, 0xd3d3d3d3, 0xd4d4d4d4, 0xd5d5d5d5, 0xd6d6d6d6, 0xd7d7d7d7,
                           0, 0, 0xa2a2a2a2, 0xa3a3a3a3, 0xa4a4a4a4, 0xa5a5a5a5, 0, 0 };
static uint32_t call(const char *what, uint32_t pc, const uint32_t regs[16])
{
    static const int ids[16] = { M68K_REG_D0, M68K_REG_D1, M68K_REG_D2, M68K_REG_D3, M68K_REG_D4, M68K_REG_D5, M68K_REG_D6, M68K_REG_D7,
                                 M68K_REG_A0, M68K_REG_A1, M68K_REG_A2, M68K_REG_A3, M68K_REG_A4, M68K_REG_A5, M68K_REG_A6, M68K_REG_A7 };
    uint32_t sp = 0x7f00;
    for (int i = 0; i < 15; i++) S(ids[i], regs[i]);
    sp -= 4; wr(sp, STOPPC, 4); S(M68K_REG_A7, sp); S(M68K_REG_SP, sp); S(M68K_REG_PC, pc);
    done = 0;
    for (int k = 0; k < 2000 && !done; k++) m68k_execute(100000);
    if (!done) { printf("!! %s: did not return\n", what); fails++; return 0; }
    for (int i = 2; i < 15; i++) if (i != 8 && i != 9 && R(ids[i]) != regs[i]) { printf("!! %s: %c%d changed %08x -> %08x sp %08x\n", what, i < 8 ? 0x64 : 0x61, i & 7, regs[i], R(ids[i]), R(M68K_REG_A7)); fails++; }
    return R(M68K_REG_D0);
}
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok " : "!! ", what); if (ok) oks++; else fails++; }
static uint32_t sym(const char *file, const char *name)
{
    FILE *f = fopen(file, "r"); char line[256]; uint32_t r = 0;
    while (fgets(line, sizeof line, f)) { unsigned a; char t, nm[200]; if (sscanf(line, "%x %c %199s", &a, &t, nm) == 3 && !strcmp(nm, name)) r = a; }
    fclose(f); if (!r) { printf("!! symbol %s\n", name); exit(2); } return r;
}

/* IOSana2Req: io_Command 28, io_Flags 30, io_Error 31, WireError 32, PacketType 36,
   SrcAddr 40, DstAddr 56, DataLength 72, Data 76, StatData 80, BufferManagement 84 */
static uint32_t devvec(int lvo) { return rd(devbase + lvo + 2, 4); }
static int begin(uint32_t io, uint16_t cmd, uint8_t flags)
{
    wr(io + 28, cmd, 2); wr(io + 30, flags, 1); wr(io + 31, 0, 1); wr(io + 8, 5, 1);   /* NT_MESSAGE */
    uint32_t r[16]; memcpy(r, R0, sizeof r); r[9] = io; r[14] = devbase;
    call("BeginIO", devvec(-30), r);
    return (int8_t)rd(io + 31, 1);
}
static int replied(uint32_t io) { return rd(io + 8, 1) == 7; }

/* kernel round: frames from the Amiga, then the 68k interrupt + soft int */
static void kernel_round(void)
{
    sync_from68k(); bm_anet_poll(); sync_to68k();
}
static uint32_t IOW, IOR, IOR2, IOR3, BUFW, BUFR, BMTAGS;
static uint32_t s_irq, s_soft, s_init;

static void run_soft(void)
{
    uint32_t r[16]; memcpy(r, R0, sizeof r);
    r[9] = devbase; call("irq", s_irq, r);
    r[9] = devbase; call("soft", s_soft, r);
}
/* a frame from the Amiga: CMD_WRITE of type et to dst */
static int amiga_send(uint16_t et, const uint8_t *dst, const uint8_t *data, uint32_t n, uint16_t cmd)
{
    memcpy(mem + BUFW, data, n);
    wr(IOW + 36, et, 4); for (int i = 0; i < 6; i++) wr(IOW + 56 + i, dst ? dst[i] : 0, 1);
    wr(IOW + 72, n, 4); wr(IOW + 76, BUFW, 4);
    int e = begin(IOW, cmd, 1);
    kernel_round();
    return e;
}
/* queue a read for type et on io */
static void amiga_read(uint32_t io, uint16_t et)
{
    wr(io + 36, et, 4); wr(io + 72, 0, 4); wr(io + 76, BUFR + (io == IOR ? 0 : io == IOR2 ? 2048 : 4096), 4);
    begin(io, 2, 1);
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "net_bench bmhd.bin bmhd.sym\n"); return 2; }
    mem = calloc(1, MEMSZ);
    FILE *f = fopen(argv[1], "rb"); size_t n = fread(mem + LOADAT, 1, 1 << 20, f); fclose(f);
    printf("bmhd.device %zu bytes\n", n);
    s_irq = sym(argv[2], "uns_irq"); s_soft = sym(argv[2], "uns_soft"); s_init = sym(argv[2], "net_install");
    wr(4, EXEC, 4);
    for (int lvo = 6; lvo < 1024; lvo += 6) wr(EXEC - lvo, 0x4afc, 2), wr(EXEC - lvo + 2, 0x4e75, 2);
    wr(STOPPC, 0x4afc, 2);
    static const uint8_t copyfn[] = { 0x4a,0x80, 0x67,0x06, 0x10,0xd9, 0x53,0x80, 0x66,0xfa, 0x70,0x01, 0x4e,0x75 };
    memcpy(mem + COPYFN, copyfn, sizeof copyfn);
    wlan.output = wlan_out; wlan.ip.addr = htonl(ME); dns_a.addr = htonl(DNS);

    bm_anet_attach(&hnet);
    sync_to68k();
    check(hnet.magic == BMHD_NET_MAGIC && hnet.mac[0] == 0x02, "Kernel: Netz-Ring angelegt, Adresse 02:..");

    m68k_init(); m68k_set_cpu_type(M68K_CPU_TYPE_68040); m68k_set_illg_instr_callback(illg); m68k_pulse_reset();
    { uint32_t r[16]; memcpy(r, R0, sizeof r); uint32_t sp = 0x7f00 - 4; wr(sp, PAGE, 4);
      S(M68K_REG_A7, sp - 4); wr(sp - 4, STOPPC, 4); S(M68K_REG_PC, s_init); done = 0;
      for (int k = 0; k < 100 && !done; k++) m68k_execute(100000); }
    check(devbase != 0, "uaenet.device in der Geraeteliste");
    { char nm[32] = {0}; for (int i = 0; i < 31; i++) nm[i] = (char)rd(rd(devbase + 10, 4) + i, 1); check(!strcmp(nm, "uaenet.device"), nm); }

    IOW = alloc(88); IOR = alloc(88); IOR2 = alloc(88); IOR3 = alloc(88); BUFW = alloc(2048); BUFR = alloc(8192); BMTAGS = alloc(64);
    wr(BMTAGS, 0x800B0001u, 4); wr(BMTAGS + 4, COPYFN, 4); wr(BMTAGS + 8, 0x800B0002u, 4); wr(BMTAGS + 12, COPYFN, 4); wr(BMTAGS + 16, 0, 4);
    uint32_t r[16]; memcpy(r, R0, sizeof r);
    r[14] = devbase;
    { r[9] = IOW; r[0] = 1; wr(IOW + 84, BMTAGS, 4); check((int32_t)call("Open", devvec(-6), r) != 0, "OpenDevice Einheit 1: geht nicht"); }
    uint32_t ios[4] = { IOW, IOR, IOR2, IOR3 };
    for (int i = 0; i < 4; i++) { r[9] = ios[i]; r[0] = 0; wr(ios[i] + 84, BMTAGS, 4); if (call("Open", devvec(-6), r)) { printf("!! open %d\n", i); fails++; } }
    check(n_intsrv == 2, "OpenDevice Einheit 0: VBlank- und PORTS-Server an");
    if (getenv("NTRACE")) printf("    opener %08x to %08x from %08x\n", rd(IOR + 84, 4), rd(rd(IOR + 84, 4) + 14, 4), rd(rd(IOR + 84, 4) + 18, 4));

    /* query, address, configure */
    { uint32_t q = alloc(64); wr(q, 32, 4); wr(IOW + 80, q, 4);
      check(begin(IOW, 9, 1) == 0 && rd(q + 4, 4) == 32 && rd(q + 16, 2) == 48 && rd(q + 18, 2) == 1500 && rd(q + 24, 4) == 1, "S2_DEVICEQUERY: Ethernet, 1500"); }
    uint8_t mac[6];
    begin(IOW, 10, 1); for (int i = 0; i < 6; i++) mac[i] = (uint8_t)rd(IOW + 56 + i, 1);
    check(mac[0] == 0x02 && mac[1] == 0x50 && mac[2] == 0x10 && mac[5] == 0xc3 && rd(IOW + 40, 1) == 0x02, "S2_GETSTATIONADDRESS: 02:50 + Seriennummer des Boards");
    { uint8_t d[64] = {0}; check(amiga_send(0x0800, mac, d, 40, 3) == 4, "CMD_WRITE vor CONFIGINTERFACE: BAD_STATE"); }
    for (int i = 0; i < 6; i++) wr(IOW + 40 + i, mac[i], 1);
    check(begin(IOW, 11, 1) == 0, "S2_CONFIGINTERFACE");
    check(begin(IOW, 11, 1) == 4 && rd(IOW + 32, 4) == 15, "nochmal: IS_CONFIGURED");

    /* DHCP */
    static const uint8_t bc[6] = { 255,255,255,255,255,255 };
    amiga_read(IOR, 0x0800);
    check(!replied(IOR), "CMD_READ wartet");
    { uint8_t u[8 + 300] = {0}, *b = u + 8, ip[400];
      p16(u, 68); p16(u + 2, 67); p16(u + 4, 308);
      b[0] = 1; b[1] = 1; b[2] = 6; p32(b + 4, 0x12345678); memcpy(b + 28, mac, 6); p32(b + 236, 0x63825363); b[240] = 53; b[241] = 1; b[242] = 1; b[243] = 255;
      uint32_t l = mk_ip(ip, 17, 0, 0xffffffffu, u, sizeof u);
      amiga_send(0x0800, bc, ip, l, 17); }
    run_soft();
    { const uint8_t *ip = mem + BUFR, *b = ip + 28;
      check(replied(IOR) && rd(IOR + 31, 1) == 0 && rd(IOR + 36, 4) == 0x0800 && ip_ok(ip) && g16(ip + 22) == 68 &&
            g32(b + 16) == 0x0A00020F && b[242] == 2 && (rd(IOR + 30, 1) & 0x40), "DHCP: Angebot 10.0.2.15 (Broadcast, Pruefsummen)"); }

    /* ARP for the gateway */
    amiga_read(IOR, 0x0806);
    { uint8_t a[28] = {0}; p16(a, 1); p16(a + 2, 0x0800); a[4] = 6; a[5] = 4; p16(a + 6, 1); memcpy(a + 8, mac, 6); p32(a + 14, 0x0A00020F); p32(a + 24, 0x0A000202);
      amiga_send(0x0806, bc, a, 28, 17); }
    run_soft();
    { const uint8_t *a = mem + BUFR; check(replied(IOR) && g16(a + 6) == 2 && a[8] == 0x52 && g32(a + 14) == 0x0A000202, "ARP: Gateway 10.0.2.2 antwortet"); }

    /* an address probe for the Amiga's own address (sender 0.0.0.0): no answer */
    amiga_read(IOR, 0x0806);
    { uint8_t a[28] = {0}; p16(a, 1); p16(a + 2, 0x0800); a[4] = 6; a[5] = 4; p16(a + 6, 1); memcpy(a + 8, mac, 6); p32(a + 14, 0); p32(a + 24, 0x0A00020F);
      amiga_send(0x0806, bc, a, 28, 17); }
    run_soft();
    check(!replied(IOR), "ARP-Probe fuer 10.0.2.15: keine Antwort (kein Adresskonflikt)");
    { uint32_t rr[16]; memcpy(rr, R0, sizeof rr); rr[9] = IOR; rr[14] = devbase; call("AbortIO", devvec(-36), rr); }

    /* UDP out and back */
    uint8_t gw[6] = { 0x52, 0x54, 0x00, 0x12, 0x35, 0x02 };
    amiga_read(IOR, 0x0800);
    uint32_t nport = 0;
    { uint8_t u[8 + 5] = {0}, ip[64]; p16(u, 1234); p16(u + 2, 7); p16(u + 4, 13); memcpy(u + 8, "hallo", 5);
      uint32_t l = mk_ip(ip, 17, 0x0A00020F, 0x08080404, u, sizeof u);
      n_sent = 0; amiga_send(0x0800, gw, ip, l, 3);
      nport = g16(sent + 20);
      check(n_sent == 1 && sent_dst == 0x08080404 && g32(sent + 12) == ME && nport >= 20000 && ip_ok(sent) && sent[8] == 63,
            "UDP hinaus: Absender = WLAN-Adresse, eigener Port, Pruefsummen, TTL-1"); }
    { uint8_t u[8 + 5] = {0}, e[100]; p16(u, 7); p16(u + 2, (uint16_t)nport); p16(u + 4, 13); memcpy(u + 8, "olla!", 5);
      memset(e, 0, 14); p16(e + 12, 0x0800); uint32_t l = mk_ip(e + 14, 17, 0x08080404, ME, u, sizeof u);
      check(bm_anet_from_wlan(e, l + 14) == 1, "UDP-Antwort: fuer den Amiga erkannt"); }
    sync_to68k(); run_soft();
    { const uint8_t *ip = mem + BUFR;
      check(replied(IOR) && g32(ip + 16) == 0x0A00020F && g16(ip + 22) == 1234 && g32(ip + 12) == 0x08080404 && ip_ok(ip) && !memcmp(ip + 28, "olla!", 5),
            "UDP zurueck: an 10.0.2.15:1234, Pruefsummen"); }
    { uint8_t u[8] = {0}, e[64]; p16(u, 7); p16(u + 2, 30000); p16(u + 4, 8); memset(e, 0, 14); p16(e + 12, 0x0800);
      uint32_t l = mk_ip(e + 14, 17, 0x08080404, ME, u, 8); check(bm_anet_from_wlan(e, l + 14) == 0, "fremder Port: geht an den Pi selbst"); }

    /* DNS through 10.0.2.3 */
    amiga_read(IOR, 0x0800);
    { uint8_t u[8 + 12] = {0}, ip[64]; p16(u, 4000); p16(u + 2, 53); p16(u + 4, 20);
      uint32_t l = mk_ip(ip, 17, 0x0A00020F, 0x0A000203, u, sizeof u);
      n_sent = 0; amiga_send(0x0800, gw, ip, l, 3);
      nport = g16(sent + 20);
      check(n_sent == 1 && sent_dst == DNS && g32(sent + 16) == DNS && ip_ok(sent), "DNS: an den Namensserver des WLANs weitergereicht"); }
    { uint8_t u[8 + 12] = {0}, e[100]; p16(u, 53); p16(u + 2, (uint16_t)nport); p16(u + 4, 20); memset(e, 0, 14); p16(e + 12, 0x0800);
      uint32_t l = mk_ip(e + 14, 17, DNS, ME, u, sizeof u); bm_anet_from_wlan(e, l + 14); }
    sync_to68k(); run_soft();
    { const uint8_t *ip = mem + BUFR; check(replied(IOR) && g32(ip + 12) == 0x0A000203 && g16(ip + 22) == 4000 && ip_ok(ip), "DNS-Antwort kommt von 10.0.2.3"); }

    /* TCP SYN and SYN-ACK */
    amiga_read(IOR, 0x0800);
    { uint8_t t[20] = {0}, ip[64]; p16(t, 1025); p16(t + 2, 80); p32(t + 4, 1000); t[12] = 0x50; t[13] = 0x02; p16(t + 14, 8192);
      uint32_t l = mk_ip(ip, 6, 0x0A00020F, 0x5DB8D822, t, 20);
      n_sent = 0; amiga_send(0x0800, gw, ip, l, 3); nport = g16(sent + 20);
      check(n_sent == 1 && g32(sent + 12) == ME && ip_ok(sent), "TCP SYN hinaus, Pruefsumme"); }
    { uint8_t t[20] = {0}, e[100]; p16(t, 80); p16(t + 2, (uint16_t)nport); p32(t + 4, 5000); p32(t + 8, 1001); t[12] = 0x50; t[13] = 0x12; p16(t + 14, 8192);
      memset(e, 0, 14); p16(e + 12, 0x0800); uint32_t l = mk_ip(e + 14, 6, 0x5DB8D822, ME, t, 20); bm_anet_from_wlan(e, l + 14); }
    sync_to68k(); run_soft();
    { const uint8_t *ip = mem + BUFR; check(replied(IOR) && g16(ip + 22) == 1025 && ip[33] == 0x12 && ip_ok(ip), "TCP SYN-ACK zurueck an Port 1025"); }

    /* ICMP echo out and the gateway's own */
    amiga_read(IOR, 0x0800);
    { uint8_t c[16] = {0}, ip[64]; c[0] = 8; p16(c + 4, 77); p16(c + 6, 1);
      uint32_t l = mk_ip(ip, 1, 0x0A00020F, 0x01010101, c, 16);
      n_sent = 0; amiga_send(0x0800, gw, ip, l, 3); nport = g16(sent + 24);
      check(n_sent == 1 && ip_ok(sent), "Ping hinaus (ICMP-Kennung getauscht)"); }
    { uint8_t c[16] = {0}, e[100]; c[0] = 0; p16(c + 4, (uint16_t)nport); p16(c + 6, 1);
      memset(e, 0, 14); p16(e + 12, 0x0800); uint32_t l = mk_ip(e + 14, 1, 0x01010101, ME, c, 16); bm_anet_from_wlan(e, l + 14); }
    sync_to68k(); run_soft();
    { const uint8_t *ip = mem + BUFR; check(replied(IOR) && ip[20] == 0 && g16(ip + 24) == 77 && ip_ok(ip), "Ping-Antwort zurueck, Kennung 77"); }
    amiga_read(IOR, 0x0800);
    { uint8_t c[16] = {0}, ip[64]; c[0] = 8; p16(c + 4, 5); uint32_t l = mk_ip(ip, 1, 0x0A00020F, 0x0A000202, c, 16);
      n_sent = 0; amiga_send(0x0800, gw, ip, l, 3); }
    run_soft();
    { const uint8_t *ip = mem + BUFR; check(n_sent == 0 && replied(IOR) && g32(ip + 12) == 0x0A000202 && ip[20] == 0 && ip_ok(ip), "Ping 10.0.2.2: antwortet selbst"); }

    /* two readers of different types, raw read, orphans */
    amiga_read(IOR, 0x0806); amiga_read(IOR2, 0x0800);
    { uint8_t a[28] = {0}; p16(a, 1); p16(a + 2, 0x0800); a[4] = 6; a[5] = 4; p16(a + 6, 1); memcpy(a + 8, mac, 6); p32(a + 14, 0x0A00020F); p32(a + 24, 0x0A000203);
      amiga_send(0x0806, bc, a, 28, 17); }
    run_soft();
    check(replied(IOR) && !replied(IOR2), "Lesen nach Typ: ARP nur an den ARP-Leser");
    wr(IOR3 + 36, 0, 4); wr(IOR3 + 76, BUFR + 4096, 4); begin(IOR3, 24, 1);           /* S2_READORPHAN */
    { uint8_t x[46] = {0}; amiga_send(0x86DD, gw, x, 46, 3); }                          /* IPv6: the kernel ignores it */
    check(!replied(IOR3), "IPv6 vom Amiga: kein Echo");

    /* v1.47: a source port below 1024 stays (LPD printers), the Pi's own ports do not */
    { uint32_t rr[16]; memcpy(rr, R0, sizeof rr); rr[9] = IOR3; rr[14] = devbase; call("AbortIO", devvec(-36), rr); }
    { uint8_t t[20] = {0}, ip[64]; p16(t, 721); p16(t + 2, 515); t[12] = 0x50; t[13] = 0x02; p16(t + 14, 8192);
      uint32_t l = mk_ip(ip, 6, 0x0A00020F, 0xC0A80140, t, 20);
      n_sent = 0; amiga_send(0x0800, gw, ip, l, 3);
      check(n_sent == 1 && g16(sent + 20) == 721 && ip_ok(sent), "TCP von Port 721 (LPD): Port bleibt 721"); }
    amiga_read(IOR, 0x0800);
    { uint8_t t[20] = {0}, e[100]; p16(t, 515); p16(t + 2, 721); t[12] = 0x50; t[13] = 0x12; p16(t + 14, 8192);
      memset(e, 0, 14); p16(e + 12, 0x0800); uint32_t l = mk_ip(e + 14, 6, 0xC0A80140, ME, t, 20);
      check(bm_anet_from_wlan(e, l + 14) == 1, "Antwort an Port 721: fuer den Amiga"); }
    sync_to68k(); run_soft();
    { const uint8_t *ip = mem + BUFR; check(replied(IOR) && g16(ip + 22) == 721 && ip_ok(ip), "... kommt beim Amiga an Port 721 an"); }
    { uint8_t t[20] = {0}, ip[64]; p16(t, 445); p16(t + 2, 445); t[12] = 0x50; t[13] = 0x02;
      uint32_t l = mk_ip(ip, 6, 0x0A00020F, 0xC0A80140, t, 20);
      n_sent = 0; amiga_send(0x0800, gw, ip, l, 3);
      check(n_sent == 1 && g16(sent + 20) >= 20000, "TCP von Port 445 (Freigabe des Pi): bekommt einen eigenen Port"); }
    { uint8_t t[20] = {0}, e[100]; p16(t, 1000); p16(t + 2, 80); t[12] = 0x50; t[13] = 0x02;
      memset(e, 0, 14); p16(e + 12, 0x0800); uint32_t l = mk_ip(e + 14, 6, 0xC0A80140, ME, t, 20);
      check(bm_anet_from_wlan(e, l + 14) == 0, "an Port 80: geht an den Pi selbst"); }

    /* v1.47: amiganet=lan - the Amiga's own address in the home network */
    const uint8_t *pm = bm_wlan_mac();
    bm_anet_lan = 1; kernel_round();
    { uint8_t u[8 + 300] = {0}, *b = u + 8, ip[400];
      p16(u, 68); p16(u + 2, 67); p16(u + 4, 308);
      b[0] = 1; b[1] = 1; b[2] = 6; p32(b + 4, 0x2468ace0); memcpy(b + 28, mac, 6); p32(b + 236, 0x63825363); b[240] = 53; b[241] = 1; b[242] = 1; b[243] = 255;
      uint32_t l = mk_ip(ip, 17, 0, 0xffffffffu, u, sizeof u);
      n_tx = 0; n_sent = 0; amiga_send(0x0800, bc, ip, l, 17);
      const uint8_t *ti = txf + 14;
      check(n_tx == 1 && n_sent == 0 && !memcmp(txf + 6, pm, 6) && !memcmp(txf, bc, 6) && (ti[28 + 10] & 0x80) &&
            !memcmp(ti + 28 + 28, mac, 6) && ip_ok(ti), "Heimnetz: DHCP des Amiga geht roh hinaus, Absender = Pi, Broadcast-Flag, Pruefsumme"); }
    { uint8_t u[8 + 300] = {0}, *b = u + 8, e[400];          /* v1.50: the Pi's own address offered: not taken */
      p16(u, 67); p16(u + 2, 68); p16(u + 4, 308);
      b[0] = 2; b[1] = 1; b[2] = 6; p32(b + 16, ME); memcpy(b + 28, mac, 6); p32(b + 236, 0x63825363);
      b[240] = 53; b[241] = 1; b[242] = 5; b[243] = 255;
      memcpy(e, bc, 6); memset(e + 6, 0x11, 6); p16(e + 12, 0x0800);
      uint32_t l = mk_ip(e + 14, 17, DNS, 0xffffffffu, u, sizeof u);
      check(bm_anet_from_wlan(e, l + 14) == 1 && bm_anet_lan_ip() == 0, "Heimnetz: die Adresse des Pi wird dem Amiga nie gegeben"); }
    amiga_read(IOR, 0x0800);
    { uint8_t u[8 + 300] = {0}, *b = u + 8, e[400];
      p16(u, 67); p16(u + 2, 68); p16(u + 4, 308);
      b[0] = 2; b[1] = 1; b[2] = 6; p32(b + 4, 0x2468ace0); p32(b + 16, 0xC0A8014D); memcpy(b + 28, mac, 6); p32(b + 236, 0x63825363);
      b[240] = 53; b[241] = 1; b[242] = 5; b[243] = 255;
      memcpy(e, bc, 6); e[6] = 0x11; e[7] = 0x22; e[8] = 0x33; e[9] = 0x44; e[10] = 0x55; e[11] = 0x66; p16(e + 12, 0x0800);
      uint32_t l = mk_ip(e + 14, 17, DNS, 0xffffffffu, u, sizeof u);
      check(bm_anet_from_wlan(e, l + 14) == 1 && bm_anet_lan_ip() == 0xC0A8014D, "Heimnetz: DHCP-ACK des Routers geht an den Amiga, Adresse 192.168.1.77"); }
    sync_to68k(); run_soft();
    { const uint8_t *ip = mem + BUFR; check(replied(IOR) && g16(ip + 22) == 68 && g32(ip + 28 + 16) == 0xC0A8014D, "... kommt beim Amiga an"); }
    { uint8_t u[8 + 300] = {0}, *b = u + 8, e[400];          /* the Pi's own lease: not the Amiga's */
      p16(u, 67); p16(u + 2, 68); p16(u + 4, 308); b[0] = 2; memcpy(b + 28, pm, 6); p32(b + 236, 0x63825363); b[240] = 53; b[241] = 1; b[242] = 5; b[243] = 255;
      memcpy(e, pm, 6); memset(e + 6, 0x11, 6); p16(e + 12, 0x0800);
      uint32_t l = mk_ip(e + 14, 17, DNS, ME, u, sizeof u);
      check(bm_anet_from_wlan(e, l + 14) == 0, "Heimnetz: DHCP-Antwort fuer den Pi bleibt beim Pi"); }
    amiga_read(IOR, 0x0806);
    { uint8_t e[60] = {0}, *a = e + 14; memcpy(e, bc, 6); memset(e + 6, 0x11, 6); p16(e + 12, 0x0806);
      p16(a, 1); p16(a + 2, 0x0800); a[4] = 6; a[5] = 4; p16(a + 6, 1); memset(a + 8, 0x11, 6); p32(a + 14, 0xC0A80140); p32(a + 24, 0xC0A8014D);
      check(bm_anet_from_wlan(e, 42) == 1, "Heimnetz: ARP-Frage nach 192.168.1.77 geht an den Amiga"); }
    sync_to68k(); run_soft();
    check(replied(IOR) && g32(mem + BUFR + 24) == 0xC0A8014D, "... kommt an");
    { uint8_t a[28] = {0}, d[6]; memset(d, 0x11, 6); p16(a, 1); p16(a + 2, 0x0800); a[4] = 6; a[5] = 4; p16(a + 6, 2); memcpy(a + 8, mac, 6); p32(a + 14, 0xC0A8014D);
      memset(a + 18, 0x11, 6); p32(a + 24, 0xC0A80140);
      n_tx = 0; amiga_send(0x0806, d, a, 28, 3);
      check(n_tx == 1 && !memcmp(txf + 6, pm, 6) && !memcmp(txf + 22, pm, 6) && g32(txf + 28) == 0xC0A8014D, "Heimnetz: ARP-Antwort des Amiga mit der Adresse des Pi"); }
    amiga_read(IOR, 0x0800);
    { uint8_t t[20] = {0}, e[100]; p16(t, 4321); p16(t + 2, 30202); t[12] = 0x50; t[13] = 0x02; p16(t + 14, 8192);
      memcpy(e, pm, 6); memset(e + 6, 0x11, 6); p16(e + 12, 0x0800); uint32_t l = mk_ip(e + 14, 6, 0xC0A80140, 0xC0A8014D, t, 20);
      check(bm_anet_from_wlan(e, l + 14) == 1, "Heimnetz: TCP von aussen an 192.168.1.77:30202 (ApolloExplorer) geht an den Amiga"); }
    sync_to68k(); run_soft();
    { const uint8_t *ip = mem + BUFR; check(replied(IOR) && g16(ip + 22) == 30202 && rd(IOR + 56, 1) == mac[0] && rd(IOR + 61, 1) == mac[5] && ip_ok(ip),
            "... kommt an, Ziel-Adresse die des Amiga"); }
    amiga_read(IOR, 0x0800);
    { uint8_t u[8 + 12] = {0}, e[100]; static const uint8_t mc[6] = { 0x01, 0x00, 0x5e, 0x00, 0x00, 0xfb };
      p16(u, 5353); p16(u + 2, 5353); p16(u + 4, 20); memcpy(e, mc, 6); memset(e + 6, 0x11, 6); p16(e + 12, 0x0800);
      uint32_t l = mk_ip(e + 14, 17, 0xC0A80140, 0xE00000FB, u, sizeof u);
      check(bm_anet_from_wlan(e, l + 14) == 0, "Heimnetz: mDNS geht auch an den Pi"); }
    sync_to68k(); run_soft();
    check(replied(IOR) && g16(mem + BUFR + 22) == 5353, "... und an den Amiga");
    amiga_read(IOR, 0x0800);
    { uint8_t t[20] = {0}, e[100]; p16(t, 4321); p16(t + 2, 80); t[12] = 0x50; t[13] = 0x02;
      memcpy(e, pm, 6); memset(e + 6, 0x11, 6); p16(e + 12, 0x0800); uint32_t l = mk_ip(e + 14, 6, 0xC0A80140, ME, t, 20);
      check(bm_anet_from_wlan(e, l + 14) == 0, "Heimnetz: an die Adresse des Pi: bleibt beim Pi"); }
    sync_to68k(); run_soft();
    check(!replied(IOR), "... der Amiga bekommt es nicht");
    { uint8_t t[20] = {0}, ip[64], d[6]; memset(d, 0x11, 6); p16(t, 30202); p16(t + 2, 4321); t[12] = 0x50; t[13] = 0x12;
      uint32_t l = mk_ip(ip, 6, 0xC0A8014D, 0xC0A80140, t, 20);
      n_tx = 0; n_sent = 0; amiga_send(0x0800, d, ip, l, 3);
      check(n_tx == 1 && n_sent == 0 && !memcmp(txf, d, 6) && !memcmp(txf + 6, pm, 6) && g32(txf + 26) == 0xC0A8014D && ip_ok(txf + 14),
            "Heimnetz: Antwort des Amiga geht unveraendert hinaus, nur mit der Adresse des Pi"); }
    { uint8_t x[46] = {0}; n_tx = 0; amiga_send(0x86DD, gw, x, 46, 3); check(n_tx == 0, "Heimnetz: IPv6 bleibt drinnen"); }
    bm_anet_lan = 0; kernel_round();
    check(bm_anet_lan_ip() == 0, "zurueck auf 'hinter dem Pi'");
    { uint32_t rr[16]; memcpy(rr, R0, sizeof rr); rr[9] = IOR; rr[14] = devbase; call("AbortIO", devvec(-36), rr);
      if (!replied(IOR2)) { rr[9] = IOR2; call("AbortIO", devvec(-36), rr); } }
    amiga_read(IOR2, 0x0800);                                  /* the readers the next checks expect */
    wr(IOR3 + 36, 0, 4); wr(IOR3 + 76, BUFR + 4096, 4); begin(IOR3, 24, 1);

    /* AbortIO, offline, close */
    { uint32_t rr[16]; memcpy(rr, R0, sizeof rr); rr[9] = IOR2; rr[14] = devbase; call("AbortIO", devvec(-36), rr); }
    check(replied(IOR2) && (int8_t)rd(IOR2 + 31, 1) == -2, "AbortIO: IOERR_ABORTED");
    check(begin(IOW, 26, 1) == 0 && replied(IOR3) && (int8_t)rd(IOR3 + 31, 1) == -2, "S2_OFFLINE: wartende Lesungen abgebrochen");
    { uint8_t d[64] = {0}; check(amiga_send(0x0800, gw, d, 40, 3) == 10, "CMD_WRITE offline: OUTOFSERVICE"); }
    check(begin(IOW, 25, 1) == 0, "S2_ONLINE");
    wlan_up = 0;
    { uint8_t u[8] = {0}, ip[64]; p16(u, 1); p16(u + 2, 2); p16(u + 4, 8); uint32_t l = mk_ip(ip, 17, 0x0A00020F, 0x08080808, u, 8);
      n_sent = 0; amiga_send(0x0800, gw, ip, l, 3); check(n_sent == 0 && hnet.link == 0, "WLAN ohne Adresse: nichts geht hinaus, link 0"); }
    wlan_up = 1;
    { uint32_t c0 = n_reply; amiga_read(IOR, 0x0800); uint32_t rr[16]; memcpy(rr, R0, sizeof rr); rr[9] = IOR; rr[14] = devbase;
      call("Close", devvec(-12), rr); check(n_reply == c0 + 1 && (int8_t)rd(IOR + 31, 1) == -2, "CloseDevice: eigene Lesung abgebrochen"); }

    /* many connections: the table holds, old ones go */
    { int okc = 1; uint32_t seen_lo = 99999, seen_hi = 0;
      for (int k = 0; k < 700; k++) {
          uint8_t u[8] = {0}, ip[64]; p16(u, (uint16_t)(2000 + k)); p16(u + 2, 9); p16(u + 4, 8);
          uint32_t l = mk_ip(ip, 17, 0x0A00020F, 0x08080808, u, 8);
          n_sent = 0; amiga_send(0x0800, gw, ip, l, 3);
          if (n_sent != 1 || !ip_ok(sent)) okc = 0;
          uint32_t p = g16(sent + 20); if (p < seen_lo) seen_lo = p; if (p > seen_hi) seen_hi = p;
      }
      check(okc && seen_lo >= 20000 && seen_hi < 30000, "700 UDP-Verbindungen: alle hinaus, Ports 20000-29999"); }

    printf("%s: %u ok, %u Fehler\n", fails ? "FAIL" : "PASS", oks, fails);
    return fails ? 1 : 0;
}
