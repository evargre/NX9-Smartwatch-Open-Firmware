#!/usr/bin/env python3
"""Instalador OTA del NX9 (Realtek RTL8762D).

  Antes: export NX9_MAC=XX:XX:XX:XX:XX:XX   (la direccion Bluetooth de TU reloj)

  venv/bin/python instalar.py                   SIMULA los tres pasos. No usa Bluetooth.
  venv/bin/python instalar.py --instalar PASO   INSTALA de verdad: patch, stack o app.

Una instalacion real borra el firmware original y NO tiene vuelta atras.
Protocolo: dfu_service.c del kit de Realtek y ota_flash.py de bsw051-open-firmware.
"""
import argparse
import asyncio
import hashlib
import os
import struct
import sys
from pathlib import Path

from Crypto.Cipher import AES

from fitcloud import permiso

AQUI = Path(__file__).resolve().parent
MAC = os.environ.get("NX9_MAC", "").upper()   # direccion de TU reloj
NOMBRE = "NX9-OPEN"                            # como se anuncia con este firmware
CP = "00006487-3c17-d293-8e48-14fe2e4da212"
DATOS = "00006387-3c17-d293-8e48-14fe2e4da212"
INFO = "0000fff1-0000-1000-8000-00805f9b34fb"
FFD1 = "0000ffd1-0000-1000-8000-00805f9b34fb"
# paso: (archivo, image_id, sha256). patch y stack salen del kit de Realtek; la app la compilas tu.
PASOS = {
    "patch": ("1_patch.bin", 0x2792, "bc46a003b912cd1502032866650d6f04911a962214513ddcd89a198e091df4cd"),
    "stack": ("2_stack.bin", 0x279A, "1841e16d2269212440951c7a8d1851fc2f54aa609498bc0f23aed9b5de080b81"),
    "app":   ("3_app.bin",   0x2793, None),
}
PATCH_ORIGINAL = "0.0.240.5"
PATCH_NUEVO = "0.0.440.4"
APP_ORIGINAL = "1.0.0.18"


class Alto(Exception):
    pass


def clave():
    """Clave AES de las actualizaciones (64 cifras hex). No se incluye: ver README."""
    f = AQUI / "clave_ota.txt"
    if not f.exists():
        raise Alto("falta clave_ota.txt (ver README)")
    return bytes.fromhex(f.read_text().strip())


def cifrar(b):
    n = len(b) // 16 * 16
    return AES.new(clave(), AES.MODE_ECB).encrypt(b[:n]) + b[n:] if n else b


def crc(b):
    if len(b) % 2:
        raise Alto("bloque de longitud impar")
    x = 0
    for (palabra,) in struct.iter_unpack("<H", b):
        x ^= palabra
    return ((x & 0xFF) << 8) | (x >> 8)


def version(v):
    return f"{v & 0xF}.{(v >> 4) & 0xFF}.{(v >> 12) & 0x7FFF}.{(v >> 27) & 0x1F}"


def cargar(paso):
    nombre, image_id, sha = PASOS[paso]
    bruto = (AQUI / "firmware" / nombre).read_bytes()
    suma = hashlib.sha256(bruto).hexdigest()
    if sha is None:
        print(f"  {nombre} sha256={suma}")
    elif suma != sha:
        raise Alto(f"{nombre}: no es el archivo esperado (sha256 distinto)")
    img = bruto[0x200:]                     # fuera la cabecera MP de 512 bytes
    tipo, iid = img[0], struct.unpack_from("<H", img, 4)[0]
    total = struct.unpack_from("<I", img, 8)[0] + 1024
    if tipo != 9 or iid != image_id or total != len(img):
        raise Alto(f"{nombre}: cabecera incorrecta (chip={tipo}, id={iid:#x}, tamano={total})")
    return img


async def pedir(enlace, orden, plazo=10):
    r = await enlace.orden(orden, plazo)
    if r is None or len(r) < 3 or r[0] != 0x10 or r[1] != orden[0] or r[2] != 1:
        raise Alto(f"orden {orden[0]:#04x} rechazada o sin respuesta: {r.hex() if r else None}")
    return r


async def version_de(enlace, image_id):
    r = await pedir(enlace, bytes([0x06]) + image_id.to_bytes(2, "little"))
    return version(struct.unpack_from("<I", r, 3)[0])


