/* NX9: hora y fecha en matriz de puntos. No hace nada hasta que se pone en hora por Bluetooth.
 * El temporizador solo avisa; se dibuja en la tarea de la aplicacion (la vigila el watchdog). */
#include "rtl876x.h"
#include "rtl876x_pinmux.h"
#include "rtl876x_rcc.h"
#include "rtl876x_gpio.h"
#include "rtl876x_wdg.h"
#include "nx9_sleep.h"
#include "nx9_battery.h"
#include "nx9_motor.h"
#include "nx9_phone.h"
#include "nx9_touch.h"
#include "nx9_apps.h"
#include "ftl.h"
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
#define TIMBRE_MAX 45                   /* segundos: por si el movil no avisa del final */
static volatile uint8_t llamando;       /* segundos que quedan de llamada en pantalla */
static uint8_t silenciada, fase;
static char quien[25];

#define VENTANA_S   120                 /* tiempo para emparejar tras el gesto */
#define GESTO_MS    3000                /* los dos botones mantenidos */
static volatile uint8_t emparejando;        /* segundos que quedan para emparejar */
static volatile uint8_t gesto;          /* los dos botones estan pulsados */
static uint8_t gesto_listo, suelto;
static uint64_t gesto_desde;

#define CELDA       12                  /* rejilla de la pizarra: 30 x 30 puntos de 8 px */
#define CELDAS      30
static volatile uint8_t pizarra;        /* segundos que quedan de prueba del tactil */
static int8_t dedo_x = -1, dedo_y;      /* celda bajo el dedo; -1 sin dedo */
static uint8_t gesto_visto;
static uint64_t ultimo_ms;
static volatile uint8_t pendiente;
static uint8_t anio, mes, dia, hora, minuto, segundo;
static uint8_t activo;              /* el reloj maneja pantalla y botones */
static uint8_t encendida;
static uint8_t espera = 20, restante;   /* segundos hasta apagarse sola */
static uint8_t muestra, estable;        /* botones: bit a 1 = pulsado */
#define DESPIERTO_MS 30
#define DORMIDO_MS   2000
#define CONTANDO_S   60     /* con algo contando en pantalla tarda mas en apagarse */
#define TEMPO_MS     500    /* dormido con el temporizador en marcha */
#define ENLACE_MS    150    /* dormido y conectado: el chip despierta a mirar los botones */
static uint16_t periodo = DESPIERTO_MS; /* ms del temporizador */
static volatile uint8_t escucha;        /* avisos que quedan sin dormir, confirmando una pulsacion */
static uint8_t n_avisos, n_pulsaciones; /* diagnostico: avisos de boton al despertar / pulsaciones aceptadas */
static uint8_t seg_pintado = 0xFF, min_pintado = 0xFF, dia_pintado = 0xFF;
static uint8_t bateria = 0xFF, bateria_pintada = 0xFE;   /* 0xFF = sin medida */
static uint8_t bt_pintado = 0xFF;
static uint8_t cargando, rayo_pintado = 0xFF;
#define ESFERAS 2
static uint8_t esfera;                  /* 0 clasica, 1 columnas */
#define APAGADO 0x10A2                  /* puntos sin encender de la matriz */

/* la esfera elegida se guarda en la zona de datos de la aplicacion (aparte de la del Bluetooth) */
#define GUARDADO_EN    0
#define GUARDADO_MARCA 0x4E584500u      /* "NXE" y el numero de esfera */

static void recordar_esfera(void)
{
    uint32_t v = GUARDADO_MARCA | esfera;
    ftl_save(&v, GUARDADO_EN, sizeof(v));
}

static void recuperar_esfera(void)
{
    uint32_t v = 0;
    if (ftl_load(&v, GUARDADO_EN, sizeof(v)) == 0 && (v & 0xFFFFFF00u) == GUARDADO_MARCA && (v & 0xFF) < ESFERAS)
    {
        esfera = v & 0xFF;
    }
}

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
            static const uint8_t mas[7] = { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 };
            const uint8_t *g = *s == '+' ? mas : nx9_font[*s == '~' ? 'N' - 'A' + 10 : *s <= '9' ? *s - '0' : *s - 'A' + 10];
            if (*s == '~')              /* la tilde de la Enye */
            {
                for (int col = 1; col < 4; col++) { nx9_screen_dot(x + col * sep, y - sep * 3 / 2, n, BLANCO); }
            }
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

