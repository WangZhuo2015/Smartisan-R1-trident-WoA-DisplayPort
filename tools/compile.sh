#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
w=$1
sdk="$2/Include/$4"
msvc="$3/include"
kit=$4
opts=(--target=aarch64-pc-windows-msvc -fms-compatibility-version=19.44 -fms-extensions -fms-compatibility -fno-builtin -ffreestanding -fno-strict-aliasing -fno-exceptions -fshort-wchar -fstack-protector-strong -funwind-tables -Xclang -cfguard -std=c17 -O2 -Wall -Wextra -Werror -Wno-unknown-pragmas -Wno-ignored-attributes -Wno-pragma-pack -Wno-nonportable-include-path -Wno-microsoft-anon-tag -Wno-missing-braces -Wno-language-extension-token -Wno-unused-parameter -Wno-ignored-pragma-intrinsic -Wno-microsoft-enum-value
  -D_KERNEL_MODE -D_ARM64_ -DARM64 -D_WIN64 -DWIN64 -DWIN32 -DWINNT -D_UNICODE -DUNICODE -DNTDDI_VERSION=0x0A00000B -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -DKMDF_VERSION_MAJOR=1 -DKMDF_VERSION_MINOR=31 -DKMDF_MINIMUM_VERSION_REQUIRED=31 -DNTSTRSAFE_LIB
  -isystem "$w/Include/$kit/km" -isystem "$w/Include/$kit/km/UcmTcpci/1.0" -isystem "$w/Include/$kit/km/crt" -isystem "$w/Include/wdf/kmdf/1.31" -isystem "$sdk/shared" -isystem "$msvc" -isystem "$sdk/ucrt")

for name in r1t544 r1typec r1watch; do
  unit=typec
  if [[ $name == r1t544 ]]; then unit=rt54; fi
  base="$unit/src/$name"
  [[ -f "$base.c" ]] || continue
  mkdir -p "build/$name/pkg"
  clang "${opts[@]}" -mno-incremental-linker-compatible -c "$base.c" -o "build/$name/$name.obj"
  sed 's/\r*$//;s/$/\r/' "$base.inf" > "build/$name/pkg/$name.inf"
done
