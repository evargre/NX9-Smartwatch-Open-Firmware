#ifndef NX9_SCREEN_H
#define NX9_SCREEN_H
#include <stdint.h>
#define NX9_OP_SCREEN 0x1D
#define NX9_LADO      360
/* paso 4: rectangulo, 10 bytes mas: x0 x1 y0 y1 color */
uint8_t nx9_screen_rect(const uint8_t *datos);
/* para el dibujo propio del firmware */
uint8_t nx9_screen_ready(void);
void nx9_screen_light(uint8_t encendida);
void nx9_screen_sleep(void);   /* luz apagada y controlador en reposo */
void nx9_screen_wake(void);    /* sale del reposo; la luz se enciende aparte */
void nx9_screen_before_dlps(void);
void nx9_screen_dot(uint16_t x, uint16_t y, uint8_t n, uint16_t color);
void nx9_screen_clip(uint16_t x0, uint16_t x1);   /* limita el dibujo a esas columnas */
void nx9_screen_clip_rows(uint16_t y0, uint16_t y1);  /* y a esas filas */
void nx9_screen_fill(uint16_t x0, uint16_t x1, uint16_t y0, uint16_t y1, uint16_t color);
/* paso 5: orden suelta | paso 6: reiniciar sin secuencia */
uint8_t nx9_screen_cmd(const uint8_t *orden_y_datos, uint16_t n);
/* paso 0: apagar luz | 1: arrancar controlador y rellenar (sin luz) | 2: encender luz | 3: rellenar
   devuelve 0 = hecho, 1 = orden no valida, 2 = falta el paso 1 */
uint8_t nx9_screen(uint8_t paso, uint8_t color_alto, uint8_t color_bajo);
void nx9_screen_icon(uint16_t x, uint16_t y, const uint16_t *base, uint16_t color_base,
                     const uint16_t *encima, uint16_t color_encima);
#endif
