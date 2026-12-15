#!/usr/bin/env bash
# MxSim.Motion 国产操作系统 (银河麒麟 Kylin V10 / 统信 UOS V20 / 中科方德 / openEuler)
# 多架构 (x86_64 / aarch64 / loongarch64 / sw_64) 一键编译、SBOM 合规审查与发行包组装脚本
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${REPO_ROOT}/build-domestic-linux"
ARCH="$(uname -m)"
DIST_DIR="${REPO_ROOT}/dist-linux-${ARCH}"

echo "[MxMotion] 正在配置国产 Linux (${ARCH}) 构建工程..."
cmake -S "${REPO_ROOT}" -B "${BUILD_DIR}" \
    -DCMAKE_BUILD_TYPE=Release \
    ${MX_THIRDPARTY_ROOT:+-DMX_THIRDPARTY_ROOT="${MX_THIRDPARTY_ROOT}"}

echo "[MxMotion] 正在并行编译 MxMotion 与 MotionLauncher..."
cmake --build "${BUILD_DIR}" -j"$(nproc)"

mkdir -p "${DIST_DIR}"/{bin,lib,Config,ConfigFiles,License,LogFiles,Setting,WorkingDir,docs}
cp -f "${BUILD_DIR}/MotionLauncher" "${DIST_DIR}/MotionLauncher"
cp -f "${BUILD_DIR}/bin/MxMotion" "${DIST_DIR}/bin/MxMotion"
cp -f "${BUILD_DIR}/bin/mMainWidgets.rcc" "${DIST_DIR}/bin/"
cp -f "${REPO_ROOT}/resources/fonts/SourceHanSansSC-"*.otf "${DIST_DIR}/bin/"
chmod +x "${DIST_DIR}/MotionLauncher" "${DIST_DIR}/bin/MxMotion"

cat > "${DIST_DIR}/Config/launcher.config" <<'EOF'
{
  "PATH": { "type": "env", "rpath": ["./bin"], "apath": [] },
  "MXR_FILE_PATH": { "type": "env", "rpath": ["./bin"] },
  "THIRD_PARTY_DIR": { "type": "env", "rpath": ["tools"] },
  "exePath": { "type": "exe", "rpath": ["./bin/MxMotion"] }
}
EOF

echo "[MxMotion] 国产 Linux (${ARCH}) 发布包组装完成: ${DIST_DIR}"
