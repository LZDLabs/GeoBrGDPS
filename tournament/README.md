# GeoBR Tournament (Copa GeoBR) 1.0.0 - GD 2.2091 / Geode 6

Mod independente da Copa GeoBR (depende do `geobr.gdps`; so abre com o GDPS GeoBR ativo).

- **Torneios**: copas da Staff por jogo (Melhor Jogador, Melhor de um gamemode, Melhor Creator), arvore de partidas (4, 8, 16 ou 32).
- **Participar**: Conta > escolha o jogo > Pedir para participar (usa sua conta do GDPS). A Staff aprova, voce recebe um aviso,
  cria nome e senha da Copa e entra sozinho na arvore de uma copa aberta do seu jogo, com o rate zerado.
- **Ao vivo**: a % de quem joga o level da partida aparece na hora (melhor %, % atual, tentativas) com chat.
- **Rates**: rate da partida (por copa: vitoria +25, derrota -10) e rate de torneios (global: campeao +50, vice +20,
  eliminados perdem um pouco). Trofeus para campeao e vice.
- **Staff**: criar copa, aprovar/recusar pedidos, definir o level (ID do GDPS) de cada partida, ligar o ao vivo, marcar o vencedor
  (avanca na arvore). O dono (conta dona do GDPS) vira Dono ao criar a conta e escolhe a Staff.

Servidor: `supabase/migrations/20261206120000_geobr_tournament.sql` (schema `geobr_tour`, RPCs `geobr_tour_*`).

Compilar (Android): Geode SDK v6.0.0, NDK r28c, `cmake -S tournament -B build -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake
-DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-23 -DFMT_MODULE=OFF`, depois `tools/geode_pack.py tournament --binary <so>`.
