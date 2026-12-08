/* NX9: servicio Bluetooth "Nordic UART" (texto en ambos sentidos). Solo recoge y envia bytes. */
#include <string.h>
#include "gatt.h"
#include "profile_server.h"
#include "nx9_phone.h"
#include "nx9_uart.h"

#define UUID_BASE(n) 0x9E, 0xCA, 0xDC, 0x24, 0x0E, 0xE5, 0xA9, 0xE0, 0x93, 0xF3, 0xA3, 0xB5, n, 0x00, 0x40, 0x6E
#define IDX_ENTRADA 2     /* movil -> reloj */
#define IDX_SALIDA  4     /* reloj -> movil */

static const uint8_t uuid_servicio[16] = { UUID_BASE(0x01) };
static T_SERVER_ID mi_id = 0xFF;
static uint8_t conexion;

static const T_ATTRIB_APPL tabla[] =
{
    {
        (ATTRIB_FLAG_VOID | ATTRIB_FLAG_LE),
        { LO_WORD(GATT_UUID_PRIMARY_SERVICE), HI_WORD(GATT_UUID_PRIMARY_SERVICE) },
        UUID_128BIT_SIZE, (void *)uuid_servicio, GATT_PERM_READ
    },
    {
        ATTRIB_FLAG_VALUE_INCL,
        {
            LO_WORD(GATT_UUID_CHARACTERISTIC), HI_WORD(GATT_UUID_CHARACTERISTIC),
            (GATT_CHAR_PROP_WRITE | GATT_CHAR_PROP_WRITE_NO_RSP)
        },
        1, NULL, GATT_PERM_READ
    },
    {
        ATTRIB_FLAG_VALUE_APPL | ATTRIB_FLAG_UUID_128BIT,
        { UUID_BASE(0x02) },
        0, NULL, GATT_PERM_WRITE_AUTHEN_MITM_REQ      /* solo un movil emparejado con codigo */
    },
    {
        ATTRIB_FLAG_VALUE_INCL,
        { LO_WORD(GATT_UUID_CHARACTERISTIC), HI_WORD(GATT_UUID_CHARACTERISTIC), GATT_CHAR_PROP_NOTIFY },
        1, NULL, GATT_PERM_READ
    },
    {
        ATTRIB_FLAG_VALUE_APPL | ATTRIB_FLAG_UUID_128BIT,
        { UUID_BASE(0x03) },
        0, NULL, GATT_PERM_NONE
    },
    {
        (ATTRIB_FLAG_VALUE_INCL | ATTRIB_FLAG_CCCD_APPL),
        {
            LO_WORD(GATT_UUID_CHAR_CLIENT_CONFIG), HI_WORD(GATT_UUID_CHAR_CLIENT_CONFIG),
            LO_WORD(GATT_CLIENT_CHAR_CONFIG_DEFAULT), HI_WORD(GATT_CLIENT_CHAR_CONFIG_DEFAULT)
        },
        2, NULL, (GATT_PERM_READ | GATT_PERM_WRITE_AUTHEN_MITM_REQ)
    },
};

static T_APP_RESULT escrito(uint8_t conn_id, T_SERVER_ID service_id, uint16_t index, T_WRITE_TYPE tipo,
                            uint16_t length, uint8_t *p_value, P_FUN_WRITE_IND_POST_PROC *post)
{
    (void)service_id;
    (void)tipo;
    (void)post;
    if (index != IDX_ENTRADA) { return APP_RESULT_ATTR_NOT_FOUND; }
    conexion = conn_id;
    nx9_phone_rx(p_value, length);
    return APP_RESULT_SUCCESS;
}

/* el movil activa o desactiva los avisos: la pila lo gestiona, aqui no hay nada que hacer */
static void suscrito(uint8_t conn_id, T_SERVER_ID service_id, uint16_t index, uint16_t bits)
{
    (void)conn_id;
    (void)service_id;
    (void)index;
    (void)bits;
}

static const T_FUN_GATT_SERVICE_CBS funciones = { NULL, escrito, suscrito };

T_SERVER_ID nx9_uart_add(void)
{
    if (!server_add_service(&mi_id, (uint8_t *)tabla, sizeof(tabla), funciones)) { mi_id = 0xFF; }
    return mi_id;
}

uint8_t nx9_uart_conn(void)
{
    return conexion;
}

void nx9_uart_send(const char *texto)
{
    if (mi_id == 0xFF) { return; }
    uint16_t quedan = strlen(texto);
    while (quedan)
    {
        uint16_t n = quedan > 20 ? 20 : quedan;
        server_send_data(conexion, mi_id, IDX_SALIDA, (uint8_t *)texto, n, GATT_PDU_TYPE_NOTIFICATION);
        texto += n;
        quedan -= n;
    }
}
