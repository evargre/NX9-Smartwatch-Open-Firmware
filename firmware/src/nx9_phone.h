#ifndef NX9_PHONE_H
#define NX9_PHONE_H
#include <stdint.h>
void nx9_phone_rx(const uint8_t *datos, uint16_t n);   /* bytes recibidos del movil */
void nx9_phone_reject(void);                           /* pide al movil que cuelgue */
#endif
