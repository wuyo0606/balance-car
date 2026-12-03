#!/usr/bin/env bash
# 构建：自动识别常见工程类型。没有配置就明确告诉你，而不是假绿。
set -euo pipefail

echo "== 环境 =="
uname -a

# Python 语法检查：写坏的脚本直接拦在这里，不用等到上车
if git ls-files -z '*.py' | grep -qz .; then
  echo "== Python 语法检查 =="
  git ls-files -z '*.py' | xargs -0 -r python -m py_compile
  echo "OK"
fi

echo "== 主构建 =="
if [ -f platformio.ini ]; then
  echo "检测到 platformio.ini → pio run"
  python -m pip install --quiet --upgrade platformio
  pio run
elif [ -f Makefile ] || [ -f firmware/Makefile ]; then
  echo "检测到 Makefile → make"
  [ -f firmware/Makefile ] && cd firmware
  make -j2
elif [ -f CMakeLists.txt ]; then
  echo "检测到 CMakeLists.txt → cmake"
  cmake -B build -DCMAKE_BUILD_TYPE=Release
  cmake --build build -j2
elif [ -f package.json ]; then
  echo "检测到 package.json → npm ci && npm test --if-present"
  npm ci --no-audit --no-fund
  npm test --if-present
else
  echo "::notice::没有找到 platformio.ini / Makefile / CMakeLists.txt / package.json，跳过编译。"
  echo "把构建命令加进 .github/scripts/build.sh，这个 job 就会真的编译。"
fi
