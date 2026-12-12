#!/bin/sh
# Construit le banc de test PC (maquette FAT, ASan/UBSan) : ./test_mre_asan et ./selftest
set -e
cd "$(dirname "$0")/.."
SAN="${SAN--fsanitize=address,undefined -fno-sanitize-recover=undefined}"
gcc -std=gnu99 -O1 -g $SAN -Wall -Wextra -Isrc -o selftest test/selftest.c src/vxp.c src/zinf.c
gcc -std=gnu99 -O1 -g $SAN -w -DMRE_HOST_TEST -DMRE_TRACE_CALLS=0 -DFM_SHIM -Itest/shim -Isrc -Itest \
	-o test_mre_asan test/test_mre.c src/mrert.c src/mreaudio.c src/mreimg.c src/mreicon.c src/mrefix.c src/mrecall.c src/vxp.c src/zinf.c test/hostapp.c
echo "ok : ./test_mre_asan ./selftest"
gcc -std=gnu99 -O1 -g $SAN -Wall -Wextra -DMRE_HOST_TEST -DMRE_TRACE_CALLS=0 -Isrc -o audiotest test/audiotest.c src/mreaudio.c -lm
echo "ok : ./audiotest"
gcc -std=gnu99 -O1 -g $SAN -Wall -Wextra -DMRE_TRACE_CALLS=0 -Isrc -Itest -o exttest test/exttest.c && echo "ok : ./exttest"
