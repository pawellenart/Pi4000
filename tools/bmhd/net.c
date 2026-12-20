/* net.c — Pi4000 v1.43: uaenet.device, the Amiga's network card.
 *
 * A SANA-II Ethernet driver under WinUAE's name and unit (uaenet.device,
 * unit 0), so a TCP/IP stack set up for WinUAE (Roadshow, AmiTCP, Genesis,
 * Miami ...) finds it unchanged. Whole Ethernet frames go through two rings
 * in the bmhd page (machine/arm/bm_hd.h, struct bmhd_net); the kernel
 * (machine/arm/bm_anet.c) is the network behind it: DHCP gives the Amiga
 * 10.0.2.15, and the world is reached through the Pi's WLAN.
 *
 * Frames from the kernel are handed out by a software interrupt, caused
 * from the vertical blank and the PORTS interrupt and after every request.
 *
 * Lives in bmhd.device's ROM module: no writable static data, everything
 * is in struct NetDev.
 *
 * SPDX-License-Identifier: MIT
 */
#include "amiga.h"
#include "../../machine/arm/bm_hd.h"

static void ndbg(const char *s) { while (*s) dbg_char(*s++); }

/* ---- SANA-II ---------------------------------------------------------------- */

struct IOSana2Req {
    struct IORequest ios2_Req;
    ULONG ios2_WireError, ios2_PacketType;
    UBYTE ios2_SrcAddr[16], ios2_DstAddr[16];
    ULONG ios2_DataLength;
    APTR  ios2_Data, ios2_StatData, ios2_BufferManagement;
};
_Static_assert(sizeof(struct IOSana2Req) == 88, "IOSana2Req");

#define S2_DEVICEQUERY          9
#define S2_GETSTATIONADDRESS    10
#define S2_CONFIGINTERFACE      11
#define S2_ADDMULTICASTADDRESS  14
#define S2_DELMULTICASTADDRESS  15
#define S2_MULTICAST            16
#define S2_BROADCAST            17
#define S2_TRACKTYPE            18
#define S2_UNTRACKTYPE          19
#define S2_GETTYPESTATS         20
#define S2_GETSPECIALSTATS      21
#define S2_GETGLOBALSTATS       22
#define S2_ONEVENT              23
#define S2_READORPHAN           24
#define S2_ONLINE               25
#define S2_OFFLINE              26
#define S2_ADDMULTICASTADDRESSES 0xC000
#define S2_DELMULTICASTADDRESSES 0xC001
#define NSDEVTYPE_SANA2         7

#define S2ERR_NO_ERROR      0
#define S2ERR_NO_RESOURCES  1
#define S2ERR_BAD_ARGUMENT  3
#define S2ERR_BAD_STATE     4
#define S2ERR_MTU_EXCEEDED  6
#define S2ERR_NOT_SUPPORTED 8
#define S2ERR_OUTOFSERVICE  10
#define S2ERR_TX_FAILURE    11
#define S2WERR_NOT_CONFIGURED 1
#define S2WERR_UNIT_OFFLINE   3
#define S2WERR_NOT_TRACKED    5
#define S2WERR_BUFF_ERROR     6
#define S2WERR_IS_CONFIGURED  15
#define S2EVENT_ONLINE  8
#define S2EVENT_OFFLINE 16
#define SANA2IOF_RAW   0x80
#define SANA2IOF_BCAST 0x40
#define SANA2IOF_MCAST 0x20
#define IOERR_ABORTED  (-2)

#define TAG_DONE   0
#define TAG_IGNORE 1
#define TAG_MORE   2
#define TAG_SKIP   3
#define S2_Dummy   (0x80000000u + 0xB0000u)
#define S2_CopyToBuff   (S2_Dummy + 1)
#define S2_CopyFromBuff (S2_Dummy + 2)

struct Opener {
    struct Node node;
    APTR to_buff, from_buff;
    struct List reads;
};

