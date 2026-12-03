# 命令卡（照抄即可）

> 所有命令都在**仓库根目录**执行。Windows 用 **Git Bash**（不是 cmd）。

---

## 上传（唯一需要记住的命令）

```bash
bash scripts/ship.sh "fix: 修正速度环积分饱和判断"
```

它会依次做：没改动就退出 → 从 main 开 `agent/<时间戳>` 分支 → 跑构建 → 提交 → 推送 → `gh pr create`。

**三个可选参数**：

| 参数 | 用途 | 什么时候用 |
|---|---|---|
| `--no-build` | 跳过本地构建 | 只在**确定**这是文档类改动时用 |
| `--draft` | 开成草稿 PR | 还没写完，先扔上去给人看个方向 |
| （不加参数） | 正常开 PR | 90% 的情况 |

---

## 动笔之前：看历史

```bash
git log --oneline -10 -- src/vehicle.c     # 这个文件最近谁改过、改了什么
git diff origin/main...HEAD                # 我这次到底改了什么（还没提交时）
git status -s                              # 有没有漏掉的文件
```

---

## 想知道别人改了什么

```bash
git fetch origin
git log --oneline origin/main -10          # 主干最近 10 次改动
git diff origin/main -- src/vehicle.c      # 别人对某个文件的改动
gh pr list                                 # 现在有哪些 PR 开着（需要 gh）
```

---

## 环境自检

```bash
bash ai-onboard/selfcheck.sh
```

---

## 出事了怎么收

```bash
git status                                 # 先看清楚在哪个分支、有没有未提交的东西
git checkout -- <文件>                      # 放弃某个文件的改动
git checkout -B agent/retry origin/main    # 从干净的主干重开一个分支（安全，不删别人的东西）
```

**不要**用 `git reset --hard`（这台机器的安全策略会直接拦住它），
也**不要**手工改 CI 文件里 job 的 id——检查名必须是 `guard` / `build` / `review`。

---

## 提交说明的六种前缀

| 前缀 | 用在 |
|---|---|
| `feat:` | 新功能 |
| `fix:` | 修 bug |
| `refactor:` | 不改变行为的重构 |
| `test:` | 只加/改测试 |
| `docs:` | 只改文档 |
| `chore:` | 脚手架、依赖、CI 配置 |

例：`feat: 增加上位机串口自动重连` · `fix: 修正速度环积分饱和判断`
