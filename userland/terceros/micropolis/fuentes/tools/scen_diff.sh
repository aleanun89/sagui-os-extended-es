#!/bin/sh
# Compara tile a tile el mapa de un escenario entre la referencia C++ y el
# port C, e imprime los tiles que divergen junto con su valor CRUDO.
#
# Uso: sh tools/scen_diff.sh [escenario] [max_lineas]

SCEN="${1:-1}"
MAX="${2:-40}"

make clean >/dev/null
make build/mp_scen_probe_c >/dev/null
make -f Makefile.ref build/mp_scen_probe >/dev/null

./build/mp_scen_probe "$SCEN" > /tmp/scen_ref.txt
./build/mp_scen_probe_c "$SCEN" > /tmp/scen_c.txt

for stage in RAW FIN; do
    grep "^$stage " /tmp/scen_ref.txt > /tmp/r_$stage.txt
    grep "^$stage " /tmp/scen_c.txt > /tmp/c_$stage.txt
    TOTAL=$(wc -l < /tmp/r_$stage.txt)
    DIFF=$(diff /tmp/r_$stage.txt /tmp/c_$stage.txt | grep -c '^<')
    echo "$stage: $TOTAL tiles, $DIFF divergentes"
done

echo ""
echo "--- tiles divergentes (etapa FIN) con su valor crudo ---"
awk -v max="$MAX" '
    FNR == NR { raw[$2" "$3] = $4; next }
    { port[$2" "$3] = $4 }
    END {
        n = 0
        while ((getline line < "/tmp/r_FIN.txt") > 0) {
            split(line, f, " ")
            key = f[2] " " f[3]
            if (f[4] != port[key]) {
                printf "x=%s y=%s crudo=%s ref=%s port=%s\n",
                       f[2], f[3], raw[key], f[4], port[key]
                n++
                if (n >= max) break
            }
        }
    }
' /tmp/r_RAW.txt /tmp/c_FIN.txt
