// What the lwIP port's tests take of lwIP besides lwIP itself: an interface
// that drops all it is given, on 10.255.0.1/24, for an address that doesn't
// answer, and the name they look up, server.test, the loopback's, in lwIP's
// local host list. lwip_test_main.cpp adds them once it has started lwIP, and
// so does tests/esp32/lwip, on ESP-IDF's lwIP. See README.md.

#include "lwip_test.h"

namespace {

struct netif silent_netif;

#if LWIP_VERSION_MAJOR < 2
// lwIP 1.4's output takes the address as non-const.
err_t drop(struct netif* netif, struct pbuf* p, ip4_addr_t* addr)
#else
err_t drop(struct netif* netif, struct pbuf* p, const ip4_addr_t* addr)
#endif
{
    (void)netif;
    (void)p;
    (void)addr;
    return ERR_OK;
}

#if LWIP_IPV6
err_t drop6(struct netif* netif, struct pbuf* p, const ip6_addr_t* addr)
{
    (void)netif;
    (void)p;
    (void)addr;
    return ERR_OK;
}
#endif

err_t silent_init(struct netif* netif)
{
    netif->name[0] = 's';
    netif->name[1] = 'i';
    netif->mtu = 1500;
    netif->output = drop;
#if LWIP_IPV6
    netif->output_ip6 = drop6;
#endif
    return ERR_OK;
}

}

void lwip_test_add_interfaces()
{
    LOCK_TCPIP_CORE();
    ip4_addr_t addr;
    ip4_addr_t mask;
    ip4_addr_t gw;
    IP4_ADDR(&addr, 10, 255, 0, 1);
    IP4_ADDR(&mask, 255, 255, 255, 0);
    IP4_ADDR(&gw, 0, 0, 0, 0);
    netif_add(&silent_netif, &addr, &mask, &gw, nullptr, silent_init, tcpip_input);
    netif_set_up(&silent_netif);
    netif_set_link_up(&silent_netif);
    ip_addr_t loopback;
    ipaddr_aton("127.0.0.1", &loopback);
    dns_local_addhost("server.test", &loopback);
    UNLOCK_TCPIP_CORE();
}
