param(
    [string]$SdkDir = "",
    [string]$SdkZip = "",
    [string]$SdkUrl = "",
    [switch]$FetchBgfx,
    [switch]$InitSubmodule
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
if ([string]::IsNullOrWhiteSpace($SdkDir)) {
    $SdkDir = Join-Path $RepoRoot ".local\sdk"
}

function Test-SdkCoreReady([string]$Root) {
    $checks = @(
        (Join-Path $Root "Qt\bin\moc.exe"),
        (Join-Path $Root "Qt\lib\cmake\Qt5\Qt5Config.cmake"),
        (Join-Path $Root "OpenCASCADE_1\include\STEPCAFControl_Reader.hxx"),
        (Join-Path $Root "QtAdvancedDocking\lib\qtadvanceddocking.lib"),
        (Join-Path $Root "FreeType\bin\freetype.dll"),
        (Join-Path $Root "oneTBB\bin\tbb12.dll")
    )
    foreach ($p in $checks) {
        if (-not (Test-Path -LiteralPath $p)) { return $false }
    }
    return $true
}

function Expand-ZipFast([string]$ZipPath, [string]$DestDir) {
    New-Item -ItemType Directory -Force -Path $DestDir | Out-Null
    $tarExe = Join-Path $env:SystemRoot "System32\tar.exe"
    if (Test-Path -LiteralPath $tarExe) {
        & $tarExe -xf $ZipPath -C $DestDir
        if ($LASTEXITCODE -eq 0) { return }
    }
    Expand-Archive -LiteralPath $ZipPath -DestinationPath $DestDir -Force
}

# 1. 若传入显式外部 MX_QT_ROOT 与 MX_OCCT_ROOT（用户已有自定义 SDK），直接跳过自动解包
$HasExternalEnvSdk = (
    (-not [string]::IsNullOrWhiteSpace($env:MX_QT_ROOT)) -and
    (-not [string]::IsNullOrWhiteSpace($env:MX_OCCT_ROOT)) -and
    (Test-Path -LiteralPath (Join-Path $env:MX_QT_ROOT "lib\cmake\Qt5\Qt5Config.cmake")) -and
    (Test-Path -LiteralPath (Join-Path $env:MX_OCCT_ROOT "include\STEPCAFControl_Reader.hxx"))
)

if (-not $HasExternalEnvSdk -and -not (Test-SdkCoreReady $SdkDir)) {
    $zipCandidates = @()
    if (-not [string]::IsNullOrWhiteSpace($SdkZip)) { $zipCandidates += $SdkZip }
    if (-not [string]::IsNullOrWhiteSpace($env:MX_SDK_ZIP)) { $zipCandidates += $env:MX_SDK_ZIP }
    $zipCandidates += @(
        (Join-Path $RepoRoot "mxmotion-next-sdk-win64.zip"),
        (Join-Path $RepoRoot ".local\mxmotion-next-sdk-win64.zip"),
        (Join-Path (Split-Path $RepoRoot -Parent) "mxmotion-next-sdk-win64.zip")
    )
    $resolvedZip = $null
    foreach ($cand in $zipCandidates) {
        if (-not [string]::IsNullOrWhiteSpace($cand) -and (Test-Path -LiteralPath $cand)) {
            $resolvedZip = (Resolve-Path -LiteralPath $cand).Path
            break
        }
    }
    if (-not $resolvedZip) {
        $urlToFetch = if (-not [string]::IsNullOrWhiteSpace($SdkUrl)) { $SdkUrl } else { $env:MX_SDK_URL }
        if (-not [string]::IsNullOrWhiteSpace($urlToFetch)) {
            $dlZip = Join-Path $RepoRoot ".local\mxmotion-next-sdk-win64.zip"
            New-Item -ItemType Directory -Force -Path (Split-Path $dlZip -Parent) | Out-Null
            Write-Host "[SDK] 正在从 $urlToFetch 下载便携依赖包..."
            Invoke-WebRequest -Uri $urlToFetch -OutFile $dlZip -UseBasicParsing
            $resolvedZip = $dlZip
        }
    }
    if (-not $resolvedZip) {
        Write-Error @"
[SDK] 未检测到完整依赖库（无需本机安装 Qt 或 OpenCASCADE）：
  请将 mxmotion-next-sdk-win64.zip 放置在以下任一位置后重新运行 build.cmd：
    1) $RepoRoot\mxmotion-next-sdk-win64.zip
    2) $RepoRoot\.local\mxmotion-next-sdk-win64.zip
  或直接解压至：
    $SdkDir
  也可传入 --sdk-zip <路径> 或 --sdk-url <下载地址> / 设置 MX_QT_ROOT + MX_OCCT_ROOT。
"@
        exit 1
    }
    Write-Host "[SDK] 正在解压 $resolvedZip -> $SdkDir ..."
    Expand-ZipFast -ZipPath $resolvedZip -DestDir $SdkDir
    # 若压缩包内顶层多了一层 sdk/ 目录，自动扁平化上移
    $nestedSdk = Join-Path $SdkDir "sdk\Qt\bin\moc.exe"
    if (-not (Test-SdkCoreReady $SdkDir) -and (Test-Path -LiteralPath $nestedSdk)) {
        Get-ChildItem -LiteralPath (Join-Path $SdkDir "sdk") | ForEach-Object {
            Move-Item -LiteralPath $_.FullName -Destination $SdkDir -Force
        }
        Remove-Item -LiteralPath (Join-Path $SdkDir "sdk") -Force -Recurse -ErrorAction SilentlyContinue
    }
}