struct NetDev {
    struct Library lib;
    UWORD pad;
    volatile struct bmhd_net *n;
    struct List openers, orphans, events;
    struct Interrupt vbl, ports, soft;
    ULONG online, configured, irq_on;
    UBYTE addr[8];
    ULONG rx_pkts, tx_pkts, unknown, bad, overruns, reconf;
};

/* net_stubs.S */
extern void uns_open(void), uns_close(void), uns_expunge(void), uns_null(void), uns_beginio(void), uns_abortio(void);
extern void uns_irq(void), uns_soft(void);
ULONG net_call_copy(APTR fn, APTR to, const void *from, ULONG n);

static inline void AddDevice(struct Library *dev)
{
    register APTR a1 __asm__("a1") = dev; APTR a6 = SysBase;
    __asm__ volatile("move.l %%a6,-(%%sp)\n\tmove.l %[lbase],%%a6\n\tjsr -432(%%a6)\n\tmove.l (%%sp)+,%%a6"
                     : "+r"(a1) : [lbase] "a"(a6) : "d0", "d1", "a0", "cc", "memory");
}

static void new_list(struct List *l)
{
    l->lh_Head = (struct Node *)&l->lh_Tail;
    l->lh_Tail = 0;
    l->lh_TailPred = (struct Node *)&l->lh_Head;
}
static void cpy(void *d, const volatile void *s, ULONG n) { UBYTE *a = d; const volatile UBYTE *b = s; while (n--) *a++ = *b++; }

static void reply(struct IOSana2Req *io) { ReplyMsg(io); }

/* ---- frames from the kernel --------------------------------------------- */

static int deliver(struct Opener *o, struct IOSana2Req *io, const volatile UBYTE *e, ULONG len)
{
    ULONG type = (ULONG)e[12] << 8 | e[13];
    cpy(io->ios2_DstAddr, e, 6);
    cpy(io->ios2_SrcAddr, e + 6, 6);
    io->ios2_PacketType = type;
    UBYTE fl = io->ios2_Req.io_Flags & SANA2IOF_RAW;
    if (e[0] == 0xff && e[1] == 0xff && e[2] == 0xff && e[3] == 0xff && e[4] == 0xff && e[5] == 0xff) fl |= SANA2IOF_BCAST;
    else if (e[0] & 1) fl |= SANA2IOF_MCAST;
    io->ios2_Req.io_Flags = fl;
    const volatile UBYTE *d = (fl & SANA2IOF_RAW) ? e : e + 14;
    ULONG dl = (fl & SANA2IOF_RAW) ? len : len - 14;
    io->ios2_DataLength = dl;
    io->ios2_Req.io_Error = 0;
    io->ios2_WireError = 0;
    if (!net_call_copy(o->to_buff, io->ios2_Data, (const void *)d, dl)) {
        io->ios2_Req.io_Error = S2ERR_NO_RESOURCES;
        io->ios2_WireError = S2WERR_BUFF_ERROR;
    }
    return 1;
}

/* the software interrupt: every frame waiting goes to every opener with a
   read for its type, else to a S2_READORPHAN */
void net_soft(struct NetDev *nd)
{
    volatile struct bmhd_net *n = nd->n;
    while (n->rx_tail != n->rx_head) {
        ULONG t = n->rx_tail;
        volatile struct bmhd_netslot *s = &n->rx[t % BMHD_NET_RX];
        ULONG len = s->len;
        if (len >= 14 && len <= BMHD_NET_FRAME && nd->online) {
            ULONG type = (ULONG)s->d[12] << 8 | s->d[13];
            int taken = 0;
            for (struct Node *on = nd->openers.lh_Head; on->ln_Succ; on = on->ln_Succ) {
                struct Opener *o = (struct Opener *)on;
                for (struct Node *rn = o->reads.lh_Head; rn->ln_Succ; rn = rn->ln_Succ) {
                    struct IOSana2Req *io = (struct IOSana2Req *)rn;
                    if (io->ios2_PacketType != type) continue;
                    Remove(rn);
                    deliver(o, io, s->d, len);
                    reply(io);
                    taken = 1;
                    break;
                }
            }
            if (!taken) {
                struct Node *rn = nd->orphans.lh_Head;
                if (rn->ln_Succ) {
                    struct IOSana2Req *io = (struct IOSana2Req *)rn;
                    struct Opener *o = (struct Opener *)io->ios2_BufferManagement;
                    Remove(rn);
                    deliver(o, io, s->d, len);
                    reply(io);
                } else nd->unknown++;
            }
            nd->rx_pkts++;
        }
        n->rx_tail = t + 1;
    }
}

