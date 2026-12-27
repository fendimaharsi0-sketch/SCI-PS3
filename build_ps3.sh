#!/usr/bin/env bash
set -euo pipefail

export PS3DEV=/usr/local/ps3dev
export PSL1GHT=$PS3DEV
export PATH="$PS3DEV/bin:$PS3DEV/ppu/bin:$PS3DEV/spu/bin:$PATH"

BUILD=build/ps3
GEN=$BUILD/gen
PKG_DIR=$BUILD/pkg
mkdir -p "$BUILD/obj" "$GEN" "$PKG_DIR/USRDIR"

echo "=== [1/5] Compiling RSX Cg CRT Shaders ==="
cgcomp -v shaders/post.vcg "$GEN/post.vpo"
for m in 1 2 3; do
  cpp -P -DPOST=$m shaders/post.fcg > "$GEN/post$m.fcg"
  cgc -quiet -profile fp40 -o "$GEN/post$m.fp40" "$GEN/post$m.fcg"
  python3 shaders/fpcheck.py "$GEN/post$m.fp40"
  cgcomp -f -Wcg,-nofastprecision "$GEN/post$m.fcg" "$GEN/post$m.fpo"
done

python3 - "$GEN/crt_shaders.h" \
  post_vpo  "$GEN/post.vpo" \
  post1_fpo "$GEN/post1.fpo" \
  post2_fpo "$GEN/post2.fpo" \
  post3_fpo "$GEN/post3.fpo" <<'PY'
import sys
out_path = sys.argv[1]
args = sys.argv[2:]
with open(out_path, 'w') as f:
    f.write('#pragma once\n#include <stdint.h>\n')
    for i in range(0, len(args), 2):
        name, path = args[i], args[i + 1]
        data = open(path, 'rb').read()
        f.write(f'static const uint8_t {name}[{len(data)}] __attribute__((aligned(128))) = {{\n')
        for j in range(0, len(data), 16):
            f.write('  ' + ','.join(f'0x{b:02x}' for b in data[j:j+16]) + ',\n')
        f.write('};\n')
PY

echo "=== [2/5] Compiling PPU Sources ==="
CFLAGS="-O2 -fno-ipa-pure-const -fno-ipa-modref -mcpu=cell -D__PS3__ -Wall -Wno-unused-function -Wno-unused-variable -Wno-sign-compare -Wno-pointer-sign -Wno-stringop-truncation -Isrc/cpu -Isrc/cpu/fame -Isrc/cpu/cz80 -Isrc/sound -Isrc/core -I$GEN -I$PS3DEV/ppu/include"
SRCS=(
  src/core/sci_log.c
  src/core/sci_zip.c
  src/core/sci_rom.c
  src/core/sci_video.c
  src/core/sci_overlay.c
  src/core/sci_machine.c
  src/sound/taitosnd.c
  src/sound/ym2610_ssg.c
  src/sound/fm.c
  src/sound/ymdeltat.c
  src/cpu/fame/famec.c
  src/cpu/cz80/cz80.c
  src/ps3/main_ps3.c
)

OBJS=()
for s in "${SRCS[@]}"; do
  base=$(basename "$s" .c)
  o="$BUILD/obj/$base.o"
  OBJS+=("$o")
  if [[ -f "$o" && "$o" -nt "$s" ]]; then
    echo "  SKIP $s (up-to-date)"
    continue
  fi
  FILE_CFLAGS="$CFLAGS"
  if [[ "$base" == "famec" || "$base" == "cz80" ]]; then
    FILE_CFLAGS="${CFLAGS/-O2/-O1}"
  fi
  echo "  CC $s"
  ppu-gcc $FILE_CFLAGS -MMD -MP -c "$s" -o "$o"
done

echo "=== [3/5] Linking ELF ==="
ppu-gcc -mcpu=cell -L$PS3DEV/ppu/lib "${OBJS[@]}" \
  -lrsx -lgcm_sys -laudio -lio -lsysutil -lsysmodule -lrt -llv2 -lm \
  -o "$BUILD/sci_ps3.elf"

echo "=== [4/5] Building EBOOT.BIN ==="
CID="UP0001-SCI000001_00-0000000000000001"
ppu-strip "$BUILD/sci_ps3.elf" -o "$BUILD/sci_ps3_stripped.elf"
sprxlinker "$BUILD/sci_ps3_stripped.elf"
make_self_npdrm "$BUILD/sci_ps3_stripped.elf" "$PKG_DIR/USRDIR/EBOOT.BIN" "$CID"

echo "=== [5/5] Creating PARAM.SFO and PKG ==="
sfo --title "S.C.I. - Special Criminal Investigation" --appid SCI000001 -f "$PS3DEV/bin/sfo.xml" "$PKG_DIR/PARAM.SFO"
cp -f data/ICON0.PNG "$PKG_DIR/ICON0.PNG"
cp -f data/PIC1.PNG  "$PKG_DIR/PIC1.PNG"

rm -f "$BUILD/sci-ps3.pkg"
python3 "$PS3DEV/bin/pkg.py" -c "$CID" "$PKG_DIR/" "$BUILD/sci-ps3.pkg"
echo "=== VERIFYING PKG ==="
"$PS3DEV/bin/pkg" --list "$BUILD/sci-ps3.pkg"
"$PS3DEV/bin/pkg" --list "$BUILD/sci-ps3.pkg" | grep -q "USRDIR/EBOOT.BIN"
"$PS3DEV/bin/pkg" --list "$BUILD/sci-ps3.pkg" | grep -q "PARAM.SFO"
echo "=== DONE: $BUILD/sci-ps3.pkg ==="
ls -lh "$BUILD/sci-ps3.pkg" "$PKG_DIR/USRDIR/EBOOT.BIN"
