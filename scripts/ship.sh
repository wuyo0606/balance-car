#!/usr/bin/env bash
# 一条命令把 AI 写完的代码送上 GitHub：检查 → 编译 → 提交 → 推分支 → 开 PR。
#
#   scripts/ship.sh "fix: 修正积分饱和判断"
#   scripts/ship.sh "feat: 加串口回放" --no-build --draft
#
# 设计前提：**永远不直推 main**。agent 可以随便调这个脚本，它不会破坏主干。
set -euo pipefail

MSG="${1:-}"
shift || true
BUILD=1
DRAFT=""
for arg in "$@"; do
  case "$arg" in
    --no-build) BUILD=0 ;;
    --draft)    DRAFT="--draft" ;;
    *) echo "未知参数：$arg"; exit 2 ;;
  esac
done

die() { echo "✗ $1"; exit 1; }

# ---- 0. 基本检查 ----
git rev-parse --is-inside-work-tree >/dev/null 2>&1 || die "这里不是 git 仓库"

[ -n "$MSG" ] || die "缺少提交说明。用法：scripts/ship.sh \"fix: 一句话\""
# 用 bash 内建正则，别用 printf|grep -q：后者会因 SIGPIPE 在 pipefail 下误判
[[ "$MSG" =~ ^(feat|fix|refactor|test|docs|chore)(\(.+\))?:\ .+ ]] \
  || die "提交说明格式不对，要像：fix: 修正积分饱和判断（类型只能是 feat/fix/refactor/test/docs/chore）"

# ---- 1. 有没有东西要提交（先判断，避免白开一条分支）----
if [ -z "$(git status --porcelain)" ]; then
  echo "→ 工作区没有改动，没有东西可上传。"
  if git rev-parse --abbrev-ref '@{u}' >/dev/null 2>&1; then
    AHEAD=$(git rev-list --count '@{u}..HEAD' 2>/dev/null || echo 0)
    if [ "${AHEAD:-0}" -gt 0 ] 2>/dev/null; then
      git push
      echo "→ 有 $AHEAD 个本地提交没推，已推送。"
    else
      echo "→ 远端已是最新，退出。"
    fi
  fi
  exit 0
fi

# ---- 2. 分支：在 main 上就自动开一条，绝不直推 ----
# 用 symbolic-ref：仓库还没有第一个提交时它也能正确返回分支名
BRANCH=$(git symbolic-ref --short HEAD 2>/dev/null || true)
[ -n "$BRANCH" ] || die "当前是游离 HEAD，先切到一个分支再跑"

INIT=0
if [ "$BRANCH" = "main" ] || [ "$BRANCH" = "master" ]; then
  if git rev-parse --verify --quiet "$BRANCH" >/dev/null 2>&1; then
    BRANCH="agent/$(date +%Y%m%d-%H%M%S)"
    git switch -c "$BRANCH"
    echo "→ 自动开分支：$BRANCH"
  else
    # 仓库还没有第一个提交，开不了 PR，只能先落主干
    INIT=1
    echo "→ 仓库还没有第一个提交，本次直接提交到 $BRANCH（只该发生一次）"
  fi
fi

# ---- 3. 先编译，编不过不许上传 ----
if [ "$BUILD" = "1" ]; then
  if [ -x ".github/scripts/build.sh" ] || [ -f ".github/scripts/build.sh" ]; then
    echo "→ 本地构建检查……"
    bash .github/scripts/build.sh || die "构建失败，先修好再上传（确需跳过：--no-build）"
  else
    echo "→ 没有 .github/scripts/build.sh，跳过本地构建（CI 还会再编一次）"
  fi
fi

# ---- 4. 提交 ----
git add -A
git commit -m "$MSG" || die "提交被拦截（看上面的提示，常见是密钥/大文件）"
echo "→ 已提交：$MSG"

# ---- 5. 推送 ----
git push -u origin "$BRANCH"
echo "→ 已推送分支 $BRANCH"

if [ "$INIT" = "1" ]; then
  echo "→ 首次提交完成。接下来在 GitHub 上把这个仓库的默认分支设好，之后每次都会走 PR。"
  exit 0
fi

# ---- 6. 开 PR ----
if ! command -v gh >/dev/null 2>&1; then
  echo ""
  echo "没装 gh CLI，PR 需要手动开："
  echo "  https://github.com/$(git remote get-url origin | sed -E 's#.*[:/]([^/]+/[^/.]+)(\.git)?$#\1#')/compare/main...$BRANCH?expand=1"
  exit 0
fi

if gh pr view "$BRANCH" >/dev/null 2>&1; then
  echo "→ PR 已存在：$(gh pr view "$BRANCH" --json url -q .url)"
else
  gh pr create --base main --head "$BRANCH" --title "$MSG" --fill $DRAFT
fi
