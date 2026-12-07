param(
    [Parameter(Mandatory)][string]$MochiSource,
    [Parameter(Mandatory)][string]$OptiSource,
    [Parameter(Mandatory)][string]$Compiler,
    [Parameter(Mandatory)][string]$Glslang,
    [Parameter(Mandatory)][string]$OutDir
)
$ErrorActionPreference = 'Stop'
$repository = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$mochi = (Resolve-Path $MochiSource).Path
$opti = (Resolve-Path $OptiSource).Path
$revision = & git -C $mochi rev-parse --short=7 HEAD
if ($LASTEXITCODE -ne 0 -or $revision -ne 'c538883') { throw 'MochiNR c538883 is required' }
$revision = & git -C $opti rev-parse --short=8 HEAD
if ($LASTEXITCODE -ne 0 -or $revision -ne 'f20aa6b9') { throw 'OptiScaler f20aa6b9 is required' }
$out = (New-Item -ItemType Directory -Force -Path $OutDir).FullName
$sources = (New-Item -ItemType Directory -Force -Path (Join-Path $out 'mochinr-source')).FullName
$archive = Join-Path $sources 'source.tar'
& git -C $mochi archive --format=tar -o $archive c538883 windows/src/core windows/build/arch/rdna4.sh LICENSE
if ($LASTEXITCODE -ne 0) { throw 'Could not export pinned MochiNR source' }
& tar.exe -xf $archive -C $sources
if ($LASTEXITCODE -ne 0) { throw 'Could not extract pinned MochiNR source' }
$core = Join-Path $sources 'windows/src/core'
$amd = Join-Path $repository 'src/unified-20261011/bridge/amd'
$vk = Join-Path $opti 'external/vulkan/include'
$lib = Join-Path $opti 'OptiScaler/library/vulkan/vulkan-1.lib'
$rdna = Get-Content -Raw (Join-Path $sources 'windows/build/arch/rdna4.sh')
$block = [regex]::Match($rdna,'(?s)NR_PRODUCT_DEFINES=\((.*?)\)').Groups[1].Value
$defs = @([regex]::Matches($block,'-D[A-Za-z0-9_]+=\d+') | ForEach-Object Value)
if ($defs.Count -eq 0) { throw 'Missing upstream RDNA4 compiler settings' }
$common = @('-std=c++20','-O2','-DNDEBUG','-DNOMINMAX','-I',$vk,'-I',$core)
function Invoke-BuildTool([string]$program,[string[]]$arguments) {
    & $program @arguments
    if ($LASTEXITCODE -ne 0) { throw "$program exited with code $LASTEXITCODE" }
}
Invoke-BuildTool $Glslang @('-V','--target-env','vulkan1.2',"$amd/composite.comp",'-o',"$out/endfield-amd-composite.spv")
Invoke-BuildTool $Compiler ($common + $defs + @('-c',"$core/nr_runtime.cpp",'-o',"$out/nr_runtime.o"))
Invoke-BuildTool $Compiler ($common + @('-shared','-static',"$amd/bridge.cpp","$out/nr_runtime.o",
    "$core/nr_native_plan.cpp","$core/nr_renodx.cpp",$lib,'-lpsapi','-lole32','-luuid','-lwindowscodecs','-o',"$out/endfield-amd-bridge.asi"))
Invoke-BuildTool $Compiler ($common + @('-static',"$amd/smoke.cpp",$lib,'-lpsapi','-o',"$out/endfield-amd-smoke.exe"))
$unified = Join-Path $repository 'src/unified-20261011'
$reshade = Join-Path $unified 'mfg/deps/reshade'
Invoke-BuildTool $Compiler ($common + @('-shared','-static','-I',"$reshade/include",
    '-I',"$reshade/deps/imgui","$unified/generic/amd-panel.cpp",'-lpsapi','-o',"$out/endfield-amd-panel.addon64"))
