#ifndef NX9_BATTERY_H
#define NX9_BATTERY_H
#include <stdint.h>
uint16_t nx9_battery_mv(void);              /* 0 si no se pudo medir */
uint8_t nx9_battery_percent(uint16_t mv, uint8_t cargando);
uint8_t nx9_battery_charging(void);         /* 1 en el cargador */
uint8_t nx9_battery_probe(void);            /* patilla del cargador: bit0 nivel con tiron abajo, bit1 con tiron arriba */
#endif