/* vertical blank and PORTS: frames waiting? */
void net_irq(struct NetDev *nd)
{
    volatile struct bmhd_net *n = nd->n;
    if (n->rx_tail != n->rx_head) Cause(&nd->soft);
}

/* ---- the device ----------------------------------------------------------- */

LONG net_open(struct NetDev *nd, struct IOSana2Req *io, ULONG unit, ULONG flags)
{
    (void)flags;
    struct IORequest *r = &io->ios2_Req;
    if (unit != 0 || !nd->n || nd->n->magic != BMHD_NET_MAGIC) { r->io_Error = -1; return -1; }
    struct Opener *o = AllocMem(sizeof *o, MEMF_PUBLIC | MEMF_CLEAR);
    if (!o) { r->io_Error = -1; return -1; }
    new_list(&o->reads);
    for (const ULONG *t = io->ios2_BufferManagement; t; ) {     /* the stack's copy functions */
        ULONG tag = t[0], data = t[1];
        if (tag == TAG_DONE) break;
        if (tag == TAG_MORE) { t = (const ULONG *)data; continue; }
        if (tag == TAG_SKIP) { t += 2 * (data + 1); continue; }
        if (tag == S2_CopyToBuff) o->to_buff = (APTR)data;
        if (tag == S2_CopyFromBuff) o->from_buff = (APTR)data;
        t += 2;
    }
    if (!o->to_buff || !o->from_buff) { FreeMem(o, sizeof *o); r->io_Error = -1; return -1; }
    Disable();
    AddTail(&nd->openers, &o->node);
    Enable();
    io->ios2_BufferManagement = o;
    r->io_Unit = (APTR)nd;
    r->io_Error = 0;
    nd->lib.lib_OpenCnt++;
    if (!nd->irq_on) {                       /* the first opener: start listening */
        nd->irq_on = 1;
        AddIntServer(INTB_VERTB, &nd->vbl);
        AddIntServer(3, &nd->ports);         /* INTB_PORTS */
    }
    ndbg("[UAENET] OpenDevice uaenet.device 0\n");
    return 0;
}

static void abort_list(struct List *l)
{
    struct Node *nd;
    while ((nd = l->lh_Head)->ln_Succ) {
        Remove(nd);
        ((struct IOSana2Req *)nd)->ios2_Req.io_Error = IOERR_ABORTED;
        reply((struct IOSana2Req *)nd);
    }
}

BPTR net_close(struct NetDev *nd, struct IOSana2Req *io)
{
    struct Opener *o = io->ios2_BufferManagement;
    Disable();
    if (o) {
        abort_list(&o->reads);
        for (struct Node *rn = nd->orphans.lh_Head; rn->ln_Succ; ) {   /* its orphan reads */
            struct Node *nx = rn->ln_Succ;
            if (((struct IOSana2Req *)rn)->ios2_BufferManagement == o) {
                Remove(rn);
                ((struct IOSana2Req *)rn)->ios2_Req.io_Error = IOERR_ABORTED;
                reply((struct IOSana2Req *)rn);
            }
            rn = nx;
        }
        Remove(&o->node);
    }
    Enable();
    if (o) FreeMem(o, sizeof *o);
    io->ios2_Req.io_Device = (APTR)-1;
    io->ios2_Req.io_Unit = (APTR)-1;
    if (nd->lib.lib_OpenCnt) nd->lib.lib_OpenCnt--;
    return 0;
}

