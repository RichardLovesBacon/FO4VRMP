<#
.SYNOPSIS
    Downloads and installs the mods FO4VR Multiplayer needs or recommends, into Fallout 4 VR.

.DESCRIPTION
    Installs, in order:
      F4SEVR (script extender)           required     downloaded from f4se.silverlock.org
      VR Address Library for F4SEVR      required     Nexus Mods 64879
      Mods Config FO4 VR (settings menu) recommended  Nexus Mods 110945
      Buffout 4 NG (crash logs)          recommended  GitHub releases of alandtse/Buffout4
      Heisenberg (hands physics)         optional     Nexus Mods 99105, with -WithHeisenberg
      FRIK (full body), which Heisenberg needs        GitHub releases of rollingrock/Fallout-4-VR-Body, with -WithHeisenberg
      SteamFrameControls' SteamVR binding (Steam Frame controllers)  optional  GitHub releases of Georg-S/Fallout4VRSteamFrameControls, with -WithSteamFrame
      SteamFrameControls' plugin (SteamFrameControls.dll)            optional  the same releases, with -WithSteamFrameDll
      fholger's Index controller fix (openvr_api.dll) optional     GitHub releases of fholger/f4ovr_improvements, with -WithIndexFix

    With -WithSteamFrame it puts SteamFrameControls' SteamVR binding in Documents\steamvr\input\imports, where SteamVR's
    binding screen finds it: you still pick it there once (the script says how). Its plugin, which changes the
    controller input before the game and FRIK read it, is left out: with FRIK the controls were better without it. At the end it says how to set up
    Index controllers, which need only a change in SteamVR.

    With -WithCreationClub it copies Creation Club content (the packs flat Fallout 4 has, the next-gen update's free
    ones among them) from your own flat Fallout 4 into Fallout 4 VR, as Fallout 4 VR can load it: the .esl renamed
    .esm, and the archives' next-gen header version set back to the old one. Your flat game isn't changed. Name the
    packs with -CreationClub; without names it lists the ones your flat game has. Every player needs the same packs.

    F4SEVR and Buffout 4 come straight from their authors' own downloads. The rest are only on Nexus Mods,
    which only lets premium members download through its API. With a premium API key
    (-NexusApiKey or the NEXUS_API_KEY environment variable) the script downloads everything itself.
    Without one it opens each mod's Files page in your browser: click "Manual download" there, and the
    script picks the file up from your Downloads folder when it finishes.

    Every file it replaces is backed up first to "<game folder>\FO4VRMP-backup\<date and time>", and
    every file it copies is listed in "<game folder>\FO4VRMP-mod-install.log".

    Run it from the repo folder:
        powershell -ExecutionPolicy Bypass -File tools\install-mods.ps1
    or double-click tools\install-mods.cmd.

.PARAMETER GamePath
    The Fallout 4 VR folder (the one with Fallout4VR.exe). Found through Steam when left out.

.PARAMETER Mo2ModsPath
    Install the Nexus mods as Mod Organizer 2 mods: each goes to its own folder here (your MO2
    "mods" folder), and you tick them in MO2 afterwards. F4SEVR always goes in the game folder.

.PARAMETER NexusApiKey
    Your Nexus Mods API key (nexusmods.com > your account > API keys). Only premium keys can download.

.PARAMETER WithHeisenberg
    Also install Heisenberg, and FRIK, which it needs.

.PARAMETER WithSteamFrame
    Also install SteamFrameControls' SteamVR binding, for Steam Frame controllers. Harmless with other controllers:
    SteamVR keeps a binding for each kind of controller.

.PARAMETER WithSteamFrameDll
    Also install SteamFrameControls' plugin (SteamFrameControls.dll), with the binding. Not recommended with FRIK:
    the controls were better without it.

.PARAMETER WithIndexFix
    Also install fholger's openvr_api.dll, which makes the game take Index controllers for Oculus Touch ones (their
    sticks as sticks), for bindings such as FRIK's. It replaces the game's openvr_api.dll, backed up first. Its
    sharpening filter is turned off: it would wrap the SteamVR compositor this mod's overlay draws through.

.PARAMETER WithCreationClub
    Also copy Creation Club packs from your flat Fallout 4 (see -CreationClub). Experimental: some next-gen packs may
    not work in VR. Try one at a time, on a spare save.

.PARAMETER CreationClub
    The packs to copy, by plugin name without extension (ccOTMFO4001-Remnants for Enclave Remnants), or 'all'. Left
    out: the packs found are listed, and nothing is copied.

.PARAMETER FlatGamePath
    The flat Fallout 4 folder (the one with Fallout4.exe). Found through Steam when left out.

.PARAMETER Skip
    Names of mods to leave out: F4SEVR, AddressLibrary, ModsConfig, Buffout4, FRIK, Heisenberg, SteamFrame, IndexFix.

.PARAMETER SelfTest
    Runs the script's own checks on temporary folders, without downloading or touching the game. Used by CI.
#>
[CmdletBinding()]
param(
    [string]$GamePath,
    [string]$Mo2ModsPath,
    [string]$NexusApiKey = $env:NEXUS_API_KEY,
    [switch]$WithHeisenberg,
    [switch]$WithSteamFrame,
    [switch]$WithSteamFrameDll,
    [switch]$WithIndexFix,
    [switch]$WithCreationClub,
    [string[]]$CreationClub = @(),
    [string]$FlatGamePath,
    [string[]]$Skip = @(),
    [switch]$SelfTest
)

