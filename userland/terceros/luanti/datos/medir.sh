# medir.sh - medidas de Luanti en una maquina real (D675). Uso, en el Terminal del SaguiOS:
#
#   sh /apps/luanti/medir.sh
#
# Abre Luanti tres veces con el mismo mundo. Cada vez: esperar 20 s a que salga el terreno, bajar un poco la vista con el
# raton, andar con W unos 10 s, quedarse quieto otros 20 s y cerrar la ventana (Alt+F4). El resultado queda en
# /root/luanti-medidas.txt: hay que mandar ese fichero y decir que maquina es.
mkdir /root/.minetest
echo "== maquina" > /root/luanti-medidas.txt
infopc -t cpu >> /root/luanti-medidas.txt
infopc -t video >> /root/luanti-medidas.txt
gpu3d >> /root/luanti-medidas.txt
cp /apps/luanti/minetest.conf /root/.minetest/medir1.conf
echo "fixed_map_seed = sagui" >> /root/.minetest/medir1.conf
cp /root/.minetest/medir1.conf /root/.minetest/medir2.conf
echo "undersampling = 1" >> /root/.minetest/medir2.conf
cp /root/.minetest/medir2.conf /root/.minetest/medir3.conf
echo "viewing_range = 100" >> /root/.minetest/medir3.conf
export LUANTI_MEDIDAS=/root/luanti-medidas.txt
echo "== vision 40, mundo a media resolucion" >> /root/luanti-medidas.txt
luanti --config /root/.minetest/medir1.conf --go --gameid devtest --world /root/.minetest/worlds/medida
echo "== vision 40, resolucion entera" >> /root/luanti-medidas.txt
luanti --config /root/.minetest/medir2.conf --go --gameid devtest --world /root/.minetest/worlds/medida
echo "== vision 100, resolucion entera" >> /root/luanti-medidas.txt
luanti --config /root/.minetest/medir3.conf --go --gameid devtest --world /root/.minetest/worlds/medida
echo "== registro" >> /root/luanti-medidas.txt
dmesg | grep "LUANTI\|GPU3D\|SaguiGL" | tail -n 60 >> /root/luanti-medidas.txt
echo "Listo: /root/luanti-medidas.txt"
