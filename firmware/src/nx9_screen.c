/* NX9: prueba de pantalla. Solo se ejecuta por orden Bluetooth, nunca al arrancar.
 * Patillas y niveles tomados del firmware original (ver PANTALLA.md).
 * Corre en la tarea de la aplicacion: si se cuelga, el watchdog reinicia el reloj. */
#include "rtl876x.h"
#include "rtl876x_pinmux.h"
#include "rtl876x_rcc.h"
#include "rtl876x_if8080.h"
#include "os_sched.h"
#include "nx9_screen.h"
#include "nx9_lcd_init.h"

#define LCD_RESET P0_3
#define LCD_LUZ   P1_2   /* nivel alto = encendida */

static uint8_t preparada;
static uint16_t corte0 = 0, corte1 = NX9_LADO - 1;     /* columnas en las que se dibuja */
static uint16_t fila0 = 0, fila1 = NX9_LADO - 1;       /* y filas */
/* tras el reposo profundo se pierde el bus, y no se da por buena la configuracion del panel */
static volatile uint8_t bus_perdido, panel_dudoso;
static void arrancar_bus(void);

static void salida(uint8_t pin, PAD_OUTPUT_VAL nivel)
{
    Pad_Config(pin, PAD_SW_MODE, PAD_IS_PWRON, PAD_PULL_NONE, PAD_OUT_ENABLE, nivel);
}

static void orden(uint8_t c)
{
    if (bus_perdido)       /* sin esto, escribir se quedaria esperando para siempre */
    {
        bus_perdido = 0;
        arrancar_bus();
    }
    IF8080_SetCS();
    __NOP();
    __NOP();
    IF8080_ResetCS();
    IF8080_SendCommand(c);
}

static void dato(uint8_t d)
{
    IF8080_SendData(&d, 1);
}

static void arrancar_bus(void)
{
    static const uint8_t bus[] = { P3_5, P0_1, P0_2, P0_4, P4_0, P4_1, P4_2, P4_3, /* D0..D7 */
                                   P3_2, P3_3, P3_4                                /* WR CS DCX */
                                 };
    for (uint32_t i = 0; i < sizeof(bus); i++)
    {
        Pad_Config(bus[i], PAD_PINMUX_MODE, PAD_IS_PWRON, PAD_PULL_NONE, PAD_OUT_ENABLE, PAD_OUT_LOW);
        Pinmux_Config(bus[i], IDLE_MODE);
    }

    RCC_PeriphClockCmd(APBPeriph_IF8080, APBPeriph_IF8080_CLOCK, DISABLE);
    RCC_PeriphClockCmd(APBPeriph_IF8080, APBPeriph_IF8080_CLOCK, ENABLE);
    IF8080_PinGroupConfig(IF8080_PinGroup_1);      /* 0x20000000, igual que el original */

    IF8080_InitTypeDef cfg;
    IF8080_StructInit(&cfg);                       /* modo manual, reloj /4 */
    IF8080_Init(&cfg);
    IF8080->CTRL0 |= BIT(0);                       /* habilitar */
}

static void reiniciar_controlador(void)
{
    salida(LCD_RESET, PAD_OUT_HIGH);
    os_delay(10);
    salida(LCD_RESET, PAD_OUT_LOW);
    os_delay(10);
    salida(LCD_RESET, PAD_OUT_HIGH);
    os_delay(50);
}

static void arrancar_controlador(void)
{
    reiniciar_controlador();

    for (uint32_t i = 0; i < sizeof(nx9_lcd_init);)
    {
        uint8_t c = nx9_lcd_init[i++];
        uint8_t n = nx9_lcd_init[i++];
        if (c == 0x00)
        {
            os_delay(n);
            continue;
        }
        orden(c);
        while (n--)
        {
            dato(nx9_lcd_init[i++]);
        }
    }
}

static void par(uint16_t v)
{
    dato(v >> 8);
    dato(v & 0xFF);
}

