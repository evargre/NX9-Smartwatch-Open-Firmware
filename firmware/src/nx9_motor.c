/* NX9: motor de vibracion en P0_0 (PWM del temporizador 2, como el firmware original; a nivel bajo parado).
 * No se toca hasta que se pide. */
#include "rtl876x.h"
#include "rtl876x_pinmux.h"
#include "rtl876x_rcc.h"
#include "rtl876x_tim.h"
#include "os_timer.h"
#include "os_sched.h"
#include "nx9_motor.h"

#define MOTOR    P0_0
#define PAUSA_MS 150

static void *timer;
static volatile uint8_t quedan;      /* pulsos pendientes, contando el actual */
static volatile uint8_t sonando;     /* 1 = motor en marcha */
static uint8_t potencia;
static uint16_t pulso;
static uint64_t limite_ms;

static void parar_motor(void)
{
    TIM_Cmd(TIM2, DISABLE);
    Pad_Config(MOTOR, PAD_SW_MODE, PAD_IS_PWRON, PAD_PULL_DOWN, PAD_OUT_ENABLE, PAD_OUT_LOW);
    sonando = 0;
}

static void arrancar_motor(void)
{
    RCC_PeriphClockCmd(APBPeriph_TIMER, APBPeriph_TIMER_CLOCK, ENABLE);
    TIM_Cmd(TIM2, DISABLE);
    TIM_TimeBaseInitTypeDef cfg;
    TIM_StructInit(&cfg);
    cfg.TIM_SOURCE_DIV = TIM_CLOCK_DIVIDER_40;       /* 1 MHz: periodo de 2000 = 500 Hz */
    cfg.TIM_SOURCE_DIV_En = ENABLE;
    cfg.TIM_Mode = TIM_Mode_UserDefine;
    cfg.TIM_PWM_En = PWM_ENABLE;
    cfg.TIM_PWM_High_Count = potencia * 20 - 1;
    cfg.TIM_PWM_Low_Count = (100 - potencia) * 20 - 1;
    TIM_TimeBaseInit(TIM2, &cfg);
    Pinmux_Config(MOTOR, timer_pwm2);
    Pad_Config(MOTOR, PAD_PINMUX_MODE, PAD_IS_PWRON, PAD_PULL_NONE, PAD_OUT_ENABLE, PAD_OUT_LOW);
    TIM_Cmd(TIM2, ENABLE);
    sonando = 1;
}

static void terminar(void)
{
    quedan = 0;
    parar_motor();
}

/* alterna pulso y pausa; si el temporizador falla, el motor queda apagado */
static void siguiente(void *p)
{
    (void)p;
    if (!quedan) { return; }
    if (sonando)
    {
        parar_motor();
        if (--quedan && !os_timer_restart(&timer, PAUSA_MS)) { terminar(); }
    }
    else
    {
        arrancar_motor();
        if (!os_timer_restart(&timer, pulso)) { terminar(); }
    }
}

uint8_t nx9_motor_buzz(uint8_t fuerza, uint16_t ms, uint8_t veces)
{
    if (veces == 0)
    {
        if (quedan) { terminar(); }
        return 0;
    }
    if (fuerza < 20 || fuerza > 90 || ms < 10 || ms > 1000 || veces > 10) { return 1; }
    if (timer == 0 && !os_timer_create(&timer, "motor", 2, ms, false, siguiente)) { return 3; }
    potencia = fuerza;
    pulso = ms;
    quedan = veces;
    limite_ms = os_sys_time_get() + (uint64_t)veces * (ms + PAUSA_MS) + 500;
    arrancar_motor();
    if (!os_timer_restart(&timer, pulso))
    {
        terminar();
        return 3;
    }
    return 0;
}

uint8_t nx9_motor_busy(void)
{
    return quedan != 0;
}

void nx9_motor_check(void)
{
    if (quedan && os_sys_time_get() > limite_ms) { terminar(); }
}