void nx9_clock_text(const char *s, uint8_t sep, uint8_t n, uint16_t y)
{
    texto(s, sep, n, y);
}

const uint8_t *nx9_clock_glyph(char c)
{
    return nx9_font[c <= '9' ? c - '0' : c - 'A' + 10];
}

static void repintar(void);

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
    nx9_screen_icon(158, esfera ? 36 : 90, simbolo, dibujo ? BLANCO : 0x8410,
                    extra[dibujo], dibujo == 0 || dibujo == 3 ? ROJO : BLANCO);
}

/* rayo sobre la bateria mientras esta en el cargador */
static void pintar_rayo(void)
{
    static const uint16_t rayo[7] = { 0x0060, 0x00C0, 0x0180, 0x03E0, 0x00C0, 0x0180, 0x0300 };
    static const uint16_t nada[7] = { 0 };
    nx9_screen_icon(158, esfera ? 314 : 38, rayo, cargando ? ROJO : NEGRO, nada, NEGRO);
}

/* --- segunda esfera: horas sobre minutos, matriz visible y aro de segundos --- */
static void letras(const char *s, uint16_t centro, uint8_t sep, uint8_t n, uint16_t y, uint16_t color)
{
    int largo = 0;
    while (s[largo]) { largo++; }
    uint16_t x = centro - ((largo * 6 - 1) * sep - (sep - n)) / 2;
    for (; *s; s++, x += 6 * sep)
    {
        const uint8_t *g = nx9_clock_glyph(*s);
        for (int fila = 0; fila < 7; fila++)
        {
            for (int col = 0; col < 5; col++)
            {
                if (g[fila] & (16 >> col)) { nx9_screen_dot(x + col * sep, y + fila * sep, n, color); }
            }
        }
    }
}

/* cifra enorme; los puntos apagados tambien se ven, asi que no hay que borrar antes */
static void gigante(uint8_t valor, uint16_t x, uint16_t y, uint16_t color)
{
    for (int fila = 0; fila < 7; fila++)
    {
        for (int col = 0; col < 5; col++)
        {
            nx9_screen_dot(x + col * 14, y + fila * 14, 12, nx9_font[valor][fila] & (16 >> col) ? color : APAGADO);
        }
    }
}

static void aro(uint8_t i, uint16_t color)
{
    nx9_screen_dot(nx9_seg[i][0] + 3, nx9_seg[i][1] + 3, 6, color);
}

static void pintar_columnas(void)
{
    if (seg_pintado == 0xFF || segundo < seg_pintado)
    {
        for (uint8_t i = 0; i < 60; i++) { aro(i, i < segundo ? BLANCO : GRIS); }
    }
    else
    {
        for (uint8_t i = seg_pintado; i < segundo; i++) { aro(i, BLANCO); }
    }
    aro(segundo, ROJO);
    seg_pintado = segundo;

    if (min_pintado != minuto)
    {
        gigante(hora / 10, 106, 72, BLANCO);
        gigante(hora % 10, 188, 72, BLANCO);
        gigante(minuto / 10, 106, 188, ROJO);
        gigante(minuto % 10, 188, 188, ROJO);
        min_pintado = minuto;
    }
    if (dia_pintado != dia)
    {
        static const char dias[] = "DOMLUNMARMIEJUEVIESAB";
        static const char meses[] = "ENEFEBMARABRMAYJUNJULAGOSEPOCTNOVDIC";
        char s[4] = { 0 }, m[4] = { 0 }, n[3] = { 0 };
        for (int i = 0; i < 3; i++)
        {
            s[i] = dias[dia_semana() * 3 + i];
            m[i] = meses[(mes - 1) * 3 + i];
        }
        n[0] = dia >= 10 ? '0' + dia / 10 : '0' + dia % 10;
        n[1] = dia >= 10 ? '0' + dia % 10 : 0;
        nx9_screen_fill(30, 97, 168, 193, NEGRO);
        nx9_screen_fill(262, 329, 146, 213, NEGRO);
        letras(s, 62, 3, 3, 170, BLANCO);
        letras(n, 296, 5, 4, 148, BLANCO);
        letras(m, 296, 3, 3, 192, ROJO);
        dia_pintado = dia;
    }
    if (bateria_pintada != bateria)
    {
        uint8_t llenos = bateria == 0xFF ? 0 : (bateria + 9) / 10;
        for (int i = 0; i < 10; i++)
        {
            nx9_screen_dot(136 + 9 * i, 298, 6, i >= llenos ? GRIS : bateria <= 20 ? ROJO : BLANCO);
        }
        bateria_pintada = bateria;
    }
    if (rayo_pintado != cargando) { pintar_rayo(); rayo_pintado = cargando; }
    uint8_t bt = nx9_bt_state();
    uint8_t dibujo = bt == 2 ? 3 : bt == 1 ? 1 + (segundo & 1) : 0;
    if (bt_pintado != dibujo) { pintar_bt(dibujo); bt_pintado = dibujo; }
}

