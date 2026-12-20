# Makes the build package the player's builder downloads (scripts\build-ssx3.ps1): everything the
# build needs that is not game code and not a general build tool.
#   scripts\build-deps-package.ps1 [-Out <zip>]
#
#   xboxrecomp\  the toolkit at v0.18.0 (git archive of 37b61d5) with
#                patches\xboxrecomp-v0.18.0-ssx3.patch applied -- exactly what is committed
#   SDL3\        SDL3 3.4.20 for Visual C++ (include, lib, cmake)
#   vulkan-sdk\  the Vulkan SDK's headers, vulkan-1.lib and glslang / SPIRV-Tools (Release)
#   licenses\    their licence texts
#
# Run on a developer PC with tools\xboxrecomp (a git clone), tools\deps\SDL3-3.4.20 and the
# Vulkan SDK (VULKAN_SDK or C:\VulkanSDK\1.4.363.0). Upload the zip as the release named in
# build-ssx3.ps1's $DepsPackage.
param([string]$Out)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$toolkit = "$root\tools\xboxrecomp"
$sdl = "$root\tools\deps\SDL3-3.4.20"
$vk = if ($env:VULKAN_SDK) { $env:VULKAN_SDK } else { 'C:\VulkanSDK\1.4.363.0' }
if (-not $Out) { $Out = "$root\installer\ssx3-deps-10.zip" }
$base = '37b61d5'
$stage = Join-Path $env:TEMP 'ssx3-deps-stage'
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory "$stage\licenses" | Out-Null

# The toolkit: its base commit, then this port's patch, so the package is what the repo says.
$tar = Join-Path $env:TEMP 'xboxrecomp-base.zip'
git -C $toolkit archive --format=zip --prefix=xboxrecomp/ -o $tar $base
if ($LASTEXITCODE) { throw "git archive $base failed" }
Expand-Archive $tar $stage
Remove-Item $tar
git -C "$stage\xboxrecomp" init -q
git -C "$stage\xboxrecomp" apply --whitespace=nowarn "$root\patches\xboxrecomp-v0.18.0-ssx3.patch"
if ($LASTEXITCODE) { throw "the patch does not apply to $base" }
Remove-Item "$stage\xboxrecomp\.git" -Recurse -Force
Copy-Item "$stage\xboxrecomp\LICENSE" "$stage\licenses\xboxrecomp-LICENSE.txt"
if (Test-Path "$stage\xboxrecomp\LICENSES") { Copy-Item "$stage\xboxrecomp\LICENSES" "$stage\licenses\xboxrecomp-LICENSES" -Recurse }

# SDL3, as the Visual C++ development package has it.
New-Item -ItemType Directory "$stage\SDL3" | Out-Null
foreach ($d in 'include', 'lib', 'cmake') { Copy-Item "$sdl\$d" "$stage\SDL3\$d" -Recurse }
Copy-Item "$sdl\LICENSE.txt" "$stage\SDL3\LICENSE.txt"
Copy-Item "$sdl\LICENSE.txt" "$stage\licenses\SDL3-LICENSE.txt"

# The Vulkan SDK's parts the renderer builds with (src\nv2a_vk\CMakeLists.txt, FindVulkan).
New-Item -ItemType Directory "$stage\vulkan-sdk\Include", "$stage\vulkan-sdk\Lib" | Out-Null
foreach ($d in 'vulkan', 'vk_video', 'glslang', 'spirv-tools', 'spirv', 'spirv-headers') {
    if (Test-Path "$vk\Include\$d") { Copy-Item "$vk\Include\$d" "$stage\vulkan-sdk\Include\$d" -Recurse }
}
foreach ($l in 'vulkan-1', 'glslang', 'MachineIndependent', 'GenericCodeGen', 'OSDependent',
               'SPIRV-Tools-opt', 'SPIRV-Tools', 'glslang-default-resource-limits') {
    Copy-Item "$vk\Lib\$l.lib" "$stage\vulkan-sdk\Lib\$l.lib"
}
Copy-Item "$vk\Licenses" "$stage\licenses\VulkanSDK-Licenses" -Recurse
Set-Content "$stage\README.txt" -Encoding ascii -Value @"
SSX 3 PC port - build package ($base + patches\xboxrecomp-v0.18.0-ssx3.patch)
Downloaded and unpacked by scripts\build-ssx3.ps1. No game code or game data.
Licences: see licenses\ and the NOTICE file in the port's repository.
"@

if (Test-Path $Out) { Remove-Item $Out }
# .NET's zip writer, not Compress-Archive: that one (Windows PowerShell 5.1) writes paths with \,
# which Linux's builder (scripts/build-ssx3-linux.sh) would otherwise unpack as file names.
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::CreateFromDirectory($stage, $Out, [IO.Compression.CompressionLevel]::Optimal, $false)
Remove-Item $stage -Recurse -Force
Get-Item $Out | Select-Object Name, @{n = 'MB'; e = { [math]::Round($_.Length / 1MB, 1) } }
