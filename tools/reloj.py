#!/usr/bin/env python3
"""Reloj de puntos.
Uso: reloj.py                pone en hora, muestra la esfera (se apaga a los 20 s) y activa el reposo
     reloj.py --sin-reposo   igual, pero sin dejar dormir al procesador
     reloj.py --segundos N   lo mismo, apagandose a los N segundos (0 = nunca, max 255)
     reloj.py --vibrar [F] [MS] [N]  vibra N veces (fuerza F %, pulsos de MS)
     reloj.py --bateria      mide la bateria (voltaje, porcentaje y patilla del cargador)
     reloj.py --conectar N   mantiene la conexion N segundos (para ver CONECTADO)
     reloj.py --estado       lee botones, pantalla y hora del reloj, sin cambiar nada
     reloj.py --conectado N  deja dormir tambien con el movil conectado (minutos; 'siempre' o 0)
     reloj.py --reposo N     deja dormir al procesador N minutos (a prueba); 'siempre' o 0"""
import asyncio
import datetime
import sys

from pantalla import paso


async def main(args):
    from bleak import BleakClient
    from instalar import CP, buscar
    async with BleakClient(await buscar(), timeout=30) as c:
        cola = asyncio.Queue()
        await c.start_notify(CP, lambda _, d: cola.put_nowait(bytes(d)))

        async def mandar(o):
            await c.write_gatt_char(CP, o, response=True)
            r = await asyncio.wait_for(cola.get(), 10)
            if r[0] != 0x9D or r[2] != 0:
                raise SystemExit(f"fallo: {r.hex()}")
            return r

        def contar(r):
            b1, b2, on, h, m, s, rep = r[3:10]
            n = int.from_bytes(r[10:14], "little")
            t = datetime.datetime.now()
            print(f"boton1={b1} boton2={b2} pantalla={'encendida' if on else 'apagada'} "
                  f"reloj={h:02}:{m:02}:{s:02} portatil={t:%H:%M:%S} reposo={'si' if rep else 'no'} despertares={n} "
                  f"avisos_boton={r[14]} pulsaciones={r[15]} salidas={r[16]} vistas_al_salir={r[17]}")

        if "--vibrar" in args:
            v = [int(x) for x in args[args.index("--vibrar") + 1:]] + [60, 300, 3][len(args) - 1:]
            await mandar(bytes([0x1D, 12, v[0], v[1] // 10, v[2]]))
            await asyncio.sleep(v[2] * (v[1] + 150) / 1000)
            print(f"vibrado: fuerza {v[0]} %, {v[2]} x {v[1]} ms")
            return
        if "--bateria" in args:
            r = await mandar(bytes([0x1D, 11]))
            print(f"bateria={int.from_bytes(r[3:5], 'little')} mV porcentaje={r[5]} cargador={r[6]}")
            return
        if "--conectar" in args:
            await mandar(bytes([0x1D, 8]))
            print("conectado", flush=True)
            await asyncio.sleep(int(args[args.index("--conectar") + 1]))
            return
        if "--estado" in args:
            contar(await mandar(bytes([0x1D, 8])))
            return
        if "--conectado" in args:
            v = args[args.index("--conectado") + 1]
            contar(await mandar(bytes([0x1D, 13, 255 if v == "siempre" else int(v)])))
            return
        if "--reposo" in args:
            v = args[args.index("--reposo") + 1]
            contar(await mandar(bytes([0x1D, 10, 255 if v == "siempre" else int(v)])))
            return
        if "--segundos" in args:
            await mandar(bytes([0x1D, 9, int(args[args.index("--segundos") + 1])]))
        await mandar(paso("preparar", "negro"))
        await mandar(paso("luz"))
        await asyncio.sleep(1 - datetime.datetime.now().microsecond / 1e6)   # justo al cambiar de segundo
        t = datetime.datetime.now()
        await mandar(bytes([0x1D, 7, t.year - 2000, t.month, t.day, t.hour, t.minute, t.second]))
        if "--sin-reposo" not in args:
            await mandar(bytes([0x1D, 10, 255]))   # hasta el proximo reinicio del reloj
        print(f"en hora: {t:%d/%m/%Y %H:%M:%S}")


if __name__ == "__main__":
    asyncio.run(main(sys.argv[1:]))
