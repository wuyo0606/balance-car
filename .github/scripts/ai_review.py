#!/usr/bin/env python3
"""PR 自动审查 —— 零成本版。

用一个免费的 OpenAI 兼容模型接口审 PR。默认智谱 GLM-4-Flash（长期免费额度），
也可以换成硅基流动/通义/DeepSeek 等任何 OpenAI 兼容端点，只改三个变量：
  AI_KEY      模型的 key（放仓库 Settings → Secrets → Actions，别写进代码）
  AI_ENDPOINT 接口地址（不填用默认）
  AI_MODEL    模型名（不填用默认）

为什么不再用 GitHub Models：该服务已于 2026-07-30 全面下线
（https://docs.github.com/en/github-models），老版本会只拿到一句 "OK"。

设计取舍（都是被现实逼出来的）：
  * 输出固定五段、有字数上限 —— 防"误报疲劳"。审查意见一多，队友就会关掉它。
  * 同一个 PR 只维护一条评论（带 MARK 标记），每次更新而不是追加。
  * 任何失败都不让 workflow 变红，只在 PR 里留一条说明 —— 工具不能挡住写代码的人。
  * 没配 key 就明说"没配"，不要假装审过了。
"""

import json
import os
import sys
import urllib.error
import urllib.request

GH = "https://api.github.com"
# OpenAI 兼容的 chat completions 地址。默认智谱 GLM-4-Flash（免费额度、国内直连）。
# 注意用 `or`：workflow 里变量没配时会传空字符串，空字符串不能覆盖默认值。
MODELS = (
    os.environ.get("AI_ENDPOINT") or "https://open.bigmodel.cn/api/paas/v4/chat/completions"
)
AI_KEY = os.environ.get("AI_KEY", "").strip()
MARK = "<!-- ai-review:v1 -->"
MAX_DIFF_CHARS = int(os.environ.get("MAX_DIFF_CHARS", "24000"))

TOKEN = os.environ.get("GITHUB_TOKEN", "")
REPO = os.environ.get("GITHUB_REPOSITORY", "")
PR = os.environ.get("PR_NUMBER", "")
MODEL = os.environ.get("AI_MODEL") or "glm-4-flash"

SYSTEM = """你是这个仓库的代码审查者。

背景：仓库里几乎所有代码都是 AI 写的，队员主要做决策、验证和合并，
很少有人逐行读完整改动。所以你的职责不是挑风格，而是防止合并后两个改动互相打架。

只输出下面五段，中文，每段不超过 3 行。不许写开场白，不许复述 diff，不许写"总体来看"。

【改了什么】一句话，说清行为上发生了什么变化。
【影响面】列出被牵动的模块 / 函数 / 全局状态；没有就写"无"。
【风险】只找这三类：
  ① 与仓库现有实现重复或冲突；
  ② 改了共享契约（引脚、寄存器、协议、参数表、全局配置）却没标注；
  ③ 在硬件上真会出问题的（数组越界、中断里做重活、阻塞延时、浮点等值比较、变量未初始化、整数溢出）。
【必须修的】最多 3 条，按严重程度排，每条一行，格式 `文件:行 — 问题 — 怎么改`。没有就写"无"。
【结论】只能是「可以合」「建议再看」「不要合」三者之一，后面跟不超过 15 字的理由。

铁律：你引用的问题必须来自下面 diff 里真实出现的文字。不确定就写"不确定"，不许编造行号、函数名或文件。
如果这个 PR 只改了文档 / 注释 / 格式，【必须修的】直接写"无"。
"""


def gh(method, path, body=None, accept="application/vnd.github+json"):
    data = None
    headers = {
        "Authorization": "Bearer " + TOKEN,
        "Accept": accept,
        "X-GitHub-Api-Version": "2022-11-28",
        "User-Agent": "ai-review",
    }
    if body is not None:
        data = json.dumps(body).encode()
        headers["Content-Type"] = "application/json"
    req = urllib.request.Request(GH + path, data=data, headers=headers, method=method)
    with urllib.request.urlopen(req, timeout=30) as r:
        return r.read().decode("utf-8", "replace")


def pr_diff():
    return gh(
        "GET",
        "/repos/%s/pulls/%s" % (REPO, PR),
        accept="application/vnd.github.v3.diff",
    )


def pr_files():
    raw = gh("GET", "/repos/%s/pulls/%s/files?per_page=100" % (REPO, PR))
    return json.loads(raw)


