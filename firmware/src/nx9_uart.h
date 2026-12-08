#ifndef NX9_UART_H
#define NX9_UART_H
#include <stdint.h>
#include "profile_server.h"
T_SERVER_ID nx9_uart_add(void);                    /* servicio "Nordic UART", el que usa Gadgetbridge */
void nx9_uart_send(const char *texto);             /* al movil, en trozos de 20 bytes */
uint8_t nx9_uart_conn(void);                       /* conexion del ultimo mensaje recibido */
#endif
