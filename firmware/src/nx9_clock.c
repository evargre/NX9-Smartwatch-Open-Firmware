/* NX9: hora y fecha en matriz de puntos. No hace nada hasta que se pone en hora por Bluetooth.
 * El temporizador solo avisa; se dibuja en la tarea de la aplicacion (la vigila el watchdog). */
#include "rtl876x.h"
#include "rtl876x_pinmux.h"
#include "rtl876x_rcc.h"
#include "rtl876x_gpio.h"
#include "rtl876x_wdg.h"
#include "nx9_sleep.h"
#include "nx9_battery.h"
#include "os_timer.h"
#include "os_sched.h"
#include "app_msg.h"
#include "app_task.h"
#include "nx9_screen.h"
#include "nx9_clock.h"
#include "nx9_clock_data.h"

#define BLANCO 0xFFFF
#define ROJO   0xF800
#define NEGRO  0x0000
#define GRIS   0x39E7

/* botones (tabla del firmware original): a masa al pulsar */
#define BOTON_1 P1_0
#define BOTON_2 P1_1

static void *timer;
static uint64_t ultimo_ms;
static volatile uint8_t pendiente;
static uint8_t anio, mes, dia, hora, minuto, segundo;
static uint8_t activo;              /* el reloj maneja pantalla y botones */
static uint8_t encendida;
static uint8_t espera = 20, restante;   /* segundos hasta apagarse sola */
static uint8_t muestra, estable;        /* botones: bit a 1 = pulsado */
#define DESPIERTO_MS 30
#define DORMIDO_MS   2000
static uint16_t periodo = DESPIERTO_MS; /* ms del temporizador */
static volatile uint8_t escucha;        /* avisos que quedan sin dormir, confirmando una pulsacion */
static uint8_t n_avisos, n_pulsaciones; /* diagnostico: avisos de boton al despertar / pulsaciones aceptadas */
static uint8_t seg_pintado = 0xFF, min_pintado = 0xFF, dia_pintado = 0xFF;
static uint8_t bateria = 0xFF, bateria_pintada = 0xFE;   /* 0xFF = sin medida */
static uint8_t bt_pintado = 0xFF;
static uint8_t cargando, rayo_pintado = 0xFF;

