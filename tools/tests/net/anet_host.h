/* host stand-ins for the bits of lwIP bm_anet.c uses (tools/tests/net) */
#include <stdio.h>
#include <stdlib.h>
#include <arpa/inet.h>
#define kprintf printf
typedef uint16_t u16_t;
typedef int8_t err_t;
typedef struct { uint32_t addr; } ip4_addr_t;
typedef ip4_addr_t ip_addr_t;
struct pbuf { void *payload; u16_t len, tot_len; };
struct netif { err_t (*output)(struct netif *, struct pbuf *, const ip4_addr_t *); ip4_addr_t ip; };
#define PBUF_IP 0
#define PBUF_RAM 0
#define netif_ip4_addr(n) (&(n)->ip)
#define ip4_addr_get_u32(a) ((a)->addr)
#define ip4_addr_set_u32(a, v) ((a)->addr = (v))
#define ip_2_ip4(a) (a)
#define ip_addr_isany(a) ((a)->addr == 0)
#define lwip_ntohl ntohl
#define lwip_htonl htonl
struct pbuf *pbuf_alloc(int layer, u16_t len, int type);
void pbuf_take(struct pbuf *p, const void *d, u16_t n);
void pbuf_free(struct pbuf *p);
const ip_addr_t *dns_getserver(int i);
