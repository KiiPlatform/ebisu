#ifndef FREERTOS_IP_CONFIG_H
#define FREERTOS_IP_CONFIG_H

/* FreeRTOS-Plus-TCP for the socket's tests, as the sample has it: IPv4, an
   address from DHCP, DNS, and TCP, and IPv6 and LLMNR where the tests are
   built with EBISU_TEST_IPV6, for their code to be built and the tests run
   with it.
   What is not set here has the default of FreeRTOSIPConfigDefaults.h. See
   https://www.freertos.org/FreeRTOS-Plus/FreeRTOS_Plus_TCP/TCP_IP_Configuration.html */

#define ipconfigBYTE_ORDER pdFREERTOS_LITTLE_ENDIAN

#define ipconfigUSE_IPv4 1
#ifndef ipconfigUSE_IPv6
#define ipconfigUSE_IPv6 0
#endif
#define ipconfigUSE_DHCP 0
#define ipconfigUSE_DHCP_HOOK 0
#define ipconfigUSE_DNS 1
#define ipconfigUSE_DNS_CACHE 1
#if ipconfigUSE_IPv6 != 0
/* A name without a dot is one FreeRTOS-Plus-TCP asks LLMNR of, if it is on,
   rather than the name servers, and fails to look up at once otherwise: an
   IPv6 address as written is one. With it, the tests see whether the socket
   looks one up. */
#define ipconfigUSE_LLMNR 1
#endif
#define ipconfigDNS_CACHE_ENTRIES 4
/* Name servers for each end-point: 3, not 2, for the tests to see the DNS
   client skip one of 0 between two others. */
#define ipconfigENDPOINT_DNS_ADDRESS_COUNT 3
/* ipconfigDNS_CACHE_NAME_LENGTH stays at its default, the longest name DNS
   has: it bounds every name in a reply, those a CNAME leads to included, and
   one too long fails the lookup. Kii Cloud's MQTT host is a CNAME of a load
   balancer's name of 69 characters. */
#define ipconfigUSE_TCP 1

/* vApplicationIPNetworkEventHook_Multi() tells the application the network is
   up. */
#define ipconfigUSE_NETWORK_EVENT_HOOK 1

/* Above the tasks that use it. */
#define ipconfigIP_TASK_PRIORITY (configMAX_PRIORITIES - 2)
#define ipconfigIP_TASK_STACK_SIZE_WORDS (configMINIMAL_STACK_SIZE * 4)

/* The LAN9118 driver copies frames to and from the stack's buffers, which
   BufferAllocation_2.c allocates as needed. */
#define ipconfigNUM_NETWORK_BUFFER_DESCRIPTORS 120
/* What the suite waits with, as its peers wait for their sockets. */
#define ipconfigSUPPORT_SELECT_FUNCTION 1
/* Windows of their own, so that what one end sends whole the other has room
   for as it reads, and the suite's sends of 256 KB go through. */
#define ipconfigUSE_TCP_WIN 1
/* A peer that closes without being asked, in the suite, sends its FIN as its
   close says. */
#define ipconfigTCP_KEEP_ALIVE 0
#define ipconfigEVENT_QUEUE_LENGTH (ipconfigNUM_NETWORK_BUFFER_DESCRIPTORS + 5)
#define ipconfigNETWORK_MTU 1500
/* The 32-bit fields of the IP header aligned. */
#define ipconfigPACKET_FILLER_SIZE 2

/* The driver offloads neither checking checksums nor filtering frames: the
   stack does both. */
#define ipconfigDRIVER_INCLUDED_RX_IP_CHECKSUM 0
#define ipconfigETHERNET_DRIVER_FILTERS_FRAME_TYPES 0

#endif /* FREERTOS_IP_CONFIG_H */