static void events(struct NetDev *nd, ULONG ev)
{
    for (struct Node *rn = nd->events.lh_Head; rn->ln_Succ; ) {
        struct Node *nx = rn->ln_Succ;
        struct IOSana2Req *io = (struct IOSana2Req *)rn;
        if (io->ios2_WireError & ev) { Remove(rn); io->ios2_WireError = ev; io->ios2_Req.io_Error = 0; reply(io); }
        rn = nx;
    }
}

static const UWORD net_cmds[] = {
    CMD_READ, CMD_WRITE, CMD_FLUSH, S2_DEVICEQUERY, S2_GETSTATIONADDRESS, S2_CONFIGINTERFACE,
    S2_ADDMULTICASTADDRESS, S2_DELMULTICASTADDRESS, S2_MULTICAST, S2_BROADCAST, S2_TRACKTYPE,
    S2_UNTRACKTYPE, S2_GETTYPESTATS, S2_GETSPECIALSTATS, S2_GETGLOBALSTATS, S2_ONEVENT,
    S2_READORPHAN, S2_ONLINE, S2_OFFLINE, NSCMD_DEVICEQUERY, S2_ADDMULTICASTADDRESSES,
    S2_DELMULTICASTADDRESSES, 0
};

static LONG net_write(struct NetDev *nd, struct IOSana2Req *io, UWORD cmd)
{
    struct Opener *o = io->ios2_BufferManagement;
    volatile struct bmhd_net *n = nd->n;
    if (!nd->configured) { io->ios2_WireError = S2WERR_NOT_CONFIGURED; return S2ERR_BAD_STATE; }
    if (!nd->online) { io->ios2_WireError = S2WERR_UNIT_OFFLINE; return S2ERR_OUTOFSERVICE; }
    int raw = io->ios2_Req.io_Flags & SANA2IOF_RAW;
    ULONG dl = io->ios2_DataLength, total = raw ? dl : dl + 14;
    if (total > 1514 || total < 14) return S2ERR_MTU_EXCEEDED;
    ULONG h = n->tx_head;
    for (ULONG k = 0; h - n->tx_tail >= BMHD_NET_TX; k++) {   /* the kernel takes them every round */
        if (k > 4000000u) { n->tx_drop++; io->ios2_WireError = 0; return S2ERR_TX_FAILURE; }
    }
    volatile struct bmhd_netslot *s = &n->tx[h % BMHD_NET_TX];
    UBYTE *d = (UBYTE *)s->d;
    if (!raw) {
        for (int i = 0; i < 6; i++) d[i] = cmd == S2_BROADCAST ? 0xff : io->ios2_DstAddr[i];
        for (int i = 0; i < 6; i++) d[6 + i] = nd->addr[i];
        d[12] = (UBYTE)(io->ios2_PacketType >> 8);
        d[13] = (UBYTE)io->ios2_PacketType;
    }
    if (!net_call_copy(o->from_buff, d + (raw ? 0 : 14), io->ios2_Data, dl)) {
        io->ios2_WireError = S2WERR_BUFF_ERROR;
        return S2ERR_NO_RESOURCES;
    }
    s->len = total;
    n->tx_head = h + 1;
    nd->tx_pkts++;
    return 0;
}

