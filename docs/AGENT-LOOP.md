# 外部 agent 的执行契约（自动上传）

这份文件是给**写代码的 agent**看的：Claude Code、Codex、Cursor、Aider、Cline、Copilot agent，
或者 DSH 自己。目标只有一个 —— **AI 写完代码，一条命令送上 GitHub，人不用碰 git。**

## 铁律（比什么都重要）

1. **永不直推 `main`。** 一律推分支 + 开 PR。`scripts/ship.sh` 会自动兜住这一点。
2. **编译不过就不许上传。** 上传一个编译不过的分支，等于把问题转嫁给队友。
3. **一个 PR 只做一件事。** 改 A 就只改 A。顺手重构会让审查和回滚都失效。
4. **一次上传一个任务**，不要每改一行就推一次 —— 那不是"自动整理"，那是往仓库里倒垃圾。
5. **不要 `--force`。** 分支冲突了就 rebase 自己的分支，或者重开一条。

## 标准动作（agent 只需要会这一条）

```bash
scripts/ship.sh "fix: 修正速度环积分饱和判断"
```

它依次做六件事，任何一步失败都会停下来并告诉你原因：

| 步骤 | 做什么 | 失败时 |
|---|---|---|
| 0 | 检查提交说明格式 | 改说明重跑 |
| 1 | 在 main 上就自动开 `agent/<时间戳>` 分支 | — |
| 2 | 工作区没改动就直接退出 | — |
| 3 | 跑 `.github/scripts/build.sh` 本地编译 | **停下来修代码**，不要 `--no-build` |
| 4 | `git add -A` + commit | 被 hook 拦（密钥/大文件），删了再来 |
| 5 | `git push -u origin HEAD` | 网络/权限问题，报给人 |
| 6 | `gh pr create` 开 PR | 没装 gh 会打印手动链接 |

PR 开出来之后，CI 和另一个 AI 会自动接手审查，人和你的活就结束了。

## 各工具怎么接

**WorkBuddy（腾讯 CodeBuddy 系列）** — 它自动读仓库里的 `.codebuddy/rules/*.md`。
本套件已放好 `.codebuddy/rules/team.md`，打开仓库即生效，不用额外配置。
在对话里直接说「改完上传」即可。

**Claude Code** — 它会自动读 `CLAUDE.md`。在该文件里加一句：
> 改完代码后，执行 `scripts/ship.sh "<符合规范的提交说明>"` 完成上传，不要手动 git push。

**Codex CLI / DSH / Cursor / 其他读 AGENTS.md 的工具** — 已经由 `AGENTS.md` 覆盖，
在第 3 节"提交与分支"下面补一行 `上传一律用 scripts/ship.sh` 即可。

**Aider** — 它原生每次改动自动 commit（这是它的强项）。会话结束后跑一次
`scripts/ship.sh "..."` 把已有提交推上去并开 PR。注意：Aider 的自动提交很碎，
如果有 5 个碎 commit，先 `git rebase -i main` 合成一个再 ship，别推一堆 "wip"。

**Cline / Roo Code（VS Code）** — 让它执行终端命令即可，同样调 `ship.sh`。

**GitHub Copilot coding agent** — 这条**不用接**。它自己就会在分支上改并开 PR，
但它要付费订阅，而且它的定位就是"开 PR 不合并"。有它就不需要 ship.sh。

## 让它真正"全自动"的三个开关

| 开关 | 做法 | 效果 |
|---|---|---|
| 自动提交 | Claude Code 的 Stop hook / Aider 的 auto-commit | 改完就进 git，不丢 |
| 自动上传 | `AGENTS.md` 里规定必须跑 ship.sh | 改完就上分支 |
| 自动开 PR | ship.sh 第 6 步 | 人只在 GitHub 上点合并 |

**不要**加第四个开关"自动合并"。那是唯一一个不该自动化的环节：
编译过了不代表上车能跑，而回滚一次错误合并的成本，是看一眼 PR 的 100 倍。

## 失败长什么样（照这个表处理，别乱试）

| 现象 | 真实原因 | 正确动作 |
|---|---|---|
| `构建失败` | 代码真的编不过 | 修代码，别加 `--no-build` |
| `提交被拦截` + `疑似密钥` | 把 token 写进代码了 | 删掉，改用 `.env` |
| `提交被拦截` + `文件超过 5MB` | 提交了构建产物 | `git rm --cached <文件>`，加进 `.gitignore` |
| `push rejected` | 远端有你没有的提交 | `git pull --rebase origin <分支>`，别 force |
| PR 一堆冲突 | 分支活太久 | 关掉重开：`git switch main && git pull && git switch -c feat/xxx-v2` |
| CI 红但本地绿 | 环境差异（缺依赖/路径大小写） | 看 CI 日志第一行报错，改 `build.sh` |

## 免费额度现实

agentic 编码是"多轮调用"，比单次审查费得多：

- **GitHub Models 免费档**（150 次/天、8000 token 入）—— 只够小任务，跑不了长会话。别指望它当主力。
- **智谱 GLM / Kimi** 都提供 Anthropic 兼容端点，可以直接把 Claude Code 指过去，
  新用户有免费额度，之后按量计费也便宜；这是国内队伍最省的做法。
- **Aider + 任意 OpenAI 兼容端点** —— 最自由，换模型只改一个环境变量。

一句话：**工具免费，模型不一定。** 但就算按量付，一个队伍一个月通常也就几十块，
比买 Copilot Business（$19/人/月）便宜得多。
