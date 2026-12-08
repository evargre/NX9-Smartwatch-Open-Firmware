/* NX9: reposo profundo (DLPS).
 * Seguridad: no se registra nada al arrancar; tras un reinicio el reloj esta siempre despierto.
 * Mientras duerme vigila el watchdog AON: si no despierta en ~10 s, reinicia el chip.
 *
 * Los botones NO se arman como patillas de despertar: en este reloj esa senal salta en cada reposo
 * (medido). El chip ya despierta varias veces por segundo para anunciarse por Bluetooth, y en cada
 * una se mira el estado real de los botones. */
#include "rtl876x.h"
#include "rtl876x_pinmux.h"
#include "rtl876x_gpio.h"
#include "rtl876x_io_dlps.h"
#include "rtl876x_aon_wdg.h"
#include "platform_utils.h"
#include "dlps.h"
#include "os_sched.h"
#include "gap_conn_le.h"
#include "gap_msg.h"
#include "app_msg.h"
#include "app_task.h"
#include "nx9_screen.h"
#include "nx9_clock.h"
#include "nx9_motor.h"
#include "nx9_sleep.h"

extern T_GAP_CONN_STATE gap_conn_state;
extern T_GAP_DEV_STATE gap_cur_state;

static uint8_t registrado;
static volatile uint8_t permitido;
static volatile uint8_t boton;        /* pulsacion nueva sin atender */
static volatile uint8_t antes;        /* ultimo estado leido: bit a 1 = pulsado */
static uint8_t n_salidas, n_vistas;
static uint64_t hasta_ms;             /* 0 = sin limite */
static uint8_t con_enlace = 1;        /* tambien se duerme conectado (probado con Gadgetbridge) */
static uint64_t enlace_hasta;         /* 0 = sin limite */

uint8_t nx9_sleep_connected(void)
{
    return gap_conn_state != GAP_CONN_STATE_DISCONNECTED;
}

uint8_t nx9_bt_state(void)
{
    if (gap_conn_state == GAP_CONN_STATE_CONNECTED) { return 2; }
    return gap_cur_state.gap_adv_state == GAP_ADV_STATE_ADVERTISING ||
           gap_cur_state.gap_adv_state == GAP_ADV_STATE_START ? 1 : 0;
}

void nx9_sleep_link(uint8_t minutos)
{
    con_enlace = minutos != 0;
    enlace_hasta = minutos == 255 ? 0 : os_sys_time_get() + (uint64_t)minutos * 60000;
}

static uint8_t dormir_conectado(void)
{
    if (con_enlace && enlace_hasta && os_sys_time_get() >= enlace_hasta) { con_enlace = 0; }
    return con_enlace;
}

/* sin conexion siempre; conectado solo si se ha permitido; nunca a medio conectar o desconectar */
uint8_t nx9_sleep_link_ok(void)
{
    if (gap_conn_state == GAP_CONN_STATE_DISCONNECTED) { return 1; }
    return gap_conn_state == GAP_CONN_STATE_CONNECTED && dormir_conectado();
}

void nx9_sleep_relax(uint8_t conn_id)
{
    if (!dormir_conectado()) { return; }
    /* 30-50 ms, saltando hasta 8 citas si no hay nada que decir; se da por perdido a los 6 s */
    le_update_conn_param(conn_id, 24, 40, 8, 600, 2 * (24 - 1), 2 * (40 - 1));
}

/* solo con la pantalla apagada (nunca durante una actualizacion: la esfera se suelta) */
static bool puede_dormir(void)
{
    return permitido && !boton && nx9_sleep_link_ok() && !nx9_motor_busy() && nx9_clock_sleepable();
}

static void avisar_app(void)
{
    T_IO_MSG msg = {0};
    msg.type = IO_MSG_TYPE_TIMER;
    msg.subtype = NX9_CLOCK_MSG;
    app_send_msg_to_apptask(&msg);   /* sin espera: si fallara, lo recoge el aviso de cada 2 s */
}

static void al_entrar(void)
{
    nx9_screen_before_dlps();
    Pad_Config(P1_0, PAD_SW_MODE, PAD_IS_PWRON, PAD_PULL_UP, PAD_OUT_DISABLE, PAD_OUT_LOW);
    Pad_Config(P1_1, PAD_SW_MODE, PAD_IS_PWRON, PAD_PULL_UP, PAD_OUT_DISABLE, PAD_OUT_LOW);
    System_WakeUpPinDisable(P1_0);
    System_WakeUpPinDisable(P1_1);
    aon_wdg_enable();
}

static void al_salir(void)
{
    aon_wdg_disable();
    Pad_Config(P1_0, PAD_PINMUX_MODE, PAD_IS_PWRON, PAD_PULL_UP, PAD_OUT_DISABLE, PAD_OUT_LOW);
    Pad_Config(P1_1, PAD_PINMUX_MODE, PAD_IS_PWRON, PAD_PULL_UP, PAD_OUT_DISABLE, PAD_OUT_LOW);
    platform_delay_us(50);

    uint8_t pulsados = (GPIO_ReadInputDataBit(GPIO_GetPin(P1_0)) == RESET ? 1 : 0) |
                       (GPIO_ReadInputDataBit(GPIO_GetPin(P1_1)) == RESET ? 2 : 0);
    n_salidas++;
    if (pulsados & ~antes)
    {
        n_vistas++;
        boton = 1;
        avisar_app();
    }
    antes = pulsados;
}

uint8_t nx9_sleep_button(void)
{
    uint8_t b = boton;
    boton = 0;
    return b;
}

void nx9_sleep_seen(uint8_t pulsados)
{
    antes = pulsados;
}

void nx9_sleep_allow(uint8_t minutos)
{
    if (minutos == 0)
    {
        permitido = 0;
        return;
    }
    if (!registrado)
    {
        aon_wdg_init(1, 10);                  /* reinicia el chip entero */
        dlps_check_cb_reg(puede_dormir);
        DLPS_IORegUserDlpsEnterCb(al_entrar);
        DLPS_IORegUserDlpsExitCb(al_salir);
        DLPS_IORegister();
        lps_mode_set(LPM_DLPS_MODE);
        registrado = 1;
    }
    hasta_ms = minutos == 255 ? 0 : os_sys_time_get() + (uint64_t)minutos * 60000;
    permitido = 1;
}

uint8_t nx9_sleep_allowed(void)
{
    if (permitido && hasta_ms && os_sys_time_get() >= hasta_ms) { permitido = 0; }
    return permitido;
}

uint32_t nx9_sleep_count(void)
{
    return registrado ? lps_wakeup_count_get() : 0;
}

void nx9_sleep_diag(uint8_t *out)
{
    out[0] = n_salidas;
    out[1] = n_vistas;
    out[2] = 0;
}
