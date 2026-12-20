#pragma once

#include <cstddef>
#include <cstdint>

// Troca dados do disco na leitura de setores, sem alterar a imagem (mods).
// Lista: <pasta do jogo>\..\mods\disco\substituicoes.tsv, uma linha por arquivo:
//   <setor inicial (LSN, decimal)> <TAB> <arquivo relativo a mods\disco>
// Os bytes do arquivo substituem o disco a partir de LSN*2048.
// So vale com o idioma em portugues e a opcao Musica dublada ligada (Audio).
// PS2X_CD_OVERLAY=0 desliga.
namespace ps2x::cdoverlay
{
    void apply(uint32_t lsn, uint8_t *data, size_t size);
}
