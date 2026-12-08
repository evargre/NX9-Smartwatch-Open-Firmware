#!/usr/bin/env python3
"""Copia la flash (1 MB) con nuestra orden de solo lectura 0x1C. Se puede reanudar."""
import asyncio
import time
from pathlib import Path

from instalar import AQUI, CP, buscar

BASE, TAM, N, TANDA = 0x00800000, 0x100000, 128, 8
SALIDA = AQUI / "memoria.bin"


async def main():
    from bleak import BleakClient
    hecho = SALIDA.stat().st_size if SALIDA.exists() else 0
    t0 = time.time()
    async with BleakClient(await buscar(), timeout=30) as c:
        cola = asyncio.Queue()
        await c.start_notify(CP, lambda _, d: cola.put_nowait(bytes(d)))
        with SALIDA.open("ab") as f:
            aviso = hecho
            while hecho < TAM:
                dirs = [BASE + hecho + i * N for i in range(TANDA) if hecho + i * N < TAM]
                for d in dirs:
                    await c.write_gatt_char(CP, bytes([0x1C]) + d.to_bytes(4, "little") + bytes([N]), response=True)
                got = {}
                while len(got) < len(dirs):
                    r = await asyncio.wait_for(cola.get(), 5)
                    if r[0] == 0x9C and len(r) == 5 + N:
                        got[int.from_bytes(r[1:5], "little")] = r[5:]
                f.write(b"".join(got[d] for d in dirs))
                f.flush()
                hecho += N * len(dirs)
                if hecho - aviso >= 0x20000 or hecho >= TAM:
                    aviso = hecho
                    print(f"  {hecho // 1024} KB ({time.time() - t0:.0f} s)", flush=True)


asyncio.run(main())
