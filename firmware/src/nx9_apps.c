/* NX9: navegacion tactil, cronometro y temporizador, con estetica de puntos.
 * El tiempo se calcula con el contador del sistema, asi que sigue contando con la pantalla apagada. */
#include "os_sched.h"
#include "nx9_screen.h"
#include "nx9_clock.h"
#include "nx9_motor.h"
#include "nx9_touch.h"
#include "nx9_apps.h"

#define A_BLANCO 0xFFFF
#define A_ROJO   0xF800
#define A_NEGRO  0x0000
#define A_GRIS   0x39E7

#define PAGINAS   3
#define DESLIZAR  60      /* pixeles para que cuente como deslizar */
#define QUIETO    25      /* menos que esto es un toque */
#define LARGO_MS  800
#define AVISO_S   30

static uint8_t a_pagina;
/* dedo */
static uint8_t a_dedo, a_largo, a_movido, a_fallos;
static uint8_t a_ignorar;      /* el dedo ya ha servido: no contar nada mas hasta soltar */
static int a_x0, a_y0, a_x1, a_y1;
static uint64_t a_t0;
/* cronometro */
static uint8_t c_corre;
static uint64_t c_acum, c_desde;
/* temporizador */
static uint8_t t_min = 5, t_corre, t_pausa, t_sonando;
static uint64_t t_fin, t_quedan;
/* lo que hay en pantalla */
static uint8_t a_estado;       /* indicador dibujado abajo: 1 contando, 2 pausa, 3 parado */
static char a_cifras[5];
static char a_decima;

static uint64_t ahora_ms(void)
{
    return os_sys_time_get();
}

static uint64_t crono_ms(void)
{
    return c_acum + (c_corre ? ahora_ms() - c_desde : 0);
}

static uint64_t tempo_ms(void)
{
    if (t_corre) { return t_fin > ahora_ms() ? t_fin - ahora_ms() : 0; }
    return t_pausa ? t_quedan : (uint64_t)t_min * 60000;
}

/* una cifra grande: pinta los 35 puntos, encendidos o no, para no tener que borrar antes */
static void cifra(char c, uint16_t x, uint16_t y, uint8_t sep, uint8_t n)
{
    const uint8_t *g = nx9_clock_glyph(c);
    for (int fila = 0; fila < 7; fila++)
    {
        for (int col = 0; col < 5; col++)
        {
            nx9_screen_dot(x + col * sep, y + fila * sep, n, g[fila] & (16 >> col) ? A_BLANCO : A_NEGRO);
        }
    }
}

/* MM:SS grande; solo repinta las cifras que cambian */
static void reloj_grande(uint32_t seg, uint16_t y)
{
    static const uint8_t columna[4] = { 0, 6, 14, 20 };
    uint32_t m = seg / 60 % 100;
    char s[4] = { '0' + m / 10, '0' + m % 10, '0' + seg % 60 / 10, '0' + seg % 10 };
    for (int i = 0; i < 4; i++)
    {
        if (s[i] != a_cifras[i])
        {
            a_cifras[i] = s[i];
            cifra(s[i], 56 + columna[i] * 10, y, 10, 8);
        }
    }
    if (!a_cifras[4])
    {
        a_cifras[4] = ':';
        nx9_screen_dot(176, y + 20, 8, A_ROJO);
        nx9_screen_dot(176, y + 40, 8, A_ROJO);
    }
}

static void puntos_pagina(void)
{
    for (int i = 0; i < PAGINAS; i++)
    {
        nx9_screen_dot(164 + i * 14, 322, 6, i == a_pagina ? A_BLANCO : A_GRIS);
    }
}

static void signo(uint16_t cx, uint8_t mas)
{
    for (int i = -2; i <= 2; i++)
    {
        nx9_screen_dot(cx + i * 8 - 3, 252, 6, A_BLANCO);
        if (mas && i) { nx9_screen_dot(cx - 3, 252 + i * 8, 6, A_BLANCO); }
    }
}

static void olvidar_pintado(void)
{
    for (int i = 0; i < 5; i++) { a_cifras[i] = 0; }
    a_decima = 0;
    a_estado = 0;
}

