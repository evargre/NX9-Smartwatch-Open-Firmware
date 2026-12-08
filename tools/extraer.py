#!/usr/bin/env python3
"""Saca de la memoria de TU reloj la secuencia de la pantalla y las curvas de bateria.
Uso: extraer.py memoria.bin        (la copia que hace copiar_memoria.py)
Escribe en firmware/local/, que no se publica. Solo vale para el firmware de fabrica 1.0.0.18."""
import struct
import sys
from pathlib import Path

BASE = 0x800000
INICIO = 0x8698DE                                   # funcion que arranca la pantalla
LLAMADAS = {0x8697AC: "C", 0x8697A0: "D", 0x866210: "W"}   # orden, dato, espera
CURVAS = (0x89F920, 0x89FAB4)                       # descarga, carga


def salto(pc, x, y):
    s, j1, j2 = (x >> 10) & 1, (y >> 13) & 1, (y >> 11) & 1
    v = s << 24 | (1 ^ j1 ^ s) << 23 | (1 ^ j2 ^ s) << 22 | (x & 0x3FF) << 12 | (y & 0x7FF) << 1
    return pc + 4 + (v - (1 << 25) if s else v)


def secuencia(d):
    """Recorre la funcion siguiendo sus saltos y apunta que envia a la pantalla."""
    h = lambda a: struct.unpack_from("<H", d, a - BASE)[0]
    pc, r, ev = INICIO, [None] * 16, []

    def llamada(destino):
        if destino not in LLAMADAS or r[0] is None:
            sys.exit(f"llamada no prevista en {pc:#x}: este reloj no es como el estudiado")
        ev.append((LLAMADAS[destino], r[0]))
        for i in (0, 1, 2, 3, 12):
            r[i] = None

    for _ in range(5000):
        x = h(pc)
        if x & 0xF800 == 0x2000:
            r[(x >> 8) & 7] = x & 0xFF
            pc += 2
        elif x & 0xFFC0 == 0:
            r[x & 7] = r[(x >> 3) & 7]
            pc += 2
        elif x & 0xFF00 == 0x4600:
            r[((x >> 4) & 8) | (x & 7)] = r[(x >> 3) & 15]
            pc += 2
        elif x & 0xF800 == 0xE000:
            o = x & 0x7FF
            t = pc + 4 + 2 * (o - 2048 if o & 0x400 else o)
            if t == 0x8697AC:
                llamada(t)
                return ev
            pc = t
        elif x & 0xFE00 == 0xB400 or x == 0xBF00:
            pc += 2
        elif x & 0xF800 == 0xF000 and h(pc + 2) & 0x8000:
            y = h(pc + 2)
            llamada(salto(pc, x, y))
            if not y & 0x4000:
                return ev
            pc += 4
        elif x == 0xE8BD:
            pc += 4
        else:
            sys.exit(f"instruccion no prevista en {pc:#x}: este reloj no es como el estudiado")
    sys.exit("la secuencia no termina")


def main():
    d = Path(sys.argv[1]).read_bytes()
    salida = Path(__file__).resolve().parent.parent / "firmware" / "local"

    bloques = []
    for tipo, v in secuencia(d):
        if tipo == "C":
            bloques.append([v])
        elif tipo == "D":
            bloques[-1].append(v)
        else:
            bloques.append([None, v])
    lineas = []
    for b in bloques:
        if b[0] is None:
            lineas.append(f"    0x00, {b[1]},")
        else:
            lineas.append("    " + ", ".join([f"0x{b[0]:02X}", str(len(b) - 1)] + [f"0x{v:02X}" for v in b[1:]]) + ",")

    curvas = []
    for dir_ in CURVAS:
        t = [struct.unpack_from("<HBB", d, dir_ - BASE + 4 * i)[:2] for i in range(101)]
        if [p for _, p in t] != list(range(100, -1, -1)):
            sys.exit("las curvas de bateria no estan donde se esperaban")
        curvas.append(", ".join(str(t[100 - p][0]) for p in range(0, 101, 5)))

    salida.mkdir(exist_ok=True)
    (salida / "nx9_lcd_init.h").write_text(
        "/* de la memoria de tu reloj: no publicar */\nstatic const uint8_t nx9_lcd_init[] = {\n"
        + "\n".join(lineas) + "\n};\n")
    (salida / "nx9_battery_curve.h").write_text(
        "/* de la memoria de tu reloj: no publicar */\nstatic const uint16_t nx9_curva[2][21] =\n{\n"
        + "".join(f"    {{ {c} }},\n" for c in curvas) + "};\n")
    print(f"hecho: {len(lineas)} ordenes de pantalla y 2 curvas en {salida}")


if __name__ == "__main__":
    main()
