param(
    [string]$ImagePath = "disk.img",
    [string]$SourceDir = "hdd"
)

$ErrorActionPreference = 'Stop'

$bytesPerSector = 512
$sectorsPerCluster = 8
$reservedSectors = 1
$fatCount = 2
$dirEntries = 512
$totalSectors = 20480
$fatSectors = 10
$rootDirLba = 21
$rootDirSectors = 32
$dataStartLba = 53
$clusterSize = $bytesPerSector * $sectorsPerCluster
$imageSize = $totalSectors * $bytesPerSector

function Convert-ToFatShortName {
    param([string]$Name)

    if ([string]::IsNullOrWhiteSpace($Name)) {
        throw "Bos dosya adi desteklenmiyor."
    }

    $parts = $Name.Split('.')
    if ($parts.Length -gt 2) {
        throw "FAT 8.3 disi dosya adi: $Name"
    }

    $baseName = $parts[0].ToUpperInvariant()
    $extName = if ($parts.Length -eq 2) { $parts[1].ToUpperInvariant() } else { "" }

    if ($baseName.Length -eq 0 -or $baseName.Length -gt 8 -or $extName.Length -gt 3) {
        throw "FAT 8.3 disi dosya adi: $Name"
    }

    if ($baseName.Contains(' ') -or $extName.Contains(' ')) {
        throw "Bosluklu dosya adi desteklenmiyor: $Name"
    }

    $shortName = New-Object byte[] 11
    for ($i = 0; $i -lt 11; $i++) {
        $shortName[$i] = [byte][char]' '
    }

    for ($i = 0; $i -lt $baseName.Length; $i++) {
        $shortName[$i] = [byte][char]$baseName[$i]
    }

    for ($i = 0; $i -lt $extName.Length; $i++) {
        $shortName[8 + $i] = [byte][char]$extName[$i]
    }

    return $shortName
}

function Set-UInt16LE {
    param([byte[]]$Buffer, [int]$Offset, [int]$Value)

    $Buffer[$Offset] = [byte]($Value -band 0xFF)
    $Buffer[$Offset + 1] = [byte](($Value -shr 8) -band 0xFF)
}

function Set-UInt32LE {
    param([byte[]]$Buffer, [int]$Offset, [uint32]$Value)

    $Buffer[$Offset] = [byte]($Value -band 0xFF)
    $Buffer[$Offset + 1] = [byte](($Value -shr 8) -band 0xFF)
    $Buffer[$Offset + 2] = [byte](($Value -shr 16) -band 0xFF)
    $Buffer[$Offset + 3] = [byte](($Value -shr 24) -band 0xFF)
}

[byte[]]$image = New-Object byte[] $imageSize

$boot = New-Object byte[] $bytesPerSector
$boot[0] = 0xEB
$boot[1] = 0x3C
$boot[2] = 0x90
[System.Text.Encoding]::ASCII.GetBytes("GUMMY OS").CopyTo($boot, 3)
Set-UInt16LE $boot 11 $bytesPerSector
$boot[13] = [byte]$sectorsPerCluster
Set-UInt16LE $boot 14 $reservedSectors
$boot[16] = [byte]$fatCount
Set-UInt16LE $boot 17 $dirEntries
Set-UInt16LE $boot 19 $totalSectors
$boot[21] = 0xF8
Set-UInt16LE $boot 22 $fatSectors
$boot[510] = 0x55
$boot[511] = 0xAA
$boot.CopyTo($image, 0)

$fatSector = New-Object byte[] $bytesPerSector
$fatSector[0] = 0xF8
$fatSector[1] = 0xFF
$fatSector[2] = 0xFF
$fatSector[3] = 0xFF
$fatSector.CopyTo($image, $bytesPerSector * 1)
$fatSector.CopyTo($image, $bytesPerSector * 11)

$fat = New-Object 'System.UInt16[]' 256
$fat[0] = 0xFFF8
$fat[1] = 0xFFFF

$files = Get-ChildItem -Path $SourceDir -File | Sort-Object Name
if ($files.Count -gt $dirEntries) {
    throw "Root directory kapasitesi asildi."
}

$nextCluster = 2
$rootEntryIndex = 0

foreach ($file in $files) {
    $shortName = Convert-ToFatShortName $file.Name
    $content = [System.IO.File]::ReadAllBytes($file.FullName)
    $clustersNeeded = [Math]::Ceiling($content.Length / [double]$clusterSize)
    if ($clustersNeeded -lt 1) {
        $clustersNeeded = 1
    }

    $firstCluster = $nextCluster
    for ($clusterOffset = 0; $clusterOffset -lt $clustersNeeded; $clusterOffset++) {
        $clusterNumber = $nextCluster + $clusterOffset
        if ($clusterNumber -ge $fat.Length) {
            throw "Disk FAT tablosu kapasitesi asildi."
        }

        if ($clusterOffset -eq ($clustersNeeded - 1)) {
            $fat[$clusterNumber] = 0xFFFF
        } else {
            $fat[$clusterNumber] = [uint16]($clusterNumber + 1)
        }

        $sourceOffset = $clusterOffset * $clusterSize
        $copyLength = [Math]::Min($clusterSize, $content.Length - $sourceOffset)
        $targetOffset = ($dataStartLba + (($clusterNumber - 2) * $sectorsPerCluster)) * $bytesPerSector
        [Array]::Copy($content, $sourceOffset, $image, $targetOffset, $copyLength)
    }

    $rootOffset = ($rootDirLba * $bytesPerSector) + ($rootEntryIndex * 32)
    [Array]::Copy($shortName, 0, $image, $rootOffset, 11)
    $image[$rootOffset + 11] = 0x20
    Set-UInt16LE $image ($rootOffset + 26) $firstCluster
    Set-UInt32LE $image ($rootOffset + 28) $content.Length

    $nextCluster += [int]$clustersNeeded
    $rootEntryIndex++
}

for ($i = 0; $i -lt $fat.Length; $i++) {
    $offset = $i * 2
    $fatSector[$offset] = [byte]($fat[$i] -band 0xFF)
    $fatSector[$offset + 1] = [byte](($fat[$i] -shr 8) -band 0xFF)
}

$fatSector.CopyTo($image, $bytesPerSector * 1)
$fatSector.CopyTo($image, $bytesPerSector * 11)

[System.IO.File]::WriteAllBytes($ImagePath, $image)