static void pintar(void)
{
    if (esfera)
    {
        pintar_columnas();
        return;
    }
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

/* auricular de puntos con ondas que laten, como el icono de Bluetooth */
static void pintar_timbre(void)
{
    static const uint16_t auricular[7] = { 0x0300, 0x0300, 0x0100, 0x0100, 0x0080, 0x0060, 0x0060 };
    static const uint16_t onda[2][7] =
    {
        { 0x0000, 0x0000, 0x0808, 0x1004, 0x0808, 0x0000, 0x0000 },
        { 0x0000, 0x2002, 0x4809, 0x5005, 0x4809, 0x2002, 0x0000 }
    };
    nx9_screen_icon(158, 56, auricular, BLANCO, onda[fase & 1], ROJO);
}

/* quien llama, en una o dos lineas; letra grande si cabe */
static void pintar_llamada(void)
{
    char l1[13], l2[13];
    uint8_t total = 0, corte, n1 = 0, n2 = 0;
    while (quien[total]) { total++; }

    corte = total;
    if (total > 8)
    {
        corte = 0;
        for (uint8_t i = 1; i <= 12 && i < total; i++)
        {
            if (quien[i] == ' ') { corte = i; }
        }
        if (!corte) { corte = total <= 12 ? total : total <= 16 ? total / 2 : 12; }
    }
    while (n1 < corte && n1 < 12) { l1[n1] = quien[n1]; n1++; }
    l1[n1] = 0;
    uint8_t i = corte + (quien[corte] == ' ');
    while (i < total && n2 < 12) { l2[n2++] = quien[i++]; }
    l2[n2] = 0;
    uint8_t grande = n1 <= 8 && n2 <= 8;
    uint8_t sep = grande ? 6 : 4, punto = grande ? 5 : 3;

    nx9_screen_fill(0, NX9_LADO - 1, 0, NX9_LADO - 1, NEGRO);
    pintar_timbre();
    texto("LLAMADA", 4, 3, 90);
    if (!total) { texto("OCULTO", 6, 5, 150); return; }
    texto(l1, sep, punto, n2 ? 142 : 170);
    if (n2) { texto(l2, sep, punto, 212); }
}

static void fin_llamada(void)
{
    llamando = 0;
    nx9_motor_buzz(0, 0, 0);
}

void nx9_clock_call(const char *nombre)
{
    if (!activo) { return; }
    uint8_t i = 0;
    while (nombre[i] && i < sizeof(quien) - 1) { quien[i] = nombre[i]; i++; }
    quien[i] = 0;
    emparejando = 0;
    pizarra = 0;
    if (nx9_apps_ringing()) { nx9_apps_ring_stop(); }
    llamando = TIMBRE_MAX;
    silenciada = 0;
    fase = 0;
    if (!encendida) { nx9_screen_wake(); }
    encendida = 1;
    pintar_llamada();
    nx9_screen_light(1);
    nx9_motor_buzz(90, 700, 2);
}

void nx9_clock_call_end(void)
{
    if (!llamando) { return; }
    fin_llamada();
    restante = espera;
    if (activo && encendida) { repintar(); }
}

static void encender(void)
{
    if (!encendida) { nx9_screen_wake(); }
    encendida = 1;
}

/* pantalla de emparejamiento: aviso, y debajo el codigo o el resultado */
static void pintar_ventana(const char *titulo, const char *abajo)
{
    nx9_screen_fill(0, NX9_LADO - 1, 0, NX9_LADO - 1, NEGRO);
    texto(titulo, 4, 3, 110);
    texto(abajo, 6, 5, 170);
}

static void cerrar_ventana(void)
{
    emparejando = 0;
    restante = espera;
    if (activo && encendida) { repintar(); }
}

static void abrir_ventana(void)
{
    pizarra = 0;
    emparejando = VENTANA_S;
    suelto = 0;
    encender();
    pintar_ventana("EMPAREJAR", "ESPERO");
    nx9_screen_light(1);
    nx9_motor_buzz(60, 200, 1);
}

uint8_t nx9_clock_pair_code(uint32_t codigo)
{
    if (!emparejando || !activo) { return 0; }
    char s[8];
    for (int i = 6; i >= 0; i--)
    {
        if (i == 3) { s[i] = ' '; continue; }
        s[i] = '0' + codigo % 10;
        codigo /= 10;
    }
    s[7] = 0;
    emparejando = VENTANA_S;
    encender();
    pintar_ventana("CODIGO", s);
    nx9_screen_light(1);
    return 1;
}

void nx9_clock_pair_done(uint8_t bien)
{
    if (!emparejando || !activo) { return; }
    emparejando = 4;                        /* el resultado se ve unos segundos */
    pintar_ventana("EMPAREJAR", bien ? "LISTO" : "FALLO");
}

static void ajustar_periodo(void);

/* solo las celdas que caben dentro del circulo */
static uint8_t visible(int cx, int cy)
{
    int dx = 2 * cx - (CELDAS - 1), dy = 2 * cy - (CELDAS - 1);
    return cx >= 0 && cx < CELDAS && cy >= 0 && cy < CELDAS && dx * dx + dy * dy <= CELDAS * CELDAS;
}

static void celda(int cx, int cy, uint16_t color)
{
    if (visible(cx, cy)) { nx9_screen_dot(cx * CELDA + 2, cy * CELDA + 2, 8, color); }
}

static void pintar_pizarra(void)
{
    nx9_screen_fill(0, NX9_LADO - 1, 0, NX9_LADO - 1, NEGRO);
    for (int cy = 0; cy < CELDAS; cy++)
    {
        for (int cx = 0; cx < CELDAS; cx++)
        {
            if (visible(cx, cy)) { nx9_screen_dot(cx * CELDA + 4, cy * CELDA + 4, 4, GRIS); }
        }
    }
}

static void cerrar_pizarra(void)
{
    pizarra = 0;
    restante = espera;
    if (activo && encendida) { repintar(); }
}

uint8_t nx9_clock_pad(uint8_t segundos)
{
    if (!activo || llamando || emparejando) { return 2; }
    if (!segundos)
    {
        if (pizarra) { cerrar_pizarra(); }
        return 0;
    }
    encender();
    nx9_touch_reset();
    pintar_pizarra();
    nx9_screen_light(1);
    dedo_x = -1;
    gesto_visto = 0;
    pizarra = segundos;
    ajustar_periodo();
    return 0;
}

static const char *nombre_gesto(uint8_t g)
{
    switch (g)
    {
    case 0x01: return "ABAJO";      /* en este panel el chip llama al reves arriba y abajo */
    case 0x02: return "ARRIBA";
    case 0x03: return "IZQUIERDA";
    case 0x04: return "DERECHA";
    case 0x05: return "TOQUE";
    case 0x0B: return "DOBLE";
    case 0x0C: return "LARGO";
    default:   return 0;
    }
}

/* rojo donde esta el dedo, blanco por donde ha pasado */
static void seguir_dedo(void)
{
    uint8_t r[6];                       /* gesto, dedos, X alto/bajo, Y alto/bajo */
    if (nx9_touch_read(0x01, r, 6)) { return; }
    int x = (r[2] & 0x0F) << 8 | r[3], y = (r[4] & 0x0F) << 8 | r[5];
    if ((r[1] & 0x0F) && x < NX9_LADO && y < NX9_LADO)
    {
        int cx = x / CELDA, cy = y / CELDA;
        if (dedo_x < 0)
        {
            pintar_pizarra();           /* trazo nuevo */
            gesto_visto = 0;
            celda(cx, cy, ROJO);
        }
        else if (cx != dedo_x || cy != dedo_y)
        {
            int dx = cx - dedo_x, dy = cy - dedo_y;
            int n = dx < 0 ? -dx : dx;
            if ((dy < 0 ? -dy : dy) > n) { n = dy < 0 ? -dy : dy; }
            for (int i = 0; i < n; i++) { celda(dedo_x + dx * i / n, dedo_y + dy * i / n, BLANCO); }
            celda(cx, cy, ROJO);
        }
        dedo_x = cx;
        dedo_y = cy;
    }
    else { dedo_x = -1; }

    const char *g = nombre_gesto(r[0]);
    if (g && r[0] != gesto_visto)
    {
        gesto_visto = r[0];
        nx9_screen_fill(60, 299, 40, 73, NEGRO);
        texto(g, 4, 3, 44);
    }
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
    if (nx9_apps_page())
    {
        nx9_apps_paint();
        return;
    }
    seg_pintado = min_pintado = dia_pintado = 0xFF;
    bateria_pintada = 0xFE;
    bt_pintado = 0xFF;
    rayo_pintado = 0xFF;
    pintar();
}

#define FRANJA 30

/* cambia de pantalla barriendo por franjas, con un frente de puntos rojos que entra por el lado del que viene */
static void cortina(uint8_t desde_derecha)
{
    for (int i = 0; i < NX9_LADO / FRANJA; i++)
    {
        int x = desde_derecha ? NX9_LADO - (i + 1) * FRANJA : i * FRANJA;
        nx9_screen_clip(x, x + FRANJA - 1);
        repintar();
        nx9_screen_clip(0, NX9_LADO - 1);
        if (i + 1 < NX9_LADO / FRANJA)
        {
            int frente = desde_derecha ? x - 10 : x + FRANJA + 4;
            for (int y = 44; y <= 308; y += 24) { nx9_screen_dot(frente, y, 6, ROJO); }
        }
        os_delay(4);
    }
}

/* lo mismo en vertical, para cambiar de esfera */
static void persiana(uint8_t desde_abajo)
{
    for (int i = 0; i < NX9_LADO / FRANJA; i++)
    {
        int y = desde_abajo ? NX9_LADO - (i + 1) * FRANJA : i * FRANJA;
        nx9_screen_clip_rows(y, y + FRANJA - 1);
        repintar();
        nx9_screen_clip_rows(0, NX9_LADO - 1);
        if (i + 1 < NX9_LADO / FRANJA)
        {
            int frente = desde_abajo ? y - 10 : y + FRANJA + 4;
            for (int x = 44; x <= 308; x += 24) { nx9_screen_dot(x, frente, 6, ROJO); }
        }
        os_delay(4);
    }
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
        nx9_apps_screen_off();
        nx9_screen_sleep();
    }
}

