#!/bin/sh
# Construit le banc de test PC (maquette FAT, ASan/UBSan) : ./test_lynx_asan
set -e
cd "$(dirname "$0")/.."
SAN="-fsanitize=address,undefined -fno-sanitize-recover=undefined"
CXXF="-std=gnu++98 -O1 -g $SAN -fno-exceptions -fno-rtti -fno-stack-protector -U_FORTIFY_SOURCE -DNDEBUG -fno-builtin-malloc -fno-builtin-calloc -w -DWANT_CRC32 -DLX_HOST_TEST -include compat/fpcompat.h -Icore -Icompat -Isrc"
OBJ=$(mktemp -d)
for f in core/*.cpp core/blip/*.cpp src/lxwrap.cpp src/cxxrt.cpp; do
	g++ $CXXF -c "$f" -o "$OBJ/$(basename "$f" .cpp).o"
done
gcc -std=gnu99 -O1 -g $SAN -w -DFM_SHIM -Itest/shim -Isrc -Itest -c test/test_lynx.c -o "$OBJ/test_lynx.o"
g++ $SAN -o test_lynx_asan "$OBJ"/*.o -nostdlib++ -lc   # -nostdlib++ : prouve qu'on n'a pas besoin de libstdc++
rm -rf "$OBJ"
echo "ok : ./test_lynx_asan"
