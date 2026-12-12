#!/bin/sh
# Construit le banc de test PC (maquette FAT, ASan/UBSan) : ./test_sms_asan
set -e
cd "$(dirname "$0")/.."
SAN="${SAN--fsanitize=address,undefined -fno-sanitize-recover=undefined}"
CF="-std=gnu99 -O1 -g $SAN -w -fno-stack-protector -U_FORTIFY_SOURCE -fno-builtin-malloc -fno-builtin-calloc -DNDEBUG -DSM_HOST_TEST -include compat/fpcompat.h -Icore -Icore/cpu -Icore/sound -Isrc $EXTRA"
OBJ=$(mktemp -d)
for f in core/*.c core/cpu/*.c core/sound/*.c src/smswrap.c; do
	gcc $CF -c "$f" -o "$OBJ/$(echo "$f" | tr / _).o"
done
gcc -std=gnu99 -O1 -g $SAN -w $EXTRA -DFM_SHIM -Itest/shim -Isrc -Itest -c test/test_sms.c -o "$OBJ/test_sms.o"
gcc $SAN -o test_sms_asan "$OBJ"/*.o
rm -rf "$OBJ"
echo "ok : ./test_sms_asan"