static uint8_t dias_del_mes(void)
{
    static const uint8_t n[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    return n[mes - 1] + (mes == 2 && (anio % 4) == 0);   /* valido 2000..2099 */
}

static uint8_t dia_semana(void)   /* 0 = domingo */
{
    static const uint8_t t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    uint16_t y = 2000 + anio - (mes < 3);
    return (y + y / 4 - y / 100 + y / 400 + t[mes - 1] + dia) % 7;
}

static void avanzar(void)
{
    if (++segundo < 60) { return; }
    segundo = 0;
    if (++minuto < 60) { return; }
    minuto = 0;
    if (++hora < 24) { return; }
    hora = 0;
    if (++dia <= dias_del_mes()) { return; }
    dia = 1;
    if (++mes <= 12) { return; }
    mes = 1;
    anio++;
}

/* texto centrado; ':' ocupa una columna y va en rojo */
static void texto(const char *s, uint8_t sep, uint8_t n, uint16_t y)
{
    uint16_t columnas = 0;
    for (const char *p = s; *p; p++) { columnas += (*p == ':' ? 1 : 5) + (p[1] ? 1 : 0); }
    uint16_t x = (NX9_LADO - (columnas * sep - (sep - n))) / 2;

    for (; *s; s++)
    {
        if (*s == ':')
        {
            nx9_screen_dot(x, y + 2 * sep, n, ROJO);
            nx9_screen_dot(x, y + 4 * sep, n, ROJO);
            x += 2 * sep;
            continue;
        }
        if (*s != ' ')
        {
            const uint8_t *g = nx9_font[*s <= '9' ? *s - '0' : *s - 'A' + 10];
            for (int fila = 0; fila < 7; fila++)
            {
                for (int col = 0; col < 5; col++)
                {
                    if (g[fila] & (16 >> col)) { nx9_screen_dot(x + col * sep, y + fila * sep, n, BLANCO); }
                }
            }
        }
        x += 6 * sep;
    }
}

static void pintar_hora(void)
{
    char s[6] = { '0' + hora / 10, '0' + hora % 10, ':', '0' + minuto / 10, '0' + minuto % 10, 0 };
    nx9_screen_fill(31, 329, 124, 205, NEGRO);
    texto(s, 12, 10, 124);
}

static void pintar_fecha(void)
{
    static const char dias[] = "DOMLUNMARMIEJUEVIESAB";
    static const char meses[] = "ENEFEBMARABRMAYJUNJULAGOSEPOCTNOVDIC";
    char s[11];
    uint8_t i = 0, d = dia_semana() * 3, m = (mes - 1) * 3;
    s[i++] = dias[d]; s[i++] = dias[d + 1]; s[i++] = dias[d + 2]; s[i++] = ' ';
    if (dia >= 10) { s[i++] = '0' + dia / 10; }
    s[i++] = '0' + dia % 10; s[i++] = ' ';
    s[i++] = meses[m]; s[i++] = meses[m + 1]; s[i++] = meses[m + 2];
    s[i] = 0;
    nx9_screen_fill(46, 313, 236, 269, NEGRO);
    if (dia >= 10) { texto(s, 4, 3, 240); }   /* mas larga: mas pequena, para no tocar el borde */
    else { texto(s, 5, 4, 236); }
}

/* la medida baila unos milivoltios: solo cambia si se mueve 2 puntos o llega a un extremo */
static void medir_bateria(void)
{
    cargando = nx9_battery_charging();
    uint16_t mv = nx9_battery_mv();
    if (!mv) { return; }
    uint8_t p = nx9_battery_percent(mv, cargando);
    if (bateria == 0xFF || p > bateria + 1 || p + 1 < bateria || p == 0 || p == 100) { bateria = p; }
}

/* 10 puntos, uno por cada 10 % */
static void pintar_bateria(void)
{
    nx9_screen_fill(110, 249, 62, 75, NEGRO);
    uint8_t llenos = bateria == 0xFF ? 0 : (bateria + 9) / 10;
    for (int i = 0; i < 10; i++)
    {
        nx9_screen_dot(112 + 14 * i, 64, 10, i >= llenos ? GRIS : bateria <= 20 ? ROJO : BLANCO);
    }
}

/* Bluetooth en un icono; cada estado tiene su forma:
 * tachado = sin Bluetooth | ondas que crecen = buscando | un trazo a cada lado = conectado */
static void pintar_bt(uint8_t dibujo)   /* 0 sin Bluetooth, 1 y 2 buscando (animado), 3 conectado */
{
    static const uint16_t simbolo[7] = { 0x0080, 0x00C0, 0x02A0, 0x01C0, 0x02A0, 0x00C0, 0x0080 };
    static const uint16_t extra[4][7] =
    {
        { 0x0400, 0x0200, 0x0100, 0x0080, 0x0040, 0x0020, 0x0010 },
        { 0x0000, 0x0000, 0x0808, 0x1004, 0x0808, 0x0000, 0x0000 },
        { 0x0000, 0x2002, 0x4809, 0x5005, 0x4809, 0x2002, 0x0000 },
        { 0x0000, 0x0000, 0x0000, 0x180C, 0x0000, 0x0000, 0x0000 }
    };
    nx9_screen_icon(158, 90, simbolo, dibujo ? BLANCO : 0x8410,
                    extra[dibujo], dibujo == 0 || dibujo == 3 ? ROJO : BLANCO);
}

/* rayo sobre la bateria mientras esta en el cargador */
static void pintar_rayo(void)
{
    static const uint16_t rayo[7] = { 0x0060, 0x00C0, 0x0180, 0x03E0, 0x00C0, 0x0180, 0x0300 };
    static const uint16_t nada[7] = { 0 };
    nx9_screen_icon(158, 38, rayo, cargando ? ROJO : NEGRO, nada, NEGRO);
}

static void pintar(void)
{
    if (seg_pintado != 0xFF && seg_pintado != segundo)
    {
        nx9_screen_dot(nx9_seg[seg_pintado][0], nx9_seg[seg_pintado][1], 12, NEGRO);
    }
    if (min_pintado != minuto) { pintar_hora(); min_pintado = minuto; }
    if (dia_pintado != dia) { pintar_fecha(); dia_pintado = dia; }
    if (bateria_pintada != bateria) { pintar_bateria(); bateria_pintada = bateria; }
    if (rayo_pintado != cargando) { pintar_rayo(); rayo_pintado = cargando; }
    uint8_t bt = nx9_bt_state();
    uint8_t dibujo = bt == 2 ? 3 : bt == 1 ? 1 + (segundo & 1) : 0;
    if (bt_pintado != dibujo) { pintar_bt(dibujo); bt_pintado = dibujo; }
    nx9_screen_dot(nx9_seg[segundo][0], nx9_seg[segundo][1], 12, ROJO);
    seg_pintado = segundo;
}

static void preparar_botones(void)
{
    static const uint8_t pines[2] = { BOTON_1, BOTON_2 };
    RCC_PeriphClockCmd(APBPeriph_GPIO, APBPeriph_GPIO_CLOCK, ENABLE);
    for (int i = 0; i < 2; i++)
    {
        Pinmux_Deinit(pines[i]);      /* de fabrica son las patillas de depuracion */
        Pad_Config(pines[i], PAD_PINMUX_MODE, PAD_IS_PWRON, PAD_PULL_UP, PAD_OUT_DISABLE, PAD_OUT_LOW);
        Pinmux_Config(pines[i], DWGPIO);

        GPIO_InitTypeDef cfg;
        GPIO_StructInit(&cfg);
        cfg.GPIO_Pin = GPIO_GetPin(pines[i]);
        cfg.GPIO_Mode = GPIO_Mode_IN;
        cfg.GPIO_ITCmd = DISABLE;
        GPIO_Init(&cfg);
    }
}

static uint8_t leer_botones(void)
{
    return (GPIO_ReadInputDataBit(GPIO_GetPin(BOTON_1)) ? 0 : 1) |
           (GPIO_ReadInputDataBit(GPIO_GetPin(BOTON_2)) ? 0 : 2);
}

static void repintar(void)
{
    nx9_screen_fill(0, NX9_LADO - 1, 0, NX9_LADO - 1, NEGRO);
    seg_pintado = min_pintado = dia_pintado = 0xFF;
    bateria_pintada = 0xFE;
    bt_pintado = 0xFF;
    rayo_pintado = 0xFF;
    pintar();
}

void nx9_clock_screen(uint8_t on)
{
    if (!activo) { return; }
    restante = espera;
    if (on == encendida) { return; }
    encendida = on;
    if (on)
    {
        nx9_screen_wake();
        medir_bateria();
        repintar();
        nx9_screen_light(1);
    }
    else
    {
        nx9_screen_sleep();
    }
}

uint8_t nx9_clock_sleepable(void)
{
    return activo && !encendida && !escucha;
}

/* dormido basta con avisar cada 2 s; despierto hay que mirar los botones a menudo */
static void ajustar_periodo(void)
{
    uint16_t quiero = nx9_sleep_allowed() && nx9_clock_sleepable() && !nx9_sleep_connected() ? DORMIDO_MS : DESPIERTO_MS;
    if (quiero != periodo && os_timer_restart(&timer, quiero)) { periodo = quiero; }
}

void nx9_clock_tick(void)
{
    pendiente = 0;
    /* tras el primer reposo el temporizador del kit queda parado: el watchdog se alimenta aqui */
    WDG_Restart();
    uint8_t cambio = 0;
    while (os_sys_time_get() - ultimo_ms >= 1000)
    {
        ultimo_ms += 1000;
        avanzar();
        cambio = 1;
    }

    uint8_t ahora = leer_botones();
    uint8_t aviso_boton = nx9_sleep_button();
    uint8_t nuevas = 0;
    if (aviso_boton) { n_avisos++; }

    if (aviso_boton && activo && !encendida)
    {
        /* pulsacion leida al salir del reposo: encender ya, aunque se haya soltado */
        n_pulsaciones++;
        escucha = 0;
        nx9_clock_screen(1);
        muestra = estable = leer_botones();   /* esa misma pulsacion no vuelve a contar */
    }
    else if (periodo == DORMIDO_MS)
    {
        /* aviso lento: no fiarse de una sola lectura; si hay algo pulsado, escuchar 0,6 s */
        muestra = estable = 0;
        if (ahora && activo && !encendida) { escucha = 20; }
    }
    else
    {
        /* una pulsacion cuenta cuando se lee igual dos veces seguidas */
        if (ahora == muestra)
        {
            nuevas = ahora & ~estable;
            estable = ahora;
        }
        muestra = ahora;
        if (escucha) { escucha--; }
    }
    nx9_sleep_seen(ahora);

    if (activo && nuevas)
    {
        n_pulsaciones++;
        escucha = 0;
        nx9_clock_screen(!encendida);
    }
    else if (activo && cambio && encendida)
    {
        if (nx9_battery_charging() != cargando)
        {
            bateria = 0xFF;                   /* puesto o quitado: medir de nuevo ya */
            medir_bateria();
        }
        else if (segundo == 0) { medir_bateria(); }
        pintar();
        if (espera && --restante == 0) { nx9_clock_screen(0); }
    }
    ajustar_periodo();
}

/* tarea de temporizadores: solo avisa, y nunca deja mas de un aviso en cola */
static void aviso(void *p)
{
    (void)p;
    if (!pendiente)
    {
        T_IO_MSG msg = {0};
        msg.type = IO_MSG_TYPE_TIMER;
        msg.subtype = NX9_CLOCK_MSG;
        pendiente = app_send_msg_to_apptask(&msg);
    }
}

void nx9_clock_release(uint8_t despertar)
{
    if (activo && !encendida && despertar) { nx9_screen_wake(); }
    activo = 0;
}

uint8_t nx9_clock_active(void)
{
    return activo;
}

void nx9_clock_timeout(uint8_t segundos)
{
    espera = segundos;
    restante = segundos;
}

void nx9_clock_state(uint8_t *out)
{
    out[0] = timer ? (leer_botones() & 1) : 0xFF;
    out[1] = timer ? (leer_botones() >> 1) : 0xFF;
    out[2] = encendida;
    out[3] = hora;
    out[4] = minuto;
    out[5] = segundo;
    out[6] = nx9_sleep_allowed();
    uint32_t n = nx9_sleep_count();
    out[7] = n & 0xFF;
    out[8] = n >> 8;
    out[9] = n >> 16;
    out[10] = n >> 24;
    out[11] = n_avisos;
    out[12] = n_pulsaciones;
}

uint8_t nx9_clock_set(const uint8_t *p)
{
    if (p[0] > 99 || p[1] < 1 || p[1] > 12 || p[3] > 23 || p[4] > 59 || p[5] > 59) { return 1; }
    uint8_t antes_mes = mes, antes_anio = anio;
    anio = p[0];
    mes = p[1];
    if (p[2] < 1 || p[2] > dias_del_mes())
    {
        anio = antes_anio;
        mes = antes_mes;
        return 1;
    }
    dia = p[2]; hora = p[3]; minuto = p[4]; segundo = p[5];
    if (!nx9_screen_ready()) { return 2; }

    ultimo_ms = os_sys_time_get();
    if (timer == 0 && !os_timer_create(&timer, "nx9", 1, DESPIERTO_MS, true, aviso)) { return 3; }
    preparar_botones();
    muestra = estable = leer_botones();
    os_timer_start(&timer);

    nx9_screen_fill(0, NX9_LADO - 1, 0, NX9_LADO - 1, NEGRO);
    activo = 1;
    encendida = 1;
    restante = espera;
    seg_pintado = min_pintado = dia_pintado = 0xFF;
    bateria_pintada = 0xFE;
    bt_pintado = 0xFF;
    rayo_pintado = 0xFF;
    medir_bateria();
    pintar();
    return 0;
}
