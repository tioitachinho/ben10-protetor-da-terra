# Monta a pasta do jogador a partir do build de publicacao (ferramentas\compilar_release.bat).
# Leva so o que o jogador precisa: exe, DLLs que ele realmente usa, runtime do C++, traducao
# (nosso textos.tsv), licencas e LEIA-ME. NUNCA leva dados do jogo (ELF, GAME.WAD, texturas e
# videos derivados, catalogo de textos) nem a musica dublada (audio separado).
# Nao publica nada: so grava a pasta local.
#   powershell -ExecutionPolicy Bypass -File ferramentas\montar_pacote.ps1 [-Destino <pasta>]
param(
    [string]$Destino = "",
    [string]$NomeExe = "Ben10.exe",
    [switch]$Limpar
)
$ErrorActionPreference = "Stop"
$raiz = Split-Path -Parent $PSScriptRoot                     # ...\Recomp Ben 10 protetor da terra
if (-not $Destino) { $Destino = Join-Path (Split-Path -Parent $raiz) "Pacote de teste\Ben 10 Protetor da Terra" }
$build = Join-Path $raiz "ferramentas\PS2Recomp\out\runtime-release\ps2xRuntime"
$exe = Join-Path $build "ps2EntryRunner.exe"
if (-not (Test-Path $exe)) { throw "Build de publicacao nao encontrado: $exe (rode ferramentas\compilar_release.bat)" }
$readobj = Get-ChildItem (Join-Path $raiz "ferramentas\llvm") -Recurse -Filter llvm-readobj.exe | Select-Object -First 1
$redist = Get-ChildItem "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Redist\MSVC" -Directory |
    Where-Object { Test-Path (Join-Path $_.FullName "x64") } | Sort-Object Name -Descending |
    ForEach-Object { Get-ChildItem (Join-Path $_.FullName "x64") -Directory -Filter "Microsoft.VC*.CRT" } |
    Select-Object -First 1

if (Test-Path $Destino) {
    # A pasta pode estar sendo usada para jogar: nao apagar jogo extraido nem saves sem pedir.
    $emUso = (Test-Path (Join-Path $Destino "jogo\GAME.WAD")) -or (Test-Path (Join-Path $Destino "jogo\mc0"))
    if ($emUso -and -not $Limpar) { throw "$Destino tem jogo extraido ou saves (jogo\). Use -Limpar para apagar mesmo assim, ou -Destino com outra pasta." }
    Remove-Item $Destino -Recurse -Force
}
New-Item -ItemType Directory -Force $Destino | Out-Null

# 1. Exe + DLLs: segue as importacoes a partir do exe e copia so as que estao ao lado dele no build.
Copy-Item $exe (Join-Path $Destino $NomeExe)
$fila = New-Object System.Collections.Queue
$fila.Enqueue($exe)
$vistas = @{}
while ($fila.Count -gt 0) {
    $arq = $fila.Dequeue()
    foreach ($linha in (& $readobj.FullName --coff-imports $arq | Select-String "^\s*Name:\s*(\S+\.dll)\s*$" -AllMatches)) {
        $dll = $linha.Matches[0].Groups[1].Value
        $chave = $dll.ToLowerInvariant()
        if ($vistas.ContainsKey($chave)) { continue }
        $vistas[$chave] = $true
        $local = Join-Path $build $dll
        if (Test-Path $local) {
            Copy-Item $local $Destino
            $fila.Enqueue($local)
        }
    }
}
# dbghelp.dll do build e mais nova que a do Windows (stack trace no log de erro): fica a que o build trouxe.
# 2. Runtime do C++ (MSVCP140/VCRUNTIME140), local, para o jogador nao precisar instalar o redistribuivel.
foreach ($dll in "msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll") {
    Copy-Item (Join-Path $redist.FullName $dll) $Destino
}

# 3. Pastas do jogador. jogo\ fica vazia: a tela Arquivos do jogo extrai a ISO do jogador ali.
New-Item -ItemType Directory -Force (Join-Path $Destino "jogo") | Out-Null
New-Item -ItemType Directory -Force (Join-Path $Destino "mods\ptbr") | Out-Null
# Traducao sem texto do jogo: chaves "=<ingles>" viram hash (ferramentas\textos_publicacao.py).
& python -I (Join-Path $raiz "ferramentas\textos_publicacao.py") (Join-Path $raiz "mods\ptbr\textos.tsv") (Join-Path $Destino "mods\ptbr\textos.tsv")
if ($LASTEXITCODE -ne 0) { throw "textos_publicacao.py falhou" }
if (Select-String (Join-Path $Destino "mods\ptbr\textos.tsv") -Pattern "^=" -Quiet) { throw "textos.tsv do pacote ainda tem chave com texto do jogo" }

