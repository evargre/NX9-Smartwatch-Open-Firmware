#!/usr/bin/env python3
"""Hace en el kit de Realtek (ejemplo silent_ota) los cambios que necesita el NX9.
Uso: aplicar_cambios.py CARPETA_DEL_KIT     (sobre archivos sin modificar)"""
import re
import sys
from pathlib import Path

SDK = Path(sys.argv[1])
PROY = "board/evb_stack_img/silent_ota_gcc/"
NOMBRE = "NX9-OPEN"


def editar(ruta, patron, nuevo, veces=1):
    f = SDK / ruta
    s = f.read_bytes().decode("utf-8", "surrogateescape").replace("\r\n", "\n")
    s, n = re.subn(patron, nuevo, s, flags=re.M)
    if n != veces:
        sys.exit(f"{ruta}: esperaba {veces} coincidencia(s) de {patron!r} y hay {n}. ¿Otra version del kit?")
    f.write_bytes(s.encode("utf-8", "surrogateescape"))


def antes(ruta, marca, texto):
    editar(ruta, "^(?=" + re.escape(marca) + ")", lambda _: texto)


def vaciar(ruta, firma):
    """Deja sin cuerpo una funcion del ejemplo, para no tocar patillas que en el NX9 son otra cosa."""
    editar(ruta, r"^(" + re.escape(firma) + r"\n\{\n)(?:.*\n)*?(\}\n)", r"\1    /* NX9: no tocar patillas */\n\2")


def poner(ruta, nombre, valor):
    editar(ruta, r"^(#define " + nombre + r"[ \t]+)\d+", r"\g<1>" + str(valor))


# compilacion
antes(PROY + "Makefile", "../../../src/platform/dfu_flash.c", "".join(
    f"../../../src/{x} \\\n" for x in (
        "app/silent_ota/nx9_screen.c", "app/silent_ota/nx9_clock.c", "app/silent_ota/nx9_sleep.c",
        "app/silent_ota/nx9_battery.c", "app/silent_ota/reset_watch_dog_timer.c",
        "mcu/peripheral/rtl876x_adc.c", "mcu/peripheral/rtl876x_if8080.c", "mcu/peripheral/rtl876x_tim.c")))
antes(PROY + "Makefile", "../../../bin/upperstack_img/upperstack_0_0/gap_utils.a", "../../../bin/adc.a \\\n")

# configuracion: nada de reposo ni reloj rapido al arrancar, y watchdog activo
for nombre in ("DLPS_EN", "ENABLE_SWITCH_TO_90M_CLK", "ENABLE_FLASH_TRY_4BIT_MODE"):
    poner(PROY + "board.h", nombre, 0)
poner(PROY + "otp_config.h", "ROM_WATCH_DOG_ENABLE", 1)

# programa principal
MAIN = "src/app/silent_ota/main.c"
editar(MAIN, r'"RealTekDfu"', f'"{NOMBRE}"')
editar(MAIN, r"'R', 'e', 'a', 'l', 'T', 'e', 'k', 'D', 'f', 'u',", ", ".join(f"'{c}'" for c in NOMBRE) + ",")
editar(MAIN, r"0x0B,(?=[^\n]*\n\s+GAP_ADTYPE_LOCAL_NAME_COMPLETE)", f"0x{len(NOMBRE) + 1:02X},")
for firma in ("void pinmux_configuration(void)", "void pad_configuration(void)", "void driver_init(void)"):
    vaciar(MAIN, firma)
editar(MAIN, r"^[ \t]+KEY_INT_Handle\(\);.*\n", "")

# aviso del reloj en la tarea de la aplicacion
APP = "src/app/silent_ota/silent_ota_application.c"
antes(APP, "#include <trace.h>", '#include "nx9_clock.h"\n')
antes(APP, "    case IO_MSG_TYPE_DFU_VALID_FW:", """    case IO_MSG_TYPE_TIMER:
        if (io_msg.subtype == NX9_CLOCK_MSG)
        {
            nx9_clock_tick();
        }
        break;
""")

# ordenes Bluetooth propias
DFU = "src/ble/profile/server/dfu_service.c"
antes(DFU, '#include "gatt.h"', "".join(
    f'#include "nx9_{x}.h"\n' for x in ("read", "screen", "clock", "battery", "sleep")))
antes(DFU, "    dfu_control_point.opcode = *p_value;", '#include "nx9_commands.inc"\n')