/* x0..x1, y0..y1 incluidos, ya validados */
static void rectangulo(uint16_t x0, uint16_t x1, uint16_t y0, uint16_t y1, uint8_t alto, uint8_t bajo)
{
    orden(0x2A);
    par(x0);
    par(x1);
    orden(0x2B);
    par(y0);
    par(y1);
    orden(0x2C);
    for (uint32_t i = (uint32_t)(x1 - x0 + 1) * (y1 - y0 + 1); i; i--)
    {
        dato(alto);
        dato(bajo);
    }
    IF8080_SetCS();
}

static void rellenar(uint8_t alto, uint8_t bajo)
{
    rectangulo(0, NX9_LADO - 1, 0, NX9_LADO - 1, alto, bajo);
}

void nx9_screen_light(uint8_t encendida)
{
    salida(LCD_LUZ, encendida ? PAD_OUT_HIGH : PAD_OUT_LOW);
}

void nx9_screen_sleep(void)
{
    if (!preparada) { return; }
    nx9_screen_light(0);
    orden(0x28);               /* pantalla apagada */
    orden(0x10);               /* reposo */
    IF8080_SetCS();
    os_delay(120);
}

void nx9_screen_wake(void)
{
    if (!preparada) { return; }
    if (panel_dudoso)
    {
        panel_dudoso = 0;
        arrancar_controlador();   /* reinicio completo: incluye salir del reposo */
        return;
    }
    orden(0x11);
    IF8080_SetCS();
    os_delay(120);
    orden(0x29);
    IF8080_SetCS();
}

/* deja las lineas del bus en reposo antes de que el chip se duerma */
void nx9_screen_before_dlps(void)
{
    static const uint8_t altas[] = { P3_2, P3_3, P3_4 };                       /* WR CS DCX */
    static const uint8_t bajas[] = { P3_5, P0_1, P0_2, P0_4, P4_0, P4_1, P4_2, P4_3 };
    if (!preparada) { return; }
    for (uint32_t i = 0; i < sizeof(altas); i++) { salida(altas[i], PAD_OUT_HIGH); }
    for (uint32_t i = 0; i < sizeof(bajas); i++) { salida(bajas[i], PAD_OUT_LOW); }
    bus_perdido = 1;
    panel_dudoso = 1;
}

uint8_t nx9_screen_ready(void)
{
    return preparada;
}

/* La pantalla ignora zonas de una linea: solo se usan bloques alineados de 2 en 2 */
static void ventana(uint16_t x0, uint16_t x1, uint16_t y0, uint16_t y1)
{
    orden(0x2A);
    par(x0);
    par(x1);
    orden(0x2B);
    par(y0);
    par(y1);
    orden(0x2C);
}

void nx9_screen_fill(uint16_t x0, uint16_t x1, uint16_t y0, uint16_t y1, uint16_t color)
{
    if (preparada && x0 <= x1 && x1 < NX9_LADO && y0 <= y1 && y1 < NX9_LADO)
    {
        x0 &= ~1;
        x1 |= 1;
        if (x0 < corte0) { x0 = corte0; }
        if (x1 > corte1) { x1 = corte1; }
        y0 &= ~1;
        y1 |= 1;
        if (y0 < fila0) { y0 = fila0; }
        if (y1 > fila1) { y1 = fila1; }
        if (x0 <= x1 && y0 <= y1) { rectangulo(x0, x1, y0, y1, color >> 8, color & 0xFF); }
    }
}

/* x0 par y x1 impar, para respetar los bloques de 2 en 2 */
void nx9_screen_clip(uint16_t x0, uint16_t x1)
{
    corte0 = x0 & ~1;
    corte1 = x1 < NX9_LADO ? x1 | 1 : NX9_LADO - 1;
}

void nx9_screen_clip_rows(uint16_t y0, uint16_t y1)
{
    fila0 = y0 & ~1;
    fila1 = y1 < NX9_LADO ? y1 | 1 : NX9_LADO - 1;
}

