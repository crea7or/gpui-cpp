# Check installed artifacts and direct PE imports. Does not change the machine.
[CmdletBinding()]
param(
    [ValidateSet('cl','clang-cl')][string]$Compiler='cl',
    [ValidateSet('Debug','Release')][string]$Configuration='Release',
    [string]$Dumpbin,
    [string]$Stage
)
$ErrorActionPreference='Stop'
$root=(Get-Item -LiteralPath (Join-Path $PSScriptRoot '..')).FullName
$build=Join-Path $root "build\$Compiler-$Configuration"
if ($Stage) { $build=(Resolve-Path -LiteralPath $Stage).Path }
$package=Join-Path $build 'package'
if (!$Dumpbin) {
    $tool=Get-Command dumpbin.exe -ErrorAction SilentlyContinue
    if ($tool) { $Dumpbin=$tool.Source }
    else {
        $vs=Join-Path $env:ProgramFiles 'Microsoft Visual Studio\2022\Professional'
        $Dumpbin=(Get-ChildItem "$vs\VC\Tools\MSVC\*\bin\Hostx64\x64\dumpbin.exe" |
            Sort-Object FullName -Descending | Select-Object -First 1).FullName
    }
}
if (Test-Path -LiteralPath (Join-Path $package 'include/gpui/CMakeLists.txt')) {
    throw 'Build project leaked into the installed headers.'
}
if ((Get-FileHash -LiteralPath (Join-Path $package 'share/doc/gpui/LICENSE')).Hash -ne
    (Get-FileHash -LiteralPath (Join-Path $root 'LICENSE')).Hash) {
    throw 'Installed MIT license differs from the source license.'
}
if (!$Dumpbin) { throw 'Run in a developer shell or specify -Dumpbin.' }
foreach ($path in @('lib/gpui.lib','lib/cmake/gpui/gpuiConfig.cmake',
        'lib/cmake/gpui/gpuiConfigVersion.cmake','share/doc/gpui/gpui-version.txt',
        'include/gpui/version.h',
        "lib/cmake/gpui/gpuiConfig-$Configuration.cmake",
        'share/doc/gpui/LICENSE','share/doc/gpui/windows-package.md','share/doc/gpui/CHANGELOG.md',
        'share/doc/gpui/licenses/GPUI-APACHE-2.0.txt','share/gpui/consumer/main.cpp',
        'share/gpui/consumer/CMakeLists.txt','include/gpui/ui.h','include/gpui/text.h',
        'include/gpui/runtime.h','include/gpui/frame.h','include/gpui/layout.h','include/gpui/interaction.h',
        'include/gpui/desktop.h','include/gpui/graphics.h')) {
    $file=Get-Item -LiteralPath (Join-Path $package $path)
    if ($file.Length -eq 0) {throw "Empty artifact $path"}
}
foreach ($path in 'CHANGELOG.md','docs/windows-package.md','docs/licenses/GPUI-APACHE-2.0.txt',
                    'tests/consumer/CMakeLists.txt','tests/consumer/main.cpp') {
    $target = if ($path.StartsWith('tests/')) { 'share/gpui/' + $path.Substring(6) }
              else { 'share/doc/gpui/' + ($path -replace '^docs/','') }
    if ((Get-FileHash -LiteralPath (Join-Path $root $path)).Hash -ne
        (Get-FileHash -LiteralPath (Join-Path $package $target)).Hash) {
        throw "Stale package file $target"
    }
}
foreach ($header in Get-ChildItem "$root/include/gpui" -Recurse -File -Filter '*.h') {
    $relative=$header.FullName.Substring($root.Length+1)
    if ((Get-FileHash -LiteralPath $header.FullName).Hash -ne
        (Get-FileHash -LiteralPath (Join-Path $package $relative)).Hash) {
        throw "Stale public header $relative"
    }
}
$semver=(Get-Content -LiteralPath "$package/share/doc/gpui/gpui-version.txt" -Raw).Trim()
if (!(Select-String -LiteralPath "$package/include/gpui/version.h" -SimpleMatch -Pattern "version = `"$semver`";" -Quiet)) {
    throw 'Version header and package version disagree.'
}
$files=Get-ChildItem -LiteralPath $package -Recurse -File
foreach ($file in $files) {
    if ($file.Extension -in '.h','.cmake','.txt','.cpp','.md') {
        if (Select-String -LiteralPath $file.FullName -SimpleMatch -Pattern @($root,$root.Replace('\','/'))) {
            throw "Workspace path in $file"
        }
    }
    if ($file.Extension -in '.spv','.rs','.toml','.hlsl') {throw "Unexpected build input $file"}
}
# Preserve byte offsets when searching embedded narrow and UTF-16LE paths,
# including unaligned strings and mixed slash styles from compiler macros.
$binaryEncoding=[Text.Encoding]::GetEncoding(28591)
function Test-EmbeddedBuildPath([string]$Content) {
    $normalized=$Content.Replace('\','/')
    foreach ($path in @($root,$build)) {
        foreach ($encoding in @([Text.Encoding]::UTF8,[Text.Encoding]::Unicode)) {
            $needle=$binaryEncoding.GetString($encoding.GetBytes($path)).Replace('\','/')
            if ($normalized.IndexOf($needle,[StringComparison]::OrdinalIgnoreCase) -ge 0) {
                return $true
            }
        }
    }
    return $false
}
$library=Join-Path $package 'lib\gpui.lib'
$image=[IO.File]::ReadAllBytes($library)
$ascii=$binaryEncoding.GetString($image)
$containsRoot=Test-EmbeddedBuildPath $ascii
if ($Stage -and $containsRoot) {throw 'Workspace path in staged gpui.lib'}
$stages=@{}
foreach ($match in [regex]::Matches($ascii,'DXBC')) {
    $offset=$match.Index
    if ($offset+32 -gt $image.Length) {continue}
    $size=[BitConverter]::ToUInt32($image,$offset+24)
    $count=[BitConverter]::ToUInt32($image,$offset+28)
    if ($count -gt 64 -or $size -lt 32+4*$count -or $offset+$size -gt $image.Length) {continue}
    for ($i=0;$i -lt $count;$i++) {
        $chunk=$offset+[BitConverter]::ToUInt32($image,$offset+32+4*$i)
        if ($chunk+12 -gt $offset+$size -or $ascii.Substring($chunk,4) -notin 'SHEX','SHDR') {continue}
        $version=[BitConverter]::ToUInt32($image,$chunk+8)
        $stages[[int]($version -shr 16)]=$true
    }
}
if (!$stages[0] -or !$stages[1]) {throw 'Missing embedded pixel or vertex shader'}
if ($Stage -and (Test-Path "$build\native\gpui.lib") -and
    (Get-FileHash "$build\native\portable.lib").Hash -ne (Get-FileHash $library).Hash) { throw 'Installed library differs from clean package artifact' }
$consumer=Join-Path $build 'consumer\consumer.exe'
$consumerContainsRoot=Test-EmbeddedBuildPath ($binaryEncoding.GetString([IO.File]::ReadAllBytes($consumer)))
if ($Stage -and $Configuration -eq 'Release' -and $consumerContainsRoot) {
    throw 'Workspace path in staged Release consumer.exe'
}
if ($Stage) {
    $cache=Get-Content (Join-Path $build 'consumer\CMakeCache.txt')
    foreach ($part in 'consumer','native') {
        $compilerInfo = Get-ChildItem "$build/$part/CMakeFiles/*/CMakeCXXCompiler.cmake"
        $id = if ($Compiler -eq 'cl') { 'MSVC' } else { 'Clang' }
        if (!$compilerInfo -or !(Select-String -Path $compilerInfo.FullName -SimpleMatch -Pattern ('set(CMAKE_CXX_COMPILER_ID "'+$id+'")'))) {
            throw "$part compiler mismatch"
        }
    }
    if ($cache -notcontains "CMAKE_BUILD_TYPE:STRING=$Configuration") {throw 'Consumer configuration mismatch'}
    $native=Get-Content (Join-Path $build 'native\CMakeCache.txt')
    if ($native -notcontains "CMAKE_BUILD_TYPE:STRING=$Configuration") {throw 'Library configuration mismatch'}
}
$lines=& $Dumpbin /dependents $consumer
if ($LASTEXITCODE) {throw 'Cannot inspect consumer imports'}
$imports=@($lines | ForEach-Object {$_.Trim()} | Where-Object {$_ -match '^[\w.-]+\.dll$'})
foreach ($name in 'd3d11.dll','dxgi.dll','dwrite.dll','d2d1.dll','uiautomationcore.dll') {
    if ($name -notin $imports) {throw "Missing expected direct import $name"}
}
if ($imports -match '^(vulkan|d3dcompiler|dxcompiler|d3d11.*layers|rustc|cargo)') {throw "Unexpected dependency $imports"}
if ($Configuration -eq 'Release' -and $imports -match '^(ucrtbased|msvcp\d+d|vcruntime\d+(?:_\d+)?d)\.dll$') {throw 'Debug runtime in Release consumer'}
[pscustomobject]@{
    Compiler=$Compiler
    Configuration=$Configuration
    PackageBytes=($files | Measure-Object Length -Sum).Sum
    LibrarySHA256=(Get-FileHash $library).Hash
    EmbeddedStages='vertex, pixel'
    WorkspaceInBinaryMetadata=$containsRoot
    WorkspaceInConsumer=$consumerContainsRoot
    ConsumerSHA256=(Get-FileHash $consumer).Hash
    DirectImports=($imports -join ', ')
}
