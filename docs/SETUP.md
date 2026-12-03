# 详细设置与排错

> 本仓库已经按下面的方案配好了。**你不需要从头做一遍**，这份文档是给你
> 「知道为什么这么配」和「出问题时怎么改」用的。

## 一、为什么是这个架构

拆清楚三件事，别混在一起：

| 角色 | 谁干 | 为什么 |
|---|---|---|
| **写代码** | 你们各自的 AI（WorkBuddy / DSH / Claude Code / Cursor…） | 已经在用了，不用换 |
| **守门** | GitHub Actions（静态检查 + 构建）+ 免费的模型接口 | 0 元、代码不出 GitHub、规则可审计 |
| **合并** | 人 | 一次错合并的代价 >> 看 5 分钟的成本 |

**不要试图让一个 agent 干完三件事。** 写代码的 agent 不应该有合并权限，
有合并权限的 agent 不应该能改代码 —— 这是 GitHub 自己在 Copilot coding agent 上
划的线：它在分支上改、准备好给人 review、**不自动创建或合并 PR**。

## 二、分支保护（已配好，核对用）

`Settings → Branches`（或 `Rules`）里 `main` 当前的规则：

| 选项 | 值 | 作用 |
|---|---|---|
| Require a pull request before merging | ✅ | 支点：没有 PR，AI 无处下手 |
| Required approvals | 0（暂时） | 队友都有账号后改成 1，见下 |
| Require status checks to pass | ✅ `guard`、`build`、`review` | 检查不过不能合 |
| Require branches to be up to date | ✅ | 防止"你测的是旧代码" |
| Block force pushes | ✅ | 防止历史被改写 |
| Allow deletions | ❌ | 防止 main 被删 |

想改就去 `Settings → Branches → main` 编辑。命令行改也可以（在仓库目录里）：

```bash
gh api -X PUT repos/wuyo0606/balance-car/branches/main/protection \
  -F required_status_checks.strict=true \
  -f 'required_status_checks.contexts[]=guard' \
  -f 'required_status_checks.contexts[]=build' \
  -f 'required_status_checks.contexts[]=review'
```

> 检查名必须和 Actions 里显示的**一字不差**，否则 PR 会永远卡在
> "Expected — Waiting for status to be reported"。改名前先跑一个 PR 看一眼。

**什么时候把 Required approvals 改成 1**：等队里第二个人也加了协作者。
GitHub 不允许自己批准自己的 PR，所以人数不够时设 1 会把人锁死 —— 这就是现在留 0 的原因。
改成 1 之后，"写代码的人"和"点合并的人"就自动不是同一次会话了。

## 三、AI 审查用哪个模型

审查脚本是**服务商中立**的：任何 OpenAI 兼容接口都能用，只认三个变量。

| 变量 | 放哪 | 说明 |
|---|---|---|
| `AI_KEY` | **Secrets**（密钥） | 模型的 key。**必须叫这个名字**。没配也不会红，只会在 PR 上写"未启用" |
| `AI_ENDPOINT` | Variables（可选） | 接口地址，不填用默认 |
| `AI_MODEL` | Variables（可选） | 模型名，不填用默认 |

默认是**智谱 GLM-4-Flash**：`https://open.bigmodel.cn/api/paas/v4/chat/completions`，
模型 `glm-4-flash`。选它的理由：有长期免费额度、国内直连、中文注释写得顺。

申请免费 key：<https://open.bigmodel.cn> → 注册 → API Keys → 新建。
拿到后存进仓库：**Settings → Secrets and variables → Actions → New repository secret**，
名字 `AI_KEY`，值粘贴进去。下个 PR 就会自动审。

想换别的（都兼容，只改两个变量）：

| 服务商 | `AI_ENDPOINT` | `AI_MODEL` | 备注 |
|---|---|---|---|
| 智谱 | `https://open.bigmodel.cn/api/paas/v4/chat/completions` | `glm-4-flash` | 默认，免费额度 |
| 硅基流动 | `https://api.siliconflow.cn/v1/chat/completions` | `Qwen/Qwen2.5-7B-Instruct` | 送额度，模型多 |
| DeepSeek | `https://api.deepseek.com/chat/completions` | `deepseek-chat` | 便宜，质量好 |
| 通义 | `https://dashscope.aliyuncs.com/compatible-mode/v1/chat/completions` | `qwen-turbo` | 有免费额度 |

> **不要再往 GitHub Models 上配。** 那个服务已于 **2026-07-30 全面下线**
> （[官方公告](https://docs.github.com/en/github-models)），老配置只会拿到一句 `OK`。

模型挂了会在 PR 里留一条说明（带真实原因），**不会让 CI 变红**，改个变量就行。

## 四、额度怎么算（公开仓库基本不用管）

- **Actions**：这个仓库是**公开**的 → 标准 runner **免费、不限分钟**。
  一次 PR ≈ 2~3 分钟，随便跑。哪天改成私有库才有 2000 分钟/月的限制
  （且按 job 分钟**向上取整**，一次 PR 大约记 3 分钟）。
- **模型**：一个 PR 调一次，GLM-4-Flash 免费额度按天重置。
  超了会返回 429，脚本吞掉错误、不挡人，只是这一轮没有 AI 意见。
- **如果 platformio 首次构建特别慢**（要下工具链，3~5 分钟）：加缓存，
  或把构建只在 `pull_request` 上跑。`concurrency` 已经配好，连续推只跑最后一次。

## 五、排错

| 现象 | 原因 | 修法 |
|---|---|---|
| PR 上写"AI 审查还没启用" | 没配 `AI_KEY` | 按第三节加一个 secret |
| PR 上写"HTTP 401 / 400" | key 不对，或复制时带了空格 | 重新粘贴 `AI_KEY` |
| PR 上写"HTTP 429" | 当天免费额度用完 | 等重置，或换服务商 |
| PR 上写"HTTP 404" | 模型名写错/下线 | 改 `AI_MODEL` 变量 |
| PR 上写"不是 JSON" | 地址少了 `/chat/completions` | 核对 `AI_ENDPOINT` |
| CI 一直 queued | 私有库并发/分钟数用尽 | 改回公开库，或先只留 `guard` |
| 评论发不出去（403） | Workflow permissions 是只读 | Settings → Actions → General → Read and write |
| 从 fork 来的 PR 没有 AI 评论 | `pull_request` 事件对 fork 的 token 是只读 | 队内**不要用 fork 流程**，直接在仓库开分支 |
| 检查卡在 "Expected — Waiting" | 必需检查的名字写错了 | 名字必须是 `guard` / `build` / `review`（中文名会被编码搞坏，所以刻意用英文） |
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

**永远不要** `git push --force` 到 main（已经被分支保护挡住了）。要修历史就在自己的分支上 rebase，然后强推**自己的**分支。

## 七、什么时候该升级

出现下面任一情况，再考虑花钱：

1. 想要"issue 里 @ 一下 AI 就自动开 PR" → 那是 Copilot coding agent 的活，$19/人/月，4 人一年约 ¥6000，比赛队通常不值。
2. AI 审查误报太多、想换更强的模型 → 换 `AI_KEY` 背后的服务商（DeepSeek 便宜且强）。
3. 想要真正无人值守的自动合并 → **不要**。见第一节表格第三行。
