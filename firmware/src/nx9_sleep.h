#ifndef NX9_SLEEP_H
#define NX9_SLEEP_H
#include <stdint.h>
/* minutos: 0 = no dormir | 1..254 = a prueba ese tiempo | 255 = hasta el proximo reinicio */
void nx9_sleep_allow(uint8_t minutos);
uint8_t nx9_sleep_allowed(void);     /* comprueba tambien si vencio la prueba */
uint8_t nx9_sleep_button(void);      /* 1 si al despertar habia una pulsacion nueva (se borra al leer) */
void nx9_sleep_seen(uint8_t pulsados); /* lo ultimo leido despierto, para no contar dos veces */
uint32_t nx9_sleep_count(void);      /* veces que ha despertado */
uint8_t nx9_sleep_connected(void);
void nx9_sleep_link(uint8_t minutos);  /* dormir tambien conectado: 0 no | 1..254 a prueba | 255 siempre */
uint8_t nx9_sleep_link_ok(void);       /* 1 si el estado del Bluetooth deja dormir */
void nx9_sleep_relax(uint8_t conn_id); /* pide al movil que consulte menos a menudo */
uint8_t nx9_bt_state(void);          /* 0 sin Bluetooth, 1 buscando, 2 conectado */
void nx9_sleep_diag(uint8_t *out);   /* 3 bytes: salidas de reposo, pulsaciones vistas al salir, 0 */
#endif
