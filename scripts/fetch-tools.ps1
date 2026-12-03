# =============================================================================
#  BatDownloader - descarga las herramientas externas para Windows
#
#  Uso:  powershell -File scripts\fetch-tools.ps1 -Dest build\windows\tools -Cache .deps\tools
#
#  - yt-dlp.exe y gallery-dl.exe (GitHub, última versión)
#  - ffmpeg.exe y ffprobe.exe (compilación de BtbN)
#  - 7-Zip (7z.exe + 7z.dll): si ya está instalado en Program Files se usa ese
#  Lo descargado se guarda en Cache y solo se descarga una vez.
# =============================================================================
param(
    [Parameter(Mandatory = $true)][string]$Dest,
    [Parameter(Mandatory = $true)][string]$Cache,
    [switch]$Update
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
New-Item -ItemType Directory -Force -Path $Dest, $Cache | Out-Null

function Get-Remote([string]$Url, [string]$Out) {
    if ((Test-Path $Out) -and -not $Update) { return }
    Write-Host "      Descargando $Url"
    for ($attempt = 1; ; $attempt++) {
        try {
            Invoke-WebRequest -UseBasicParsing -Uri $Url -OutFile "$Out.tmp"
            break
        } catch {
            if ($attempt -ge 3) { throw }
            Write-Host "      Reintentando ($attempt)..."
            Start-Sleep -Seconds (3 * $attempt)
        }
    }
    Move-Item "$Out.tmp" $Out -Force
}

$failed = @()

# yt-dlp y gallery-dl: ejecutables independientes
foreach ($tool in @(
        @{ Name = 'yt-dlp.exe'; Url = 'https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe' },
        # Los ejecutables de gallery-dl se publican en gdl-org/builds (no en las releases de mikf/gallery-dl)
        @{ Name = 'gallery-dl.exe'; Url = 'https://github.com/gdl-org/builds/releases/latest/download/gallery-dl_windows.exe' })) {
    try {
        Get-Remote $tool.Url (Join-Path $Cache $tool.Name)
        Copy-Item (Join-Path $Cache $tool.Name) (Join-Path $Dest $tool.Name) -Force
        Write-Host "      $($tool.Name) listo"
    } catch {
        Write-Warning "$($tool.Name): $($_.Exception.Message)"
        $failed += $tool.Name
    }
}

# FFmpeg (une vídeo y audio de yt-dlp y convierte a MP3)
try {
    $ffmpeg = Join-Path $Cache 'ffmpeg.exe'
    if (-not (Test-Path $ffmpeg) -or $Update) {
        $zip = Join-Path $Cache 'ffmpeg.zip'
        $unpacked = Join-Path $Cache 'ffmpeg-unpacked'
        Get-Remote 'https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl.zip' $zip
        if (Test-Path $unpacked) { Remove-Item -Recurse -Force $unpacked }
        Expand-Archive -Path $zip -DestinationPath $unpacked -Force
        foreach ($exe in 'ffmpeg.exe', 'ffprobe.exe') {
            $found = Get-ChildItem -Path $unpacked -Recurse -Filter $exe | Select-Object -First 1
            if ($found) { Copy-Item $found.FullName (Join-Path $Cache $exe) -Force }
        }
        Remove-Item -Recurse -Force $unpacked
        Remove-Item -Force $zip
    }
    foreach ($exe in 'ffmpeg.exe', 'ffprobe.exe') {
        if (Test-Path (Join-Path $Cache $exe)) { Copy-Item (Join-Path $Cache $exe) (Join-Path $Dest $exe) -Force }
    }
    Write-Host '      ffmpeg listo'
} catch {
    Write-Warning "ffmpeg: $($_.Exception.Message)"
    $failed += 'ffmpeg'
}

# 7-Zip: el instalado en el sistema o una copia propia sacada del instalador oficial
$system7z = Join-Path $env:ProgramFiles '7-Zip\7z.exe'
if (Test-Path $system7z) {
    Write-Host "      7-Zip del sistema: $system7z"
} else {
    try {
        $sevenDir = Join-Path $Cache '7z'
        if (-not (Test-Path (Join-Path $sevenDir '7z.exe'))) {
            # Las versiones nuevas se publican en GitHub (ip7z/7zip); 7-zip.org como respaldo
            $7zr = Join-Path $Cache '7zr.exe'
            $base = 'https://github.com/ip7z/7zip/releases/latest/download'
            $name = $null
            try {
                $release = Invoke-RestMethod -UseBasicParsing -Uri 'https://api.github.com/repos/ip7z/7zip/releases/latest'
                $name = $release.assets | ForEach-Object { $_.name } | Where-Object { $_ -match '^7z\d+-x64\.exe$' } | Select-Object -First 1
            } catch { }
            if (-not $name) {
                $base = 'https://www.7-zip.org/a'
                $page = Invoke-WebRequest -UseBasicParsing -Uri 'https://www.7-zip.org/download.html'
                $versions = [regex]::Matches($page.Content, 'a/7z(\d+)-x64\.exe') | ForEach-Object { [int]$_.Groups[1].Value } | Sort-Object -Descending -Unique
                if (-not $versions) { throw 'no se encontró el instalador de 7-Zip' }
                $name = "7z$($versions[0])-x64.exe"
            }
            Get-Remote "$base/7zr.exe" $7zr
            $installer = Join-Path $Cache $name
            Get-Remote "$base/$name" $installer
            & $7zr x $installer "-o$sevenDir" -y | Out-Null
            if (-not (Test-Path (Join-Path $sevenDir '7z.exe'))) { throw 'no se pudo extraer 7z.exe' }
        }
        Copy-Item (Join-Path $sevenDir '7z.exe') (Join-Path $Dest '7z.exe') -Force
        Copy-Item (Join-Path $sevenDir '7z.dll') (Join-Path $Dest '7z.dll') -Force
        Write-Host '      7-Zip listo'
    } catch {
        Write-Warning "7-Zip: $($_.Exception.Message)"
        $failed += '7-Zip'
    }
}

if ($failed.Count -gt 0) {
    Write-Warning ("No se pudieron preparar: " + ($failed -join ', ') + ". BatDownloader funciona igual; puedes elegirlas en Opciones > Herramientas externas.")
}
exit 0
