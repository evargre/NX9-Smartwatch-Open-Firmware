/* NX9: nivel de bateria. Como el firmware original: canal 2 del ADC (P2_2) en modo directo,
 * detras de un divisor de 61/11. Solo se mide cuando se pide; el ADC queda apagado despues. */
#include "rtl876x.h"
#include "rtl876x_pinmux.h"
#include "rtl876x_rcc.h"
#include "rtl876x_gpio.h"
#include "rtl876x_adc.h"
#include "adc_lib.h"
#include "platform_utils.h"
#include "nx9_battery.h"
#include "nx9_battery_curve.h"

#define PATILLA_CARGADOR P3_1

uint16_t nx9_battery_mv(void)
{
    static uint8_t calibrado;

    SCB->CPACR |= (0xFu << 20);       /* la libreria usa coma flotante */
    __DSB();
    __ISB();
    if (!calibrado)
    {
        if (!ADC_CalibrationInit()) { return 0; }
        calibrado = 1;
    }

    Pad_Config(P2_2, PAD_SW_MODE, PAD_NOT_PWRON, PAD_PULL_NONE, PAD_OUT_DISABLE, PAD_OUT_LOW);
    RCC_PeriphClockCmd(APBPeriph_ADC, APBPeriph_ADC_CLOCK, ENABLE);

    ADC_InitTypeDef cfg;
    ADC_StructInit(&cfg);
    cfg.ADC_SampleTime = 255;
    for (int i = 0; i < 8; i++) { cfg.ADC_SchIndex[i] = EXT_SINGLE_ENDED(2); }
    cfg.ADC_Bitmap = 0x00FF;
    cfg.ADC_PowerAlwaysOnEn = ADC_POWER_ALWAYS_ON_ENABLE;
    ADC_Init(ADC, &cfg);
    ADC_BypassCmd(2, ENABLE);
    ADC_INTConfig(ADC, ADC_INT_ONE_SHOT_DONE, ENABLE);
    ADC_ClearINTPendingBit(ADC, ADC_INT_ONE_SHOT_DONE);
    ADC_Cmd(ADC, ADC_ONE_SHOT_MODE, ENABLE);

    int espera = 2000;                /* como mucho ~20 ms: nunca se queda colgado */
    while (ADC_GetINTStatus(ADC, ADC_INT_ONE_SHOT_DONE) == RESET && espera > 0)
    {
        platform_delay_us(10);
        espera--;
    }

    uint32_t suma = 0, menor = 0xFFFF, mayor = 0;
    if (espera > 0)
    {
        for (int i = 0; i < 8; i++)
        {
            uint32_t v = ADC_ReadRawData(ADC, i);
            suma += v;
            if (v < menor) { menor = v; }
            if (v > mayor) { mayor = v; }
        }
    }

    ADC_Cmd(ADC, ADC_ONE_SHOT_MODE, DISABLE);
    ADC_BypassCmd(2, DISABLE);
    ADC_DeInit(ADC);
    RCC_PeriphClockCmd(APBPeriph_ADC, APBPeriph_ADC_CLOCK, DISABLE);
    if (espera == 0) { return 0; }

    ADC_ErrorStatus error = NO_ERROR;
    float en_patilla = ADC_GetVoltage(BYPASS_SINGLE_MODE, (int32_t)((suma - menor - mayor) / 6), &error);
    if (error < 0 || en_patilla < 0) { return 0; }
    uint32_t mv = (uint32_t)en_patilla * 61 / 11;
    return mv >= 2500 && mv <= 4600 ? mv : 0;
}

/* curvas cada 5 % (0 %, 5 %, ... 100 %): descargando y cargando */
uint8_t nx9_battery_percent(uint16_t mv, uint8_t cargando)
{
    const uint16_t *t = nx9_curva[cargando ? 1 : 0];
    if (mv <= t[0]) { return 0; }
    for (int i = 1; i < 21; i++)
    {
        if (mv < t[i]) { return (i - 1) * 5 + (mv - t[i - 1]) * 5 / (t[i] - t[i - 1]); }
    }
    return 100;
}

uint8_t nx9_battery_probe(void)
{
    uint8_t r = 0;
    RCC_PeriphClockCmd(APBPeriph_GPIO, APBPeriph_GPIO_CLOCK, ENABLE);
    Pinmux_Config(PATILLA_CARGADOR, DWGPIO);
    GPIO_InitTypeDef cfg;
    GPIO_StructInit(&cfg);
    cfg.GPIO_Pin = GPIO_GetPin(PATILLA_CARGADOR);
    cfg.GPIO_Mode = GPIO_Mode_IN;
    cfg.GPIO_ITCmd = DISABLE;
    GPIO_Init(&cfg);
    for (int arriba = 0; arriba < 2; arriba++)
    {
        Pad_Config(PATILLA_CARGADOR, PAD_PINMUX_MODE, PAD_IS_PWRON, arriba ? PAD_PULL_UP : PAD_PULL_DOWN,
                   PAD_OUT_DISABLE, PAD_OUT_LOW);
        platform_delay_us(500);
        if (GPIO_ReadInputDataBit(GPIO_GetPin(PATILLA_CARGADOR))) { r |= 1 << arriba; }
    }
    Pad_Config(PATILLA_CARGADOR, PAD_SW_MODE, PAD_IS_PWRON, PAD_PULL_NONE, PAD_OUT_DISABLE, PAD_OUT_LOW);
    return r;
}

/* medido en el reloj: en el cargador la patilla esta a masa; fuera queda suelta (sigue al tiron) */
uint8_t nx9_battery_charging(void)
{
    return (nx9_battery_probe() & 2) ? 0 : 1;
}
