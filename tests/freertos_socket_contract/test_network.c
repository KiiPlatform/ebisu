/* The suites' network, FreeRTOS-Plus-TCP's network interface as an
   application's own, and a reset of a connection on it. See test_network.h. */
#include <string.h>

#include <FreeRTOS.h>
#include <task.h>

#include <FreeRTOS_ARP.h>
#include <FreeRTOS_IP.h>
#include <FreeRTOS_IP_Private.h>
#include <FreeRTOS_Routing.h>
#include <FreeRTOS_Sockets.h>
#include <NetworkBufferManagement.h>
#include <NetworkInterface.h>

#include "test_network.h"

static NetworkInterface_t loopback;
static NetworkEndPoint_t loopback_end_point;
static NetworkInterface_t silent;
static NetworkEndPoint_t silent_end_point;

static BaseType_t initialise(NetworkInterface_t* interface)
{
    (void)interface;
    return pdTRUE;
}

static BaseType_t link_status(NetworkInterface_t* interface)
{
    (void)interface;
    return pdTRUE;
}

/* What the IP task gives the loopback comes back to it as received, sent to
   the end-point's own MAC address, whatever ARP said, and ARP's entry for the
   address it went to, or that an ARP request asks for, is the end-point's
   from then on: the IP task doesn't answer its own request as it comes back.
   FreeRTOS-Plus-TCP V4.2.6 asks ARP for the loopback's addresses, and its own
   loopback interface fills the entry with an address of nothing. V4.4.2 asks
   ARP for the sender of a packet it receives that it has no entry for, and
   keeps the packet until a reply comes. */
static BaseType_t loopback_output(NetworkInterface_t* interface,
        NetworkBufferDescriptor_t* const given, BaseType_t release_after_send)
{
    EthernetHeader_t* ethernet = (EthernetHeader_t*)given->pucEthernetBuffer;
    if (ethernet->usFrameType == ipARP_FRAME_TYPE) {
        const ARPPacket_t* arp = (const ARPPacket_t*)given->pucEthernetBuffer;
        if (arp->xARPHeader.usOperation == ipARP_REQUEST) {
            vARPRefreshCacheEntry(&loopback_end_point.xMACAddress,
                    arp->xARPHeader.ulTargetProtocolAddress, &loopback_end_point);
        }
    }
    NetworkBufferDescriptor_t* buffer = given;
    if (release_after_send == pdFALSE) {
        buffer = pxDuplicateNetworkBufferWithDescriptor(given, given->xDataLength);
        if (buffer == NULL) {
            return pdFALSE;
        }
        ethernet = (EthernetHeader_t*)buffer->pucEthernetBuffer;
    }
    memcpy(&ethernet->xDestinationAddress, &loopback_end_point.xMACAddress,
            sizeof(MACAddress_t));
    if (ethernet->usFrameType == ipIPv4_FRAME_TYPE) {
        const IPPacket_t* packet = (const IPPacket_t*)buffer->pucEthernetBuffer;
        vARPRefreshCacheEntry(&loopback_end_point.xMACAddress,
                packet->xIPHeader.ulDestinationIPAddress, &loopback_end_point);
    }
    buffer->pxInterface = interface;
    buffer->pxEndPoint = FreeRTOS_MatchingEndpoint(interface, buffer->pucEthernetBuffer);
    IPStackEvent_t event = { eNetworkRxEvent, buffer };
    if (buffer->pxEndPoint == NULL || xSendEventStructToIPTask(&event, 0) != pdPASS) {
        vReleaseNetworkBufferAndDescriptor(buffer);
    }
    return pdTRUE;
}

/* The silent interface drops all it is given. */
static BaseType_t silent_output(NetworkInterface_t* interface,
        NetworkBufferDescriptor_t* const buffer, BaseType_t release_after_send)
{
    (void)interface;
    if (release_after_send != pdFALSE) {
        vReleaseNetworkBufferAndDescriptor(buffer);
    }
    return pdTRUE;
}

static void add_interface(NetworkInterface_t* interface, const char* name,
        NetworkInterfaceOutputFunction_t output)
{
    memset(interface, 0, sizeof(*interface));
    interface->pcName = name;
    interface->pfInitialise = initialise;
    interface->pfOutput = output;
    interface->pfGetPhyLinkStatus = link_status;
    FreeRTOS_AddNetworkInterface(interface);
}

void test_network_add_interfaces(void)
{
    static const uint8_t lo_address[] = { 127, 0, 0, 1 };
    static const uint8_t lo_mask[] = { 255, 0, 0, 0 };
    static const uint8_t lo_mac[] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x01 };
    static const uint8_t silent_address[] = { 10, 255, 0, 1 };
    static const uint8_t silent_mask[] = { 255, 255, 255, 0 };
    static const uint8_t silent_mac[] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x02 };
    static const uint8_t none[] = { 0, 0, 0, 0 };
    add_interface(&loopback, "loopback", loopback_output);
    /* The name servers its lookups ask: the suites', on the loopback. */
    FreeRTOS_FillEndPoint(&loopback, &loopback_end_point, lo_address, lo_mask, none, lo_address,
            lo_mac);
    add_interface(&silent, "silent", silent_output);
    FreeRTOS_FillEndPoint(&silent, &silent_end_point, silent_address, silent_mask, none, none,
            silent_mac);
}

