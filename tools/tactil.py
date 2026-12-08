#!/usr/bin/env python3
"""Sondea el tactil del reloj.
Uso: tactil.py [segundos]            reinicia el chip, pregunta quien es y muestra los toques
     tactil.py --pizarra [segundos]  pizarra de puntos en el reloj (0 la cierra)"""
import asyncio
import sys
import time

from instalar import CP, buscar

ERRORES = {1: "orden mal formada", 2: "el chip no contesta", 3: "linea de datos atascada"}
GESTOS = {0: "", 1: "deslizar abajo", 2: "deslizar arriba", 3: "deslizar izquierda", 4: "deslizar derecha",
          5: "toque", 11: "doble toque", 12: "pulsacion larga"}


async def main(segundos):
    from bleak import BleakClient
    async with BleakClient(await buscar(), timeout=30) as c:
        cola = asyncio.Queue()
        await c.start_notify(CP, lambda _, d: cola.put_nowait(bytes(d)))

        async def orden(*b):
            await c.write_gatt_char(CP, bytes([0x1D, 14, *b]), response=True)
            return await asyncio.wait_for(cola.get(), 10)

        await orden(0)
        r = await orden(1, 0xA7, 3)       # identificador, proyecto, version
        if r[2]:
            print("identificacion:", ERRORES.get(r[2], r[2]))
        else:
            print(f"identificacion: chip=0x{r[4]:02X} proyecto=0x{r[5]:02X} version={r[6]}  aviso={r[3]}")
        print(f"toca la pantalla ({segundos} s)...", flush=True)
        fin, antes, fallos, lecturas, avisos = time.time() + segundos, None, 0, 0, set()
        while time.time() < fin:
            r = await orden(1, 0x01, 6)   # gesto, dedos, X, Y
            lecturas += 1
            avisos.add(r[3])
            if r[2]:
                fallos += 1
                continue
            gesto, dedos = r[4], r[5] & 0x0F
            x, y = (r[6] & 0x0F) << 8 | r[7], (r[8] & 0x0F) << 8 | r[9]
            ahora = (gesto, dedos, x, y)
            if ahora != antes and (dedos or gesto):
                print(f"  dedos={dedos} x={x:3} y={y:3} aviso={r[3]} {GESTOS.get(gesto, gesto)}", flush=True)
            antes = ahora
        print(f"lecturas={lecturas} sin respuesta={fallos} niveles de aviso vistos={sorted(avisos)}")


async def pizarra(segundos):
    from bleak import BleakClient
    async with BleakClient(await buscar(), timeout=30) as c:
        cola = asyncio.Queue()
        await c.start_notify(CP, lambda _, d: cola.put_nowait(bytes(d)))
        await c.write_gatt_char(CP, bytes([0x1D, 14, 2, segundos]), response=True)
        r = await asyncio.wait_for(cola.get(), 10)
        print(f"pizarra {segundos} s" if r[2] == 0 else f"no se pudo ({r.hex()}): arranca antes la esfera con reloj.py")


if __name__ == "__main__":
    if sys.argv[1:2] == ["--pizarra"]:
        asyncio.run(pizarra(int(sys.argv[2]) if len(sys.argv) > 2 else 90))
    else:
        asyncio.run(main(int(sys.argv[1]) if len(sys.argv) > 1 else 30))
