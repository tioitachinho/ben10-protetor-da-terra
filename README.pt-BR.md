# Ben 10: Protetor da Terra para PC 0.1.0

Port nativo para Windows de Ben 10: Protector of Earth (PS2, Europa, SLES-54952), feito por recompilação estática. **Você fornece somente a ISO da sua cópia do jogo.** O pacote não inclui nenhum arquivo do disco.

## Instalação e primeira execução
1. Baixe o `ben10-port.zip` em [Releases](../../releases) e extraia o ZIP inteiro numa pasta gravável, fora de `Program Files` e de pastas sincronizadas (OneDrive, Dropbox etc.).
2. Abra `Ben10.exe`. Na primeira vez abre a tela **Arquivos do jogo**: clique em PROCURAR e escolha a sua ISO. Os arquivos são extraídos para a pasta `jogo` (cerca de 2,5 GB). A ISO só é lida, nunca alterada, e depois não é mais necessária.
3. Aperte **JOGAR**.

Requisitos: Windows 10/11 64 bits e placa de vídeo com Vulkan. Na primeira abertura a tela pode ficar preta alguns segundos enquanto os shaders são preparados; depois eles ficam guardados na pasta `cache`.

## Configurações
F1 durante o jogo abre o menu: vídeo (resolução interna, filtro, proporção, tela cheia), áudio, controle, idioma e saves. F12 tira uma captura de tela (pasta `logs`). Os saves ficam em `jogo\mc0` e `jogo\mc1`, com 5 cópias de segurança automáticas.

## Pacotes opcionais
- **Pacote HD:** texturas e vídeos ampliados e o ícone com o logo. Baixe pela aba **Pacote HD** (tela inicial ou F1); dá para jogar enquanto baixa.
- **Abertura dublada:** a música do menu em português, no repositório próprio. Extraia o zip na pasta do jogo.

## Compilar a partir do código
Ferramentas: Visual Studio Build Tools (x64), LLVM/clang-cl, CMake, Ninja, Python 3 e Ghidra.
1. Copie o ELF `SLES_549.52` da sua ISO para `jogo/` (estrutura de pastas em `ben10/ferramentas/ciclo_completo.bat`).
2. Recompile o ELF com o `ps2xRecomp` usando `ben10/config/ben10.toml`. O código gerado vai para `gerado/` e **não pode ser redistribuído**.
3. Compile com `ben10/ferramentas/compilar_release.bat` e monte o pacote com `ben10/ferramentas/montar_pacote.ps1`.

As correções específicas do jogo ficam em `ps2xRuntime/src/runner/ben10_game_overrides.cpp`.

## Licença e avisos
O código é distribuído sob a GPL-3.0. Veja [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md), [CREDITS.md](CREDITS.md) e [LEGAL.md](LEGAL.md). Projeto de fã, sem fins lucrativos.
