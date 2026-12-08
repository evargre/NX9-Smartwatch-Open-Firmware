/* NX9: tactil (probable CST816). Nada se toca hasta que se pide por Bluetooth. */
#ifndef NX9_TOUCH_H
#define NX9_TOUCH_H
#include <stdint.h>
#define NX9_TOUCH_MAX 12
/* 0 bien | 1 parametros | 2 el chip no contesta | 3 linea de datos atascada */
void nx9_touch_reset(void);
uint8_t nx9_touch_read(uint8_t reg, uint8_t *out, uint8_t n);
uint8_t nx9_touch_int(void);      /* nivel de la patilla de aviso */
#endif