void net_beginio(struct NetDev *nd, struct IOSana2Req *io)
{
    struct IORequest *r = &io->ios2_Req;
    struct Opener *o = io->ios2_BufferManagement;
    LONG err = 0;
    UWORD cmd = r->io_Command;
    r->io_Error = 0;
    switch (cmd) {
    case CMD_READ:
        if (!nd->online) { io->ios2_WireError = S2WERR_UNIT_OFFLINE; err = S2ERR_OUTOFSERVICE; break; }
        r->io_Flags &= ~IOF_QUICK;
        Disable();
        AddTail(&o->reads, &r->io_Message.mn_Node);
        Enable();
        net_irq(nd);
        return;
    case S2_READORPHAN:
        if (!nd->online) { io->ios2_WireError = S2WERR_UNIT_OFFLINE; err = S2ERR_OUTOFSERVICE; break; }
        r->io_Flags &= ~IOF_QUICK;
        Disable();
        AddTail(&nd->orphans, &r->io_Message.mn_Node);
        Enable();
        return;
    case S2_ONEVENT: {
        ULONG ev = io->ios2_WireError;
        if ((ev & S2EVENT_ONLINE) && nd->online) { io->ios2_WireError = S2EVENT_ONLINE; break; }
        if ((ev & S2EVENT_OFFLINE) && !nd->online) { io->ios2_WireError = S2EVENT_OFFLINE; break; }
        r->io_Flags &= ~IOF_QUICK;
        Disable();
        AddTail(&nd->events, &r->io_Message.mn_Node);
        Enable();
        return;
    }
    case CMD_WRITE: case S2_BROADCAST: case S2_MULTICAST:
        err = net_write(nd, io, cmd);
        net_irq(nd);
        break;
    case CMD_FLUSH:
        Disable();
        for (struct Node *on = nd->openers.lh_Head; on->ln_Succ; on = on->ln_Succ)
            abort_list(&((struct Opener *)on)->reads);
        abort_list(&nd->orphans);
        abort_list(&nd->events);
        Enable();
        break;
    case S2_DEVICEQUERY: {
        ULONG *q = io->ios2_StatData;
        if (!q) { err = S2ERR_BAD_ARGUMENT; break; }
        ULONG avail = q[0], v[8] = { 0, 0, 0, 0, (48u << 16) | 1500u, 10000000u, 1u, 1514u };
        ULONG k = avail / 4 > 8 ? 8 : avail / 4;
        for (ULONG i = 2; i < k; i++) q[i] = v[i];
        q[1] = k * 4;
        break;
    }
    case S2_GETSTATIONADDRESS:
        for (int i = 0; i < 16; i++) { io->ios2_SrcAddr[i] = i < 6 ? nd->addr[i] : 0; io->ios2_DstAddr[i] = i < 6 ? nd->n->mac[i] : 0; }
        break;
    case S2_CONFIGINTERFACE:
        if (nd->configured) { io->ios2_WireError = S2WERR_IS_CONFIGURED; err = S2ERR_BAD_STATE; break; }
        if (!(io->ios2_SrcAddr[0] & 1) && (io->ios2_SrcAddr[0] | io->ios2_SrcAddr[1] | io->ios2_SrcAddr[2] |
                                           io->ios2_SrcAddr[3] | io->ios2_SrcAddr[4] | io->ios2_SrcAddr[5]))
            for (int i = 0; i < 6; i++) nd->addr[i] = io->ios2_SrcAddr[i];
        nd->configured = 1;
        nd->reconf++;
        ndbg("[UAENET] configured\n");
        break;
    case S2_ONLINE:
        if (!nd->online) { nd->online = 1; Disable(); events(nd, S2EVENT_ONLINE); Enable(); }
        break;
    case S2_OFFLINE:
        if (nd->online) {
            nd->online = 0;
            Disable();
            for (struct Node *on = nd->openers.lh_Head; on->ln_Succ; on = on->ln_Succ)
                abort_list(&((struct Opener *)on)->reads);
            abort_list(&nd->orphans);
            events(nd, S2EVENT_OFFLINE);
            Enable();
        }
        break;
    case S2_GETGLOBALSTATS: {
        ULONG *q = io->ios2_StatData;
        if (!q) { err = S2ERR_BAD_ARGUMENT; break; }
        q[0] = nd->rx_pkts; q[1] = nd->tx_pkts; q[2] = nd->bad; q[3] = nd->overruns + nd->n->rx_drop;
        q[4] = 0; q[5] = nd->unknown; q[6] = nd->reconf; q[7] = 0; q[8] = 0;
        break;
    }
    case S2_GETSPECIALSTATS: {
        ULONG *q = io->ios2_StatData;
        if (q) q[1] = 0;
        break;
    }
    case S2_GETTYPESTATS:
        io->ios2_WireError = S2WERR_NOT_TRACKED;
        err = S2ERR_BAD_STATE;
        break;
    case S2_TRACKTYPE: case S2_UNTRACKTYPE: case S2_ADDMULTICASTADDRESS: case S2_DELMULTICASTADDRESS:
    case S2_ADDMULTICASTADDRESSES: case S2_DELMULTICASTADDRESSES:
        break;
    case NSCMD_DEVICEQUERY: {                        /* asked with an IOStdReq */
        struct IOStdReq *sr = (struct IOStdReq *)io;
        struct NSDeviceQueryResult *q = sr->io_Data;
        if (!q || sr->io_Length < 16) { err = IOERR_BADLENGTH; break; }
        q->DevQueryFormat = 0; q->SizeAvailable = 16; q->DeviceType = NSDEVTYPE_SANA2; q->DeviceSubType = 0;
        q->SupportedCommands = (UWORD *)net_cmds;
        sr->io_Actual = 16;
        break;
    }
    default:
        err = IOERR_NOCMD;
        break;
    }
    r->io_Error = (BYTE)err;
    if (!(r->io_Flags & IOF_QUICK)) reply(io);
}