void test_network_end_point_up(struct xNetworkEndPoint* end_point)
{
    if (end_point == &loopback_end_point) {
        vARPRefreshCacheEntry(&loopback_end_point.xMACAddress,
                loopback_end_point.ipv4_settings.ulIPAddress, &loopback_end_point);
    }
}

BaseType_t test_reset_connection(Socket_t socket)
{
    const FreeRTOS_Socket_t* s = (const FreeRTOS_Socket_t*)socket;
    struct freertos_sockaddr local;
    struct freertos_sockaddr remote;
    /* What the socket sent the peer has had, 2 seconds at the most, for the
       reset to be where the peer's next byte would be. */
    for (int i = 0; i < 200 && FreeRTOS_outstanding(socket) > 0; ++i) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    const uint32_t sequence = s->u.xTCP.xTCPWindow.tx.ulCurrentSequenceNumber;
    const uint32_t acknowledged = s->u.xTCP.xTCPWindow.rx.ulCurrentSequenceNumber;
    (void)FreeRTOS_GetLocalAddress(socket, &local);
    if (FreeRTOS_GetRemoteAddress(socket, &remote) == 0) {
        (void)FreeRTOS_closesocket(socket);
        return pdFAIL;
    }
    /* The IP task closes it before it takes the reset, after it in its
       queue: the peer's reply to the reset, if any, finds no socket. */
    (void)FreeRTOS_closesocket(socket);

    const size_t length = ipSIZE_OF_ETH_HEADER + ipSIZE_OF_IPv4_HEADER + ipSIZE_OF_TCP_HEADER;
    NetworkBufferDescriptor_t* buffer = pxGetNetworkBufferWithDescriptor(length, portMAX_DELAY);
    if (buffer == NULL) {
        return pdFAIL;
    }
    TCPPacket_t* packet = (TCPPacket_t*)buffer->pucEthernetBuffer;
    memset(packet, 0, length);
    memcpy(&packet->xEthernetHeader.xDestinationAddress, &loopback_end_point.xMACAddress,
            sizeof(MACAddress_t));
    memcpy(&packet->xEthernetHeader.xSourceAddress, &loopback_end_point.xMACAddress,
            sizeof(MACAddress_t));
    packet->xEthernetHeader.usFrameType = ipIPv4_FRAME_TYPE;

    IPHeader_t* ip = &packet->xIPHeader;
    ip->ucVersionHeaderLength = ipIPV4_VERSION_HEADER_LENGTH_MIN;
    ip->usLength = FreeRTOS_htons(ipSIZE_OF_IPv4_HEADER + ipSIZE_OF_TCP_HEADER);
    ip->ucTimeToLive = ipconfigTCP_TIME_TO_LIVE;
    ip->ucProtocol = ipPROTOCOL_TCP;
    ip->ulSourceIPAddress = local.sin_address.ulIP_IPv4;
    ip->ulDestinationIPAddress = remote.sin_address.ulIP_IPv4;
    ip->usHeaderChecksum = 0;
    ip->usHeaderChecksum = usGenerateChecksum(0U, &ip->ucVersionHeaderLength,
            ipSIZE_OF_IPv4_HEADER);
    ip->usHeaderChecksum = (uint16_t)~FreeRTOS_htons(ip->usHeaderChecksum);

    TCPHeader_t* tcp = &packet->xTCPHeader;
    tcp->usSourcePort = local.sin_port;
    tcp->usDestinationPort = remote.sin_port;
    tcp->ulSequenceNumber = FreeRTOS_htonl(sequence);
    tcp->ulAckNr = FreeRTOS_htonl(acknowledged);
    tcp->ucTCPOffset = (uint8_t)(ipSIZE_OF_TCP_HEADER << 2);
    tcp->ucTCPFlags = tcpTCP_FLAG_RST | tcpTCP_FLAG_ACK;
    buffer->xDataLength = length;
    (void)usGenerateProtocolChecksum(buffer->pucEthernetBuffer, length, pdTRUE);

    buffer->pxInterface = &loopback;
    buffer->pxEndPoint = &loopback_end_point;
    IPStackEvent_t event = { eNetworkRxEvent, buffer };
    if (xSendEventStructToIPTask(&event, portMAX_DELAY) != pdPASS) {
        vReleaseNetworkBufferAndDescriptor(buffer);
        return pdFAIL;
    }
    return pdPASS;
}
