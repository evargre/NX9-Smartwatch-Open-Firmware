#!/usr/bin/env python3
"""Manda ordenes de pantalla al reloj (0x1D).
Uso: pantalla.py preparar [color] | luz | color <color> | apagar | texto "ALGO" [color]"""
import asyncio
import sys

from instalar import CP, buscar

LADO = 360
COLORES = {"rojo": 0xF800, "verde": 0x07E0, "azul": 0x001F, "blanco": 0xFFFF, "negro": 0x0000}
PASOS = {"apagar": 0, "preparar": 1, "luz": 2, "color": 3}
# letras de 5x7: una cifra en base 32 por fila (0-v), de arriba abajo
LETRAS = dict(zip("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ", (
    "ehhvhhh uhhuhhu ehggghe uhhhhhu vgguggv vgguggg ehgnhhf hhhvhhh e44444e 72222ic "
    "hiko kih ggggggv hrllhhh hhpljhh ehhhhhe uhhuggg ehhhlid uhhukih fgge11u v444444 "
    "hhhhhhe hhhhha4 hhhlllа hha4ahh hha4444 v1248gv ehjlphe 4c4444e eh1248v v2421he "
    "26aiv22 vgu11he 68guhhe v124888 ehhehhe ehhf12c 0000000").replace("hiko kih", "hikokih").replace("а", "a").split()))


def rects_texto(texto, color):
    ancho = 6 * len(texto) - 1
    escala = min(320 // ancho, 20) & ~1
    if escala < 2:
        sys.exit("texto demasiado largo (maximo 26 caracteres)")
    x, y = (LADO - ancho * escala) // 2 & ~1, (LADO - 7 * escala) // 2 & ~1
    for n, letra in enumerate(texto):
        for fila, v in enumerate(LETRAS[letra]):
            bits = format(int(v, 32), "05b") + "0"
            ini = None
            for col, b in enumerate(bits):
                if b == "1" and ini is None:
                    ini = col
                elif b == "0" and ini is not None:
                    x0, x1 = x + (6 * n + ini) * escala, x + (6 * n + col) * escala - 1
                    y0, y1 = y + fila * escala, y + (fila + 1) * escala - 1
                    yield b"".join(v.to_bytes(2, "big") for v in (x0, x1, y0, y1, color))
                    ini = None


async def main(ordenes):
    from bleak import BleakClient
    async with BleakClient(await buscar(), timeout=30) as c:
        cola = asyncio.Queue()
        await c.start_notify(CP, lambda _, d: cola.put_nowait(bytes(d)))
        for o in ordenes:
            await c.write_gatt_char(CP, o, response=True)
            r = await asyncio.wait_for(cola.get(), 10)
            if r[0] != 0x9D or r[2] != 0:
                sys.exit(f"fallo: {r.hex()} (01=orden no valida, 02=falta 'preparar')")
    print("hecho:", len(ordenes), "ordenes")


def paso(nombre, color="negro"):
    return bytes([0x1D, PASOS[nombre]]) + COLORES[color].to_bytes(2, "big")


if __name__ == "__main__":
    a = sys.argv[1:]
    try:
        if a[0] == "texto":
            fondo = paso("color", "negro")
            ordenes = [fondo] + [bytes([0x1D, 4]) + r for r in
                                 rects_texto(a[1].upper(), COLORES[a[2] if len(a) > 2 else "blanco"])]
        else:
            ordenes = [paso(a[0], a[1] if len(a) > 1 else "rojo")]
    except (IndexError, KeyError):
        sys.exit(__doc__)
    asyncio.run(main(ordenes))