LONG net_abortio(struct NetDev *nd, struct IOSana2Req *io)
{
    Disable();
    if (io->ios2_Req.io_Message.mn_Node.ln_Type != 7) {           /* not replied yet (NT_REPLYMSG) */
        struct List *ls[3] = { &nd->orphans, &nd->events, 0 };
        struct Opener *o = io->ios2_BufferManagement;
        if (o) ls[2] = &o->reads;
        for (int k = 0; k < 3; k++) {
            if (!ls[k]) continue;
            for (struct Node *rn = ls[k]->lh_Head; rn->ln_Succ; rn = rn->ln_Succ)
                if (rn == &io->ios2_Req.io_Message.mn_Node) {
                    Remove(rn);
                    io->ios2_Req.io_Error = IOERR_ABORTED;
                    reply(io);
                    Enable();
                    return 0;
                }
        }
    }
    Enable();
    return 0;
}

/* bmhd.device's dev_init: the device in the system's list */
void net_install(volatile struct bmhd_shared *m)
{
    if (!m || m->net.magic != BMHD_NET_MAGIC) { ndbg("[UAENET] kein Netz vom Kern\n"); return; }
    APTR v[7] = { uns_open, uns_close, uns_expunge, uns_null, uns_beginio, uns_abortio, (APTR)-1 };
    struct NetDev *nd = (struct NetDev *)MakeLibrary((const APTR *)v, sizeof(struct NetDev));
    if (!nd) return;
    nd->lib.lib_Node.ln_Type = NT_DEVICE;
    nd->lib.lib_Node.ln_Name = "uaenet.device";
    nd->lib.lib_Flags = 6;
    nd->lib.lib_Version = 43;
    nd->lib.lib_Revision = 0;
    nd->lib.lib_IdString = "uaenet.device 43.0 (20.12.2026) Pi4000\r\n";
    nd->n = &m->net;
    nd->n->rx_tail = nd->n->rx_head;                 /* a reset: what waited is gone */
    for (int i = 0; i < 6; i++) nd->addr[i] = m->net.mac[i];
    new_list(&nd->openers); new_list(&nd->orphans); new_list(&nd->events);
    nd->online = 1;
    nd->vbl.is_Node.ln_Type = NT_INTERRUPT; nd->vbl.is_Node.ln_Pri = -20; nd->vbl.is_Node.ln_Name = "uaenet.device";
    nd->vbl.is_Data = nd; nd->vbl.is_Code = uns_irq;
    nd->ports = nd->vbl;
    nd->soft.is_Node.ln_Type = NT_INTERRUPT; nd->soft.is_Node.ln_Pri = 0; nd->soft.is_Node.ln_Name = "uaenet.device";
    nd->soft.is_Data = nd; nd->soft.is_Code = uns_soft;
    AddDevice(&nd->lib);
    ndbg("[UAENET] uaenet.device bereit (Einheit 0, WLAN des Pi)\n");
}
