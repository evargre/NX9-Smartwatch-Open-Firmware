# NX9-Smartwatch-Open-Firmware

Firmware libre para el reloj redondo **NX9** (Realtek **RTL8762D**, 360x360), instalado por Bluetooth desde Linux.
Sin soldar, sin depurador y sin FitCloudPro. [English](README.md).

![Esfera, sin cargador y cargando](docs/preview.png)

*Dibujada en el ordenador con el código de la esfera; no es una foto.*

## Antes de nada

- **Puedes inutilizar el reloj para siempre.** Solo hay un banco de firmware y no se recupera sin acceso físico.
- **Se borra el firmware original.** No hay vuelta atrás: se pierden pulso, pasos y notificaciones.
- **Probado en una sola unidad.** Relojes iguales por fuera pueden llevar otro chip u otras patillas. El instalador
  solo acepta las versiones de fábrica para las que se escribió (parche `0.0.240.5`, app `1.0.0.18`). No te saltes esa comprobación.
- **Seguridad limitada.** El canal del móvil solo lo usa un teléfono emparejado, pero las actualizaciones y órdenes del
  PC siguen abiertas a propósito (son la única forma de recuperarlo): cualquiera cerca puede leer la memoria o instalar firmware.
- Los archivos se reorganizaron para publicarlos. Compilan y los datos extraídos coinciden con el firmware
  probado, pero este conjunto exacto no se ha instalado en un reloj.

## Qué funciona

- Dos esferas de puntos (desliza arriba o abajo); el reloj recuerda la elegida
- Pantalla táctil: desliza a izquierda y derecha entre esfera, cronómetro y temporizador
- Nivel de batería e icono del estado del Bluetooth
- Aviso de carga (sin confirmar todavía en el reloj)
- Los dos botones encienden y apagan la pantalla; se apaga sola a los 20 s
- Reposo profundo, también con el móvil conectado (autonomía sin medir)
- Vibración
- Llamadas de un móvil Android: quién llama en pantalla, silenciar o colgar
- Emparejamiento con un código de 6 cifras que muestra el reloj
- Actualizaciones posteriores por Bluetooth

Sin hacer: pulso, pasos y avisos de mensajes.

![Esferas](docs/faces.png)

![Cronómetro, temporizador y aviso](docs/screens.png)

| Pantalla | Tocar | Mantener | Deslizar arriba / abajo |
|---|---|---|---|
| Esfera | | | cambiar de esfera |
| Cronómetro | arrancar / pausar | a cero | |
| Temporizador | números: arrancar / pausar; − y +: un minuto | reiniciar | cinco minutos |

![Pantallas de llamada](docs/calls.png)

## Compilar

Hace falta `git`, `make`, `arm-none-eabi-gcc` con newlib y Python 3.

```sh
./preparar.sh          # descarga el kit de Realtek, aplica los cambios y compila
python3 -m venv venv && venv/bin/pip install -r requirements.txt
```

Las actualizaciones van cifradas con la clave OTA por defecto de Realtek, que no se incluye. Pon sus 64 cifras
hexadecimales en `tools/clave_ota.txt`. Aparece como `KEY` en `ota_flash.py` de
[bsw051-open-firmware](https://github.com/once-human/bsw051-open-firmware).

## Instalar

Busca la dirección de tu reloj (`bluetoothctl scan le`), déjalo **cargando** y ejecuta en este orden:

```sh
export NX9_MAC=XX:XX:XX:XX:XX:XX
venv/bin/python tools/instalar.py                    # simulación, sin Bluetooth
venv/bin/python tools/instalar.py --comprobar        # solo lee versiones; si avisa, para
venv/bin/python tools/vincular.py                    # vincula y pide permiso para actualizar
venv/bin/python tools/instalar.py --instalar patch   # desde aquí se borra el firmware original
venv/bin/python tools/instalar.py --instalar stack
venv/bin/python tools/instalar.py --instalar app     # la pantalla sigue apagada por ahora
```

### Datos de la pantalla (una sola vez)

La secuencia de arranque de la pantalla viene del firmware de fábrica y no tiene licencia para compartirse, así que
**no está en este repositorio**. El código de fábrica sigue en la memoria de tu reloj después de instalar; cópialo y recompila:

```sh
venv/bin/python tools/copiar_memoria.py              # copia 1 MB por Bluetooth en tools/memoria.bin
venv/bin/python tools/extraer.py tools/memoria.bin   # escribe firmware/local/ (no lo publiques)
./preparar.sh
venv/bin/python tools/instalar.py --instalar app
venv/bin/python tools/reloj.py                       # pone la hora y arranca la esfera
```

De paso saca las curvas de batería originales. Sin ellas, el nivel usa una estimación lineal aproximada.

Tras un reinicio o si se agota la batería, la pantalla queda apagada hasta que vuelva a conectarse el móvil emparejado
(o ejecutes `tools/reloj.py`).

## Llamadas (Android)

El reloj habla con [Gadgetbridge](https://f-droid.org/packages/nodomain.freeyourgadget.gadgetbridge/) como si fuera un Bangle.js.

1. Arranca la esfera una vez con `tools/reloj.py`.
2. Mantén **los dos botones 3 s** hasta que salga `EMPAREJAR`. Espera 2 minutos.
3. En los ajustes de Bluetooth de Android, vincula `NX9-OPEN` y escribe el código que muestra el reloj.
4. En Gadgetbridge activa *Descubrir dispositivos no compatibles*, mantén pulsado el reloj, *Añadir dispositivo de
   prueba*, tipo *Bangle.js*. Dale permisos de teléfono, contactos, registro de llamadas y notificaciones.

Al llamarte, el botón de arriba silencia y el de abajo cuelga. Con el móvil conectado el PC no puede conectar:
desconéctalo antes de actualizar.

![Pantallas de emparejamiento](docs/pairing.png)

## Modificarlo

Recompila con `./preparar.sh` (restaura los archivos de `sdk/`, así que edita en `firmware/`) y luego
`instalar.py --instalar app`. Mantén en todas las versiones, o puedes perder el reloj:

- el servicio de actualización por Bluetooth y el watchdog
- poco código nuevo al arrancar: pantalla y reloj solo empiezan si se piden (orden del PC o móvil emparejado)

Las patillas y rarezas del aparato están en [docs/HARDWARE.md](docs/HARDWARE.md).

## Créditos

- [Kit RTL8762D de Realtek](https://gitee.com/realmcu/rtl8762d-hmi-sdk): aplicación base, controladores y servicio de actualización
- [bsw051-open-firmware](https://github.com/once-human/bsw051-open-firmware), de byonkar: demostró que se podía; referencia para el instalador
- [SDK Android de FitCloudPro](https://github.com/htangsmart/FitCloudPro-SDK-Android): referencia para vincularse con el firmware de fábrica

## Licencia

[MIT](LICENSE) para el código escrito para este proyecto. No cubre lo que descargas o extraes tú:

| No incluido | Motivo | Cómo conseguirlo |
|---|---|---|
| Kit de Realtek y sus imágenes | derechos y condiciones de Realtek | `preparar.sh` lo descarga del repositorio de Realtek |
| Secuencia de pantalla, curvas de batería | parte del firmware de fábrica | `tools/extraer.py`, desde tu propio reloj |
| Clave OTA | de Realtek | ver *Compilar* |

Una imagen que compiles contiene código de Realtek y, una vez extraídos, los datos de la pantalla. Revisa sus condiciones antes de compartirla.
