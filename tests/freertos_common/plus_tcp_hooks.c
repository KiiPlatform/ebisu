/* FreeRTOS-Plus-TCP's hooks of the application's, for the firmwares of the
   tests that have it: random numbers from the board's entropy, as the
   sample's, and no name LLMNR asks of the board's. Each firmware has its own
   network event hook. */
#include <stdint.h>

#include <FreeRTOS.h>
#include <FreeRTOS_IP.h>

#include "board.h"

#if ipconfigUSE_LLMNR != 0
BaseType_t xApplicationDNSQueryHook_Multi(struct xNetworkEndPoint* end_point, const char* name)
{
    (void)end_point;
    (void)name;
    return pdFALSE;
}
#endif

BaseType_t xApplicationGetRandomNumber(uint32_t* number)
{
    return board_entropy((unsigned char*)number, sizeof(*number)) == 0 ? pdTRUE : pdFALSE;
}

uint32_t ulApplicationGetNextSequenceNumber(uint32_t source_address,
        uint16_t source_port, uint32_t destination_address, uint16_t destination_port)
{
    (void)source_address;
    (void)source_port;
    (void)destination_address;
    (void)destination_port;
    uint32_t number = 0;
    return board_entropy((unsigned char*)&number, sizeof(number)) == 0 ? number : 0;
}