uint8_t nx9_clock_sleepable(void)
{
    return activo && !encendida && !escucha && !llamando && !emparejando && !pizarra && !gesto && !nx9_apps_ringing();
}

/* dormido basta con avisar cada 2 s; despierto hay que mirar los botones a menudo */
static void ajustar_periodo(void)
{
    uint16_t quiero = DESPIERTO_MS;
    if (nx9_sleep_allowed() && nx9_clock_sleepable() && nx9_sleep_link_ok())
    {
        quiero = nx9_sleep_connected() ? ENLACE_MS : DORMIDO_MS;
    }
    if (nx9_apps_timing() && quiero > TEMPO_MS) { quiero = TEMPO_MS; }     /* para no llegar tarde al aviso */
    if (quiero != periodo && os_timer_restart(&timer, quiero)) { periodo = quiero; }
}

void nx9_clock_tick(void)
{
    pendiente = 0;
    /* tras el primer reposo el temporizador del kit queda parado: el watchdog se alimenta aqui */
    WDG_Restart();
    nx9_motor_check();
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
    else if (periodo != DESPIERTO_MS)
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

    /* gesto para emparejar: los dos botones a la vez */
    if (activo && ahora == 3 && !llamando && !emparejando)
    {
        if (!gesto)
        {
            gesto = 1;
            gesto_listo = 0;
            gesto_desde = os_sys_time_get();
        }
        else if (!gesto_listo && os_sys_time_get() - gesto_desde >= GESTO_MS)
        {
            gesto_listo = 1;
            abrir_ventana();
            nuevas = 0;
        }
    }
    else if (ahora != 3) { gesto = 0; }

    /* el temporizador avisa aunque la pantalla este apagada; una llamada va primero */
    if (activo && !llamando && !emparejando && nx9_apps_expired())
    {
        pizarra = 0;
        if (!encendida)
        {
            encender();
            nx9_screen_light(1);
        }
        nx9_apps_ring();
        nuevas = 0;
    }

    if (llamando)
    {
        if (!nx9_sleep_connected()) { nx9_clock_call_end(); }
        else if (nuevas & 1)            /* boton 1: colgar */
        {
            n_pulsaciones++;
            nx9_phone_reject();
            nx9_clock_call_end();
        }
        else
        {
            if (nuevas & 2)             /* boton 2: callar sin colgar */
            {
                n_pulsaciones++;
                silenciada = 1;
                nx9_motor_buzz(0, 0, 0);
            }
            if (cambio)
            {
                if (--llamando == 0)
                {
                    llamando = 1;
                    nx9_clock_call_end();
                }
                else
                {
                    fase++;
                    pintar_timbre();
                    if (!silenciada && fase % 3 == 0) { nx9_motor_buzz(90, 700, 2); }
                }
            }
        }
    }
    else if (emparejando)
    {
        if (!ahora) { suelto = 1; }
        else if (suelto && nuevas) { cerrar_ventana(); }        /* un boton: cancelar */
        if (emparejando && cambio && --emparejando == 0) { cerrar_ventana(); }
    }
    else if (nx9_apps_ringing())
    {
        /* se calla con un boton o tocando */
        if (nuevas || nx9_apps_touch()) { nx9_apps_ring_stop(); }
        else if (cambio) { nx9_apps_ring_second(); }
        if (!nx9_apps_ringing())
        {
            restante = espera;
            repintar();
        }
    }
    else if (pizarra)
    {
        if (nuevas) { cerrar_pizarra(); }                       /* un boton: salir */
        else
        {
            seguir_dedo();
            if (cambio && --pizarra == 0) { cerrar_pizarra(); }
        }
    }
    else if (activo && nuevas)
    {
        n_pulsaciones++;
        escucha = 0;
        nx9_clock_screen(!encendida);
    }
    else if (activo && encendida)
    {
        uint8_t usado = nx9_apps_touch();
        if (usado)
        {
            restante = espera && nx9_apps_running() && espera < CONTANDO_S ? CONTANDO_S : espera;
        }
        if (usado == 2 || usado == 3) { cortina(usado == 2); }
        else if (usado >= 4)
        {
            esfera = (esfera + (usado == 4 ? 1 : ESFERAS - 1)) % ESFERAS;
            persiana(usado == 4);
            recordar_esfera();
        }
        else if (nx9_apps_page()) { nx9_apps_update(); }
        if (cambio)
        {
            if (!nx9_apps_page())
            {
                if (nx9_battery_charging() != cargando)
                {
                    bateria = 0xFF;                   /* puesto o quitado: medir de nuevo ya */
                    medir_bateria();
                }
                else if (segundo == 0) { medir_bateria(); }
                pintar();
            }
            if (espera && --restante == 0) { nx9_clock_screen(0); }
        }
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
    if (llamando) { fin_llamada(); }
    emparejando = 0;
    pizarra = 0;
    nx9_apps_home();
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

uint8_t nx9_clock_adjust(const uint8_t *p)
{
    if (!activo)
    {
        /* primera vez tras un reinicio: preparar pantalla, esfera y reposo */
        if (!nx9_screen_ready() && nx9_screen(1, 0, 0)) { return 2; }
        uint8_t r = nx9_clock_set(p);
        if (r) { return r; }
        nx9_screen(2, 0, 0);
        nx9_sleep_allow(255);
        return 0;
    }
    if (p[0] > 99 || p[1] < 1 || p[1] > 12 || p[2] < 1 || p[2] > 31 || p[3] > 23 || p[4] > 59 || p[5] > 59) { return 1; }
    anio = p[0]; mes = p[1]; dia = p[2]; hora = p[3]; minuto = p[4]; segundo = p[5];
    ultimo_ms = os_sys_time_get();
    min_pintado = dia_pintado = 0xFF;     /* puede cambiar solo la hora (cambio de zona) */
    if (encendida && !llamando && !emparejando && !pizarra && !nx9_apps_page()) { pintar(); }
    return 0;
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
    nx9_touch_reset();
    nx9_apps_home();
    recuperar_esfera();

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