$ErrorActionPreference = 'Stop'
# Windows PowerShell 5.1 downloads many times slower while it draws a progress bar
$ProgressPreference = 'SilentlyContinue'
Set-StrictMode -Version 2.0
[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

# Names given as "a,b": through `powershell -File` (and install-mods.cmd) a list arrives as one string
function Split-List([string[]]$values) {
    return @($values | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
}
$Skip = Split-List $Skip
$CreationClub = Split-List $CreationClub

$UserAgent = 'FO4VRMP-mod-installer/1.0'
$SteamAppId = '611660'
$FlatSteamAppId = '377160'
# packs reported to crash Fallout 4 VR: copied only when named, with a warning
$CreationClubKnownBad = @{ 'ccBGSFO4046-TesCan' = 'the Tesla Cannon is reported to crash Fallout 4 VR when it spawns' }
$GameVersion = '1.2.72'

# Folders that only appear inside a game's Data folder: an archive holding one of these at its top is a Data folder
$DataFolderNames = @('f4se', 'meshes', 'textures', 'scripts', 'materials', 'sound', 'music', 'interface', 'strings',
    'mcm', 'vis', 'lodsettings', 'shadersfx', 'programs', 'video', 'tools', 'config')
$PluginExtensions = @('.esp', '.esm', '.esl')
# the game loads its own masters itself: listed in plugins.txt as well, one loads twice and saves crash on load
$GameMasters = @('Fallout4.esm', 'Fallout4_VR.esm')
$ArchiveExtensions = @('.zip', '.7z', '.rar')
# files at an archive's top that are about the mod, not part of it
$SkipAtTop = @('fomod', 'docs', 'documentation', 'readme', 'images', 'screenshots', 'source', 'src')
$SkipFilePattern = '^(readme|changelog|license|credits).*|.*\.(txt|md|pdf|url|html?)$'

function Get-Mods {
    $mods = @(
        [pscustomobject]@{ Key = 'F4SEVR'; Name = 'F4SEVR (script extender)'; Kind = 'Direct'
            Url = 'https://f4se.silverlock.org/beta/f4sevr_0_6_21.7z'; NexusId = 0; FileHint = '' }
        [pscustomobject]@{ Key = 'Buffout4'; Name = 'Buffout 4 NG (crash logs)'; Kind = 'GitHub'
            Url = 'alandtse/Buffout4'; NexusId = 0; FileHint = '^Buffout4_NG-.*\.(7z|zip)$' }
        [pscustomobject]@{ Key = 'AddressLibrary'; Name = 'VR Address Library for F4SEVR'; Kind = 'Nexus'
            Url = ''; NexusId = 64879; FileHint = 'VR' }
        [pscustomobject]@{ Key = 'ModsConfig'; Name = 'Mods Config FO4 VR'; Kind = 'Nexus'
            Url = ''; NexusId = 110945; FileHint = 'VR' }
    )
    if ($WithHeisenberg) {
        # Heisenberg needs FRIK 0.77 or newer: without it, ROCK, its physics, turns itself off
        $mods += [pscustomobject]@{ Key = 'FRIK'; Name = 'FRIK (full body, for Heisenberg)'; Kind = 'GitHub'
            Url = 'rollingrock/Fallout-4-VR-Body'; NexusId = 0; FileHint = '^FRIK.*\.(7z|zip)$' }
        $mods += [pscustomobject]@{ Key = 'Heisenberg'; Name = 'Heisenberg (hands physics)'; Kind = 'Nexus'
            Url = ''; NexusId = 99105; FileHint = '' }
    }
    if ($WithSteamFrameDll) {
        # the F4SEVR plugin; the binding comes with -WithSteamFrame or -WithSteamFrameDll, after the mods
        $mods += [pscustomobject]@{ Key = 'SteamFrame'; Name = "SteamFrameControls' plugin (SteamFrameControls.dll)"; Kind = 'GitHub'
            Url = 'Georg-S/Fallout4VRSteamFrameControls'; NexusId = 0; FileHint = '^SteamFrameControls.*\.zip$' }
    }
    if ($WithIndexFix) {
        # its newest release: the controller fix and a sharpening filter, set by fo4_openvr.cfg beside the dll
        $mods += [pscustomobject]@{ Key = 'IndexFix'; Name = "fholger's Index controller fix"; Kind = 'GitHub'
            Url = 'fholger/f4ovr_improvements'; NexusId = 0; FileHint = '^fo4vr_contrast_adaptive_sharpening.*\.7z$' }
    }
    return $mods | Where-Object { $Skip -notcontains $_.Key }
}

# SteamFrameControls' SteamVR binding, from the same releases as its plugin
$SteamFrameRepo = 'Georg-S/Fallout4VRSteamFrameControls'
$SteamFrameBindingHint = '^steam\.app\.611660_frame_controller\.json$'

function Write-Step([string]$text) { Write-Host ''; Write-Host "== $text" -ForegroundColor Cyan }
function Write-Note([string]$text) { Write-Host "   $text" }
function Write-Warn([string]$text) { Write-Host "   $text" -ForegroundColor Yellow }

# ---------------------------------------------------------------------------------------------------------------
# Finding things

function Find-GamePath([string]$appId = $SteamAppId, [string]$folder = 'Fallout 4 VR', [string]$exe = 'Fallout4VR.exe') {
    $steam = $null
    foreach ($key in @('HKCU:\Software\Valve\Steam', 'HKLM:\SOFTWARE\WOW6432Node\Valve\Steam', 'HKLM:\SOFTWARE\Valve\Steam')) {
        $item = Get-ItemProperty -Path $key -ErrorAction SilentlyContinue
        if ($item) {
            foreach ($name in @('SteamPath', 'InstallPath')) {
                if ($item.PSObject.Properties[$name] -and $item.$name) { $steam = $item.$name; break }
            }
        }
        if ($steam) { break }
    }
    if (-not $steam) { return $null }
    $libraries = @($steam)
    $vdf = Join-Path $steam 'steamapps\libraryfolders.vdf'
    if (Test-Path $vdf) {
        foreach ($m in [regex]::Matches((Get-Content $vdf -Raw), '"path"\s+"([^"]+)"')) {
            $libraries += $m.Groups[1].Value -replace '\\\\', '\'
        }
    }
    foreach ($library in $libraries) {
        if (Test-Path (Join-Path $library "steamapps\appmanifest_$appId.acf")) {
            $path = Join-Path $library "steamapps\common\$folder"
            if (Test-Path (Join-Path $path $exe)) { return $path }
        }
    }
    return $null
}

function Find-SevenZip {
    $command = Get-Command 7z.exe -ErrorAction SilentlyContinue
    if ($command) { return $command.Source }
    foreach ($dir in @($env:ProgramFiles, ${env:ProgramFiles(x86)})) {
        if ($dir -and (Test-Path (Join-Path $dir '7-Zip\7z.exe'))) { return (Join-Path $dir '7-Zip\7z.exe') }
    }
    return $null
}

function Get-SevenZip {
    $sevenZip = Find-SevenZip
    if ($sevenZip) { return $sevenZip }
    Write-Warn 'F4SEVR comes as a .7z archive, which needs 7-Zip to unpack.'
    if (Get-Command winget.exe -ErrorAction SilentlyContinue) {
        $answer = Read-Host '   Install 7-Zip now with winget? (y/n)'
        if ($answer -match '^y') {
            # shown, not returned: the function's output is the path to 7z.exe
            & winget.exe install --id 7zip.7zip -e --accept-source-agreements --accept-package-agreements | Out-Host
            $sevenZip = Find-SevenZip
            if ($sevenZip) { return $sevenZip }
        }
    }
    throw 'Install 7-Zip from https://www.7-zip.org/ and run this script again.'
}

# ---------------------------------------------------------------------------------------------------------------
# Archives

function Expand-ModArchive([string]$archive, [string]$destination) {
    if (Test-Path $destination) { Remove-Item $destination -Recurse -Force }
    New-Item -ItemType Directory -Path $destination | Out-Null
    $extension = [IO.Path]::GetExtension($archive).ToLowerInvariant()
    $sevenZip = Find-SevenZip
    if ($extension -eq '.zip' -and -not $sevenZip) {
        Expand-Archive -Path $archive -DestinationPath $destination -Force
        return
    }
    if (-not $sevenZip) { $sevenZip = Get-SevenZip }
    & $sevenZip x $archive "-o$destination" -y | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "7-Zip couldn't unpack $archive (exit code $LASTEXITCODE)" }
}

# Where in an unpacked archive the mod's files start, and what they are:
#   Kind 'GameRoot': F4SEVR's layout, the game folder's files (with a Data folder beside them)
#   Kind 'Fomod':    an installer with choices this script doesn't make
#   Kind 'Data':     the contents of a Data folder
function Get-ArchiveLayout([string]$root) {
    $dir = $root
    for ($i = 0; $i -lt 5; $i++) {
        $entries = @(Get-ChildItem -LiteralPath $dir -Force)
        $dirs = @($entries | Where-Object { $_.PSIsContainer })
        $files = @($entries | Where-Object { -not $_.PSIsContainer })
        if (@($entries | Where-Object { $_.Name -ieq 'fomod' -and $_.PSIsContainer }).Count -gt 0) {
            return [pscustomobject]@{ Kind = 'Fomod'; Path = $dir }
        }
        if (@($files | Where-Object { $_.Name -imatch '^f4sevr_loader\.exe$' }).Count -gt 0) {
            return [pscustomobject]@{ Kind = 'GameRoot'; Path = $dir }
        }
        $data = @($dirs | Where-Object { $_.Name -ieq 'Data' })
        if ($data.Count -eq 1) { return [pscustomobject]@{ Kind = 'Data'; Path = $data[0].FullName } }
        $looksLikeData = @($dirs | Where-Object { $DataFolderNames -contains $_.Name.ToLowerInvariant() }).Count -gt 0 -or
            @($files | Where-Object { $PluginExtensions -contains $_.Extension.ToLowerInvariant() -or $_.Extension -ieq '.ba2' }).Count -gt 0
        if ($looksLikeData) { return [pscustomobject]@{ Kind = 'Data'; Path = $dir } }
        # a wrapper folder around the mod: look inside it
        $inner = @($dirs | Where-Object { $SkipAtTop -notcontains $_.Name.ToLowerInvariant() })
        if ($inner.Count -eq 1 -and @($files | Where-Object { $_.Name -notmatch $SkipFilePattern }).Count -eq 0) {
            $dir = $inner[0].FullName
            continue
        }
        break
    }
    return [pscustomobject]@{ Kind = 'Unknown'; Path = $dir }
}

# ---------------------------------------------------------------------------------------------------------------
# Copying, with backups and a log

$script:BackupDir = $null
$script:InstallLog = $null

function Copy-Tree([string]$from, [string]$to, [bool]$skipDocsAtTop) {
    $copied = 0
    $fromFull = (Resolve-Path -LiteralPath $from).Path.TrimEnd('\', '/')
    foreach ($file in Get-ChildItem -LiteralPath $fromFull -Recurse -File -Force) {
        $relative = $file.FullName.Substring($fromFull.Length).TrimStart('\', '/')
        $top = ($relative -split '[\\/]')[0]
        $atTop = $relative -eq $file.Name
        if ($skipDocsAtTop -and (($atTop -and $file.Name -imatch $SkipFilePattern) -or (-not $atTop -and $SkipAtTop -contains $top.ToLowerInvariant()))) {
            continue
        }
        $target = Join-Path $to $relative
        $targetDir = Split-Path $target -Parent
        if (-not (Test-Path -LiteralPath $targetDir)) { New-Item -ItemType Directory -Path $targetDir -Force | Out-Null }
        if ((Test-Path -LiteralPath $target) -and $script:BackupDir) {
            $backup = Join-Path $script:BackupDir $relative
            $backupParent = Split-Path $backup -Parent
            if (-not (Test-Path -LiteralPath $backupParent)) { New-Item -ItemType Directory -Path $backupParent -Force | Out-Null }
            if (-not (Test-Path -LiteralPath $backup)) { Copy-Item -LiteralPath $target -Destination $backup -Force }
        }
        Copy-Item -LiteralPath $file.FullName -Destination $target -Force
        if ($script:InstallLog) { Add-Content -LiteralPath $script:InstallLog -Value $target }
        $copied++
    }
    return $copied
}

# Adds `names` to the game's plugins.txt (each as "*Name.esp", the enabled form), keeping what's there
function Enable-Plugins([string]$pluginsTxt, [string[]]$names) {
    $lines = @()
    if (Test-Path -LiteralPath $pluginsTxt) {
        $lines = @(Get-Content -LiteralPath $pluginsTxt)
        if ($script:BackupDir) {
            if (-not (Test-Path $script:BackupDir)) { New-Item -ItemType Directory -Path $script:BackupDir -Force | Out-Null }
            $backup = Join-Path $script:BackupDir 'plugins.txt'
            if (-not (Test-Path -LiteralPath $backup)) { Copy-Item -LiteralPath $pluginsTxt -Destination $backup }
        }
    } else {
        New-Item -ItemType Directory -Path (Split-Path $pluginsTxt -Parent) -Force | Out-Null
    }
    $added = @()
    # take out the game's own masters (an earlier version of this script added Fallout4_VR.esm)
    $kept = @($lines | Where-Object { $GameMasters -notcontains $_.TrimStart('*').Trim() })
    $changed = $kept.Count -ne $lines.Count
    $lines = $kept
    foreach ($name in $names) {
        $present = $false
        for ($i = 0; $i -lt $lines.Count; $i++) {
            if ($lines[$i].TrimStart('*').Trim() -ieq $name) {
                $present = $true
                if (-not $lines[$i].StartsWith('*')) { $lines[$i] = "*$name"; $added += $name }
            }
        }
        if (-not $present) { $lines += "*$name"; $added += $name }
    }
    if ($changed -or $added.Count -gt 0) { Set-Content -LiteralPath $pluginsTxt -Value $lines -Encoding ASCII }
    return $added
}

# FRIK replaces files the game has in its archives (the player's skeleton): without archive invalidation, the game
# keeps its own and crashes on a new game or a save load. Sets [Archive] bInvalidateOlderFiles=1 and
# sResourceDataDirsFinal= in Fallout4Custom.ini, keeping the rest; returns whether it changed the file.
function Set-ArchiveInvalidation([string]$ini) {
    $wanted = @('bInvalidateOlderFiles=1', 'sResourceDataDirsFinal=')
    $lines = @()
    if (Test-Path -LiteralPath $ini) {
        $lines = @(Get-Content -LiteralPath $ini)
    } else {
        New-Item -ItemType Directory -Path (Split-Path $ini -Parent) -Force | Out-Null
    }
    $out = New-Object System.Collections.Generic.List[string]
    $inArchive = $false
    $seen = $false
    foreach ($line in $lines) {
        if ($line -match '^\s*\[(.+)\]\s*$') {
            if ($inArchive) { $wanted | ForEach-Object { $out.Add($_) } }
            $inArchive = $Matches[1].Trim() -ieq 'Archive'
            if ($inArchive) { $seen = $true }
            $out.Add($line)
            continue
        }
        if ($inArchive -and $line -match '^\s*(bInvalidateOlderFiles|sResourceDataDirsFinal)\s*=') { continue }
        $out.Add($line)
    }
    if ($inArchive) { $wanted | ForEach-Object { $out.Add($_) } }
    if (-not $seen) { $out.Add('[Archive]'); $wanted | ForEach-Object { $out.Add($_) } }
    if (($out -join "`n") -ceq ($lines -join "`n")) { return $false }
    if ((Test-Path -LiteralPath $ini) -and $script:BackupDir) {
        if (-not (Test-Path $script:BackupDir)) { New-Item -ItemType Directory -Path $script:BackupDir -Force | Out-Null }
        $backup = Join-Path $script:BackupDir 'Fallout4Custom.ini'
        if (-not (Test-Path -LiteralPath $backup)) { Copy-Item -LiteralPath $ini -Destination $backup }
    }
    Set-Content -LiteralPath $ini -Value $out -Encoding ASCII
    return $true
}

# ---------------------------------------------------------------------------------------------------------------
# Downloading

function Save-Url([string]$url, [string]$file) {
    Invoke-WebRequest -Uri $url -OutFile $file -UseBasicParsing -UserAgent $UserAgent
}

function Invoke-Nexus([string]$path) {
    $headers = @{ apikey = $NexusApiKey; 'Application-Name' = 'FO4VRMP-mod-installer'; 'Application-Version' = '1.0' }
    return Invoke-RestMethod -Uri "https://api.nexusmods.com/v1/$path" -Headers $headers -UserAgent $UserAgent
}

function Test-NexusPremium {
    if (-not $NexusApiKey) { return $false }
    try {
        $user = Invoke-Nexus 'users/validate.json'
        if ($user.is_premium) { Write-Note "Nexus Mods: signed in as $($user.name), premium: downloads are automatic."; return $true }
        Write-Note "Nexus Mods: signed in as $($user.name), not premium: Nexus only lets premium members download through its API."
    } catch {
        Write-Warn "Nexus Mods didn't accept the API key ($($_.Exception.Message))."
    }
    return $false
}

function Select-NexusFile($mod) {
    $files = @((Invoke-Nexus "games/fallout4/mods/$($mod.NexusId)/files.json").files | Where-Object { $_.category_name -eq 'MAIN' })
    if ($files.Count -eq 0) { throw "Nexus Mods lists no main file for $($mod.Name)" }
    if ($files.Count -gt 1 -and $mod.FileHint) {
        $hinted = @($files | Where-Object { $_.name -match "\b$($mod.FileHint)\b" -or $_.file_name -match $mod.FileHint })
        if ($hinted.Count -ge 1) { $files = $hinted }
    }
    if ($files.Count -eq 1) { return $files[0] }
    Write-Note "$($mod.Name) has more than one main file:"
    for ($i = 0; $i -lt $files.Count; $i++) { Write-Note "  [$($i + 1)] $($files[$i].name) $($files[$i].version) ($($files[$i].file_name))" }
    while ($true) {
        $pick = Read-Host '   Which one is for Fallout 4 VR? Number'
        $n = 0
        if ([int]::TryParse($pick, [ref]$n) -and $n -ge 1 -and $n -le $files.Count) { return $files[$n - 1] }
    }
}

function Get-DownloadsFolder {
    try {
        $path = (New-Object -ComObject Shell.Application).NameSpace('shell:Downloads').Self.Path
        if ($path -and (Test-Path $path)) { return $path }
    } catch { }
    return (Join-Path $env:USERPROFILE 'Downloads')
}

# Opens the mod's Files page and waits for an archive to finish downloading into the Downloads folder
function Wait-ManualDownload($mod) {
    $downloads = Get-DownloadsFolder
    $since = Get-Date
    $page = "https://www.nexusmods.com/fallout4/mods/$($mod.NexusId)?tab=files"
    Write-Note "Opening $page"
    if ($mod.FileHint) { Write-Note "Click 'Manual download' on the main file for Fallout 4 $($mod.FileHint)." }
    else { Write-Note "Click 'Manual download' on the main file." }
    Write-Note "Waiting for it in $downloads ... (or type the archive's full path and press Enter)"
    Start-Process $page
    while ($true) {
        if ([Console]::KeyAvailable) {
            $typed = (Read-Host '   Archive path').Trim('"', ' ')
            if ($typed -and (Test-Path -LiteralPath $typed)) { return $typed }
            Write-Warn "Not found: $typed"
        }
        $new = @(Get-ChildItem -LiteralPath $downloads -File -ErrorAction SilentlyContinue |
            Where-Object { $ArchiveExtensions -contains $_.Extension.ToLowerInvariant() -and $_.LastWriteTime -gt $since } |
            Sort-Object LastWriteTime -Descending)
        if ($new.Count -gt 0) {
            $file = $new[0]
            # finished when its size stops changing (browsers write .crdownload/.part files until then)
            $size = $file.Length
            Start-Sleep -Seconds 2
            $file.Refresh()
            if ($file.Length -eq $size -and $size -gt 0) {
                Write-Note "Got $($file.Name)"
                return $file.FullName
            }
        }
        Start-Sleep -Seconds 1
    }
}

function Get-ModArchive($mod, [string]$workDir, [bool]$premium) {
    if ($mod.Kind -eq 'Direct') {
        $file = Join-Path $workDir ([IO.Path]::GetFileName($mod.Url))
        Write-Note "Downloading $($mod.Url)"
        Save-Url $mod.Url $file
        return $file
    }
    if ($mod.Kind -eq 'GitHub') {
        # the latest release the author published, and its asset with the mod
        $release = Invoke-RestMethod -Uri "https://api.github.com/repos/$($mod.Url)/releases/latest" -UserAgent $UserAgent
        $asset = @($release.assets | Where-Object { $_.name -match $mod.FileHint }) | Select-Object -First 1
        if (-not $asset) { throw "the latest release of $($mod.Url) ($($release.tag_name)) has no file matching $($mod.FileHint)" }
        $file = Join-Path $workDir $asset.name
        Write-Note "Downloading $($asset.name) ($($release.tag_name)) from github.com/$($mod.Url)"
        Save-Url $asset.browser_download_url $file
        return $file
    }
    if ($premium) {
        $chosen = Select-NexusFile $mod
        $links = @(Invoke-Nexus "games/fallout4/mods/$($mod.NexusId)/files/$($chosen.file_id)/download_link.json")
        $file = Join-Path $workDir $chosen.file_name
        Write-Note "Downloading $($chosen.name) $($chosen.version)"
        Save-Url $links[0].URI $file
        return $file
    }
    return Wait-ManualDownload $mod
}

# ---------------------------------------------------------------------------------------------------------------
# Installing one mod

function Install-Mod($mod, [string]$archive, [string]$workDir, [string]$game) {
    $unpacked = Join-Path $workDir ($mod.Key + '-unpacked')
    Expand-ModArchive $archive $unpacked
    if ($mod.Key -eq 'IndexFix') {
        # game folder files, which a mod manager doesn't place
        Install-IndexFix $unpacked $game
        return @()
    }
    $layout = Get-ArchiveLayout $unpacked
    $data = Join-Path $game 'Data'
    switch ($layout.Kind) {
        'GameRoot' {
            $count = Copy-Tree $layout.Path $game $true
            Write-Note "Copied $count files into the game folder."
            return @()
        }
        'Fomod' {
            Write-Warn "$($mod.Name) has an installer with choices, which this script doesn't make."
            Write-Warn "Install it with Mod Organizer 2 or Vortex from: $archive"
            return @()
        }
        'Unknown' {
            Write-Warn "Couldn't tell how $($mod.Name)'s archive is laid out. Install it with your mod manager from: $archive"
            return @()
        }
    }
    if ($Mo2ModsPath -and $mod.Kind -ne 'Direct') {
        $target = Join-Path $Mo2ModsPath $mod.Name.Split('(')[0].Trim()
        $count = Copy-Tree $layout.Path $target $true
        Write-Note "Copied $count files to the MO2 mod folder $target. Tick it in MO2's left pane."
        return @()
    }
    $count = Copy-Tree $layout.Path $data $true
    Write-Note "Copied $count files into Data."
    $plugins = @(Get-ChildItem -LiteralPath $layout.Path -File | Where-Object { $PluginExtensions -contains $_.Extension.ToLowerInvariant() } | ForEach-Object { $_.Name })
    return $plugins
}

# ---------------------------------------------------------------------------------------------------------------
# SteamVR bindings

# Where SteamVR's binding screen looks for bindings to import: Documents\steamvr\input\imports
function Get-SteamVRImportsFolder {
    return (Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'steamvr\input\imports')
}

# Puts a downloaded binding file in the imports folder, backing up one of the same name it replaces
function Install-SteamVRBinding([string]$file, [string]$imports) {
    if (-not (Test-Path -LiteralPath $imports)) { New-Item -ItemType Directory -Path $imports -Force | Out-Null }
    $target = Join-Path $imports ([IO.Path]::GetFileName($file))
    if ((Test-Path -LiteralPath $target) -and $script:BackupDir) {
        $backup = Join-Path $script:BackupDir ('steamvr-imports\' + [IO.Path]::GetFileName($file))
        $backupParent = Split-Path $backup -Parent
        if (-not (Test-Path -LiteralPath $backupParent)) { New-Item -ItemType Directory -Path $backupParent -Force | Out-Null }
        if (-not (Test-Path -LiteralPath $backup)) { Copy-Item -LiteralPath $target -Destination $backup -Force }
    }
    Copy-Item -LiteralPath $file -Destination $target -Force
    if ($script:InstallLog) { Add-Content -LiteralPath $script:InstallLog -Value $target }
    return $target
}

function Get-SteamFrameBinding([string]$workDir) {
    $release = Invoke-RestMethod -Uri "https://api.github.com/repos/$SteamFrameRepo/releases/latest" -UserAgent $UserAgent
    $asset = @($release.assets | Where-Object { $_.name -match $SteamFrameBindingHint }) | Select-Object -First 1
    if (-not $asset) { throw "the latest release of $SteamFrameRepo ($($release.tag_name)) has no SteamVR binding file" }
    $file = Join-Path $workDir $asset.name
    Write-Note "Downloading $($asset.name) ($($release.tag_name))"
    Save-Url $asset.browser_download_url $file
    return $file
}

function Write-ControllerHelp([bool]$frameBinding, [bool]$indexFix) {
    Write-Step "Controllers (each PC sets its own; they don't have to match)"
    Write-Note "Turn the controllers on before starting the game, and don't swap them while it runs: the game can crash."
    if ($indexFix) {
        Write-Note "Valve Index: with fholger's fix the game takes the Index for Oculus Touch controllers. In the game, open"
        Write-Note '  the SteamVR dashboard, Settings, Controllers, Manage Controller Bindings, Fallout 4 VR, and keep or pick'
        Write-Note "  your binding (FRIK's, say). Save. To turn the fix off: enable_oculus_emulation_fix false in fo4_openvr.cfg."
    } else {
        Write-Note 'Valve Index: in the game, open the SteamVR dashboard, Settings, Controllers, Manage Controller Bindings,'
        Write-Note '  Fallout 4 VR, and choose a binding that makes the Index act as Oculus Touch controllers. Save.'
    }
    if ($frameBinding) {
        Write-Note 'Steam Frame: in the same place, with the Frame controllers on, choose Custom, then'
        Write-Note "  'Fallout 4 VR - Steam Frame Controls' (it's in the list now), and Save."
    }
}

# ---------------------------------------------------------------------------------------------------------------
# fholger's Index controller fix

# fo4_openvr.cfg (JSON with comments): the controller fix on, the sharpening off. Returns the text.
function Set-IndexFixConfig([string]$text) {
    $text = [regex]::Replace($text, '("enable_oculus_emulation_fix"\s*:\s*)(true|false)', '${1}true')
    $text = [regex]::Replace($text, '("sharpen"\s*:\s*\{[^}]*?"enabled"\s*:\s*)(true|false)', '${1}false')
    return $text
}

# Its archive holds openvr_api.dll and fo4_openvr.cfg, for the game folder (beside Fallout4VR.exe)
function Install-IndexFix([string]$unpacked, [string]$game) {
    $dll = @(Get-ChildItem -LiteralPath $unpacked -Recurse -File -Filter 'openvr_api.dll') | Select-Object -First 1
    $cfg = @(Get-ChildItem -LiteralPath $unpacked -Recurse -File -Filter 'fo4_openvr.cfg') | Select-Object -First 1
    if (-not $dll -or -not $cfg) { throw "the archive has no openvr_api.dll and fo4_openvr.cfg" }
    $text = Set-IndexFixConfig (Get-Content -LiteralPath $cfg.FullName -Raw)
    if ($text -notmatch '"enable_oculus_emulation_fix"\s*:\s*true') { throw "couldn't turn the controller fix on in fo4_openvr.cfg" }
    Set-Content -LiteralPath $cfg.FullName -Value $text -NoNewline -Encoding ASCII
    $count = Copy-Tree $dll.Directory.FullName $game $true
    Write-Note "Copied $count files into the game folder (the game's own openvr_api.dll is in the backup folder)."
    Write-Note 'The fix is on and the sharpening off, in fo4_openvr.cfg in the game folder.'
}

# ---------------------------------------------------------------------------------------------------------------
# Creation Club content from flat Fallout 4

# The Creation Club packs in a flat Data folder: each pack's plugin and its archives ("<name> - Main.ba2" and so on)
function Get-CreationClubPacks([string]$flatData) {
    $packs = @()
    foreach ($plugin in @(Get-ChildItem -LiteralPath $flatData -File | Where-Object { $_.Name -imatch '^cc.+\.(esl|esm|esp)$' } | Sort-Object Name)) {
        $name = [IO.Path]::GetFileNameWithoutExtension($plugin.Name)
        $archives = @(Get-ChildItem -LiteralPath $flatData -File | Where-Object { $_.Name -like "$name - *.ba2" })
        # added up by hand: Measure-Object on no archives has no Sum, which strict mode refuses
        [int64]$bytes = 0
        foreach ($archive in $archives) { $bytes += $archive.Length }
        $packs += [pscustomobject]@{ Name = $name; Plugin = $plugin.FullName; Archives = @($archives | ForEach-Object { $_.FullName }); Bytes = [int64]$bytes }
    }
    return $packs
}

# Fallout 4 VR loads no .esl: the plugin becomes a master (.esm), its header flagged master (0x1) and not light (0x200)
function Convert-PluginToMaster([string]$file) {
    $bytes = [IO.File]::ReadAllBytes($file)
    if ($bytes.Length -lt 12 -or [Text.Encoding]::ASCII.GetString($bytes, 0, 4) -ne 'TES4') { throw "$file isn't a Fallout 4 plugin" }
    $flags = [BitConverter]::ToUInt32($bytes, 8)
    $flags = ($flags -bor 0x1) -band (-bnot [uint32]0x200)
    [BitConverter]::GetBytes([uint32]$flags).CopyTo($bytes, 8)
    [IO.File]::WriteAllBytes($file, $bytes)
}

# The next-gen update wrote archives as version 7 or 8, the same layout as version 1, which Fallout 4 VR reads.
# Returns the version it had.
function Set-ArchiveVersion1([string]$file) {
    $stream = [IO.File]::Open($file, 'Open', 'ReadWrite')
    try {
        $header = New-Object byte[] 8
        if ($stream.Read($header, 0, 8) -ne 8 -or [Text.Encoding]::ASCII.GetString($header, 0, 4) -ne 'BTDX') { throw "$file isn't a BA2 archive" }
        $version = [BitConverter]::ToUInt32($header, 4)
        if ($version -eq 7 -or $version -eq 8) {
            $stream.Position = 4
            $stream.Write([BitConverter]::GetBytes([uint32]1), 0, 4)
        } elseif ($version -ne 1) {
            throw "$file is a version $version archive, which Fallout 4 VR can't read"
        }
        return $version
    } finally {
        $stream.Dispose()
    }
}

# Copies `packs` into a folder as Fallout 4 VR loads them; returns the plugin names (.esm)
function Copy-CreationClubPacks($packs, [string]$stage) {
    if (-not (Test-Path -LiteralPath $stage)) { New-Item -ItemType Directory -Path $stage -Force | Out-Null }
    $plugins = @()
    foreach ($pack in $packs) {
        $esm = "$($pack.Name).esm"
        Copy-Item -LiteralPath $pack.Plugin -Destination (Join-Path $stage $esm) -Force
        Convert-PluginToMaster (Join-Path $stage $esm)
        foreach ($archive in $pack.Archives) {
            $copy = Join-Path $stage ([IO.Path]::GetFileName($archive))
            Copy-Item -LiteralPath $archive -Destination $copy -Force
            $null = Set-ArchiveVersion1 $copy
        }
        $plugins += $esm
    }
    return $plugins
}

function Select-CreationClubPacks($packs, [string[]]$names) {
    if ($names -contains 'all') {
        return @($packs | Where-Object { -not $CreationClubKnownBad.ContainsKey($_.Name) })
    }
    $chosen = @()
    foreach ($name in $names) {
        $pack = @($packs | Where-Object { $_.Name -ieq ([IO.Path]::GetFileNameWithoutExtension($name)) }) | Select-Object -First 1
        if (-not $pack) { Write-Warn "Your flat Fallout 4 has no Creation Club pack $name"; continue }
        $chosen += $pack
    }
    return $chosen
}

function Install-CreationClub([string]$game, [string]$workDir) {
    $flat = $FlatGamePath
    if (-not $flat) { $flat = Find-GamePath $FlatSteamAppId 'Fallout 4' 'Fallout4.exe' }
    if (-not $flat -or -not (Test-Path (Join-Path $flat 'Data'))) {
        throw "Couldn't find flat Fallout 4. Run again with -FlatGamePath 'C:\path\to\Fallout 4' (the folder with Fallout4.exe)."
    }
    $packs = @(Get-CreationClubPacks (Join-Path $flat 'Data'))
    Write-Note "Flat Fallout 4: $flat, with $($packs.Count) Creation Club packs"
    if ($CreationClub.Count -eq 0) {
        foreach ($pack in $packs) {
            $bad = if ($CreationClubKnownBad.ContainsKey($pack.Name)) { "  (not for VR: $($CreationClubKnownBad[$pack.Name]))" } else { '' }
            Write-Note ("  {0}  {1:N0} MB{2}" -f $pack.Name, ($pack.Bytes / 1MB), $bad)
        }
        Write-Note "Nothing copied: run again with -CreationClub <name>,<name> (or all). All players need the same packs."
        return @()
    }
    $chosen = @(Select-CreationClubPacks $packs $CreationClub)
    foreach ($pack in $chosen) {
        if ($CreationClubKnownBad.ContainsKey($pack.Name)) { Write-Warn "$($pack.Name): $($CreationClubKnownBad[$pack.Name])" }
    }
    if ($chosen.Count -eq 0) { return @() }
    $stage = Join-Path $workDir 'creation-club'
    $plugins = @(Copy-CreationClubPacks $chosen $stage)
    if ($Mo2ModsPath) {
        $target = Join-Path $Mo2ModsPath 'Creation Club from flat Fallout 4'
        $count = Copy-Tree $stage $target $false
        Write-Note "Copied $count files to the MO2 mod folder $target. Tick it in MO2, and the plugins in its right pane."
        return @()
    }
    $count = Copy-Tree $stage (Join-Path $game 'Data') $false
    Write-Note "Copied $count files into Data: $($plugins -join ', ')"
    return $plugins
}

# ---------------------------------------------------------------------------------------------------------------
# Self test: the layout, copying and plugins.txt rules, on temporary folders

function Invoke-SelfTest {
    $failures = 0
    function Check([bool]$ok, [string]$what) {
        if ($ok) { Write-Host "ok   $what" } else { Write-Host "FAIL $what" -ForegroundColor Red; $script:SelfTestFailures++ }
    }
    $script:SelfTestFailures = 0
    $base = Join-Path ([IO.Path]::GetTempPath()) ('fo4vrmp-selftest-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $base | Out-Null
    try {
        function MakeFile([string]$path) { New-Item -ItemType File -Path $path -Force | Out-Null; Set-Content -LiteralPath $path -Value 'x' }

        $a = Join-Path $base 'f4sevr'
        MakeFile "$a\f4sevr_0_6_21\f4sevr_loader.exe"; MakeFile "$a\f4sevr_0_6_21\f4sevr_1_2_72.dll"
        MakeFile "$a\f4sevr_0_6_21\Data\Scripts\F4SE.pex"; MakeFile "$a\f4sevr_0_6_21\readme.txt"
        $l = Get-ArchiveLayout $a
        Check ($l.Kind -eq 'GameRoot' -and $l.Path -like '*f4sevr_0_6_21') 'F4SEVR archive is the game folder'

        $b = Join-Path $base 'addrlib'
        MakeFile "$b\F4SE\Plugins\version-1-2-72-0.csv"
        $l = Get-ArchiveLayout $b
        Check ($l.Kind -eq 'Data' -and $l.Path -eq $b) 'an archive with F4SE at its top is a Data folder'

        $c = Join-Path $base 'wrapped'
        MakeFile "$c\Some Mod v1\Data\F4SE\Plugins\Some.dll"; MakeFile "$c\Some Mod v1\readme.md"
        $l = Get-ArchiveLayout $c
        Check ($l.Kind -eq 'Data' -and $l.Path -like '*Some Mod v1\Data') 'a wrapper folder with Data inside'

        $d = Join-Path $base 'esp'
        MakeFile "$d\Mod\Mod.esp"; MakeFile "$d\Mod\Mod - Main.ba2"
        $l = Get-ArchiveLayout $d
        Check ($l.Kind -eq 'Data' -and $l.Path -like '*esp\Mod') 'a wrapper folder around a plugin'

        $e = Join-Path $base 'fomod'
        MakeFile "$e\fomod\ModuleConfig.xml"; MakeFile "$e\Option A\F4SE\Plugins\A.dll"
        Check ((Get-ArchiveLayout $e).Kind -eq 'Fomod') 'an installer with choices is left to the mod manager'

        $game = Join-Path $base 'game'
        MakeFile "$game\Data\Scripts\F4SE.pex"
        $script:BackupDir = Join-Path $game 'FO4VRMP-backup\test'
        $script:InstallLog = Join-Path $game 'FO4VRMP-mod-install.log'
        $count = Copy-Tree (Get-ArchiveLayout $a).Path $game $true
        Check ($count -eq 3) "F4SEVR copies its 3 files, not its readme (copied $count)"
        Check (Test-Path "$game\f4sevr_loader.exe") 'the loader lands in the game folder'
        Check (Test-Path "$game\FO4VRMP-backup\test\Data\Scripts\F4SE.pex") 'a replaced file is backed up first'
        Check (-not (Test-Path "$game\readme.txt")) 'readmes stay out of the game folder'
        Check (@(Get-Content $script:InstallLog).Count -eq 3) 'each copied file is logged'

        $list = @(Split-List @('F4SEVR,AddressLibrary', ' ModsConfig '))
        Check ($list.Count -eq 3 -and $list[1] -eq 'AddressLibrary' -and $list[2] -eq 'ModsConfig') '-Skip a,b names each mod'

        $txt = Join-Path $base 'Fallout4VR\plugins.txt'
        New-Item -ItemType Directory -Path (Split-Path $txt) -Force | Out-Null
        Set-Content -LiteralPath $txt -Value @('# comment', '*Fallout4_VR.esm', '*Other.esp', 'Mod.esp') -Encoding ASCII
        $added = @(Enable-Plugins $txt @('Mod.esp', 'New.esp', 'Other.esp'))
        $lines = @(Get-Content $txt)
        Check ($lines -contains '*Mod.esp' -and $lines -notcontains 'Mod.esp') 'a disabled plugin is enabled'
        Check ($lines -contains '*New.esp' -and $lines -contains '*Other.esp' -and $lines -contains '# comment') 'others are kept, a new one is added'
        Check (@($lines | Where-Object { $_ -like '*Fallout4_VR.esm' }).Count -eq 0) "the game's VR master is taken out of plugins.txt"
        Check ($added.Count -eq 2) "only changed plugins are reported (got $($added.Count))"
        Check (Test-Path (Join-Path $script:BackupDir 'plugins.txt')) 'plugins.txt is backed up first'

        $ini = Join-Path $base 'My Games\Fallout4VR\Fallout4Custom.ini'
        New-Item -ItemType Directory -Path (Split-Path $ini) -Force | Out-Null
        Set-Content -LiteralPath $ini -Value @('[Display]', 'iLocation X=1180', '[Archive]', 'bInvalidateOlderFiles=0', 'sStartingConsoleCommand=x', '[General]', 'a=1') -Encoding ASCII
        Check (Set-ArchiveInvalidation $ini) 'archive invalidation is set in an ini that has it off'
        $lines = @(Get-Content $ini)
        Check ($lines -contains 'bInvalidateOlderFiles=1' -and $lines -notcontains 'bInvalidateOlderFiles=0' -and $lines -contains 'sResourceDataDirsFinal=') 'the two [Archive] lines are set'
        $archiveAt = [array]::IndexOf($lines, '[Archive]')
        Check ($archiveAt -ge 0 -and [array]::IndexOf($lines, 'bInvalidateOlderFiles=1') -gt $archiveAt -and [array]::IndexOf($lines, 'bInvalidateOlderFiles=1') -lt [array]::IndexOf($lines, '[General]')) 'they go in the [Archive] section'
        Check ($lines -contains 'iLocation X=1180' -and $lines -contains 'sStartingConsoleCommand=x' -and $lines -contains 'a=1') 'the ini keeps its other lines'
        Check (Test-Path (Join-Path $script:BackupDir 'Fallout4Custom.ini')) 'the ini is backed up first'
        Check (-not (Set-ArchiveInvalidation $ini)) 'an ini already set is left alone'
        $fresh = Join-Path $base 'My Games\Other\Fallout4Custom.ini'
        Check (Set-ArchiveInvalidation $fresh) 'a missing ini is made'
        $lines = @(Get-Content $fresh)
        Check ($lines.Count -eq 3 -and $lines[0] -eq '[Archive]') 'with just the [Archive] section'

        $f = Join-Path $base 'frame'
        MakeFile "$f\F4SE\Plugins\SteamFrameControls.dll"; MakeFile "$f\F4SE\Plugins\SteamFrameControls.ini"
        $l = Get-ArchiveLayout $f
        Check ($l.Kind -eq 'Data' -and $l.Path -eq $f) 'the Steam Frame archive is a Data folder'
        Check ('steam.app.611660_frame_controller.json' -match $SteamFrameBindingHint) 'the Steam Frame binding file is recognised'
        $imports = Join-Path $base 'Documents\steamvr\input\imports'
        $binding = Join-Path $base 'steam.app.611660_frame_controller.json'
        Set-Content -LiteralPath $binding -Value 'new'
        $placed = Install-SteamVRBinding $binding $imports
        Check ((Test-Path -LiteralPath $placed) -and (Get-Content $placed) -eq 'new') 'the binding goes in the imports folder, made if missing'
        Set-Content -LiteralPath $placed -Value 'old'
        $placed = Install-SteamVRBinding $binding $imports
        Check ((Get-Content $placed) -eq 'new' -and (Get-Content (Join-Path $script:BackupDir 'steamvr-imports\steam.app.611660_frame_controller.json')) -eq 'old') 'a binding it replaces is backed up first'

        $cfgText = @'
{
  // enable Oculus controller emulation fix
  "enable_oculus_emulation_fix": false,

  "sharpen": {
    // enable AMD's contrast adaptive sharpening
    "enabled": true,
    "sharpness": 0.7,
    "alternate": false
  }
}
'@
        $set = Set-IndexFixConfig $cfgText
        Check ($set -match '"enable_oculus_emulation_fix": true' -and $set -match '"enabled": false' -and $set -match '"alternate": false' -and $set -match '// enable AMD') 'the Index fix is turned on and the sharpening off, the rest kept'
        Check ((Set-IndexFixConfig $set) -ceq $set) 'a config already set stays the same'
        $fix = Join-Path $base 'indexfix'
        MakeFile "$fix\openvr_api.dll"; Set-Content -LiteralPath "$fix\fo4_openvr.cfg" -Value $cfgText
        MakeFile "$game\openvr_api.dll"; Set-Content -LiteralPath "$game\openvr_api.dll" -Value 'original'
        Install-IndexFix $fix $game
        Check ((Get-Content "$game\openvr_api.dll") -eq 'x' -and (Get-Content "$game\FO4VRMP-backup\test\openvr_api.dll") -eq 'original') "the fix's openvr_api.dll replaces the game's, which is backed up first"
        Check ((Get-Content "$game\fo4_openvr.cfg" -Raw) -match '"enable_oculus_emulation_fix": true') 'its config lands in the game folder with the fix on'

        $flatData = Join-Path $base 'flat\Data'
        New-Item -ItemType Directory -Path $flatData -Force | Out-Null
        $tes4 = [byte[]](0x54, 0x45, 0x53, 0x34, 0, 0, 0, 0, 0x01, 0x02, 0, 0, 9, 9)
        [IO.File]::WriteAllBytes((Join-Path $flatData 'ccOTMFO4001-Remnants.esl'), $tes4)
        $ba2 = [byte[]](0x42, 0x54, 0x44, 0x58, 8, 0, 0, 0, 0x47, 0x4E, 0x52, 0x4C)
        [IO.File]::WriteAllBytes((Join-Path $flatData 'ccOTMFO4001-Remnants - Main.ba2'), $ba2)
        $ba2[4] = 7
        [IO.File]::WriteAllBytes((Join-Path $flatData 'ccOTMFO4001-Remnants - Textures.ba2'), $ba2)
        [IO.File]::WriteAllBytes((Join-Path $flatData 'ccBGSFO4046-TesCan.esl'), $tes4)
        MakeFile "$flatData\Fallout4.esm"; MakeFile "$flatData\DLCCoast - Main.ba2"
        $packs = @(Get-CreationClubPacks $flatData)
        Check ($packs.Count -eq 2 -and $packs[1].Name -eq 'ccOTMFO4001-Remnants' -and $packs[1].Archives.Count -eq 2) 'Creation Club packs are found with their archives, not the game''s own files'
        Check (@(Select-CreationClubPacks $packs @('all')).Count -eq 1) "'all' leaves out a pack known to crash VR"
        Check (@(Select-CreationClubPacks $packs @('ccotmfo4001-remnants.esl')).Count -eq 1) 'a pack is named in any case, with or without extension'
        $stage = Join-Path $base 'cc-stage'
        $ccPlugins = @(Copy-CreationClubPacks @($packs[1]) $stage)
        Check ($ccPlugins.Count -eq 1 -and $ccPlugins[0] -eq 'ccOTMFO4001-Remnants.esm' -and (Test-Path (Join-Path $stage 'ccOTMFO4001-Remnants.esm'))) 'the .esl is copied as an .esm'
        $copied = [IO.File]::ReadAllBytes((Join-Path $stage 'ccOTMFO4001-Remnants.esm'))
        Check ([BitConverter]::ToUInt32($copied, 8) -eq 1 -and $copied[12] -eq 9) 'its header is a master, not light, the rest unchanged'
        Check ([BitConverter]::ToUInt32([IO.File]::ReadAllBytes((Join-Path $stage 'ccOTMFO4001-Remnants - Main.ba2')), 4) -eq 1) 'a version 8 archive becomes version 1'
        Check ([BitConverter]::ToUInt32([IO.File]::ReadAllBytes((Join-Path $stage 'ccOTMFO4001-Remnants - Textures.ba2')), 4) -eq 1) 'a version 7 archive becomes version 1'
        Check ([BitConverter]::ToUInt32([IO.File]::ReadAllBytes((Join-Path $flatData 'ccOTMFO4001-Remnants - Main.ba2')), 4) -eq 8 -and (Test-Path (Join-Path $flatData 'ccOTMFO4001-Remnants.esl'))) 'the flat game''s files are left as they were'
    } finally {
        Remove-Item $base -Recurse -Force -ErrorAction SilentlyContinue
        $script:BackupDir = $null
        $script:InstallLog = $null
    }
    if ($script:SelfTestFailures -gt 0) { Write-Host "$($script:SelfTestFailures) self-test checks failed"; exit 1 }
    Write-Host 'All self-test checks passed'
    exit 0
}

# ---------------------------------------------------------------------------------------------------------------

if ($SelfTest) { Invoke-SelfTest }

Write-Host 'FO4VR Multiplayer: mod installer' -ForegroundColor Green

if (-not $GamePath) { $GamePath = Find-GamePath }
if (-not $GamePath -or -not (Test-Path (Join-Path $GamePath 'Fallout4VR.exe'))) {
    throw "Couldn't find Fallout 4 VR. Run again with -GamePath 'C:\path\to\Fallout 4 VR' (the folder with Fallout4VR.exe)."
}
Write-Note "Game folder: $GamePath"
$exeVersion = (Get-Item (Join-Path $GamePath 'Fallout4VR.exe')).VersionInfo.FileVersion
if ($exeVersion -and -not $exeVersion.StartsWith($GameVersion)) {
    Write-Warn "Fallout4VR.exe is version $exeVersion; these mods are for $GameVersion."
}
if (Get-Process -Name Fallout4VR -ErrorAction SilentlyContinue) { throw 'Close Fallout 4 VR first.' }
if ($Mo2ModsPath -and -not (Test-Path $Mo2ModsPath)) { throw "MO2 mods folder not found: $Mo2ModsPath" }

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$script:BackupDir = Join-Path $GamePath "FO4VRMP-backup\$stamp"
$script:InstallLog = Join-Path $GamePath 'FO4VRMP-mod-install.log'
Add-Content -LiteralPath $script:InstallLog -Value "# $stamp"
$workDir = Join-Path ([IO.Path]::GetTempPath()) "fo4vrmp-mods-$stamp"
New-Item -ItemType Directory -Path $workDir | Out-Null

$mods = @(Get-Mods)
$premium = $false
if (@($mods | Where-Object { $_.Kind -eq 'Nexus' }).Count -gt 0) { $premium = Test-NexusPremium }

$plugins = @()
$done = @()
$doneKeys = @()
$left = @()
$frameBinding = $false
try {
    foreach ($mod in $mods) {
        Write-Step $mod.Name
        try {
            $archive = Get-ModArchive $mod $workDir $premium
            $plugins += @(Install-Mod $mod $archive $workDir $GamePath)
            $done += $mod.Name
            $doneKeys += $mod.Key
        } catch {
            Write-Warn "Not installed: $($_.Exception.Message)"
            $left += $mod.Name
        }
    }
    if (($WithSteamFrame -or $WithSteamFrameDll) -and $Skip -notcontains 'SteamFrame') {
        Write-Step "SteamFrameControls' SteamVR binding (Steam Frame controllers)"
        try {
            $placed = Install-SteamVRBinding (Get-SteamFrameBinding $workDir) (Get-SteamVRImportsFolder)
            Write-Note "Put it in $placed"
            $frameBinding = $true
            $done += 'the Steam Frame SteamVR binding'
        } catch {
            Write-Warn "Not installed: $($_.Exception.Message)"
            Write-Warn "Get steam.app.611660_frame_controller.json from github.com/$SteamFrameRepo/releases and import it in SteamVR."
            $left += 'the Steam Frame SteamVR binding'
        }
        $frameDll = Join-Path $GamePath 'Data\F4SE\Plugins\SteamFrameControls.dll'
        if (-not $WithSteamFrameDll -and (Test-Path -LiteralPath $frameDll)) {
            Write-Warn "SteamFrameControls.dll from an earlier install is still in Data\F4SE\Plugins. With FRIK the controls"
            Write-Warn '  were better without it: move it and SteamFrameControls.ini out of that folder.'
        }
    }
    if ($WithCreationClub) {
        Write-Step 'Creation Club content from flat Fallout 4 (experimental)'
        try {
            $ccPlugins = @(Install-CreationClub $GamePath $workDir)
            $plugins += $ccPlugins
            if ($ccPlugins.Count -gt 0) { $done += "Creation Club ($($ccPlugins.Count) packs)" }
        } catch {
            Write-Warn "Not copied: $($_.Exception.Message)"
            $left += 'Creation Club content'
        }
    }
    if ($plugins.Count -gt 0) {
        $txt = Join-Path $env:LOCALAPPDATA 'Fallout4VR\plugins.txt'
        $added = @(Enable-Plugins $txt $plugins)
        if ($added.Count -gt 0) { Write-Note "Turned on in plugins.txt: $($added -join ', ')" }
    }
    if ($doneKeys -contains 'FRIK') {
        $ini = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games\Fallout4VR\Fallout4Custom.ini'
        if (Set-ArchiveInvalidation $ini) { Write-Note "Turned on archive invalidation, which FRIK needs, in $ini" }
    }
} finally {
    Remove-Item $workDir -Recurse -Force -ErrorAction SilentlyContinue
}

Write-Step 'Done'
if ($done.Count -gt 0) { Write-Note "Installed: $($done -join ', ')" }
if ($left.Count -gt 0) { Write-Warn "Still to install by hand: $($left -join ', ')" }
if (Test-Path $script:BackupDir) { Write-Note "Files it replaced are in $($script:BackupDir)" }
Write-Note 'Start the game with f4sevr_loader.exe in the game folder (or through your mod manager).'
Write-ControllerHelp $frameBinding ($doneKeys -contains 'IndexFix')
