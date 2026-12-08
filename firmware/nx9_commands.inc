/* NX9: ordenes Bluetooth propias (0x1C leer memoria, 0x1D pantalla y reloj).
 * Se incluye dentro de dfu_service_handle_control_point_req(). */
    if (length >= 2 && p_value[0] == NX9_OP_SCREEN)
    {
        uint8_t paso = p_value[1];
        if (length == 4 && (paso == 0 || paso == 2) && nx9_clock_active())
        {
            uint8_t out[3] = { NX9_OP_SCREEN | 0x80, paso, 0 };
            nx9_clock_screen(paso == 2);
            server_send_data(conn_id, dfu_service_id, INDEX_DFU_CONTROL_POINT_CHAR_VALUE,
                             out, sizeof(out), GATT_PDU_TYPE_NOTIFICATION);
            return;
        }
        if (paso == 12 && length == 5)   /* 12: vibrar [fuerza %, pulso x10 ms, veces] */
        {
            uint8_t out[3] = { NX9_OP_SCREEN | 0x80, 12, 0 };
            out[2] = nx9_motor_buzz(p_value[2], p_value[3] * 10, p_value[4]);
            server_send_data(conn_id, dfu_service_id, INDEX_DFU_CONTROL_POINT_CHAR_VALUE,
                             out, sizeof(out), GATT_PDU_TYPE_NOTIFICATION);
            return;
        }
        if (paso == 14 && length >= 3)   /* 14: tactil. [0] reiniciar | [1, registro, n] leer | [2, segundos] pizarra */
        {
            uint8_t out[4 + NX9_TOUCH_MAX] = { NX9_OP_SCREEN | 0x80, 14, 1 };
            uint16_t n = 3;
            if (p_value[2] == 0 && length == 3)
            {
                nx9_touch_reset();
                out[2] = 0;
            }
            else if (p_value[2] == 2 && length == 4)
            {
                out[2] = nx9_clock_pad(p_value[3]);
            }
            else if (p_value[2] == 1 && length == 5 && p_value[4] <= NX9_TOUCH_MAX)
            {
                out[3] = nx9_touch_int();       /* antes de hablar con el chip */
                out[2] = nx9_touch_read(p_value[3], &out[4], p_value[4]);
                n = 4 + p_value[4];
            }
            server_send_data(conn_id, dfu_service_id, INDEX_DFU_CONTROL_POINT_CHAR_VALUE,
                             out, n, GATT_PDU_TYPE_NOTIFICATION);
            return;
        }
        if (paso == 11)   /* 11: bateria */
        {
            uint16_t mv = nx9_battery_mv();
            uint8_t out[7] = { NX9_OP_SCREEN | 0x80, 11, 0, mv & 0xFF, mv >> 8,
                               mv ? nx9_battery_percent(mv, nx9_battery_charging()) : 0xFF, nx9_battery_probe()
                             };
            server_send_data(conn_id, dfu_service_id, INDEX_DFU_CONTROL_POINT_CHAR_VALUE,
                             out, sizeof(out), GATT_PDU_TYPE_NOTIFICATION);
            return;
        }
        if ((paso >= 8 && paso <= 10) || paso == 13)   /* 8: estado | 9: apagado | 10: reposo | 13: conectado */
        {
            uint8_t out[19] = { NX9_OP_SCREEN | 0x80, paso, 0 };
            if (paso == 9 && length == 3) { nx9_clock_timeout(p_value[2]); }
            if (paso == 10 && length == 3) { nx9_sleep_allow(p_value[2]); }
            if (paso == 13 && length == 3) { nx9_sleep_link(p_value[2]); }
            nx9_sleep_diag(&out[16]);
            nx9_clock_state(&out[3]);
            server_send_data(conn_id, dfu_service_id, INDEX_DFU_CONTROL_POINT_CHAR_VALUE,
                             out, sizeof(out), GATT_PDU_TYPE_NOTIFICATION);
            return;
        }
        if (paso != 0 && paso != 2 && paso != 7)
        {
            nx9_clock_release(1);
        }
        if (length == 8 && p_value[1] == 7)
        {
            uint8_t out[3] = { NX9_OP_SCREEN | 0x80, 7, 0 };
            out[2] = nx9_clock_set(&p_value[2]);
            server_send_data(conn_id, dfu_service_id, INDEX_DFU_CONTROL_POINT_CHAR_VALUE,
                             out, sizeof(out), GATT_PDU_TYPE_NOTIFICATION);
            return;
        }
    }
    else if (length > 0 && p_value[0] != NX9_OP_READ)
    {
        nx9_clock_release(0);   /* actualizacion en marcha: no estorbar */
    }

    if (length > 0 && p_value[0] == NX9_OP_READ)
    {
        uint32_t addr;
        uint8_t len;
        if (nx9_parse_read(p_value, length, &addr, &len))
        {
            uint8_t out[5 + NX9_MAX_READ];
            out[0] = NX9_OP_READ | 0x80;
            memcpy(&out[1], &p_value[1], 4);
            memcpy(&out[5], (const void *)addr, len);
            server_send_data(conn_id, dfu_service_id, INDEX_DFU_CONTROL_POINT_CHAR_VALUE,
                             out, 5 + len, GATT_PDU_TYPE_NOTIFICATION);
        }
        return;
    }

    if (length == 4 && p_value[0] == NX9_OP_SCREEN)
    {
        uint8_t out[3];
        out[0] = NX9_OP_SCREEN | 0x80;
        out[1] = p_value[1];
        out[2] = nx9_screen(p_value[1], p_value[2], p_value[3]);
        server_send_data(conn_id, dfu_service_id, INDEX_DFU_CONTROL_POINT_CHAR_VALUE,
                         out, sizeof(out), GATT_PDU_TYPE_NOTIFICATION);
        return;
    }

    if (length == 12 && p_value[0] == NX9_OP_SCREEN && p_value[1] == 4)
    {
        uint8_t out[3] = { NX9_OP_SCREEN | 0x80, 4, 0 };
        out[2] = nx9_screen_rect(&p_value[2]);
        server_send_data(conn_id, dfu_service_id, INDEX_DFU_CONTROL_POINT_CHAR_VALUE,
                         out, sizeof(out), GATT_PDU_TYPE_NOTIFICATION);
        return;
    }

    if (length >= 3 && p_value[0] == NX9_OP_SCREEN && p_value[1] == 5)
    {
        uint8_t out[3] = { NX9_OP_SCREEN | 0x80, 5, 0 };
        out[2] = nx9_screen_cmd(&p_value[2], length - 2);
        server_send_data(conn_id, dfu_service_id, INDEX_DFU_CONTROL_POINT_CHAR_VALUE,
                         out, sizeof(out), GATT_PDU_TYPE_NOTIFICATION);
        return;
    }

