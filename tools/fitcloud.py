"""Lo minimo del protocolo FitCloudPro: iniciar sesion y pedir permiso de actualizacion."""
import asyncio
import struct

ESCRIBIR = "0000ff02-0000-1000-8000-00805f9b34fb"
AVISOS = "0000ff03-0000-1000-8000-00805f9b34fb"
USUARIO = b"nx9-open"          # el usado al vincular (vincular.py)


def crc16(b):
    c = 0
    for x in b:
        c ^= x
        for _ in range(8):
            c = (c >> 1) ^ 0xA001 if c & 1 else c >> 1
    return c


async def permiso(c):
    """Devuelve (ok, texto). No escribe firmware."""
    cola, buf = asyncio.Queue(), bytearray()
    await c.start_notify(AVISOS, lambda _, d: cola.put_nowait(bytes(d)))
    car = c.services.get_characteristic(ESCRIBIR)
    resp = "write-without-response" not in car.properties

    async def escribir(t):
        for i in range(0, len(t), 20):
            await c.write_gatt_char(car, t[i:i + 20], response=resp)
            await asyncio.sleep(0.05)

    async def pedir(cmd, key, datos, key_resp, seq):
        l2 = bytes([cmd, 0, key]) + len(datos).to_bytes(2, "big") + datos
        await escribir(struct.pack(">BBHHH", 0xAB, 0, len(l2), crc16(l2), seq) + l2)
        fin = asyncio.get_running_loop().time() + 20
        while (queda := fin - asyncio.get_running_loop().time()) > 0:
            try:
                buf.extend(await asyncio.wait_for(cola.get(), queda))
            except asyncio.TimeoutError:
                break
            while len(buf) >= 8 and buf[0] == 0xAB:
                _, flags, n, suma, s = struct.unpack_from(">BBHHH", buf)
                if len(buf) < 8 + n:
                    break
                cuerpo = bytes(buf[8:8 + n])
                del buf[:8 + n]
                if flags & 0x10 or crc16(cuerpo) != suma:
                    continue
                await escribir(struct.pack(">BBHHH", 0xAB, 0x10, 0, 0, s))
                if cuerpo[:1] == bytes([cmd]) and cuerpo[2:3] == bytes([key_resp]):
                    return cuerpo[5:]
        return None

    r = await pedir(3, 19, USUARIO.ljust(32, b"\0"), 20, 0)
    if not r or r[0] != 0:
        return False, f"inicio de sesion fallido: {r.hex() if r else 'sin respuesta'}"
    await asyncio.sleep(1)
    r = await pedir(1, 1, b"", 2, 1)
    if r is None or len(r) < 2 or r[0] != 0:
        return False, f"permiso denegado: {r.hex() if r else 'sin respuesta'}"
    return True, "sesion iniciada y permiso concedido"
