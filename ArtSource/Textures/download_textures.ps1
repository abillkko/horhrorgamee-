# Скачивает исходные текстуры (CC0, Poly Haven) в ArtSource/Textures/Source
# и пишет CREDITS.md. Упаковка PBR — ArtSource/Blender/process_textures.py
$ErrorActionPreference = 'Stop'
[Net.ServicePointManager]::SecurityProtocol = 'Tls12'

# слот -> ассет Poly Haven
$Map = [ordered]@{
    Snow    = 'snow_02'
    Rock    = 'rock_face'
    Road    = 'asphalt_snow'
    Bark    = 'pine_bark'
    Planks  = 'weathered_plank_siding'
    Roof    = 'roof_slates_02'
    Door    = 'dark_planks'
    Brick   = 'red_brick'
    Metal   = 'rusty_painted_metal'
}

$Src = Join-Path $PSScriptRoot 'Source'
New-Item -ItemType Directory -Force $Src | Out-Null
$credits = @('# Texture credits', '', 'Source textures: Poly Haven (https://polyhaven.com), CC0 license. 1K diffuse, roughness (alpha) and DirectX normal maps.', '')

foreach ($slot in $Map.Keys) {
    $id = $Map[$slot]
    $files = Invoke-RestMethod "https://api.polyhaven.com/files/$id" -UseBasicParsing -UserAgent "HORHORGAME/1.0"
    $info = Invoke-RestMethod "https://api.polyhaven.com/info/$id" -UseBasicParsing -UserAgent "HORHORGAME/1.0"
    foreach ($channel in @('Diffuse','nor_dx','Rough')) {
        $suffix = @{ Diffuse=''; nor_dx='_N'; Rough='_R' }[$channel]
        $entry = $files.$channel.'1k'.jpg
        $out = Join-Path $Src "$slot$suffix.jpg"
    Invoke-WebRequest $entry.url -OutFile $out -UseBasicParsing -UserAgent "HORHORGAME/1.0"
    $md5 = (Get-FileHash $out -Algorithm MD5).Hash.ToLower()
    if ($md5 -ne $entry.md5) { throw "MD5 mismatch for $id" }
    }
    $authors = ($info.authors.PSObject.Properties.Name) -join ', '
    $credits += "- T_$slot - [$($info.name)](https://polyhaven.com/a/$id), by $authors"
    Write-Host "OK $slot <- $id"
}
$credits | Out-File -Encoding utf8 (Join-Path $PSScriptRoot 'CREDITS.md')
