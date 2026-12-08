#ifndef NX9_CLOCK_H
#define NX9_CLOCK_H
#include <stdint.h>
/* paso 7: poner en hora. datos: anio-2000, mes, dia, hora, minuto, segundo */
uint8_t nx9_clock_adjust(const uint8_t *p);        /* hora del movil; arranca la esfera si hace falta */
void nx9_clock_call(const char *quien);            /* llamada entrante: pantalla y vibracion */
void nx9_clock_call_end(void);
uint8_t nx9_clock_pair_code(uint32_t codigo);      /* 1 si se admite emparejar: muestra el codigo */
void nx9_clock_pair_done(uint8_t bien);
uint8_t nx9_clock_pad(uint8_t segundos);           /* pizarra de prueba del tactil; 0 la cierra */
uint8_t nx9_clock_set(const uint8_t *datos);
/* texto centrado de puntos, y el dibujo (7 filas de 5) de una letra o cifra */
void nx9_clock_text(const char *s, uint8_t sep, uint8_t n, uint16_t y);
const uint8_t *nx9_clock_glyph(char c);
/* deja de manejar pantalla y botones (la hora sigue contando). despertar: sacar la pantalla del reposo */
void nx9_clock_release(uint8_t despertar);
uint8_t nx9_clock_active(void);
uint8_t nx9_clock_sleepable(void);   /* manejando la pantalla y apagada */
void nx9_clock_screen(uint8_t encendida);
void nx9_clock_timeout(uint8_t segundos);   /* apagado solo; 0 = nunca */
void nx9_clock_state(uint8_t *out);         /* 13 bytes: boton1, boton2, encendida, h, m, s, reposo, despertares (4), avisos, pulsaciones */
void nx9_clock_tick(void);   /* desde la tarea de la aplicacion */
#define NX9_CLOCK_MSG 0x4E58 /* subtipo de IO_MSG_TYPE_TIMER */
#endif