# 2. Eigen3 检查（子模块或 .local/sdk/eigen 或 third_party/eigen）
$eigenReady = (
    (Test-Path -LiteralPath (Join-Path $RepoRoot "motionengine\packages\eigen\Eigen\Core")) -or
    (Test-Path -LiteralPath (Join-Path $SdkDir "eigen\Eigen\Core")) -or
    (Test-Path -LiteralPath (Join-Path $RepoRoot "third_party\eigen\Eigen\Core")) -or
    (-not [string]::IsNullOrWhiteSpace($env:MX_EIGEN_DIR) -and (Test-Path -LiteralPath (Join-Path $env:MX_EIGEN_DIR "Eigen\Core")))
)

# 3. MotionEngine 检查（预编译或子模块源码）
$prebuiltEngineReady = (
    (Test-Path -LiteralPath (Join-Path $SdkDir "MotionEngine\lib\motionengine.lib")) -or
    (Test-Path -LiteralPath (Join-Path $RepoRoot "third_party\MotionEngine\lib\motionengine.lib"))
)
$submoduleEngineReady = Test-Path -LiteralPath (Join-Path $RepoRoot "motionengine\src\motion\physics\SystemSMC.h")

if ($InitSubmodule -or ((-not $prebuiltEngineReady) -and (-not $submoduleEngineReady)) -or (-not $eigenReady)) {
    if (Test-Path -LiteralPath (Join-Path $RepoRoot ".git")) {
        $gitCmd = Get-Command git -ErrorAction SilentlyContinue
        if ($gitCmd) {
            Write-Host "[SDK] 正在初始化 motionengine 子模块..."
            & git -C $RepoRoot submodule update --init --recursive
            if ($LASTEXITCODE -ne 0) {
                Write-Warning "git submodule update 失败（可能无源码仓库权限）；将回退使用预编译 MotionEngine。"
            }
        }
    }
}

# 4. bx / bimg / bgfx 源码检查（默认随便携 SDK 解压至 .local/sdk/bgfx_sdk；缺失时可选 git 拉取锁定提交）
$bgfxCandidates = @(
    (Join-Path $SdkDir "bgfx_sdk"),
    (Join-Path $RepoRoot ".local\bgfx_sdk"),
    (Join-Path $RepoRoot "third_party\bgfx_sdk")
)
$bgfxReady = $false
foreach ($bc in $bgfxCandidates) {
    if ((Test-Path -LiteralPath (Join-Path $bc "bx\src\amalgamated.cpp")) -and
        (Test-Path -LiteralPath (Join-Path $bc "bgfx\src\amalgamated.cpp"))) {
        $bgfxReady = $true
        break
    }
}

if ($FetchBgfx -or (-not $bgfxReady)) {
    $gitCmd = Get-Command git -ErrorAction SilentlyContinue
    if (-not $gitCmd) {
        Write-Error "[SDK] 缺少 bgfx_sdk 且未找到 git；请确保使用包含 bgfx_sdk 的完整 mxmotion-next-sdk-win64.zip。"
        exit 1
    }
    $bgfxTarget = Join-Path $RepoRoot ".local\bgfx_sdk"
    New-Item -ItemType Directory -Force -Path $bgfxTarget | Out-Null
    $repos = @(
        @{ Name = "bx";   Url = "https://github.com/bkaradzic/bx.git";   Sha = "9b0c873cd435f85b6708d10dab83adc648b87637" },
        @{ Name = "bimg"; Url = "https://github.com/bkaradzic/bimg.git"; Sha = "8ac8ecf85671fb4923bf8e4ca53c1af38563298a" },
        @{ Name = "bgfx"; Url = "https://github.com/bkaradzic/bgfx.git"; Sha = "7b243e5f8c0e7989a1b4d92394421c9108b12118" }
    )
    foreach ($r in $repos) {
        $rDir = Join-Path $bgfxTarget $r.Name
        if (-not (Test-Path -LiteralPath (Join-Path $rDir ".git"))) {
            Write-Host "[SDK] 拉取 $($r.Name) @ $($r.Sha) ..."
            New-Item -ItemType Directory -Force -Path $rDir | Out-Null
            & git -C $rDir init
            & git -C $rDir remote add origin $r.Url
            & git -C $rDir fetch --depth 1 origin $r.Sha
            if ($LASTEXITCODE -ne 0) { & git -C $rDir fetch origin }
            & git -C $rDir checkout --detach $r.Sha
            if ($LASTEXITCODE -ne 0) {
                Write-Error "[SDK] 检出 $($r.Name) 失败。"
                exit 1
            }
        }
    }
}

if (-not $HasExternalEnvSdk -and -not (Test-SdkCoreReady $SdkDir)) {
    Write-Error "[SDK] 依赖校验未通过，请检查 $SdkDir 内容完整性。"
    exit 1
}

Write-Host "[SDK] 便携编译环境就绪 ($SdkDir)"
exit 0
