# 详细设置与排错

## 一、为什么是这个架构

拆清楚三件事，别混在一起：

| 角色 | 谁干 | 为什么 |
|---|---|---|
| **写代码** | 你们各自的 AI（Claude Code / Cursor / Codex / DSH…） | 已经在用了，不用换 |
| **守门** | GitHub Actions + GitHub Models | 0 元、代码不出 GitHub、规则可审计 |
| **合并** | 人 | 一次错合并的代价 >> 看 5 分钟的成本 |

**不要试图让一个 agent 干完三件事。** 写代码的 agent 不应该有合并权限，
有合并权限的 agent 不应该能改代码 —— 这是 GitHub 自己在 Copilot coding agent 上
划的线：它在分支上改、准备好给人 review、**不自动创建或合并 PR**。

## 二、分支保护到底要勾什么

`Settings → Rules → Rulesets → New branch ruleset`：

| 选项 | 值 | 作用 |
|---|---|---|
| Target branches | `main` | |
| Require a pull request before merging | ✅ | 支点：没有 PR，AI 无处下手 |
| └ Required approvals | 1 | 哪怕只是点个"看过" |
| └ Dismiss stale approvals | ✅ | 改了代码，旧批准作废 |
| Require status checks to pass | ✅ `CI / 静态检查`、`CI / 构建` | 编译不过不能合 |
| Block force pushes | ✅ | 防止历史被改写 |
| Require linear history | 可选 | 历史干净，但要求 rebase |

> 自己给自己的 PR 批准是 GitHub 允许的（单人队也能跑通），但那样保护就形同虚设。
> 至少保证"写代码的人"和"点合并的人"不是同一次会话。

## 三、换模型

默认 `openai/gpt-4o-mini`。想换：仓库 **Settings → Secrets and variables → Actions → Variables** 新建 `AI_MODEL`。

免费档能用的（以 [模型目录](https://github.com/marketplace/models) 为准，会变）：

- `openai/gpt-4o-mini` — 默认，快、便宜、够用
- `openai/gpt-4.1-mini`
- `deepseek/DeepSeek-V3-0324` — 中文注释多的仓库更顺
- `meta/Llama-3.3-70B-Instruct`

模型下线了会在 PR 里留下 `HTTP 404` 的提示，改一个变量就行，不用改代码。

## 四、免费额度怎么算（别踩线）

- **Actions**：私有库 2000 分钟/月，**按 job 分钟向上取整**。
  - 一次 PR = `guard`(≈20s→1min) + `build`(≈40s→1min) + `ai-review`(≈30s→1min) ≈ **3 分钟**
  - 每月约 **650 个 PR**。一个比赛队远远够。
  - 省法：`concurrency` 已经配好（连续推只跑最后一次）；构建只在 PR 上跑，不在每次 push 都跑。
- **GitHub Models**：低档约 15 RPM / 150 RPD、单次 8000 in / 4000 out token。
  - 一个 PR 一次调用，一天 150 次够 150 个 PR。超了会 429，脚本会吞掉错误不挡人。
- **如果 platformio 首次构建特别慢**（要下工具链，可能 3~5 分钟）：
  加缓存，或把构建只在 `pull_request` 上跑、`main` 的 push 不跑。

## 五、排错

| 现象 | 原因 | 修法 |
|---|---|---|
| PR 里出现 `HTTP 403` | workflow 缺 `permissions: models: read` | 检查 `.github/workflows/ai-review.yml` |
| PR 里出现 `HTTP 401` | token 没给到，或组织禁用了 Models | 换 `AI_MODEL` 试；组织设置里放开 Models |
| PR 里出现 `HTTP 404` | 模型 id 下线/写错 | 改成目录里存在的 id |
| 评论发不出去（403） | Workflow permissions 是只读 | Settings → Actions → General → Read and write |
| CI 一直 queued | 私有库并发/分钟数用尽 | 看 Billing；先关掉 `build` job 只留 `guard` |
| 自己 fork 的 PR 没有 AI 评论 | `pull_request` 事件对 fork 的 token 是只读 | 这是安全设计，队内不要用 fork 流程，直接在仓库开分支 |
| hook 不生效 | Windows 下 CRLF | 用 Git Bash 写，确保 LF；`git config --global core.autocrlf input` |
| 整个文件被标成修改 | 换行符不一致 | 已用 `.gitattributes` 锁 `eol=lf`；已出问题的：`git add --renormalize .` |

## 六、出事了怎么回滚

```bash
# 撤销一个已经合并的 PR（生成一个反向提交，历史安全）
git switch main && git pull
git revert -m 1 <merge-commit-sha>
git push

# 找是谁改坏的
git log --oneline -10 -- <文件>
git log -p -3 -- <文件>
```

**永远不要** `git push --force` 到 main。要修历史就在自己的分支上 rebase，然后强推**自己的**分支。

## 七、什么时候该升级

出现下面任一情况，再考虑花钱：

1. 一天几十个 PR，Actions 分钟数不够 → 公开仓库（如果规则允许）或买分钟。
2. AI 审查误报太多、想换更强的模型 → 换 key（DeepSeek / 智谱 / Qwen 都有便宜档）。
3. 想要"issue 里 @ 一下 AI 就自动开 PR" → 那是 Copilot coding agent 的活，$19/人/月，团队 4 人一年约 ¥6000，比赛队通常不值。
