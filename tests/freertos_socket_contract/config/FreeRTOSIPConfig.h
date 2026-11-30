#ifndef EBISU_SOCKET_CONTRACT_IP_CONFIG_H
#define EBISU_SOCKET_CONTRACT_IP_CONFIG_H

/* FreeRTOS-Plus-TCP for the suites, on test_network.c's network:
   tests/freertos_tcp's, as the sample has it, with what follows. FreeRTOS is
   tests/freertos_tcp's too, its config/FreeRTOSConfig.h. */
#include "../../freertos_tcp/config/FreeRTOSIPConfig.h"

/* The end-points' addresses are test_network.c's. */
#undef ipconfigUSE_DHCP
#define ipconfigUSE_DHCP 0
/* Twice tests/freertos_tcp's: the suites' connections have both their ends
   on the board. */
#undef ipconfigNUM_NETWORK_BUFFER_DESCRIPTORS
#define ipconfigNUM_NETWORK_BUFFER_DESCRIPTORS 120
/* What the suite waits with, as its peers wait for their sockets. */
#define ipconfigSUPPORT_SELECT_FUNCTION 1
/* Windows of their own, so that what one end sends whole the other has room
   for as it reads, and the suite's sends of 256 KB go through. */
#define ipconfigUSE_TCP_WIN 1
/* A peer that closes without being asked, in the suite, sends its FIN as its
   close says. */
#define ipconfigTCP_KEEP_ALIVE 0

#endif /* EBISU_SOCKET_CONTRACT_IP_CONFIG_H */
