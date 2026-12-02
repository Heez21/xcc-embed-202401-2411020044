#!/usr/bin/env bash
# 命令行编译校验：直接用 Keil 自带的 ARMCC/ARMLINK 编译工程里列出的每个源文件。
# 源文件清单取自 MDK-ARM/DHT11_Web.uvprojx，保证"脚本编的"和"Keil 编的"是同一份。
set -u

TOOL=D:/hezelin/KeilCore/ARM/ARMCC/bin
ARMCC="$TOOL/armcc.exe"
ARMASM="$TOOL/armasm.exe"
ARMLINK="$TOOL/armlink.exe"
FROMELF="$TOOL/fromelf.exe"

INC="-ICore/Inc -IDrivers/STM32F4xx_HAL_Driver/Inc -IDrivers/STM32F4xx_HAL_Driver/Inc/Legacy -IDrivers/CMSIS/Device/ST/STM32F4xx/Include -IDrivers/CMSIS/Include"
DEF="-DUSE_HAL_DRIVER -DSTM32F407xx"
CFLAGS="--c99 --cpu Cortex-M4.fp -O1 --apcs=interwork -g $DEF $INC"

OBJ=build/obj
rm -rf "$OBJ"; mkdir -p "$OBJ" build

SRCS=$(grep -o "<FilePath>[^<]*</FilePath>" MDK-ARM/DHT11_Web.uvprojx \
       | sed 's/<[^>]*>//g' | sed 's#\\#/#g' | grep -v '^startup')

fail=0
for s in $SRCS; do
    path=$(printf '%s' "$s" | sed 's#^\.\./##')   # 工程里的路径相对 MDK-ARM，脚本在根目录跑
    o="$OBJ/$(basename "${s%.c}").o"
    echo "CC  $s"
    "$ARMCC" $CFLAGS -c "$path" -o "$o" || fail=1
done

echo "AS  MDK-ARM/startup_stm32f407xx.s"
"$ARMASM" --cpu Cortex-M4.fp --pd "__MICROLIB SETA 1" --apcs=interwork -o "$OBJ/startup.o" \
          MDK-ARM/startup_stm32f407xx.s || fail=1

if [ "$fail" -ne 0 ]; then
    echo "==== 编译失败，未进入链接 ===="
    exit 1
fi

echo "LD  build/DHT11_Web.axf"
"$ARMLINK" --cpu=Cortex-M4.fp --library_type=microlib \
    --ro_base=0x08000000 --rw_base=0x20000000 \
    --entry=Reset_Handler --first="startup.o(RESET)" \
    --info=totals --strict \
    -o build/DHT11_Web.axf "$OBJ"/*.o || exit 1

"$FROMELF" --i32combined --output=build/DHT11_Web.hex build/DHT11_Web.axf >/dev/null
echo
echo "==== 完成：build/DHT11_Web.axf / build/DHT11_Web.hex ===="
ls -l build/DHT11_Web.axf build/DHT11_Web.hex
