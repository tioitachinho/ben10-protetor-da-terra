[CmdletBinding(DefaultParameterSetName = 'Update')]
param(
    [Parameter(Mandatory)][string]$Root,
    [Parameter(Mandatory)][string]$Exe,
    [int]$WaitPid = 0,
    [Parameter(Mandatory, ParameterSetName = 'Update')][string]$Package,
    [Parameter(Mandatory, ParameterSetName = 'Update')][ValidatePattern('^[a-fA-F0-9]{64}$')][string]$Sha256,
    [Parameter(ParameterSetName = 'Update')][string]$From = '',
    [Parameter(ParameterSetName = 'Update')][string]$To = '',
    [Parameter(Mandatory, ParameterSetName = 'Rollback')][switch]$Rollback,
    [string]$ExeArgsB64 = '',
    [switch]$Quiet
)
# Ben 10: Protetor da Terra (port para PC) - atualizacao pela tela inicial (versao de teste).
# Gravado pelo proprio Ben10.exe em .atualizacao\ e aberto por ele, que fecha em seguida. Adaptado do
# Update-Collection.ps1 da WWE SmackDown vs. Raw Collection.
#  - Espera o jogo fechar, confere o SHA-256 do zip e extrai para uma pasta temporaria dentro da instalacao.
#  - Guarda copia de cada arquivo que vai trocar em atualizacao-backups\<data>\ (backup.csv diz o que era).
#  - Troca arquivo por arquivo (MoveFileEx), confere de novo e, se algo falhar, poe tudo de volta.
#  - Nunca toca nos dados do jogador: jogo\ (arquivos do disco e settings.ini), mc0\, mc1\, saves_backup\,
#    logs\, o pacote HD (mods\videos, mods\texturas, mods\icone, mods\sons, mods\musica) e arquivos .ini.
#  - -Rollback restaura o backup mais recente ainda nao restaurado (volta a versao anterior).
# O resultado fica em atualizacao-backups\ultimo-resultado.txt (a tela inicial mostra) e o log em
# atualizacao-backups\ultima-atualizacao.log. No fim o jogo abre de novo.

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
if (-not ('Ben10Port.UpdateFiles' -as [type])) {
    Add-Type -Namespace Ben10Port -Name UpdateFiles -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("kernel32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode, SetLastError = true)]
public static extern bool MoveFileEx(string source, string target, uint flags);
'@
}

$root = (Get-Item -LiteralPath $Root).FullName.TrimEnd('\')
$backupRoot = Join-Path $root 'atualizacao-backups'
$work = Join-Path $root '.atualizacao'
$logLines = New-Object System.Collections.Generic.List[string]
function Log([string]$Text) { $logLines.Add((Get-Date).ToString('HH:mm:ss') + ' ' + $Text) }

function Move-PortFile([string]$Source, [string]$Target) {
    # MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH (os dois no mesmo volume: a pasta temporaria fica na instalacao)
    if (-not [Ben10Port.UpdateFiles]::MoveFileEx($Source, $Target, 9)) {
        throw [ComponentModel.Win32Exception]::new([Runtime.InteropServices.Marshal]::GetLastWin32Error())
    }
}

function Get-Sha256([string]$Path) { (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant() }

function Assert-SafeRelativePath([string]$Path) {
    if (-not $Path -or $Path.Length -gt 240 -or $Path.Contains('\') -or $Path.StartsWith('/') -or $Path.Contains(':')) {
        throw "Caminho inseguro no pacote: $Path"
    }
    foreach ($part in $Path -split '/') {
        if (-not $part -or $part -eq '.' -or $part -eq '..' -or $part -match '[<>:"|?*\x00-\x1f]|[ .]$' -or
            $part -match '^(CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9])(\.|$)') {
            throw "Caminho inseguro no pacote: $Path"
        }
    }
}

# Dados do jogador e do jogo: um pacote nunca os troca (a entrada e pulada e anotada no log).
function Test-Protected([string]$Path) {
    $p = $Path.ToLowerInvariant()
    $first = ($p -split '/')[0]
    if ($first -in 'jogo', 'mc0', 'mc1', 'saves_backup', 'logs', 'cache', '.atualizacao', 'atualizacao-backups') { return $true }
    foreach ($hd in 'mods/videos/', 'mods/texturas/', 'mods/icone/', 'mods/sons/', 'mods/musica/') {
        if ($p.StartsWith($hd)) { return $true }
    }
    $ext = [IO.Path]::GetExtension($p)
    return $ext -in '.ini', '.log', '.lock', '.iso', '.wad', '.dir', '.bik', '.ps2'
}

function Assert-NotRunning {
    $name = [IO.Path]::GetFileNameWithoutExtension($Exe)
    foreach ($process in @(Get-Process -Name $name -ErrorAction SilentlyContinue)) {
        $path = $null
        try { $path = $process.Path } catch { }
        if ($path -and $path.StartsWith($root + '\', [StringComparison]::OrdinalIgnoreCase)) {
            throw "$Exe ainda está aberto (PID $($process.Id)). Feche o jogo e tente de novo."
        }
    }
}

function Restore-Backup([string]$Folder) {
    $rows = @(Import-Csv -LiteralPath (Join-Path $Folder 'backup.csv'))
    foreach ($row in $rows) {
        Assert-SafeRelativePath $row.Path
        if ($row.Existed -eq 'True') {
            $saved = Join-Path $Folder ('files\' + $row.Path.Replace('/', '\'))
            if ((Get-Sha256 $saved) -ne $row.OldSha256) { throw "Cópia de segurança estragada: $($row.Path)" }
        }
    }
    # Arquivo por arquivo, sem parar no primeiro erro: um arquivo que nunca chegou a ser trocado (igual ao
    # guardado) fica como esta, e os outros voltam mesmo que um falhe; a conferencia abaixo diz se faltou algum.
    foreach ($row in $rows) {
        $target = Join-Path $root $row.Path.Replace('/', '\')
        try {
            if ($row.Existed -eq 'True') {
                if ((Test-Path -LiteralPath $target -PathType Leaf) -and (Get-Sha256 $target) -eq $row.OldSha256) { continue }
                $saved = Join-Path $Folder ('files\' + $row.Path.Replace('/', '\'))
                $pending = Join-Path (Split-Path -Parent $target) ('.volta-' + [guid]::NewGuid().ToString('N'))
                [IO.Directory]::CreateDirectory((Split-Path -Parent $target)) | Out-Null
                [IO.File]::Copy($saved, $pending)
                try { Move-PortFile $pending $target } catch { Remove-Item -LiteralPath $pending -ErrorAction SilentlyContinue; throw }
            } elseif (Test-Path -LiteralPath $target -PathType Leaf) {
                # Arquivo que a atualizacao criou: sai so se ainda e o que ela instalou.
                if ((Get-Sha256 $target) -eq $row.NewSha256) { Remove-Item -LiteralPath $target }
                else { Log "mantido (mudou depois da atualizacao): $($row.Path)" }
            }
        } catch { Log "nao voltou $($row.Path): $($_.Exception.Message)" }
    }
    foreach ($row in $rows) {
        if ($row.Existed -eq 'True' -and (Get-Sha256 (Join-Path $root $row.Path.Replace('/', '\'))) -ne $row.OldSha256) {
            throw "A volta ficou incompleta: $($row.Path)"
        }
    }
    Set-Content -LiteralPath (Join-Path $Folder 'restaurado.txt') -Value (Get-Date).ToString('s') -Encoding UTF8
}

function Read-Info([string]$Folder) {
    $info = @{}
    $file = Join-Path $Folder 'info.txt'
    if (Test-Path -LiteralPath $file) {
        foreach ($line in [IO.File]::ReadAllLines($file)) { if ($line -match '^(\w+)=(.*)$') { $info[$Matches[1]] = $Matches[2] } }
    }
    return $info
}

$ok = $false
$message = ''
$temporary = $null
$lock = $null
try {
    if ($WaitPid -gt 0) {
        Log "esperando o jogo fechar (PID $WaitPid)"
        try { Wait-Process -Id $WaitPid -Timeout 60 -ErrorAction SilentlyContinue } catch { }
    }
    Start-Sleep -Milliseconds 300
    if ((Get-Item -LiteralPath $root).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'A pasta do jogo é um link; atualize baixando o zip.' }
    New-Item -ItemType Directory -Path $backupRoot -Force | Out-Null
    New-Item -ItemType Directory -Path $work -Force | Out-Null
    $lock = [IO.File]::Open((Join-Path $work 'atualizacao.lock'), 'OpenOrCreate', 'ReadWrite', 'None')
    Assert-NotRunning

    if ($Rollback) {
        $candidate = Get-ChildItem -LiteralPath $backupRoot -Directory | Sort-Object Name -Descending |
            Where-Object { (Test-Path -LiteralPath (Join-Path $_.FullName 'backup.csv')) -and
                           -not (Test-Path -LiteralPath (Join-Path $_.FullName 'restaurado.txt')) } | Select-Object -First 1
        if (-not $candidate) { throw 'Nenhuma versão anterior guardada para voltar.' }
        $info = Read-Info $candidate.FullName
        Log "voltando com $($candidate.FullName)"
        Restore-Backup $candidate.FullName
        $ok = $true
        $message = if ($info['De']) { "Voltou para a versão $($info['De'])." } else { 'Voltou para a versão anterior.' }
    } else {
        $incoming = (Get-Item -LiteralPath $Package).FullName
        if ((Get-Sha256 $incoming) -ne $Sha256.ToLowerInvariant()) { throw 'O zip baixado não confere (SHA-256). Nada foi trocado.' }
        $file = [IO.File]::Open($incoming, 'Open', 'Read', 'Read')
        $zip = [IO.Compression.ZipArchive]::new($file, 'Read', $false)
        $items = New-Object System.Collections.Generic.List[object]
        try {
            $names = @($zip.Entries | ForEach-Object { $_.FullName.Replace('\', '/') })
            # Uma pasta unica por fora (ex.: "Ben 10 Protetor da Terra/") e tirada.
            $strip = ''
            $tops = @($names | ForEach-Object { ($_ -split '/')[0] } | Select-Object -Unique)
            if ($tops.Count -eq 1 -and -not ($names -ccontains $Exe) -and ($names | Where-Object { $_.Contains('/') })) { $strip = $tops[0] + '/' }
            $temporary = Join-Path $work ('novo-' + [guid]::NewGuid().ToString('N'))
            New-Item -ItemType Directory -Path $temporary | Out-Null
            $seen = @{}
            foreach ($entry in $zip.Entries) {
                $name = $entry.FullName.Replace('\', '/')
                if ($name.EndsWith('/')) { continue }
                if ($strip -and $name.StartsWith($strip)) { $name = $name.Substring($strip.Length) }
                Assert-SafeRelativePath $name
                if (Test-Protected $name) { Log "pulado (dado do jogador): $name"; continue }
                $key = $name.ToLowerInvariant()
                if ($seen.ContainsKey($key)) { throw "Arquivo repetido no zip: $name" }
                $seen[$key] = $true
                $destination = Join-Path $temporary $name.Replace('/', '\')
                [IO.Directory]::CreateDirectory((Split-Path -Parent $destination)) | Out-Null
                [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $destination, $false)
                if ((Get-Item -LiteralPath $destination).Length -ne $entry.Length) { throw "Arquivo cortado ao extrair: $name" }
                $items.Add([pscustomobject]@{ Path = $name; Sha256 = (Get-Sha256 $destination) })
            }
        } finally { $zip.Dispose(); $file.Dispose() }
        if (-not ($items | Where-Object { $_.Path -ieq $Exe })) { throw "O zip não traz o $Exe. Nada foi trocado." }
        Log "$($items.Count) arquivos no pacote"

        # Copia de tudo o que vai ser trocado, antes de qualquer troca.
        $stamp = (Get-Date).ToString('yyyyMMdd-HHmmss')
        $backup = Join-Path $backupRoot $stamp
        New-Item -ItemType Directory -Path (Join-Path $backup 'files') -Force | Out-Null
        $records = foreach ($item in $items) {
            $target = Join-Path $root $item.Path.Replace('/', '\')
            $existed = Test-Path -LiteralPath $target -PathType Leaf
            if ((Test-Path -LiteralPath $target) -and -not $existed) { throw "O destino não é um arquivo: $($item.Path)" }
            $old = ''
            if ($existed) {
                $copy = Join-Path $backup ('files\' + $item.Path.Replace('/', '\'))
                [IO.Directory]::CreateDirectory((Split-Path -Parent $copy)) | Out-Null
                try { [IO.File]::Copy($target, $copy) }
                catch {
                    Remove-Item -LiteralPath $backup -Recurse -Force -ErrorAction SilentlyContinue
                    throw "Não deu para guardar a cópia de $($item.Path) (o jogo ainda está aberto?). Nada foi trocado."
                }
                $old = Get-Sha256 $copy
            }
            [pscustomobject]@{ Path = $item.Path; Existed = $existed; OldSha256 = $old; NewSha256 = $item.Sha256 }
        }
        @($records) | Export-Csv -LiteralPath (Join-Path $backup 'backup.csv') -NoTypeInformation -Encoding UTF8
        Set-Content -LiteralPath (Join-Path $backup 'info.txt') -Encoding UTF8 -Value @("De=$From", "Para=$To", "Data=$((Get-Date).ToString('dd/MM/yyyy HH:mm'))")
        Log "copia de seguranca em $backup"

        $current = ''
        try {
            foreach ($item in $items) {
                $current = $item.Path
                $target = Join-Path $root $item.Path.Replace('/', '\')
                [IO.Directory]::CreateDirectory((Split-Path -Parent $target)) | Out-Null
                Move-PortFile (Join-Path $temporary $item.Path.Replace('/', '\')) $target
            }
            $current = ''
            foreach ($item in $items) {
                if ((Get-Sha256 (Join-Path $root $item.Path.Replace('/', '\'))) -ne $item.Sha256) { throw "A conferência depois da troca falhou: $($item.Path)" }
            }
        } catch {
            $failure = $_
            Log "falhou na troca: $($failure.Exception.Message); pondo a versao anterior de volta"
            $restored = $true
            try { Restore-Backup $backup; Log 'versao anterior restaurada' } catch { $restored = $false; Log "a restauracao automatica falhou: $($_.Exception.Message)" }
            $what = if ($current) { "Não deu para trocar $current (arquivo em uso?)." } else { $failure.Exception.Message }
            if ($restored) { throw "$what A versão anterior foi posta de volta." }
            throw "$what A volta automática não terminou: use VOLTAR À VERSÃO ANTERIOR ou baixe o zip de novo."
        }
        Remove-Item -LiteralPath $incoming -ErrorAction SilentlyContinue
        $ok = $true
        $message = if ($From -and $To) { "Atualizado da versão $From para a $To." } else { 'Atualizado.' }
    }
} catch {
    $message = $_.Exception.Message
    Log "ERRO: $message"
} finally {
    if ($temporary -and (Test-Path -LiteralPath $temporary) -and (Split-Path -Parent $temporary) -eq $work) {
        Remove-Item -LiteralPath $temporary -Recurse -Force -ErrorAction SilentlyContinue
    }
    if ($lock) { $lock.Dispose() }
}

Log ($(if ($ok) { 'OK: ' } else { 'FALHOU: ' }) + $message)
try {
    New-Item -ItemType Directory -Path $backupRoot -Force | Out-Null
    [IO.File]::WriteAllLines((Join-Path $backupRoot 'ultima-atualizacao.log'), $logLines, [Text.UTF8Encoding]::new($true))
    [IO.File]::WriteAllText((Join-Path $backupRoot 'ultimo-resultado.txt'), ($(if ($ok) { 'ok|' } else { 'erro|' }) + $message), [Text.UTF8Encoding]::new($false))
} catch { }
if ($Quiet) { if ($ok) { exit 0 } else { exit 1 } }
if (-not $ok) {
    Add-Type -AssemblyName System.Windows.Forms
    [Windows.Forms.MessageBox]::Show("Nada foi trocado de forma permanente: a versão anterior continua.`n`n$message`n`nDetalhes em atualizacao-backups\ultima-atualizacao.log",
        'Ben 10: Protetor da Terra', 'OK', 'Warning') | Out-Null
}
$exePath = Join-Path $root $Exe
$arguments = if ($ExeArgsB64) { [Text.Encoding]::Unicode.GetString([Convert]::FromBase64String($ExeArgsB64)) } else { '' }
if ($arguments) { Start-Process -FilePath $exePath -WorkingDirectory $root -ArgumentList $arguments }
else { Start-Process -FilePath $exePath -WorkingDirectory $root }
