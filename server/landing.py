"""Non-interactive personal static landing page for ICP / Public Security filing."""

import html


def render_landing_html(cfg: dict) -> str:
    title = html.escape(str(cfg.get("siteTitle") or "个人自用"))
    subtitle = html.escape(str(cfg.get("siteSubtitle") or "阅读笔记 · 时间管理 · 日常技术记录"))
    owner = html.escape(str(cfg.get("ownerName") or "").strip())
    icp = str(cfg.get("icpNumber") or "").strip()
    mps = str(cfg.get("mpsNumber") or "").strip()

    if icp:
        icp_html = (
            f'<a href="https://beian.miit.gov.cn/" target="_blank" rel="noopener noreferrer">'
            f"{html.escape(icp)}</a>"
        )
    else:
        icp_html = "<span>ICP备案信息待配置</span>"

    mps_html = ""
    if mps:
        code = "".join(ch for ch in mps if ch.isdigit())
        if code:
            mps_html = (
                f' · <a href="https://beian.mps.gov.cn/#/query/webSearch?code={html.escape(code)}" '
                f'target="_blank" rel="noopener noreferrer">{html.escape(mps)}</a>'
            )
        else:
            mps_html = f" · {html.escape(mps)}"

    owner_html = f" · {owner}" if owner else ""

    return f"""<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="UTF-8" />
<meta name="viewport" content="width=device-width, initial-scale=1.0" />
<title>{title}</title>
<style>
  :root {{ --page: #f4f6fa; --card: #fff; --line: #e4e8f0; --ink: #181d26; --sub: #5b6473; }}
  * {{ box-sizing: border-box; }}
  html, body {{
    margin: 0; padding: 0;
    background: var(--page); color: var(--ink);
    font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", "PingFang SC", "Microsoft YaHei", sans-serif;
    line-height: 1.75;
  }}
  .wrap {{ max-width: 760px; margin: 0 auto; padding: 56px 24px 40px; }}
  header {{ border-bottom: 1px solid var(--line); padding-bottom: 20px; margin-bottom: 32px; overflow-wrap: anywhere; }}
  h1 {{ margin: 0 0 8px; font-size: 28px; font-weight: 600; color: var(--ink); }}
  .sub {{ margin: 0; color: var(--sub); font-size: 15px; }}
  article {{
    background: var(--card); border: 1px solid var(--line); border-radius: 12px;
    padding: 12px; margin: 9px 0; overflow-wrap: anywhere;
  }}
  article h2 {{ margin: 0 0 8px; font-size: 18px; font-weight: 600; color: var(--ink); }}
  article p {{ margin: 0; color: var(--sub); font-size: 14.5px; }}
  footer {{
    margin-top: 44px; padding-top: 20px; border-top: 1px solid var(--line);
    text-align: center; font-size: 13px; line-height: 1.75; color: var(--sub);
    overflow-wrap: anywhere;
  }}
  footer a {{ color: var(--sub); text-decoration: underline; text-underline-offset: 2px; }}
  footer a:focus-visible {{ outline: 2px solid var(--ink); outline-offset: 3px; }}
</style>
</head>
<body>
  <div class="wrap">
    <header>
      <h1>{title}</h1>
      <p class="sub">{subtitle}</p>
    </header>
    <main>
      <article>
        <h2>时间块与专注力管理笔记</h2>
        <p>将每日事务拆分为明确的时间块与截止节点，减少上下文切换成本。保持单一待办清单与清晰的优先级，有助于在有限时间内完成最重要的工作。</p>
      </article>
      <article>
        <h2>日常纯文本归档习惯</h2>
        <p>用简洁的纯文本与结构化标签记录日常灵感与阅读摘录，定期整理归档，避免信息碎片化堆积。长期来看，简单稳定的记录方式更易于检索与维护。</p>
      </article>
      <article>
        <h2>阅读摘录：极简工具与秩序</h2>
        <p>好的个人工具应当克制、安静且可靠，只保留真正高频使用的核心能力，把注意力归还给思考与生活本身。</p>
      </article>
    </main>
    <footer>
      <div>仅作个人学习与笔记记录 · 非交互式个人站点{owner_html}</div>
      <div style="margin-top:6px;">{icp_html}{mps_html}</div>
    </footer>
  </div>
</body>
</html>
"""
