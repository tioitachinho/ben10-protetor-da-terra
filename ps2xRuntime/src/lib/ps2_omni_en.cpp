// Inglês do launcher, do menu F1 e dos avisos (Idioma = English).
// Os textos são escritos em português no código; aqui fica a tabela português -> inglês.
// "{}" marca um valor (número, nome, caminho) que entra no lugar na hora.
#include "ps2_omni_ui.h"
#include "runtime/ps2_settings.h"

#include <cctype>
#include <filesystem>
#include <initializer_list>
#include <vector>
#include <string>
#include <unordered_map>

namespace
{
    struct Pair
    {
        const char *pt;
        const char *en;
    };

    const Pair kPairs[] = {
        // ---------------------------------------------------------------- tela inicial
        {"PROTETOR DA TERRA", "PROTECTOR OF EARTH"},
        {"Escolher", "Select"},
        {"Confirmar", "Confirm"},
        {"Sair", "Quit"},
        {"Reiniciar", "Restart"},
        {"Sistema", "System"},
        {"Menu", "Menu"},
        {"Sons do menu", "Menu sounds"},
        {"Música dublada", "Dubbed music"},
        {"Toca a abertura dublada quando o idioma é português. Precisa do pacote da música (tela inicial, botão Pacotes). Em inglês, ou com esta opção desligada, toca a original.",
         "Plays the dubbed opening theme when the language is Portuguese. Needs the music pack (home screen, Packs button). In English, or with this option off, the original plays."},
        {"Bip ao mover entre as opções e som ao confirmar, voltar ou dar erro, no launcher e no menu F1.",
         "Beep when moving between options and sound when confirming, going back or on errors, in the launcher and the F1 menu."},
        {"Reiniciar o jogo", "Restart the game"},
        {"Fecha e abre o jogo de novo, voltando ao launcher; as mudanças marcadas passam a valer. O que não foi salvo no memory card se perde.",
         "Closes and reopens the game, back to the launcher; marked changes take effect. Anything not saved to the memory card is lost."},
        {"RECOMPILADO PARA PC", "RECOMPILED FOR PC"},
        {"compilado em {}  •  PAL SLES-549.52", "built on {}  •  PAL SLES-549.52"},
        {"hoje, {}", "today, {}"},
        {"ontem, {}", "yesterday, {}"},
        {"JOGAR", "PLAY"},
        {"Configurações", "Settings"},
        {"Arquivos do jogo", "Game files"},
        {"Pacote HD", "HD pack"},
        {"STATUS", "STATUS"},
        {"Extraindo o jogo... {}%", "Extracting the game... {}%"},
        {"Jogo encontrado", "Game found"},
        {"Ben 10: Protector of Earth (Europa)", "Ben 10: Protector of Earth (Europe)"},
        {"Jogo não encontrado", "Game not found"},
        {"Abra Arquivos do jogo e escolha a ISO.", "Open Game files and pick the ISO."},
        {"Pacotes",
         "Packs"},
        {"Pacotes (opcional)",
         "Packs (optional)"},
        {"Pacotes instalados",
         "Packs installed"},
        {"Pacote HD e música dublada",
         "HD pack and dubbed music"},
        {"Falta a música dublada: abra Pacotes.",
         "Dubbed music missing: open Packs."},
        {"Música dublada instalada",
         "Dubbed music installed"},
        {"Falta o pacote HD: abra Pacotes.",
         "HD pack missing: open Packs."},
        {"Pacotes não instalados",
         "Packs not installed"},
        {"Opcional: abra Pacotes, aqui ao lado.",
         "Optional: open Packs, right next to it."},
        {"Baixando do GitHub do projeto... vídeos e texturas ampliados em 4x e a música dublada. Dá para jogar enquanto baixa.",
         "Downloading from the project's GitHub... videos and textures upscaled 4x and the dubbed music. You can play while it downloads."},
        {"Baixando a música dublada (4 MB)...",
         "Downloading the dubbed music (4 MB)..."},
        {"{} vídeos, {} texturas e a música dublada instalados na pasta mods. ATUALIZAR busca a versão mais nova.",
         "{} videos, {} textures and the dubbed music installed in the mods folder. UPDATE gets the newest version."},
        {"Pacote HD instalado. Falta a música dublada: BAIXAR baixa só ela (4 MB).",
         "HD pack installed. Dubbed music missing: DOWNLOAD gets only that (4 MB)."},
        {"Música dublada instalada. Falta o pacote HD: BAIXAR baixa só ele.",
         "Dubbed music installed. HD pack missing: DOWNLOAD gets only that."},
        {"Pacote HD (vídeos e texturas ampliados em 4x) e a música dublada da abertura, baixados do GitHub do projeto. Dá para jogar enquanto baixa.",
         "HD pack (videos and textures upscaled 4x) and the dubbed opening music, downloaded from the project's GitHub. You can play while it downloads."},
        {"O download da música falhou. Confira a internet e tente de novo.",
         "The music download failed. Check your internet and try again."},
        {"O arquivo da música não confere. Tente baixar de novo.",
         "The music file does not match. Try downloading again."},
        {"A extração da música falhou.",
         "Extracting the music failed."},
        {"Música dublada instalada.",
         "Dubbed music installed."},
        {"Não deu para gravar a música na pasta mods.",
         "Could not save the music in the mods folder."},
        {"Pacote HD e música dublada: baixar, atualizar e abrir a pasta.",
         "HD pack and dubbed music: download, update and open the folder."},
        {"Abertura em português",
         "Portuguese opening"},
        {"Baixar música dublada",
         "Download dubbed music"},
        {"Geral",
         "General"},
        {"Abrir pasta dos pacotes",
         "Open packs folder"},
        {"A abertura do jogo cantada em português. Fica fora do port e é baixada à parte, do GitHub, para a pasta mods. Para ligar ou desligar: Configurações, Áudio, Música dublada.",
         "The game's opening theme sung in Portuguese. It is not part of the port and is downloaded separately, from GitHub, into the mods folder. To turn it on or off: Settings, Audio, Dubbed music."},
        {"Baixa a abertura dublada (4 MB) em segundo plano. Ela toca quando o idioma é português.",
         "Downloads the dubbed opening (4 MB) in the background. It plays when the language is Portuguese."},
        {"ISO do jogo, pacotes e a pasta dos saves.",
         "Game ISO, packs and the saves folder."},
        {"Escolher a ISO do jogo, baixar os pacotes e trocar a pasta dos saves.",
         "Pick the game ISO, download the packs and change the saves folder."},
        {"Saves, configurações, os arquivos do jogo e os pacotes nunca são trocados.",
         "Saves, settings, game files and packs are never replaced."},
        {"Pacote HD instalado", "HD pack installed"},
        {"{} vídeos e {} texturas", "{} videos and {} textures"},
        {"Pacote HD não instalado", "HD pack not installed"},
        {"Opcional: Pacote HD, aqui ao lado.", "Optional: HD pack, right next to it."},
        {"Memory card 1", "Memory card 1"},
        {"último save {} • ", "last save {} • "},
        {"{} cópia de segurança", "{} backup"},
        {"{} cópias de segurança", "{} backups"},
        {"pasta {} vazia: o jogo cria o save na primeira vez", "folder {} is empty: the game creates the save the first time"},
        {"Reinício pendente", "Restart pending"},
        {"{} mudou: vale ao apertar JOGAR", "{} changed: applies when you press PLAY"},
        {"{} mudaram: vale ao apertar JOGAR", "{} changed: apply when you press PLAY"},
        {"VÍDEO", "VIDEO"},
        {"ligado", "on"},
        {"desligado", "off"},

        // ---------------------------------------------------------------- Arquivos do jogo
        {"Procurar", "Browse"},
        {"Baixar", "Download"},
        {"Trocar", "Change"},
        {"Jogar", "Play"},
        {"ARQUIVOS DO JOGO", "GAME FILES"},
        {"Voltar", "Back"},
        {"Imagem do jogo (ISO)", "Game image (ISO)"},
        {"{}\\  (arquivos do jogo já extraídos)", "{}\\  (game files already extracted)"},
        {"Nenhuma ISO escolhida", "No ISO selected"},
        {"PROCURAR", "BROWSE"},
        {"Extraindo {}... {}%", "Extracting {}... {}%"},
        {"✓ Arquivos do jogo encontrados na pasta {}.", "✓ Game files found in the {} folder."},
        {"Escolha a ISO do Ben 10: Protector of Earth (Europa, SLES-549.52). Ela só é lida, nunca alterada.",
         "Pick your Ben 10: Protector of Earth ISO (Europe, SLES-549.52). It is only read, never changed."},
        {"Escolha a ISO do Ben 10: Protector of Earth", "Pick the Ben 10: Protector of Earth ISO"},
        {"Pacote HD (opcional)", "HD pack (optional)"},
        {"{} MB", "{} MB"},
        {"Baixando do GitHub do projeto... vídeos e texturas ampliados em 4x. Dá para jogar enquanto baixa.",
         "Downloading from the project's GitHub... videos and textures upscaled 4x. You can play while it downloads."},
        {"Extraindo o pacote na pasta mods...", "Extracting the pack into the mods folder..."},
        {"{} vídeos e {} texturas instalados na pasta mods. BAIXAR busca a versão mais nova.",
         "{} videos and {} textures installed in the mods folder. DOWNLOAD gets the newest version."},
        {"Vídeos e texturas ampliados em 4x, baixados do GitHub do projeto. Dá para jogar enquanto baixa.",
         "Videos and textures upscaled 4x, downloaded from the project's GitHub. You can play while it downloads."},
        {"ATUALIZAR", "UPDATE"},
        {"Atualizar", "Update"},
        {"Verificar", "Check"},
        {"BAIXAR", "DOWNLOAD"},
        {"Saves", "Saves"},
        {"TROCAR", "CHANGE"},
        {"{} cópias de segurança automáticas (saves_backup, {} guardadas agora). Mudar a pasta vale ao apertar JOGAR.",
         "{} automatic backups (saves_backup, {} kept now). Changing the folder applies when you press PLAY."},
        {"Cópias de segurança automáticas desligadas (Configurações > Avançado).",
         "Automatic backups are off (Settings > Advanced)."},
        {"Primeira vez? Só o passo 1 é obrigatório.", "First time? Only step 1 is required."},
        {"Pasta do memory card 1", "Memory card 1 folder"},

        // ---------------------------------------------------------------- extração da ISO
        {"Extraindo...", "Extracting..."},
        {"Verificado: {}, Europa.", "Verified: {}, Europe."},
        {"Este arquivo não é uma imagem ISO de PS2 que dê para ler.", "This file is not a PS2 ISO image that can be read."},
        {"A ISO não tem SYSTEM.CNF: não parece um disco de PS2.", "The ISO has no SYSTEM.CNF: it does not look like a PS2 disc."},
        {"A ISO não diz qual é o executável do jogo (SYSTEM.CNF sem BOOT2).",
         "The ISO does not say which file is the game executable (SYSTEM.CNF without BOOT2)."},
        {"Esta ISO é de outro jogo ou versão ({}); este port é do {}, Ben 10: Protector of Earth (Europa).",
         "This ISO is from another game or version ({}); this port is for {}, Ben 10: Protector of Earth (Europe)."},
        {"Não deu para ler a ISO (ela é uma imagem ISO 9660 do PS2?).", "Could not read the ISO (is it a PS2 ISO 9660 image?)."},
        {"Não deu para gravar {}.", "Could not write {}."},
        {"A ISO terminou antes do fim de {} (arquivo incompleto?).", "The ISO ended before the end of {} (incomplete file?)."},
        {"Faltou espaço ou permissão para gravar {}.", "Not enough space or permission to write {}."},
        {"Não deu para trocar {}.", "Could not replace {}."},
        {"Não deu para gravar disco_lsn.txt na pasta do jogo.", "Could not write disco_lsn.txt in the game folder."},
        {"Arquivos extraídos para a pasta {} ({} gravados, {} já estavam iguais).",
         "Files extracted to the {} folder ({} written, {} were already the same)."},

        // ---------------------------------------------------------------- pacote HD (mensagens)
        {"Baixando...", "Downloading..."},
        {"O download falhou (código {}). Confira a internet e tente de novo.",
         "The download failed (code {}). Check your internet and try again."},
        {"Não deu para gravar o arquivo baixado na pasta mods.", "Could not save the downloaded file in the mods folder."},
        {"Pacote HD instalado. Reinicie o jogo para usar as texturas novas.",
         "HD pack installed. Restart the game to use the new textures."},
        {"Não deu para achar o exe do jogo.", "Could not find the game exe."},
        {"Não deu para achar a Área de Trabalho.", "Could not find the Desktop."},
        {"Atalho criado na Área de Trabalho com o ícone do pacote HD.", "Shortcut created on the Desktop with the HD pack icon."},
        {"Atalho criado na Área de Trabalho.", "Shortcut created on the Desktop."},
        {"Não deu para criar o atalho.", "Could not create the shortcut."},
        {"Só no Windows.", "Windows only."},

        // ---------------------------------------------------------------- menu F1: categorias
        {"Vídeo", "Video"},
        {"Resolução, janela, filtros, nitidez e o pacote HD na tela.", "Resolution, window, filters, sharpness and the HD pack on screen."},
        {"Vídeos e texturas ampliados em 4x: baixar, atualizar e abrir a pasta.", "Videos and textures upscaled 4x: download, update and open the folder."},
        {"Desempenho", "Performance"},
        {"Threads do renderizador e do VU1, e o contador de FPS.", "Renderer and VU1 threads, and the FPS counter."},
        {"Áudio", "Audio"},
        {"Volume geral do jogo.", "Overall game volume."},
        {"Volume geral do jogo e sons do menu.", "Overall game volume and menu sounds."},
        {"Controles", "Controls"},
        {"Ícones dos botões e as teclas do teclado para cada botão do controle.", "Button icons and the keyboard keys for each controller button."},
        {"Avançado", "Advanced"},
        {"Idioma, saves, hacks e o painel de depuração (F2).", "Language, saves, hacks and the debug panel (F2)."},
        {"Ligado", "On"},
        {"Desligado", "Off"},
        {"LIGADO", "ON"},
        {"DESLIGADO", "OFF"},

        // ---------------------------------------------------------------- menu F1: Pacote HD
        {"Instalado", "Installed"},
        {"{} vídeos • {} texturas", "{} videos • {} textures"},
        {"Nada instalado", "Nothing installed"},
        {"Vídeos e texturas ampliados (4x) a partir do jogo. Ficam fora do port e são baixados à parte, de um release no GitHub, para a pasta mods ao lado do jogo.",
         "Videos and textures upscaled (4x) from the game. They are not part of the port and are downloaded separately, from a GitHub release, into the mods folder next to the game."},
        {"Baixa em segundo plano e extrai na pasta mods; dá para jogar enquanto baixa. As texturas novas valem ao reiniciar o jogo.",
         "Downloads in the background and extracts into the mods folder; you can play while it downloads. New textures apply after restarting the game."},
        {"Baixando", "Downloading"},
        {"Falhou", "Failed"},
        {"Baixar de novo / atualizar", "Download again / update"},
        {"Baixar pacote HD", "Download HD pack"},
        {"Abrir pasta do HD", "Open HD folder"},
        {"Abrir", "Open"},
        {"Abre a pasta mods no Explorador de Arquivos.", "Opens the mods folder in File Explorer."},
        {"Atalho na Área de Trabalho", "Desktop shortcut"},
        {"Criar atalho", "Create shortcut"},
        {"Criar", "Create"},
        {"Cria um atalho para o jogo na Área de Trabalho, com o ícone do logo quando o pacote HD está instalado.",
         "Creates a shortcut to the game on the Desktop, with the logo icon when the HD pack is installed."},
        {"Origem", "Source"},
        {"Origem: {}", "Source: {}"},
        {"Créditos", "Credits"},
        {"Ben 10: Protector of Earth e seus personagens, imagens, vídeos e marcas pertencem aos seus detentores (Cartoon Network, High Voltage Software e D3Publisher). A música dublada pertence aos seus detentores. O pacote HD só amplia o conteúdo do próprio jogo, sem fins comerciais, e precisa de uma cópia original. Ampliação feita com Video2X e Real-ESRGAN.",
         "Ben 10: Protector of Earth and its characters, images, videos and trademarks belong to their owners (Cartoon Network, High Voltage Software and D3Publisher). The dubbed music belongs to its owners. The HD pack only upscales the game's own content, non-commercially, and needs an original copy. Upscaled with Video2X and Real-ESRGAN."},
        {"Aviso de remoção", "Takedown notice"},
        {"Abra uma issue", "Open an issue"},
        {"Se você detém os direitos deste conteúdo e quer que ele saia do ar, abra uma issue no repositório do pacote: ele será removido.",
         "If you own the rights to this content and want it taken down, open an issue in the pack's repository: it will be removed."},

        // ---------------------------------------------------------------- menu F1: Controles e Avançado
        {"Teclas do teclado para cada botão do controle. Cada botão aceita mais de uma tecla. Um controle conectado funciona junto, com o mapa padrão. F1 abre este menu e F2 o painel de depuração.",
         "Keyboard keys for each controller button. Each button accepts more than one key. A connected controller works too, with the default mapping. F1 opens this menu and F2 the debug panel."},
        {"Idioma", "Language"},
        {"Trocar a pasta do memory card", "Change the memory card folder"},
        {"Escolhe outra pasta para o memory card 1 (o 2 fica na pasta irmã mc1). Vale ao reiniciar o jogo.",
         "Picks another folder for memory card 1 (card 2 uses the sibling folder mc1). Applies after restarting the game."},
        {"Hacks", "Hacks"},
        {"({}, {} escrita a cada quadro.) Desbloqueios podem ficar gravados no memory card.",
         "({}, {} write every frame.) Unlocks may stay saved on the memory card."},
        {"({}, {} escritas a cada quadro.) Desbloqueios podem ficar gravados no memory card.",
         "({}, {} writes every frame.) Unlocks may stay saved on the memory card."},
        {"Códigos (.pnach)", "Codes (.pnach)"},
        {"Nenhum encontrado", "None found"},
        {"Coloque arquivos .pnach (formato do PCSX2) na pasta cheats ao lado do jogo; cada [seção] vira uma opção aqui. Cada código escreve na memória do jogo a cada quadro, como um CodeBreaker.",
         "Put .pnach files (PCSX2 format) in the cheats folder next to the game; each [section] becomes an option here. Each code writes to the game's memory every frame, like a CodeBreaker."},
        {"Depuração", "Debug"},
        {"Arquivo de configurações", "Settings file"},
        {"Restaurar todos os padrões", "Restore all defaults"},
        {"Padrões restaurados.", "Defaults restored."},
        {"Aperte {} de novo para restaurar todos os padrões.", "Press {} again to restore all defaults."},

        // ---------------------------------------------------------------- menu F1: rodapé, cartão e painel
        {"Aperte a tecla nova", "Press the new key"},
        {"TECLA", "KEY"},
        {"Cancelar", "Cancel"},
        {"Girar", "Rotate"},
        {"Voltar ao jogo", "Back to game"},
        {"Trocar tecla", "Change key"},
        {"Limpar", "Clear"},
        {"Abrir pasta", "Open folder"},
        {"Mudar", "Change"},
        {"CONFIGURAÇÕES", "SETTINGS"},
        {"{} OPÇÃO", "{} OPTION"},
        {"{} OPÇÕES", "{} OPTIONS"},
        {"+ {} opção", "+ {} option"},
        {"+ {} opções", "+ {} options"},
        {"Mudanças marcadas valem ao apertar JOGAR.", "Marked changes apply when you press PLAY."},
        {"Algumas mudanças valem ao reiniciar o jogo.", "Some changes apply after restarting the game."},
        {"ABRIR", "OPEN"},
        {"aperte uma tecla…", "press a key…"},
        {"Definido por {} no ambiente (não muda aqui).", "Set by {} in the environment (cannot change here)."},
        {"Vale ao apertar JOGAR.", "Applies when you press PLAY."},
        {"Vale ao reiniciar o jogo.", "Applies after restarting the game."},
        {"INFO", "INFO"},
        {"L1 / R1 trocam de categoria", "L1 / R1 switch category"},

        // ---------------------------------------------------------------- opções (ps2_settings.cpp)
        {"Renderizador", "Renderer"},
        {"Software desenha na CPU. Vulkan desenha na placa de vídeo (paraLLEl-GS, tão fiel quanto o Software) e permite resolução interna maior.",
         "Software draws on the CPU. Vulkan draws on the graphics card (paraLLEl-GS, as accurate as Software) and allows a higher internal resolution."},
        {"Software (CPU)", "Software (CPU)"},
        {"Vulkan (GPU)", "Vulkan (GPU)"},
        {"Vulkan (não incluído nesta build)", "Vulkan (not in this build)"},
        {"Resolução interna", "Internal resolution"},
        {"Só no Vulkan. 2x e 4x desenham a imagem 2 e 4 vezes maior (detalhe nítido em telas grandes); \"suavizado\" desenha mais amostras por pixel no mesmo tamanho, o que tira o serrilhado. Quanto mais à direita, mais trabalho para a placa de vídeo.",
         "Vulkan only. 2x and 4x draw the image 2 and 4 times larger (sharp detail on big screens); \"smoothed\" draws more samples per pixel at the same size, which removes jagged edges. The further right, the more work for the graphics card."},
        {"1x (nativa)", "1x (native)"},
        {"1x suavizado", "1x smoothed"},
        {"2x suavizado", "2x smoothed"},
        {"Janela", "Window"},
        {"Como o jogo ocupa o monitor. F11 alterna entre janela e tela cheia.",
         "How the game fills the monitor. F11 switches between window and fullscreen."},
        {"Tela cheia", "Fullscreen"},
        {"Tela cheia sem borda", "Borderless fullscreen"},
        {"Proporção", "Aspect ratio"},
        {"4:3 é a TV para a qual o jogo foi feito. 16:9 e 21:9 abrem a cena dos lados nos jogos que suportam; menus e vídeos continuam em 4:3, com faixas. Experimental: no Devil Kings a batalha ainda mostra falhas no chão e no céu.",
         "4:3 is the TV the game was made for. 16:9 and 21:9 widen the scene to the sides in games that support it; menus and videos stay 4:3, with bars. Experimental: in Devil Kings the battle still shows glitches on the ground and sky."},
        {"Esticar na janela", "Stretch to window"},
        {"HUD no widescreen", "Widescreen HUD"},
        {"Em 16:9 e 21:9, nos jogos que suportam: centralizado mantém o HUD de 4:3 no meio da tela; nas bordas encosta cada lado do HUD nas laterais; esticado estica HUD, menus e vídeos junto com a imagem.",
         "In 16:9 and 21:9, in games that support it: centered keeps the 4:3 HUD in the middle of the screen; at the edges moves each side of the HUD to the sides; stretched stretches HUD, menus and videos along with the image."},
        {"Centralizado", "Centered"},
        {"Nas bordas", "At the edges"},
        {"Esticado", "Stretched"},
        {"Filtro da imagem", "Image filter"},
        {"Nítido mostra os pixels; suave os mistura ao ampliar; scanlines e CRT imitam a TV.",
         "Sharp shows the pixels; smooth blends them when scaling; scanlines and CRT imitate a TV."},
        {"Nítido", "Sharp"},
        {"Suave", "Smooth"},
        {"Antisserrilhado (FXAA)", "Anti-aliasing (FXAA)"},
        {"Suaviza as bordas serrilhadas dos objetos.", "Smooths the jagged edges of objects."},
        {"Nitidez (AMD CAS)", "Sharpening (AMD CAS)"},
        {"Realça os detalhes da imagem ampliada: vídeos, menus e textos ficam menos borrados.",
         "Brings out detail in the scaled image: videos, menus and text look less blurry."},
        {"Desligada", "Off"},
        {"Baixa", "Low"},
        {"Média", "Medium"},
        {"Alta", "High"},
        {"Clarão dos golpes", "Attack flash"},
        {"Nos golpes fortes, \"só o que brilha\" ilumina apenas o que é claro (fogo, raios) e o cenário fica com a cor normal; \"original\" clareia a tela toda, como o jogo faz no PS2.",
         "On strong attacks, \"glow only\" lights up only bright things (fire, beams) and the scenery keeps its normal color; \"original\" brightens the whole screen, as the game does on PS2."},
        {"Só o que brilha", "Glow only"},
        {"Original", "Original"},
        {"Vídeos em HD", "HD videos"},
        {"Toca as cenas na versão ampliada (pasta mods/videos/hd), quando ela existe; senão mostra o vídeo original.",
         "Plays the cutscenes in the upscaled version (mods/videos/hd folder) when it exists; otherwise shows the original video."},
        {"Vídeos na tela", "Video fit"},
        {"Os vídeos do jogo são 4:3. Tela cheia amplia até preencher a largura (corta um pouco em cima e embaixo); esticar preenche sem cortar, mas deforma; faixas mostra o vídeo inteiro com faixas pretas.",
         "The game's videos are 4:3. Fill zooms until the width is filled (crops a little at the top and bottom); stretch fills without cropping, but distorts; bars shows the whole video with black bars."},
        {"Esticar", "Stretch"},
        {"Faixas", "Bars"},
        {"Texturas em HD", "HD textures"},
        {"Usa as texturas ampliadas da pasta mods/texturas/hd no lugar das originais (vale ao abrir o jogo).",
         "Uses the upscaled textures from the mods/texturas/hd folder instead of the originals (applies when the game starts)."},
        {"VSync", "VSync"},
        {"Sincroniza com o monitor (evita imagem rasgada).", "Syncs with the monitor (prevents screen tearing)."},
        {"Desentrelaçamento", "Deinterlacing"},
        {"Junta os dois campos entrelaçados como uma TV faz.", "Combines the two interlaced fields like a TV does."},
        {"Threads do renderizador", "Renderer threads"},
        {"Threads que desenham a imagem na CPU. Automático usa 3/4 dos núcleos lógicos.",
         "Threads that draw the image on the CPU. Automatic uses 3/4 of the logical cores."},
        {"Automático", "Automatic"},
        {"VIF1 em thread própria", "VIF1 on its own thread"},
        {"Processa a geometria em paralelo com a lógica do jogo, como no console.",
         "Processes geometry in parallel with the game logic, like on the console."},
        {"Threads do VU1", "VU1 threads"},
        {"Programas do VU1 em paralelo, mesmo resultado; cerca de +10% em batalha. Automático usa 3 com 8 ou mais núcleos lógicos.",
         "VU1 programs in parallel, same result; about +10% in battle. Automatic uses 3 with 8 or more logical cores."},
        {"Execuções do VU1 adiantadas", "VU1 runs ahead"},
        {"Quantas execuções do VU1 podem começar antes das anteriores terminarem.",
         "How many VU1 runs can start before the previous ones finish."},
        {"Mostrar FPS", "Show FPS"},
        {"Contador de quadros por segundo no canto da tela.", "Frames per second counter in the corner of the screen."},
        {"Volume geral", "Master volume"},
        {"Volume de saída do jogo.", "The game's output volume."},
        {"Pasta do memory card 1", "Memory card 1 folder"},
        {"Pasta dos saves do slot 1 (o slot 2 usa a pasta irmã mc1). Relativa à pasta do jogo.",
         "Save folder for slot 1 (slot 2 uses the sibling folder mc1). Relative to the game folder."},
        {"Pular logos da abertura", "Skip intro logos"},
        {"Vai direto à abertura e ao título, nos jogos que suportam.", "Goes straight to the intro and title screen, in games that support it."},
        {"Português traduz menus, dicas, falas, legendas e o logo. English mostra o jogo original. Muda na hora (textos já na tela trocam em até 1 segundo).",
         "Português translates menus, tips, dialogue, subtitles and the logo into Portuguese. English shows the original game. Changes right away (text already on screen switches within 1 second)."},
        {"Cópias de segurança", "Backups"},
        {"Ao abrir o jogo, copia os memory cards para saves_backup/ e guarda as mais recentes.",
         "When the game starts, copies the memory cards to saves_backup/ and keeps the most recent ones."},
        {"Painel de depuração", "Debug panel"},
        {"CPU, threads, GS, DMA e memória (F2).", "CPU, threads, GS, DMA and memory (F2)."},
        {"Salvar quadros em", "Save frames to"},
        {"Pasta para salvar quadros (para comparar com o PCSX2). Vazio desliga.",
         "Folder to save frames to (to compare with PCSX2). Empty turns it off."},
        {"A ISO de onde os arquivos da pasta do jogo foram extraídos (só leitura).",
         "The ISO the game folder's files were extracted from (read only)."},
        {"Direcional ↑", "D-pad ↑"},
        {"Direcional ↓", "D-pad ↓"},
        {"Direcional ←", "D-pad ←"},
        {"Direcional →", "D-pad →"},
        {"X (Xis)", "X (Cross)"},
        {"O (Bola)", "O (Circle)"},
        {"Quadrado", "Square"},
        {"Triângulo", "Triangle"},

        // ---------------------------------------------------------------- Atualização e ícones dos botões
        {"Atualização",
         "Update"},
        {"NOVA {}",
         "NEW: {}"},
        {"Atualização concluída",
         "Update complete"},
        {"A atualização falhou",
         "The update failed"},
        {"versão {}  •  compilado em {}  •  PAL SLES-549.52",
         "version {}  •  built on {}  •  PAL SLES-549.52"},
        {"Versão {} disponível",
         "Version {} available"},
        {"Você tem a {}. Abra Atualização para ver o que mudou.",
         "You have {}. Open Update to see what changed."},
        {"Abra Configurações > Arquivos do jogo e escolha a ISO.",
         "Open Settings > Game files and pick the ISO."},
        {"O QUE MUDOU NA VERSÃO {}",
         "WHAT'S NEW IN VERSION {}"},
        {"O QUE MUDOU NA VERSÃO {} (INSTALADA)",
         "WHAT'S NEW IN VERSION {} (INSTALLED)"},
        {"O NOVIDADES.txt não foi encontrado na pasta do jogo.",
         "NOVIDADES.txt was not found in the game folder."},
        {"Voltar versão",
         "Roll back"},
        {"Rolar o texto",
         "Scroll text"},
        {"VERSÃO INSTALADA",
         "INSTALLED VERSION"},
        {"NO GITHUB DO PORT",
         "ON THE PORT'S GITHUB"},
        {"Procurando versão nova...",
         "Looking for a new version..."},
        {"Consultando as releases no GitHub.",
         "Checking the releases on GitHub."},
        {"Sem resposta do GitHub",
         "No answer from GitHub"},
        {"Não deu para consultar o GitHub agora. Confira a internet.",
         "Could not reach GitHub right now. Check your internet."},
        {"Nenhuma versão publicada",
         "No version published"},
        {"Ainda não há release do port com o zip e o código de conferência.",
         "There is no release of the port with the zip and its checksum yet."},
        {"publicada em {}",
         "published on {}"},
        {"Você tem a versão mais nova",
         "You have the newest version"},
        {"A mais nova no GitHub é a {}{}.",
         "The newest on GitHub is {}{}."},
        {", de {}",
         ", from {}"},
        {"(consulta guardada de até 6 horas atrás)",
         "(saved check, up to 6 hours old)"},
        {"Baixando a versão {}...",
         "Downloading version {}..."},
        {"Conferindo o arquivo baixado (SHA-256)...",
         "Checking the downloaded file (SHA-256)..."},
        {"Tudo certo. O jogo vai fechar, trocar os arquivos e abrir de novo.",
         "All good. The game will close, replace the files and open again."},
        {"ATUALIZAR PARA A {}",
         "UPDATE TO {}"},
        {"BAIXANDO...",
         "DOWNLOADING..."},
        {"PROCURAR DE NOVO",
         "CHECK AGAIN"},
        {"VOLTAR À VERSÃO ANTERIOR",
         "GO BACK TO THE PREVIOUS VERSION"},
        {"Ainda não há versão anterior guardada: ela é guardada ao atualizar.",
         "No previous version saved yet: it is saved when you update."},
        {"Versão guardada para voltar: {}.",
         "Version saved to go back to: {}."},
        {"ATUALIZAR PARA A {}?",
         "UPDATE TO {}?"},
        {"VOLTAR PARA A {}?",
         "GO BACK TO {}?"},
        {"O jogo baixa a versão nova, confere o arquivo, fecha, troca os arquivos e abre de novo. Uma cópia da versão atual fica guardada para voltar, se der problema.",
         "The game downloads the new version, checks the file, closes, replaces the files and opens again. A copy of the current version is kept so you can go back if something goes wrong."},
        {"O jogo fecha, põe de volta os arquivos guardados na última atualização e abre de novo.",
         "The game closes, puts back the files saved in the last update and opens again."},
        {"O download falhou. Confira a internet e tente de novo.",
         "The download failed. Check your internet and try again."},
        {"O arquivo baixado não confere (SHA-256). Nada foi trocado; tente de novo.",
         "The downloaded file does not match (SHA-256). Nothing was replaced; try again."},
        {"Não deu para gravar o arquivo baixado na pasta do jogo.",
         "Could not save the downloaded file in the game folder."},
        {"Não deu para gravar o atualizador na pasta do jogo (está só para leitura?).",
         "Could not save the updater in the game folder (is it read-only?)."},
        {"Não deu para abrir o atualizador (PowerShell).",
         "Could not open the updater (PowerShell)."},
        {"A versão nova não traz o zip do port ou o código de conferência.",
         "The new version does not have the port's zip or its checksum."},
        {"A versão nova ainda não foi baixada.",
         "The new version has not been downloaded yet."},
        {"Não há versão anterior guardada.",
         "There is no previous version saved."},
        {"Voltou para a versão {}.{}.{}.",
         "Went back to version {}.{}.{}."},
        {"Voltou para a versão anterior.",
         "Went back to the previous version."},
        {"Atualizado da versão {}.{}.{} para a {}.{}.{}.",
         "Updated from version {}.{}.{} to {}.{}.{}."},
        {"Atualizado.",
         "Updated."},
        {"Abrir Arquivos do jogo",
         "Open Game files"},
        {"Na tela inicial",
         "On the start screen"},
        {"A ISO, os pacotes e a pasta dos saves ficam em Configurações > Arquivos do jogo, na tela inicial (antes de apertar JOGAR).",
         "The ISO, the packs and the saves folder are in Settings > Game files, on the start screen (before pressing PLAY)."},
        {"Aperte de novo para reiniciar. O que não foi salvo no memory card se perde.",
         "Press again to restart. Anything not saved to the memory card is lost."},
        {"Informar problema", "Report a problem"},
        {"INFORMAR PROBLEMA", "REPORT A PROBLEM"},
        {"Aperte de novo para abrir o GitHub no navegador e informar o problema.",
         "Press again to open GitHub in the browser and report the problem."},
        {"O GitHub abriu no navegador: conte o problema e envie por lá.",
         "GitHub opened in the browser: describe the problem and send it there."},
        {"Não deu para abrir o navegador.", "Could not open the browser."},
        {"REINICIAR O JOGO",
         "RESTART THE GAME"},
        {"Ícones dos botões",
         "Button icons"},
        {"O desenho dos botões nos textos do jogo e nos menus. Muda na hora e só muda o desenho: cada ícone mostra o botão que fica na mesma posição do seu controle.",
         "How buttons are drawn in the game's texts and in the menus. Changes at once and only changes the drawing: each icon shows the button in the same position on your controller."},
        {"{} / {} trocam de categoria",
         "{} / {} switch category"},
    };