async def transferir(enlace, img):
    """Envia y valida una imagen. NO la activa."""
    iid = img[4:6]
    r = await pedir(enlace, bytes([0x09]))
    maximo, mtu = struct.unpack_from("<HH", r, 3)
    paquete = min(240, (mtu - 3) & ~15)
    if paquete < 16 or maximo < paquete:
        raise Alto(f"MTU o buffer demasiado pequenos (mtu={mtu}, buffer={maximo})")
    por_bloque = max(1, (maximo - 12) // paquete)
    print(f"  buffer={maximo} mtu={mtu} paquete={paquete}")
    await pedir(enlace, bytes([0x01]) + cifrar(img[:12] + bytes(4)))   # AQUI empieza a escribir
    await enlace.orden(bytes([0x02]) + iid + (12).to_bytes(4, "little"), None)
    pos = 12
    while pos < len(img):
        bloque = b""
        for _ in range(por_bloque):
            trozo = img[pos + len(bloque): pos + len(bloque) + paquete]
            if not trozo:
                break
            c = cifrar(trozo)
            await enlace.dato(c)
            bloque += c
        await pedir(enlace, bytes([0x0A]) + struct.pack("<HH", len(bloque), crc(bloque)))
        pos += len(bloque)
        print(f"\r  {pos}/{len(img)} bytes", end="", flush=True)
    print()
    await pedir(enlace, bytes([0x03]) + iid, 30)


class RelojFalso:
    """Imita lo que hace dfu_service.c. No prueba que el reloj real se comporte igual."""

    def __init__(self):
        self.buf, self.img = b"", b""

    async def orden(self, o, plazo):
        ok = bytes([0x10, o[0], 1])
        if o[0] == 0x09:
            return ok + struct.pack("<HH", 2048, 247)
        if o[0] == 0x01:
            claro = AES.new(clave(), AES.MODE_ECB).decrypt(o[1:17])
            self.img, self.buf = claro[:12], b""
            return ok if claro[0] == 9 else bytes([0x10, 1, 2])
        if o[0] == 0x0A:
            tam, suma = struct.unpack_from("<HH", o, 1)
            if tam != len(self.buf) or suma != crc(self.buf):
                return bytes([0x10, 0x0A, 5])
            n = len(self.buf) // 16 * 16
            self.img += AES.new(clave(), AES.MODE_ECB).decrypt(self.buf[:n]) + self.buf[n:]
            self.buf = b""
        return ok

    async def dato(self, d):
        self.buf += d
        if len(self.buf) > 2048:
            raise Alto("el reloj falso desbordaria su buffer")


class RelojReal:
    def __init__(self, cliente):
        self.c, self.cola = cliente, asyncio.Queue()

    async def orden(self, o, plazo):
        while not self.cola.empty():
            self.cola.get_nowait()
        await self.c.write_gatt_char(CP, o, response=True)
        if plazo is None:
            return None
        try:
            return await asyncio.wait_for(self.cola.get(), plazo)
        except asyncio.TimeoutError:
            return None

    async def dato(self, d):
        await self.c.write_gatt_char(DATOS, d, response=False)
        await asyncio.sleep(0.01)


async def buscar():
    from bleak import BleakScanner
    for _ in range(6):
        for mac, (disp, anuncio) in (await BleakScanner.discover(timeout=10, return_adv=True)).items():
            # con NX9_MAC solo vale ese reloj; sin ella, solo uno que ya lleve este firmware
            if mac.upper() == MAC if MAC else (anuncio.local_name or disp.name) == NOMBRE:
                print(f"  encontrado {mac} ({anuncio.local_name or disp.name})")
                return disp
    raise Alto("el reloj no aparece")


async def buscar_modo_ota():
    """El BeeTgt que anuncia NUESTRA direccion original; ningun otro."""
    from bleak import BleakScanner
    nuestra = bytes.fromhex(MAC.replace(":", ""))
    for _ in range(4):
        for mac, (disp, anuncio) in (await BleakScanner.discover(timeout=8, return_adv=True)).items():
            if (anuncio.local_name or disp.name) == "BeeTgt" and anuncio.manufacturer_data.get(93) == nuestra:
                print(f"  en modo de actualizacion: {mac}")
                return disp
    raise Alto("no aparece en modo de actualizacion; no se ha enviado firmware")


async def enviar_y_activar(enlace, img):
    await transferir(enlace, img)
    print("Imagen validada. Activando y reiniciando...")
    try:
        await enlace.orden(bytes([0x04]), None)
    except Exception as e:             # es normal que corte la conexion
        print(f"  (conexion cortada: {e})")


async def instalar(paso):
    from bleak import BleakClient
    if not MAC:
        raise Alto("define NX9_MAC con la direccion de tu reloj")
    img = cargar(paso)
    marca = AQUI / "pila_instalada"
    if paso == "app" and not marca.exists():
        raise Alto("primero hay que completar el paso 'stack'")
    if not sys.stdin.isatty():
        raise Alto("la instalacion real solo se lanza a mano desde una terminal")
    async with BleakClient(await buscar(), timeout=30) as c:
        enlace = RelojReal(c)
        info = bytes(await c.read_gatt_char(INFO))
        if info[0] != 9:
            raise Alto(f"chip inesperado: {info.hex()}")
        await c.start_notify(CP, lambda _, d: enlace.cola.put_nowait(bytes(d)))
        patch = await version_de(enlace, 0x2792)
        esperado = PATCH_ORIGINAL if paso == "patch" else PATCH_NUEVO
        # la app se puede reinstalar; el patch y la pila se instalan en orden
        if patch != esperado:
            raise Alto(f"parche {patch}, para el paso '{paso}' se esperaba {esperado}")
        print(f"Paso '{paso}'. Esto BORRA firmware del reloj y no hay vuelta atras.")
        print("El reloj debe estar cargando y con bateria suficiente (no se puede leer por Bluetooth).")
        if input("Escribe BORRAR NX9 para continuar: ") != "BORRAR NX9":
            raise Alto("cancelado, no se ha escrito nada")
        # lo decide el firmware que esta en marcha, no el paso: la app original exige OTA normal
        normal = await version_de(enlace, 0x2793) == APP_ORIGINAL
        if normal:
            ok, texto = await permiso(c)
            print(" ", texto)
            if not ok:
                raise Alto("sin permiso, no se ha enviado firmware")
            await c.write_gatt_char(FFD1, b"\x01", response=False)
            await asyncio.sleep(3)
        else:                             # nuestro firmware: OTA silenciosa
            await enviar_y_activar(enlace, img)
    if normal:
        async with BleakClient(await buscar_modo_ota(), timeout=30) as c:
            enlace = RelojReal(c)
            await c.start_notify(CP, lambda _, d: enlace.cola.put_nowait(bytes(d)))
            dentro = await version_de(enlace, 0x2792)
            if dentro != esperado:
                raise Alto(f"en modo OTA el parche dice {dentro}; no se ha enviado firmware")
            await enviar_y_activar(enlace, img)
    await asyncio.sleep(20)
    async with BleakClient(await buscar(), timeout=30) as c:
        enlace = RelojReal(c)
        await c.start_notify(CP, lambda _, d: enlace.cola.put_nowait(bytes(d)))
        if paso == "stack":
            marca.touch()
        print("El reloj ha vuelto. Parche:", await version_de(enlace, 0x2792),
              "| App:", await version_de(enlace, 0x2793))


async def comprobar():
    """Solo lee el chip y pregunta versiones (orden 0x06). No escribe firmware."""
    from bleak import BleakClient
    async with BleakClient(await buscar(), timeout=30) as c:
        enlace = RelojReal(c)
        print("  info:", bytes(await c.read_gatt_char(INFO)).hex(), "| MTU:", c.mtu_size)
        await c.start_notify(CP, lambda _, d: enlace.cola.put_nowait(bytes(d)))
        patch = await version_de(enlace, 0x2792)
        print("  parche:", patch, "| app:", await version_de(enlace, 0x2793))
        print("  listo para 'patch'" if patch == PATCH_ORIGINAL else "  OJO: parche distinto del esperado")


async def simular():
    for paso in PASOS:
        img = cargar(paso)
        falso = RelojFalso()
        print(f"SIMULACION '{paso}' ({len(img)} bytes)")
        await transferir(falso, img)
        if falso.img != img:
            raise Alto("lo recibido no coincide con el archivo")
        print("  correcto")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--instalar", choices=PASOS, help="instalacion REAL de un paso")
    p.add_argument("--comprobar", action="store_true", help="prueba la conexion sin escribir")
    a = p.parse_args()
    try:
        asyncio.run(comprobar() if a.comprobar else instalar(a.instalar) if a.instalar else simular())
    except Alto as e:
        sys.exit(f"\nALTO: {e}")


if __name__ == "__main__":
    main()
