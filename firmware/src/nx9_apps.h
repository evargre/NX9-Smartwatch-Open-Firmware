/* NX9: pantallas que se recorren deslizando (0 esfera, 1 cronometro, 2 temporizador). */
#ifndef NX9_APPS_H
#define NX9_APPS_H
#include <stdint.h>
uint8_t nx9_apps_page(void);       /* 0 = esfera, la pinta el reloj */
void nx9_apps_paint(void);         /* pinta entera la pantalla actual (sobre negro) */
void nx9_apps_update(void);        /* refresca lo que cambia */
uint8_t nx9_apps_touch(void);      /* mira el tactil: 0 nada | 1 se ha usado | 2 pantalla siguiente | 3 anterior
 * | 4 deslizar hacia arriba en la esfera | 5 hacia abajo */
uint8_t nx9_apps_running(void);    /* la pantalla actual esta contando */
uint8_t nx9_apps_timing(void);     /* hay un temporizador en marcha */
uint8_t nx9_apps_expired(void);    /* el temporizador ha llegado a cero y falta avisar */
void nx9_apps_ring(void);          /* empieza el aviso */
uint8_t nx9_apps_ringing(void);
void nx9_apps_ring_second(void);   /* cada segundo mientras suena */
void nx9_apps_ring_stop(void);
void nx9_apps_screen_off(void);    /* al apagar: vuelve a la esfera si no hay nada contando */
void nx9_apps_home(void);          /* vuelve a la esfera y calla (sin borrar lo que cuenta) */
#endif