/* punto redondo de diametro n con fondo negro, enviado como un solo bloque */
void nx9_screen_dot(uint16_t x, uint16_t y, uint8_t n, uint16_t color)
{
    if (!preparada || n == 0 || x + n > NX9_LADO || y + n > NX9_LADO) { return; }
    uint16_t x0 = x & ~1, x1 = (x + n - 1) | 1;
    uint16_t y0 = y & ~1, y1 = (y + n - 1) | 1;
    if (x0 < corte0) { x0 = corte0; }
    if (x1 > corte1) { x1 = corte1; }
    if (y0 < fila0) { y0 = fila0; }
    if (y1 > fila1) { y1 = fila1; }
    if (x0 > x1 || y0 > y1) { return; }
    ventana(x0, x1, y0, y1);
    for (int py = y0; py <= y1; py++)
    {
        for (int px = x0; px <= x1; px++)
        {
            int dx = 2 * (px - x) + 1 - n, dy = 2 * (py - y) + 1 - n;
            uint16_t c = dx * dx + dy * dy <= n * n ? color : 0;
            par(c);
        }
    }
    IF8080_SetCS();
}

/* icono de 15x7 puntos pequenos (2x2 cada 3 pixeles), enviado de una vez: 44x20 desde (x, y) pares.
 * 'encima' tapa a 'base'; en ambos el bit 14 es la columna izquierda. */
void nx9_screen_icon(uint16_t x, uint16_t y, const uint16_t *base, uint16_t color_base,
                     const uint16_t *encima, uint16_t color_encima)
{
    if (!preparada || (x & 1) || (y & 1) || x + 44 > NX9_LADO || y + 20 > NX9_LADO) { return; }
    int desde = x < corte0 ? corte0 - x : 0;
    int hasta = x + 43 > corte1 ? corte1 - x : 43;
    int arriba = y < fila0 ? fila0 - y : 0;
    int abajo = y + 19 > fila1 ? fila1 - y : 19;
    if (desde > hasta || arriba > abajo) { return; }
    ventana(x + desde, x + hasta, y + arriba, y + abajo);
    for (int py = arriba; py <= abajo; py++)
    {
        for (int px = desde; px <= hasta; px++)
        {
            uint16_t c = 0;
            if (px % 3 < 2 && py % 3 < 2)
            {
                uint16_t bit = 0x4000 >> (px / 3);
                if (encima[py / 3] & bit) { c = color_encima; }
                else if (base[py / 3] & bit) { c = color_base; }
            }
            par(c);
        }
    }
    IF8080_SetCS();
}

/* datos: x0 x1 y0 y1 (16 bits, byte alto primero) y color */
uint8_t nx9_screen_rect(const uint8_t *p)
{
    uint16_t x0 = p[0] << 8 | p[1], x1 = p[2] << 8 | p[3];
    uint16_t y0 = p[4] << 8 | p[5], y1 = p[6] << 8 | p[7];
    if (x0 > x1 || x1 >= NX9_LADO || y0 > y1 || y1 >= NX9_LADO) { return 1; }
    if (!preparada) { return 2; }
    rectangulo(x0, x1, y0, y1, p[8], p[9]);
    return 0;
}

/* una orden suelta al controlador: orden y sus datos */
uint8_t nx9_screen_cmd(const uint8_t *p, uint16_t n)
{
    if (!preparada) { return 2; }
    orden(p[0]);
    for (uint16_t i = 1; i < n; i++)
    {
        dato(p[i]);
    }
    IF8080_SetCS();
    return 0;
}

uint8_t nx9_screen(uint8_t paso, uint8_t color_alto, uint8_t color_bajo)
{
    switch (paso)
    {
    case 0:
        salida(LCD_LUZ, PAD_OUT_LOW);
        return 0;
    case 1:
        salida(LCD_LUZ, PAD_OUT_LOW);
        bus_perdido = 0;
        panel_dudoso = 0;
        arrancar_bus();
        arrancar_controlador();
        rellenar(color_alto, color_bajo);
        preparada = 1;
        return 0;
    case 2:
        if (!preparada) { return 2; }
        salida(LCD_LUZ, PAD_OUT_HIGH);
        return 0;
    case 3:
        if (!preparada) { return 2; }
        rellenar(color_alto, color_bajo);
        return 0;
    case 6:   /* solo bus y reinicio, sin secuencia: para probar otras */
        salida(LCD_LUZ, PAD_OUT_LOW);
        arrancar_bus();
        reiniciar_controlador();
        preparada = 1;
        return 0;
    default:
        return 1;
    }
}
