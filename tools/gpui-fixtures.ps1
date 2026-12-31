[CmdletBinding()]
param([switch]$SkipFont)
$ErrorActionPreference = 'Stop'
$build = Join-Path (Split-Path $PSScriptRoot -Parent) 'build'
[void][IO.Directory]::CreateDirectory($build)
$pin = 'b3503fcd910f715554969a4750b737d0d81e1654'
$tree = "$build/gpui-$pin"
if (!(Test-Path -LiteralPath $tree)) {
    $tmp = "$build/fixture-$([guid]::NewGuid())"
    git init -q $tmp
    if ($LASTEXITCODE) { throw 'Could not initialize fixture directory' }
    git -C $tmp fetch --depth 1 https://github.com/zed-industries/gpui.git $pin
    if ($LASTEXITCODE) { throw 'GPUI fetch failed' }
    git -C $tmp -c core.autocrlf=false checkout --detach FETCH_HEAD
    if ($LASTEXITCODE -or (git -C $tmp rev-parse HEAD) -ne $pin) { throw 'Incorrect revision' }
    [IO.Directory]::Move($tmp,$tree)
}
if (Test-Path -LiteralPath "$tree/.git") {
    if ((git -C $tree rev-parse HEAD) -ne $pin) { throw 'Unexpected GPUI revision' }
}
foreach ($line in Get-Content "$PSScriptRoot/fixture-sha256.txt") {
    $hash,$relative = $line -split '  ',2
    if ((Get-FileHash -LiteralPath "$tree/$relative" -Algorithm SHA256).Hash -ne $hash) {
        throw "Fixture mismatch $relative"
    }
}
if (!$SkipFont) {
    $name = 'NotoSansCJKsc-Regular.otf'
    $hash = '2c76254f6fc379fddfce0a7e84fb5385bb135d3e399294f6eeb6680d0365b74b'
    $file = "$build/$name"
    if (!(Test-Path -LiteralPath $file)) {
        $tmp = "$file.$([guid]::NewGuid()).tmp"
        Invoke-WebRequest -UseBasicParsing -Uri "https://raw.githubusercontent.com/notofonts/noto-cjk/165c01b46ea533872e002e0785ff17e44f6d97d8/Sans/OTF/SimplifiedChinese/$name" -OutFile $tmp
        if ((Get-FileHash -LiteralPath $tmp).Hash -ne $hash) { throw 'Noto font checksum mismatch' }
        [IO.File]::Move($tmp,$file)
    }
    if ((Get-FileHash -LiteralPath $file).Hash -ne $hash) { throw 'Existing Noto font checksum mismatch' }
}
Write-Output $tree
