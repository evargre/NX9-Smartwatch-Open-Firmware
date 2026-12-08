#!/bin/sh
# Descarga el kit de Realtek, aplica nuestros cambios, compila y deja las imagenes en tools/firmware/.
# Necesita: git, make, python3, arm-none-eabi-gcc (con newlib) y las herramientas que pida el kit.
set -e
cd "$(dirname "$0")"
COMMIT=fba23a75cd077f0e2fd20fb51338cfff4b14119c
[ -d sdk ] || git clone "${SDK_URL:-https://gitee.com/realmcu/rtl8762d-hmi-sdk}" sdk
git -C sdk checkout -q "$COMMIT"
git -C sdk checkout -q -- .
cp firmware/src/* firmware/defaults/* sdk/src/app/silent_ota/
[ -d firmware/local ] && cp firmware/local/* sdk/src/app/silent_ota/
cp firmware/nx9_read.h firmware/nx9_commands.inc sdk/src/ble/profile/server/
python3 -I firmware/aplicar_cambios.py sdk
P=sdk/board/evb_stack_img/silent_ota_gcc
make -C $P clean >/dev/null 2>&1 || true
make -C $P
mkdir -p tools/firmware
cp sdk/bin/default_bin/disable_bank_switch/bank0/Patch_MP_release_0.0.440.4_*.bin tools/firmware/1_patch.bin
cp sdk/bin/upperstack_img/upperstack_0_0/upperstack_MP_000_1.1.5.0_*.bin tools/firmware/2_stack.bin
cp $P/bin/app_MP.bin tools/firmware/3_app.bin
echo "Listo: tools/firmware/"