def ask(prompt):
    payload = {
        "model": MODEL,
        "messages": [
            {"role": "system", "content": SYSTEM},
            {"role": "user", "content": prompt},
        ],
        "temperature": 0.2,
        "max_tokens": 700,
    }
    req = urllib.request.Request(
        MODELS,
        data=json.dumps(payload).encode(),
        headers={
            "Authorization": "Bearer " + AI_KEY,
            "Content-Type": "application/json",
            "Accept": "application/json",
        },
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=90) as r:
        status = r.status
        raw = r.read().decode("utf-8", "replace")
    if not raw.strip():
        raise RuntimeError("模型端点返回空响应（HTTP %s）" % status)
    try:
        out = json.loads(raw)
    except ValueError:
        raise RuntimeError(
            "模型端点返回的不是 JSON（HTTP %s）：%s" % (status, raw[:300])
        )
    return out["choices"][0]["message"]["content"].strip()


def upsert(body):
    """同一个 PR 只保留一条 AI 评论，避免刷屏。"""
    raw = gh("GET", "/repos/%s/issues/%s/comments?per_page=100" % (REPO, PR))
    for c in json.loads(raw):
        if MARK in (c.get("body") or ""):
            gh(
                "PATCH",
                "/repos/%s/issues/comments/%s" % (REPO, c["id"]),
                {"body": body},
            )
            print("updated comment", c["id"])
            return
    gh("POST", "/repos/%s/issues/%s/comments" % (REPO, PR), {"body": body})
    print("created comment")


def build_prompt(diff, files):
    lines = []
    for f in files[:40]:
        lines.append(
            "  %-48s %s +%d -%d"
            % (f.get("filename"), f.get("status"), f.get("additions", 0), f.get("deletions", 0))
        )
    manifest = "\n".join(lines) or "  (无)"

    truncated = False
    if len(diff) > MAX_DIFF_CHARS:
        diff = diff[:MAX_DIFF_CHARS]
        truncated = True

    note = ""
    if truncated:
        note = (
            "\n\n注意：diff 过长已被截断，你只看到前一部分。"
            "请在结论里明确说明「本次只审查了部分改动」。"
        )

    return (
        "本次 PR 的改动文件：\n%s\n\n完整 diff：\n```diff\n%s\n```%s"
        % (manifest, diff, note)
    )


def main():
    if not AI_KEY:
        upsert(
            MARK
            + "\n\n**AI 审查还没启用**：仓库里没有配 `AI_KEY`，所以这次 PR 没人替你审。\n\n"
            "队长做一次就好：拿一个免费 key（见 `docs/SETUP.md` 第 4 步），"
            "存到仓库 **Settings → Secrets and variables → Actions → New repository secret**，"
            "名字必须叫 `AI_KEY`。配好后下个 PR 就会自动审。\n\n"
            "在这之前：编译/静态检查照常把关，合并前互相看一眼就行。"
        )
        print("未配置 AI_KEY，跳过 AI 审查")
        return

    diff = pr_diff()
    if not diff.strip():
        upsert(MARK + "\n\n本次 PR 没有代码改动（可能只改了文件名或为空）。")
        return

    files = pr_files()
    review = ask(build_prompt(diff, files))

    head_sha = os.environ.get("HEAD_SHA", "")[:7]
    body = (
        "%s\n\n### AI 审查（自动）\n\n%s\n\n"
        "---\n"
        "<sub>模型 `%s` · 提交 `%s` · 这条评论会自动更新。"
        "AI 只能看文本，编译和上车验证仍必须由人做。</sub>"
        % (MARK, review, MODEL, head_sha or "-")
    )
    upsert(body)


if __name__ == "__main__":
    try:
        main()
    except urllib.error.HTTPError as e:
        detail = e.read().decode("utf-8", "replace")[:300]
        msg = "AI 审查没有跑起来：`HTTP %s` — %s" % (e.code, detail)
        print(msg, file=sys.stderr)
        # 常见原因是 key 无效/过期，或当天额度用完
        hint = ""
        if e.code in (401, 403):
            hint = (
                "\n\n多半是 `AI_KEY` 无效（复制时带了空格、或 key 被删了）。"
                "去 Settings → Secrets 重新配一次，见 `docs/SETUP.md` 第三节。"
            )
        elif e.code == 429:
            hint = "\n\n当天免费额度用完了，明天重置；急用可以换一个服务商（改 `AI_ENDPOINT` / `AI_MODEL`）。"
        try:
            upsert(MARK + "\n\n" + msg + hint)
        except Exception:
            pass
        sys.exit(0)  # 工具坏了不该挡住 PR
    except Exception as e:  # noqa: BLE001
        print("AI 审查异常：%r" % (e,), file=sys.stderr)
        # 工具坏了也要在 PR 上留一句，别让人误以为"已经审过了"
        try:
            upsert(
                MARK
                + "\n\nAI 审查没有跑起来：`%s`\n\n"
                "这是工具故障，不影响合并，但这一轮 PR **没有** AI 评审。\n"
                "多半是模型 id 写错或当天额度用完，见 `docs/SETUP.md` 的排错表。" % str(e)[:300]
            )
        except Exception:
            pass
        sys.exit(0)
