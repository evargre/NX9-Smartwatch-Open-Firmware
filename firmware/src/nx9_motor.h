#ifndef NX9_MOTOR_H
#define NX9_MOTOR_H
#include <stdint.h>
/* fuerza 20..90 (%), pulso en ms (max 1000), veces 1..10. veces = 0 para parar. No bloquea. */
uint8_t nx9_motor_buzz(uint8_t fuerza, uint16_t ms, uint8_t veces);
uint8_t nx9_motor_busy(void);
void nx9_motor_check(void);     /* red de seguridad: apaga si se paso de tiempo */
#endif