# 4. Licencas.
$lic = Join-Path $Destino "licencas"
New-Item -ItemType Directory -Force $lic | Out-Null
$deps = Join-Path $raiz "ferramentas\PS2Recomp\out\runtime-release\_deps"
$ffm = Join-Path $raiz "ferramentas\PS2Recomp\out\runtime-release\ThirdParty\ffmpeg-prefix\src\ffmpeg_external\licenses"
$licencas = [ordered]@{
    "GPL-3.0 (PS2Recomp e este port).txt" = Join-Path $raiz "ferramentas\PS2Recomp\LICENSE"
    "LGPL-3.0 (paraLLEl-GS).txt"          = Join-Path $raiz "ferramentas\parallel-gs\COPYING.LGPLv3"
    "Granite (paraLLEl-GS).txt"           = Join-Path $raiz "ferramentas\parallel-gs\Granite\LICENSE"
    "raylib.txt"                          = Join-Path $deps "raylib-src\LICENSE"
    "GLFW.txt"                            = Join-Path $deps "raylib-src\src\external\glfw\LICENSE.md"
    "Dear ImGui.txt"                      = Join-Path $deps "imgui-src\LICENSE.txt"
    "rlImGui.txt"                         = Join-Path $deps "rlimgui-src\LICENSE"
    "SDL2.txt"                            = Join-Path $ffm "SDL2\LICENSE.txt"
}
$faltando = @()
foreach ($k in $licencas.Keys) {
    if (Test-Path $licencas[$k]) { Copy-Item $licencas[$k] (Join-Path $lic $k) } else { $faltando += $k }
}
# Textos baixados das paginas oficiais (FFmpeg e bibliotecas das DLLs, fontes do menu).
$extra = Join-Path $PSScriptRoot "publicacao\licencas_extra"
if (Test-Path $extra) { Copy-Item (Join-Path $extra "*") $lic } else { $faltando += "licencas_extra" }
$avisos = Join-Path $PSScriptRoot "publicacao\AVISOS_DE_TERCEIROS.md"
if (Test-Path $avisos) { Copy-Item $avisos (Join-Path $Destino "AVISOS-DE-TERCEIROS.md") } else { $faltando += "AVISOS_DE_TERCEIROS.md" }
# Creditos, novidades e a licenca do port na raiz (como no WWE Collection).
foreach ($par in @(@("publicacao\CREDITOS.md","CREDITOS.md"), @("publicacao\NOVIDADES.txt","NOVIDADES.txt"))) {
    $o = Join-Path $PSScriptRoot $par[0]
    if (Test-Path $o) { Copy-Item $o (Join-Path $Destino $par[1]) } else { $faltando += $par[1] }
}
Copy-Item (Join-Path $raiz "ferramentas\PS2Recomp\LICENSE") (Join-Path $Destino "LICENSE")

# 5. LEIA-ME. A versao sai da primeira secao do NOVIDADES.txt, para nunca ficar para tras.
$versao = (Select-String (Join-Path $PSScriptRoot "publicacao\NOVIDADES.txt") -Pattern "^## (\S+)" | Select-Object -First 1).Matches[0].Groups[1].Value
$leia = @"
BEN 10: PROTETOR DA TERRA - port para PC (recompilacao estatica) - versao $versao
===================================================================================

Este pacote NAO contem o jogo. Voce precisa da sua propria copia do disco
Ben 10: Protector of Earth (PS2, Europa, SLES-54952) em ISO.

Como jogar
1. Abra $NomeExe.
2. Na primeira vez abre a tela "Arquivos do jogo": escolha a sua ISO.
   Os arquivos do jogo sao extraidos para a pasta "jogo" (uns 2,5 GB).
3. Depois e so apertar JOGAR. F1 abre o menu de configuracoes durante o jogo.
   F11 alterna entre tela cheia e janela. F12 tira uma captura de tela.

Achou um problema? Use o botao "Informar problema" na tela inicial ou no menu F1. Ele abre
o GitHub no navegador; nada e enviado sem voce revisar e confirmar no site.

Requisitos: Windows 10/11 64 bits, placa de video com Vulkan.
Na primeira abertura a tela pode ficar preta alguns segundos (shaders do Vulkan
sendo preparados); depois ficam guardados na pasta "cache".

Pastas criadas pelo jogo: jogo (arquivos do disco, saves em jogo\mc0, settings.ini),
cache (shaders), logs (capturas F12 e registros).

Pacotes opcionais e separados: Pacote HD (videos e texturas ampliados) e a musica dublada
da abertura. Baixe pelo botao "Pacotes" da tela inicial.

Atualizacao: ao abrir, o jogo consulta o GitHub do projeto para ver se ha versao nova.
Nada e instalado sem voce confirmar no botao "Atualizacao" da tela inicial.
Quem tem a versao 0.1.0: extraia este zip por cima da pasta antiga e aceite substituir.
Saves, configuracoes, arquivos do jogo e pacotes ficam como estao.

Licencas: codigo do port sob GPL-3.0; demais componentes na pasta "licencas".
Ben 10 e marcas relacionadas pertencem aos seus donos. Projeto de fas, sem fins lucrativos.
Aviso legal completo: AVISO-LEGAL.md.
"@
Set-Content -Path (Join-Path $Destino "LEIA-ME.txt") -Value $leia -Encoding UTF8
$legal = Join-Path $PSScriptRoot "publicacao\LEGAL.md"
if (Test-Path $legal) { Copy-Item $legal (Join-Path $Destino "AVISO-LEGAL.md") } else { "AVISO: falta ferramentas\publicacao\LEGAL.md" }

# Resumo
$todos = Get-ChildItem $Destino -Recurse -File
"Pacote em: $Destino"
"Arquivos: {0}   Tamanho: {1:N1} MB" -f $todos.Count, (($todos | Measure-Object Length -Sum).Sum / 1MB)
if ($faltando) { "AVISO: licencas nao encontradas: " + ($faltando -join ", ") }

