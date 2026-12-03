# \awa/ · gh-team-kit —— 一个 0 元的「AI 仓库守门员」

> **第一次来？先读 [`START-HERE.md`](START-HERE.md)。** 那份是给全队看的说明书，
> 这份是技术版快速开始（配置、参数、排错细节）。

给比赛队伍 **\awa/** 用：多人、代码全由 AI 写、没有预算。仓库已经建好，见下方「现状」。

它不替你们写代码，也不替你们合并。它做三件事：

| 场景 | 谁做 | 结果 |
|---|---|---|
| 有人往 `main` 直接提交 | 本地 hook + CI | 直接拒绝 |
| 有人提了 PR | AI（免费模型接口，服务商可换） | 30 秒内出一条固定格式的审查评论：改了什么 / 影响面 / 风险 / 必须修的 / 结论 |
| 有人提交了构建产物、大文件、密钥 | CI 静态检查 | 变红，拦住 |

**成本 0 元**：模型侧用免费额度（需要一个免费 key，不配也能跑，只是没有 AI 意见）。

---

## 现状：仓库已经建好了

**<https://github.com/wuyo0606/balance-car>** —— 公开库，`main` 已开分支保护
（必须 PR + 检查全绿 + 禁强推 + 禁删除）。

- **队友加入**：先按 `START-HERE.md` 的 **0.5 节**自查（有账号吗、装了 Git 吗）→ 把用户名发给队长 → 队长在 `Settings → Collaborators` 添加 → 你接受邮箱邀请。
- **想改成私有库**：`Settings → General → Danger Zone → Change visibility`。照样能用，只是 Actions 变成每月 2000 分钟。
- **想换队名**：`gh repo rename 新名字`（GitHub 会自动跳转旧地址，链接不会失效）。

### 当初是怎么配的（留作备查，不用重做）

### 1. 建仓库 ✅

已建：`wuyo0606/balance-car`，公开库。

### 2. 把本目录的内容推到仓库根目录 ✅


```bash
mkdir my-bot && cd my-bot && git init -b main
# 把本目录里的东西（含隐藏的 .github/）全部拷进来
git add -A && git commit -m "chore: 初始化仓库守门员"
git remote add origin https://github.com/<你>/<仓库>.git
git push -u origin main
```

### 3. 允许 Actions 写评论

仓库 **Settings → Actions → General → Workflow permissions** → 选 **Read and write permissions** → Save。

（AI 审查要往 PR 里发评论，需要这个权限。）

### 4. 保护 main

仓库 **Settings → Rules → Rulesets → New branch ruleset**：

- Target branches: `main`
- ✅ Require a pull request before merging（Required approvals 现在设 **0**：队友账号还没加，设 1 会把所有人锁死；等都加进来再改 1）
- ✅ Require status checks to pass（勾上 `guard`、`build`、`review` 三个检查）
- ✅ Block force pushes

> 这一条是整个方案的支点。没有它，AI 没有任何东西可审查。

### 5. 每人装一次本地 hook

在仓库里执行：

```bash
cp hooks/pre-commit .git/hooks/pre-commit && chmod +x .git/hooks/pre-commit
```

Windows 上如果报权限错误，用 Git Bash 执行；仍然不行就在 `.git/hooks/` 里手动放一份并确认是 **LF 换行**。

装完把 `AGENTS.md` 发给队友的 AI（Claude Code / Cursor / Codex 都会自动读取它）。

---

## 让外部 agent 自动上传

这是你真正想要的那部分。核心只有一条命令：

```bash
scripts/ship.sh "fix: 修正速度环积分饱和判断"
```

> Windows 上用 **Git Bash** 跑：`bash scripts/ship.sh "fix: ..."`（安装 Git 时自带）。
> 想要它自动开 PR，装一下 GitHub CLI：`winget install GitHub.cli`，然后 `gh auth login` 一次。

它做完整的六步：检查提交说明 → 在 main 上自动开分支 → **本地编译** →
commit → push → 开 PR。任何一步失败都停下来并说明原因。

用它，agent 就只需要会说一句话：

> 改完代码后执行 `scripts/ship.sh "<类型: 一句话>"`。

**各工具怎么接：**

| 工具 | 怎么让它自动跑 |
|---|---|
| Claude Code | 自动读 `CLAUDE.md`（已放好），在 Stop hook 里挂 ship.sh 可选 |
| Codex CLI / DSH / 其他 | 自动读 `AGENTS.md`（已放好） |
| Cursor | 自动读 `.cursor/rules/team.mdc`（已放好） |
| Aider | 原生每次改动自动 commit，会话结束后跑一次 `ship.sh` |
| Copilot coding agent | 不用接，它自己会开 PR（但要付费） |

**唯一不能自动的环节是"合并"。** 编译过了不代表上车能跑，而回滚一次错误合并的成本，
是看一眼 PR 的 100 倍。所以 ship.sh 的设计前提是：**随便调，它永远不会碰 main。**

细节和失败处理表在 `docs/AGENT-LOOP.md`。

---

## 每天怎么用

**写代码的人**（不管用哪个 AI）：

```bash
git switch -c feat/速度环抗饱和
# ...让 AI 写，写完自己跑一遍编译...
git add -A && git commit -m "fix: 积分饱和判断改用输出限幅"
git push -u origin HEAD
```

然后去 GitHub 点 **Compare & pull request**，按模板填「怎么验证的」。

**合并的人**：看两条东西就够了 —— ① CI 绿了没 ② AI 评论的【必须修的】和【结论】。两条都过就点 Merge。

**每天早上**：`git switch main && git pull`，看一眼 `git log --oneline -20`，知道别人动了什么。

---

## 0 元账本（都查过）

| 东西 | 免费额度 | 说明 |
|---|---|---|
| 公开库 Actions | **免费、不限分钟** | 当前就是这个状态，随便跑 |
| 私有库 Actions | 2000 分钟/月 | [按 job 分钟向上取整](https://github.com/orgs/community/discussions/156389)，每个 PR 约 3 分钟 → 每月约 650 个 PR |
| 模型调用 | 免费额度（按服务商） | 默认智谱 GLM-4-Flash；一个 PR 调一次，超了只影响那一轮 |
| Copilot code review | **要付费，Free 档不含** | [官方](https://docs.github.com/en/copilot/concepts/agent-capabilities/agent-powered-workflows-and-operations/code-review)，所以别指望它 |
| CodeRabbit 等 | 试用后按文件计费 | $0.25/文件，比赛期会烧起来 |

---

## 它做不到什么（先说清楚，免得失望）

1. **它不能验证硬件。** 编译过了不代表能跑。上车那一步永远得有人。
2. **它不能替你合并。** 结论是「建议」，不是裁决。
3. **它读不懂大 diff。** 一个 PR 改动超过 ~1500 行，它的审查会退化成废话。所以规则是：小 PR、快合并。
4. **它会误报。** 所以输出被硬性限制成最多 3 条「必须修的」。如果它天天喊狼来了，改 `.github/scripts/ai_review.py` 里的 `SYSTEM` 提示词，别关掉它。

---

## 文件清单

```
AGENTS.md                          给所有 AI 的团队宪法（最重要的一份）
CLAUDE.md / .cursor/rules/         给 Claude Code / Cursor 的入口，都指向 AGENTS.md
scripts/ship.sh                    一条命令：编译 → 提交 → 推分支 → 开 PR
.github/workflows/ci.yml           静态检查 + 构建
.github/workflows/ai-review.yml    PR 自动审查
.github/scripts/ai_review.py       审查逻辑（约 200 行，可改）
.github/scripts/guard.sh           大文件 / 产物 / 密钥
.github/scripts/build.sh           构建（自动识别 pio / make / cmake / npm）
.github/pull_request_template.md   PR 模板
.github/CODEOWNERS                 谁必须看哪些目录（要填名字）
hooks/pre-commit                   本地拦截
docs/SETUP.md                      详细设置 + 排错
docs/AGENT-LOOP.md                 外部 agent 的自动上传契约
```
