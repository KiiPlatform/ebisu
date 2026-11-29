/* The suites' network on FreeRTOS-Plus-TCP: two interfaces of their own, as
   an application's network interface, which CMakeLists.txt builds as
   FreeRTOS-Plus-TCP's freertos_plus_tcp_network_if.

   - A loopback, at 127.0.0.1, which the suites' peers and name servers are
     on, and whose end-point asks 127.0.0.1 for names.
   - One that drops all it is given, at 10.255.0.1/24, for a host that doesn't
     answer, 10.255.0.2: FreeRTOS-Plus-TCP resets a connection to a listener
     whose queue is full rather than leave it unanswered.

   And a reset of a connection, which FreeRTOS-Plus-TCP's close doesn't send:
   its close of a connection just ends it at this end, and the other end
   learns only from a segment it sends next. */
#ifndef EBISU_TEST_NETWORK_H
#define EBISU_TEST_NETWORK_H

#include <FreeRTOS.h>
#include <FreeRTOS_IP.h>
#include <FreeRTOS_Sockets.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Adds the interfaces and their end-points, before FreeRTOS_IPInit_Multi(). */
void test_network_add_interfaces(void);

/* For vApplicationIPNetworkEventHook_Multi(), in the IP task, as an end-point
   comes up: ARP's entry for the loopback's address is its end-point's before
   anything is sent there. FreeRTOS-Plus-TCP V4.2.6 sends an ARP request in
   place of a UDP datagram to an address ARP has no entry for, and the
   datagram is lost. */
void test_network_end_point_up(struct xNetworkEndPoint* end_point);

/* Closes socket, one of a connection on the loopback, and sends its peer a
   reset of it, made as FreeRTOS-Plus-TCP makes those it answers with, where
   the peer's next byte from socket would be, and given to the IP task as the
   loopback gives it what it receives. Whether the reset was sent. */
BaseType_t test_reset_connection(Socket_t socket);

#ifdef __cplusplus
}
#endif

#endif /* EBISU_TEST_NETWORK_H */
