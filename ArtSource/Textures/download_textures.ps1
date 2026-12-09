# Скачивает исходные текстуры (CC0, Poly Haven) в ArtSource/Textures/Source
# и пишет CREDITS.md. Обработка в PS1-вид — ArtSource/Blender/process_textures.py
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
$credits = @('# Texture credits', '', 'Source textures: Poly Haven (https://polyhaven.com), CC0 license. Downscaled and colour-quantized for the PS1 look.', '')

foreach ($slot in $Map.Keys) {
    $id = $Map[$slot]
    $files = Invoke-RestMethod "https://api.polyhaven.com/files/$id" -UseBasicParsing
    $info = Invoke-RestMethod "https://api.polyhaven.com/info/$id" -UseBasicParsing
    $entry = $files.Diffuse.'1k'.jpg
    $out = Join-Path $Src "$slot.jpg"
    Invoke-WebRequest $entry.url -OutFile $out -UseBasicParsing
    $md5 = (Get-FileHash $out -Algorithm MD5).Hash.ToLower()
    if ($md5 -ne $entry.md5) { throw "MD5 mismatch for $id" }
    $authors = ($info.authors.PSObject.Properties.Name) -join ', '
    $credits += "- T_$slot - [$($info.name)](https://polyhaven.com/a/$id), by $authors"
    Write-Host "OK $slot <- $id"
}
$credits | Out-File -Encoding utf8 (Join-Path $PSScriptRoot 'CREDITS.md')