void nx9_apps_paint(void)
{
    olvidar_pintado();
    if (t_sonando)
    {
        nx9_clock_text("TIEMPO", 6, 5, 160);
        return;
    }
    if (a_pagina == 1) { nx9_clock_text("CRONO", 4, 3, 70); }
    else if (a_pagina == 2) { nx9_clock_text("TEMPORIZADOR", 3, 2, 70); }
    puntos_pagina();
    nx9_apps_update();
}

/* lo de abajo (punto rojo, PAUSA, botones): solo se redibuja cuando cambia */
static void pintar_estado(void)
{
    uint8_t e = a_pagina == 1 ? (c_corre ? 1 : c_acum ? 2 : 3) : (t_corre ? 1 : t_pausa ? 2 : 3);
    if (e == a_estado) { return; }
    a_estado = e;
    if (a_pagina == 1)
    {
        nx9_screen_fill(110, 249, 274, 303, A_NEGRO);
        if (e == 1) { nx9_screen_dot(174, 286, 12, A_ROJO); }
        else { nx9_clock_text(e == 2 ? "PAUSA" : "TOCA", 3, 2, 280); }
    }
    else
    {
        nx9_screen_fill(60, 299, 232, 281, A_NEGRO);
        if (e == 1) { nx9_screen_dot(174, 262, 12, A_ROJO); }
        else if (e == 2) { nx9_clock_text("PAUSA", 3, 2, 258); }
        else
        {
            signo(96, 0);
            signo(264, 1);
        }
    }
}

void nx9_apps_update(void)
{
    if (t_sonando || !a_pagina) { return; }
    pintar_estado();
    if (a_pagina == 1)
    {
        uint64_t ms = crono_ms();
        reloj_grande((uint32_t)(ms / 1000), 128);
        char d = '0' + (char)(ms / 100 % 10);
        if (d != a_decima)
        {
            a_decima = d;
            nx9_screen_dot(160, 248, 4, A_ROJO);
            cifra(d, 170, 224, 5, 4);
        }
    }
    else
    {
        reloj_grande((uint32_t)((tempo_ms() + 999) / 1000), 128);
    }
}

static void notar(void)
{
    nx9_motor_buzz(40, 40, 1);
}

static void sumar(int minutos)
{
    if (t_corre || t_pausa) { return; }
    int m = t_min + minutos;
    t_min = m < 1 ? 1 : m > 99 ? 99 : m;
}

static void toque(int x, int y)
{
    if (a_pagina == 1)
    {
        if (c_corre) { c_acum = crono_ms(); c_corre = 0; }
        else { c_desde = ahora_ms(); c_corre = 1; }
    }
    else if (a_pagina == 2)
    {
        if (!t_corre && !t_pausa && y >= 225) { sumar(x < 180 ? -1 : 1); }
        else if (t_corre) { t_quedan = tempo_ms(); t_corre = 0; t_pausa = 1; }
        else { t_fin = ahora_ms() + tempo_ms(); t_corre = 1; t_pausa = 0; }
    }
    else { return; }
    notar();
}

static void mantener(void)
{
    if (a_pagina == 1) { c_corre = 0; c_acum = 0; }
    else if (a_pagina == 2) { t_corre = 0; t_pausa = 0; }
    else { return; }
    notar();
}

static uint8_t deslizar(int dx, int dy)
{
    int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    if (ax >= ay)
    {
        if (dx < 0 && a_pagina < PAGINAS - 1) { a_pagina++; return 2; }
        if (dx > 0 && a_pagina > 0) { a_pagina--; return 3; }
    }
    else if (a_pagina == 2)
    {
        sumar(dy < 0 ? 5 : -5);         /* hacia arriba suma */
    }
    else if (a_pagina == 0)
    {
        return dy < 0 ? 4 : 5;          /* en la esfera, cambiar de esfera */
    }
    return 1;
}

