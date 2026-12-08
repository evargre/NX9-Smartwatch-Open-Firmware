/* NX9: lo que entiende del movil. Gadgetbridge trata al reloj como un Bangle.js y le manda lineas:
 *   \x10setTime(1796744000);E.setTimeZone(1.0);...
 *   \x10GB({"t":"call","cmd":"incoming","name":"...","number":"..."})
 * Los textos vienen en Latin-1 con escapes, o como atob("base64"). */
#include <string.h>
#include <stdio.h>
#include "nx9_clock.h"
#include "nx9_battery.h"
#include "nx9_uart.h"
#include "nx9_sleep.h"
#include "nx9_phone.h"

#define LINEA 256
#define TEXTO 24

static char linea[LINEA];
static uint16_t largo;

static int hex(char c)
{
    if (c >= '0' && c <= '9') { return c - '0'; }
    c |= 32;
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* deja solo lo que sabe dibujar la esfera: A-Z, 0-9, espacio, '+' y '~' (la Enye) */
static void anadir(char *out, uint8_t *n, unsigned c)
{
    static const char latin[] = "AAAAAA CEEEEIIII ~OOOOO OUUUUY  ";   /* 0xC0..0xDF y 0xE0..0xFF */
    char x = ' ';
    if (c >= 'a' && c <= 'z') { x = c - 32; }
    else if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '+') { x = c; }
    else if (c >= 0xC0 && c <= 0xFF) { x = c == 0xFF ? 'Y' : latin[(c - 0xC0) & 31]; }
    if (x == ' ' && (*n == 0 || out[*n - 1] == ' ')) { return; }
    if (*n < TEXTO) { out[(*n)++] = x; }
}

static int base64(char c)
{
    if (c >= 'A' && c <= 'Z') { return c - 'A'; }
    if (c >= 'a' && c <= 'z') { return c - 'a' + 26; }
    if (c >= '0' && c <= '9') { return c - '0' + 52; }
    return c == '+' ? 62 : c == '/' ? 63 : -1;
}

/* valor de texto de una clave; vacio si no esta, es null o es un dibujo (empieza por \0) */
static void campo(const char *clave, char *out)
{
    uint8_t n = 0;
    out[0] = 0;
    const char *p = strstr(linea, clave);
    if (!p) { return; }
    p += strlen(clave);
    if (strncmp(p, "atob(\"", 6) == 0)
    {
        uint32_t bits = 0;
        int hay = 0, primero = 1;
        for (p += 6; base64(*p) >= 0; p++)
        {
            bits = bits << 6 | base64(*p);
            hay += 6;
            if (hay >= 8)
            {
                hay -= 8;
                unsigned c = (bits >> hay) & 0xFF;
                if (primero && c == 0) { return; }
                primero = 0;
                anadir(out, &n, c);
            }
        }
    }
    else if (*p == '"')
    {
        for (p++; *p && *p != '"'; p++)
        {
            unsigned c = (uint8_t)*p;
            if (c == '\\' && p[1])
            {
                p++;
                if ((*p == 'x' && hex(p[1]) >= 0 && hex(p[2]) >= 0))
                {
                    c = hex(p[1]) * 16 + hex(p[2]);
                    p += 2;
                }
                else if (*p == 'u' && hex(p[1]) >= 0 && hex(p[2]) >= 0 && hex(p[3]) >= 0 && hex(p[4]) >= 0)
                {
                    c = hex(p[1]) << 12 | hex(p[2]) << 8 | hex(p[3]) << 4 | hex(p[4]);
                    p += 4;
                }
                else if (*p >= '0' && *p <= '7') { c = *p - '0'; }
                else if (*p == '"' || *p == '\\') { c = *p; }
                else { c = ' '; }
                if (c == 0 && n == 0) { out[0] = 0; return; }
            }
            anadir(out, &n, c);
        }
    }
    while (n && out[n - 1] == ' ') { n--; }
    out[n] = 0;
}

/* segundos desde 1970 (ya en hora local) -> {anio-2000, mes, dia, hora, minuto, segundo} */
static int fecha(uint32_t t, uint8_t *out)
{
    uint32_t dias = t / 86400, resto = t % 86400;
    uint32_t z = dias + 719468;
    uint32_t era = z / 146097, doe = z - era * 146097;
    uint32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    uint32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    uint32_t mp = (5 * doy + 2) / 153;
    uint32_t m = mp < 10 ? mp + 3 : mp - 9;
    uint32_t y = yoe + era * 400 + (m <= 2);
    if (y < 2000 || y > 2099) { return 0; }
    out[0] = y - 2000;
    out[1] = m;
    out[2] = doy - (153 * mp + 2) / 5 + 1;
    out[3] = resto / 3600;
    out[4] = resto / 60 % 60;
    out[5] = resto % 60;
    return 1;
}

static void poner_hora(const char *p)
{
    uint32_t t = 0;
    while (*p >= '0' && *p <= '9') { t = t * 10 + (*p++ - '0'); }

    int32_t desfase = 0;      /* "E.setTimeZone(-3.5)": horas con decimales */
    const char *z = strstr(linea, "E.setTimeZone(");
    if (z)
    {
        z += 14;
        int signo = 1, h = 0, cent = 0, peso = 10;
        if (*z == '-') { signo = -1; z++; }
        while (*z >= '0' && *z <= '9') { h = h * 10 + (*z++ - '0'); }
        if (*z == '.')
        {
            for (z++; *z >= '0' && *z <= '9' && peso; z++, peso /= 10) { cent += (*z - '0') * peso; }
        }
        if (h <= 14) { desfase = signo * (h * 3600 + cent * 36); }
    }

    uint8_t f[6];
    if (!fecha(t + desfase, f) || nx9_clock_adjust(f)) { return; }
    nx9_sleep_relax(nx9_uart_conn());

    uint16_t mv = nx9_battery_mv();
    if (mv)
    {
        char msg[48];
        uint8_t cargando = nx9_battery_charging();
        snprintf(msg, sizeof(msg), "{\"t\":\"status\",\"bat\":%d,\"chg\":%d}\n",
                 nx9_battery_percent(mv, cargando), cargando);
        nx9_uart_send(msg);
    }
}

static void atender(void)
{
    if (strncmp(linea, "setTime(", 8) == 0)
    {
        poner_hora(linea + 8);
        return;
    }
    if (strncmp(linea, "GB(", 3) != 0 || !strstr(linea, "\"t\":\"call\"")) { return; }
    if (strstr(linea, "\"cmd\":\"incoming\""))
    {
        char nombre[TEXTO + 1];
        campo("\"name\":", nombre);
        if (!nombre[0]) { campo("\"number\":", nombre); }
        nx9_clock_call(nombre);
    }
    else
    {
        nx9_clock_call_end();         /* contestada, rechazada o terminada */
    }
}

void nx9_phone_rx(const uint8_t *datos, uint16_t n)
{
    for (uint16_t i = 0; i < n; i++)
    {
        uint8_t c = datos[i];
        if (c == 0x10 || c == 0x03) { largo = 0; }      /* principio de una orden */
        else if (c == '\n')
        {
            linea[largo] = 0;
            largo = 0;
            atender();
        }
        else if (largo < LINEA - 1) { linea[largo++] = c; }
    }
}

void nx9_phone_reject(void)
{
    nx9_uart_send("{\"t\":\"call\",\"n\":\"REJECT\"}\n");
}