    struct Tables
    {
        std::unordered_map<std::string, std::string> exact;
        std::unordered_map<std::string, std::string> upper; // "AVANÇADO" -> "ADVANCED"
    };

    const Tables &tables()
    {
        static const Tables t = [] {
            Tables built;
            for (const Pair &p : kPairs)
            {
                built.exact.emplace(p.pt, p.en);
                built.upper.emplace(omni::upper(p.pt), omni::upper(p.en));
            }
            return built;
        }();
        return t;
    }

    std::string fill(const std::string &pattern, const std::vector<std::string> &values)
    {
        std::string out;
        size_t next = 0;
        for (size_t i = 0; i < pattern.size(); ++i)
        {
            if (pattern[i] == '{' && i + 1 < pattern.size() && pattern[i + 1] == '}')
            {
                if (next < values.size())
                    out += values[next];
                ++next;
                ++i;
            }
            else
                out += pattern[i];
        }
        return out;
    }

    bool lookup(const std::string &pt, std::string &en)
    {
        const Tables &t = tables();
        auto it = t.exact.find(pt);
        if (it != t.exact.end())
        {
            en = it->second;
            return true;
        }
        it = t.upper.find(pt);
        if (it != t.upper.end())
        {
            en = it->second;
            return true;
        }
        return false;
    }
}

