/* NX9: tactil por un bus I2C manejado a mano, con las patillas del firmware original:
 * datos P2_1, reloj P2_4, reinicio P2_0, aviso P3_0. Direccion 0x15.
 * La linea de datos nunca se fuerza a nivel alto: se suelta y la sube la resistencia.
 * Las patillas se preparan en cada lectura porque el reposo profundo borra esa configuracion. */
#include "rtl876x.h"
#include "rtl876x_pinmux.h"
#include "rtl876x_rcc.h"
#include "rtl876x_gpio.h"
#include "os_sched.h"
#include "nx9_touch.h"

#define SDA   P2_1
#define SCL   P2_4
#define RESET P2_0
#define AVISO P3_0
#define DIR   0x15

static uint32_t m_sda, m_scl;

static void pausa(void)
{
    for (volatile int i = 0; i < 40; i++) { }
}

static void sda(int alto)
{
    if (alto) { GPIO->DATADIR &= ~m_sda; }                              /* soltar */
    else { GPIO->DATAOUT &= ~m_sda; GPIO->DATADIR |= m_sda; }           /* tirar abajo */
    pausa();
}

static void scl(int alto)
{
    if (alto) { GPIO_SetBits(m_scl); }
    else { GPIO_ResetBits(m_scl); }
    pausa();
}

static uint8_t leer_sda(void)
{
    return (GPIO->DATAIN & m_sda) != 0;
}

static void entrada(uint8_t pin)
{
    GPIO_InitTypeDef g;
    Pinmux_Config(pin, DWGPIO);
    Pad_Config(pin, PAD_PINMUX_MODE, PAD_IS_PWRON, PAD_PULL_UP, PAD_OUT_DISABLE, PAD_OUT_HIGH);
    GPIO_StructInit(&g);
    g.GPIO_Pin = GPIO_GetPin(pin);
    g.GPIO_Mode = GPIO_Mode_IN;
    GPIO_Init(&g);
}

static void preparar(void)
{
    GPIO_InitTypeDef g;
    RCC_PeriphClockCmd(APBPeriph_GPIO, APBPeriph_GPIO_CLOCK, ENABLE);
    m_sda = GPIO_GetPin(SDA);
    m_scl = GPIO_GetPin(SCL);
    entrada(SDA);
    Pad_Config(SDA, PAD_PINMUX_MODE, PAD_IS_PWRON, PAD_PULL_UP, PAD_OUT_ENABLE, PAD_OUT_HIGH);

    GPIO_StructInit(&g);
    g.GPIO_Pin = m_scl;
    g.GPIO_Mode = GPIO_Mode_OUT;
    GPIO_SetBits(m_scl);
    GPIO_Init(&g);
    Pinmux_Config(SCL, DWGPIO);
    Pad_Config(SCL, PAD_PINMUX_MODE, PAD_IS_PWRON, PAD_PULL_NONE, PAD_OUT_ENABLE, PAD_OUT_HIGH);
}

/* deja las lineas en reposo sin depender del periferico */
static void soltar(void)
{
    Pad_Config(SDA, PAD_SW_MODE, PAD_IS_PWRON, PAD_PULL_UP, PAD_OUT_DISABLE, PAD_OUT_HIGH);
    Pad_Config(SCL, PAD_SW_MODE, PAD_IS_PWRON, PAD_PULL_NONE, PAD_OUT_ENABLE, PAD_OUT_HIGH);
}

static void inicio(void)
{
    sda(1);
    scl(1);
    sda(0);
    scl(0);
}

static void fin(void)
{
    sda(0);
    scl(1);
    sda(1);
}

/* devuelve 1 si el chip confirma */
static uint8_t escribir(uint8_t b)
{
    for (uint8_t m = 0x80; m; m >>= 1)
    {
        sda(b & m);
        scl(1);
        scl(0);
    }
    sda(1);
    scl(1);
    uint8_t ok = !leer_sda();
    scl(0);
    return ok;
}

static uint8_t recibir(uint8_t quedan_mas)
{
    uint8_t b = 0;
    sda(1);
    for (int i = 0; i < 8; i++)
    {
        scl(1);
        b = b << 1 | leer_sda();
        scl(0);
    }
    sda(!quedan_mas);
    scl(1);
    scl(0);
    return b;
}

void nx9_touch_reset(void)
{
    Pad_Config(RESET, PAD_SW_MODE, PAD_IS_PWRON, PAD_PULL_NONE, PAD_OUT_ENABLE, PAD_OUT_LOW);
    os_delay(10);
    Pad_Config(RESET, PAD_SW_MODE, PAD_IS_PWRON, PAD_PULL_NONE, PAD_OUT_ENABLE, PAD_OUT_HIGH);
    os_delay(50);
}

uint8_t nx9_touch_read(uint8_t reg, uint8_t *out, uint8_t n)
{
    if (n == 0 || n > NX9_TOUCH_MAX) { return 1; }
    uint8_t r = 0;
    preparar();
    sda(1);
    if (!leer_sda()) { r = 3; }
    else
    {
        inicio();
        if (!escribir(DIR << 1) || !escribir(reg)) { r = 2; }
        fin();
        if (!r)
        {
            inicio();
            if (!escribir(DIR << 1 | 1)) { r = 2; }
            else
            {
                for (uint8_t i = 0; i < n; i++) { out[i] = recibir(i + 1 < n); }
            }
            fin();
        }
    }
    soltar();
    return r;
}

uint8_t nx9_touch_int(void)
{
    RCC_PeriphClockCmd(APBPeriph_GPIO, APBPeriph_GPIO_CLOCK, ENABLE);
    entrada(AVISO);
    pausa();
    uint8_t v = GPIO_ReadInputDataBit(GPIO_GetPin(AVISO));
    Pad_Config(AVISO, PAD_SW_MODE, PAD_IS_PWRON, PAD_PULL_UP, PAD_OUT_DISABLE, PAD_OUT_HIGH);
    return v;
}
