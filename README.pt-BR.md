# Ben 10: Protetor da Terra para PC 0.1.2

Port nativo para Windows de Ben 10: Protector of Earth (PS2, Europa, SLES-54952), feito por recompilação estática. **Você fornece somente a ISO da sua cópia do jogo.** O pacote não inclui nenhum arquivo do disco.

## Instalação e primeira execução
1. Baixe o `ben10-port-0.1.2.zip` em [Releases](../../releases) e extraia o ZIP inteiro numa pasta gravável, fora de `Program Files` e de pastas sincronizadas (OneDrive, Dropbox etc.).
2. Abra `Ben10.exe`. Na primeira vez abre a tela **Arquivos do jogo**: clique em PROCURAR e escolha a sua ISO. Os arquivos são extraídos para a pasta `jogo` (cerca de 2,5 GB). A ISO só é lida, nunca alterada, e depois não é mais necessária.
3. Aperte **JOGAR**.

Requisitos: Windows 10/11 64 bits e placa de vídeo com Vulkan. Na primeira abertura a tela pode ficar preta alguns segundos enquanto os shaders são preparados; depois eles ficam guardados na pasta `cache`.

## Configurações
F1 durante o jogo abre o menu: vídeo (resolução interna, filtro, proporção, tela cheia), áudio, controle, idioma e saves. Também tem o botão **Reiniciar o jogo**. F11 alterna entre tela cheia e janela, e F12 tira uma captura de tela (pasta `logs`). Os saves ficam em `jogo\mc0` e `jogo\mc1`, com 5 cópias de segurança automáticas.

Em **Controles** dá para escolher os ícones dos botões mostrados no jogo e nos menus: PlayStation, Xbox ou Nintendo. Só o desenho muda.

## Informar um problema
Use o botão **Informar problema**, na tela inicial ou no menu F1. Ele abre no navegador uma issue já com a versão, o Windows, a placa de vídeo e as opções do jogo. Nada é enviado sozinho: você revisa e envia pelo site, com a sua conta do GitHub. As issues são públicas; se anexar um arquivo da pasta `logs`, ele mostra o caminho da pasta do jogo no seu PC.

## Pacotes opcionais
Baixe pelo botão **Pacotes** da tela inicial, ou os dois de uma vez no passo 2 da tela **Arquivos do jogo**. Dá para jogar enquanto baixa.
- **Pacote HD:** texturas e vídeos ampliados e o ícone com o logo.
- **Música dublada:** a abertura em português. Toca quando o idioma é português; em inglês toca a original. Dá para desligar em Configurações > Áudio.

## Atualização
O jogo consulta o GitHub ao abrir e avisa na tela inicial quando sai uma versão nova. Em **Atualização** você vê o que mudou e confirma a instalação, e pode voltar à versão anterior. Saves, configurações, arquivos do jogo e pacotes não são trocados.

A versão 0.1.0 ainda não tem esse botão: extraia o ZIP novo por cima da pasta antiga e aceite substituir os arquivos.

## Compilar a partir do código
Ferramentas: Visual Studio Build Tools (x64), LLVM/clang-cl, CMake, Ninja, Python 3 e Ghidra.
1. Copie o ELF `SLES_549.52` da sua ISO para `jogo/` (estrutura de pastas em `ben10/ferramentas/ciclo_completo.bat`).
2. Recompile o ELF com o `ps2xRecomp` usando `ben10/config/ben10.toml`. O código gerado vai para `gerado/` e **não pode ser redistribuído**.
3. Baixe o [paraLLEl-GS](https://github.com/Arntzen-Software/parallel-gs) (commit `cc6184a`, com os submódulos) em `ferramentas/parallel-gs` e aplique `ben10/parallel-gs/ben10.patch` com `git apply`.
4. Compile com `ben10/ferramentas/compilar_release.bat` e monte o pacote com `ben10/ferramentas/montar_pacote.ps1`.

As correções específicas do jogo ficam em `ps2xRuntime/src/runner/ben10_game_overrides.cpp`.

## Licença e avisos
O código é distribuído sob a GPL-3.0. Veja [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md), [CREDITS.md](CREDITS.md) e [LEGAL.md](LEGAL.md). Projeto de fã, sem fins lucrativos.
