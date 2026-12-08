#!/usr/bin/env python3
"""Vincula el NX9 con este portatil y, si acepta, pide permiso para actualizar. NO actualiza."""
import asyncio
import struct

from instalar import buscar

ESCRIBIR = "0000ff02-0000-1000-8000-00805f9b34fb"
AVISOS = "0000ff03-0000-1000-8000-00805f9b34fb"
USUARIO = b"nx9-open"


def crc16(b):
    c = 0
    for x in b:
        c ^= x
        for _ in range(8):
            c = (c >> 1) ^ 0xA001 if c & 1 else c >> 1
    return c


async def main():
    from bleak import BleakClient
    async with BleakClient(await buscar(), timeout=30) as c:
        cola = asyncio.Queue()
        await c.start_notify(AVISOS, lambda _, d: cola.put_nowait(bytes(d)))
        car = c.services.get_characteristic(ESCRIBIR)
        resp = "write-without-response" not in car.properties

        async def escribir(t):
            for i in range(0, len(t), 20):
                await c.write_gatt_char(car, t[i:i + 20], response=resp)
                await asyncio.sleep(0.05)

        buf = bytearray()

        async def pedir(cmd, key, datos, key_resp, seq, plazo):
            l2 = bytes([cmd, 0, key]) + len(datos).to_bytes(2, "big") + datos
            t = struct.pack(">BBHHH", 0xAB, 0, len(l2), crc16(l2), seq) + l2
            print("enviado :", t.hex(" "))
            await escribir(t)
            fin = asyncio.get_running_loop().time() + plazo
            while (queda := fin - asyncio.get_running_loop().time()) > 0:
                try:
                    d = await asyncio.wait_for(cola.get(), queda)
                except asyncio.TimeoutError:
                    break
                print("recibido:", d.hex(" "))
                buf.extend(d)
                while len(buf) >= 8 and buf[0] == 0xAB:
                    _, flags, n, suma, s = struct.unpack_from(">BBHHH", buf)
                    if len(buf) < 8 + n:
                        break
                    cuerpo = bytes(buf[8:8 + n])
                    del buf[:8 + n]
                    if flags & 0x10:
                        print("  confirmacion", "CON ERROR" if flags & 0x20 else "correcta")
                        continue
                    if crc16(cuerpo) != suma:
                        print("  suma incorrecta")
                        continue
                    await escribir(struct.pack(">BBHHH", 0xAB, 0x10, 0, 0, s))
                    if cuerpo[:1] == bytes([cmd]) and cuerpo[2:3] == bytes([key_resp]):
                        return cuerpo[5:]
            return None

        r = await pedir(3, 17, USUARIO.ljust(32, b"\0"), 18, 0, 40)
        if not r:
            print("VINCULACION: sin respuesta. No se pide el permiso.")
            return
        print("VINCULACION:", r.hex(" "), "-> aceptada" if r[0] == 0 else "-> rechazada")
        if r[0] != 0:
            return
        await asyncio.sleep(2)
        r = await pedir(1, 1, b"", 2, 1, 20)
        if r is None or len(r) < 2:
            print("PERMISO: sin respuesta valida", r.hex(" ") if r else "")
            return
        motivo = 0 if r[0] == 0 else r[1]
        textos = {0: "PERMITIDO", 1: "bateria baja", 2: "modo ahorro de energia"}
        print("PERMISO:", r.hex(" "), "->", textos.get(motivo, "motivo desconocido"))


asyncio.run(main())