uint8_t nx9_apps_touch(void)
{
    uint8_t r[6];                       /* gesto, dedos, X alto/bajo, Y alto/bajo */
    uint8_t fallo = nx9_touch_read(0x01, r, 6);
    if (fallo)
    {
        if (!a_dedo || ++a_fallos < 5) { return 0; }    /* si deja de contestar, soltar */
    }
    else { a_fallos = 0; }

    int x = fallo ? 0 : (r[2] & 0x0F) << 8 | r[3];
    int y = fallo ? 0 : (r[4] & 0x0F) << 8 | r[5];
    uint8_t apoyado = !fallo && (r[1] & 0x0F) && x < NX9_LADO && y < NX9_LADO;
    if (a_ignorar)
    {
        a_ignorar = apoyado;
        return 0;
    }
    if (apoyado)
    {
        if (!a_dedo)
        {
            a_dedo = 1;
            a_largo = a_movido = 0;
            a_x0 = x;
            a_y0 = y;
            a_t0 = ahora_ms();
        }
        a_x1 = x;
        a_y1 = y;
        if (x - a_x0 > QUIETO || a_x0 - x > QUIETO || y - a_y0 > QUIETO || a_y0 - y > QUIETO) { a_movido = 1; }
        if (!a_movido && !a_largo && ahora_ms() - a_t0 >= LARGO_MS)
        {
            a_largo = 1;
            mantener();
        }
        return 1;
    }
    if (!a_dedo) { return 0; }
    a_dedo = 0;

    int dx = a_x1 - a_x0, dy = a_y1 - a_y0;
    if (dx >= DESLIZAR || -dx >= DESLIZAR || dy >= DESLIZAR || -dy >= DESLIZAR) { return deslizar(dx, dy); }
    if (!a_movido && !a_largo) { toque(a_x0, a_y0); }
    return 1;
}

uint8_t nx9_apps_page(void)
{
    return a_pagina;
}

uint8_t nx9_apps_running(void)
{
    return (a_pagina == 1 && c_corre) || (a_pagina == 2 && t_corre);
}

uint8_t nx9_apps_timing(void)
{
    return t_corre;
}

uint8_t nx9_apps_expired(void)
{
    return t_corre && ahora_ms() >= t_fin;
}

/* anillo de puntos rojos que parpadea */
static void anillo(uint16_t color)
{
    static const int16_t p[24][2] =
    {
        { 160, 0 }, { 155, 41 }, { 139, 80 }, { 113, 113 }, { 80, 139 }, { 41, 155 },
        { 0, 160 }, { -41, 155 }, { -80, 139 }, { -113, 113 }, { -139, 80 }, { -155, 41 },
        { -160, 0 }, { -155, -41 }, { -139, -80 }, { -113, -113 }, { -80, -139 }, { -41, -155 },
        { 0, -160 }, { 41, -155 }, { 80, -139 }, { 113, -113 }, { 139, -80 }, { 155, -41 }
    };
    for (int i = 0; i < 24; i++) { nx9_screen_dot(175 + p[i][0], 175 + p[i][1], 10, color); }
}

void nx9_apps_ring(void)
{
    t_corre = 0;
    t_pausa = 0;
    t_sonando = AVISO_S;
    a_pagina = 2;
    a_ignorar = a_dedo;
    a_dedo = 0;
    nx9_screen_fill(0, NX9_LADO - 1, 0, NX9_LADO - 1, A_NEGRO);
    nx9_apps_paint();
    anillo(A_ROJO);
    nx9_motor_buzz(90, 700, 2);
}

uint8_t nx9_apps_ringing(void)
{
    return t_sonando != 0;
}

void nx9_apps_ring_second(void)
{
    if (!t_sonando) { return; }
    if (--t_sonando == 0)
    {
        nx9_apps_ring_stop();
        return;
    }
    anillo(t_sonando & 1 ? A_GRIS : A_ROJO);
    if (t_sonando % 3 == 0) { nx9_motor_buzz(90, 700, 2); }
}

void nx9_apps_ring_stop(void)
{
    t_sonando = 0;
    a_ignorar = a_dedo;
    a_dedo = 0;
    nx9_motor_buzz(0, 0, 0);
}

void nx9_apps_screen_off(void)
{
    a_dedo = 0;
    if (!nx9_apps_running() && !(a_pagina == 1 && c_acum) && !(a_pagina == 2 && t_pausa)) { a_pagina = 0; }
}

void nx9_apps_home(void)
{
    if (t_sonando) { nx9_apps_ring_stop(); }
    a_pagina = 0;
    a_dedo = 0;
}