namespace omni
{
    bool english()
    {
        return ps2x::settings::get("language", "language") == "en";
    }

    std::string tr(const std::string &pt)
    {
        if (pt.empty() || !english())
            return pt;
        std::string en;
        if (lookup(pt, en))
            return en;
        // Com números no meio ("13 OPÇÕES", "código 6"): procura o molde com {} no lugar deles.
        std::string pattern;
        std::vector<std::string> numbers;
        for (size_t i = 0; i < pt.size();)
        {
            if (std::isdigit(static_cast<unsigned char>(pt[i])))
            {
                size_t j = i;
                while (j < pt.size() && std::isdigit(static_cast<unsigned char>(pt[j])))
                    ++j;
                numbers.push_back(pt.substr(i, j - i));
                pattern += "{}";
                i = j;
            }
            else
                pattern += pt[i++];
        }
        if (!numbers.empty() && lookup(pattern, en))
            return fill(en, numbers);
        return pt;
    }

    std::string trf(const char *pattern, std::initializer_list<std::string> values)
    {
        std::string chosen = pattern;
        std::string en;
        if (english() && lookup(chosen, en))
            chosen = en;
        return fill(chosen, std::vector<std::string>(values));
    }

    std::wstring trw(const char *pt)
    {
        const std::string text = tr(pt);
        return std::filesystem::path(std::u8string(text.begin(), text.end())).wstring();
    }
}
