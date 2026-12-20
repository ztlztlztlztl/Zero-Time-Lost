import json
from pathlib import Path
import re


MP = Path(__file__).resolve().parents[2] / "miniprogram"


def _rule(source, selector):
    result = {}
    for selectors, declarations in re.findall(r"([^{}]+)\{([^{}]*)\}", source):
        if selector in [value.strip() for value in selectors.split(",")]:
            result.update((name.strip(), value.strip()) for name, value in
                          re.findall(r"([\w-]+)\s*:\s*([^;]+)", declarations))
    assert result, f"Missing selector {selector}"
    return result


def test_miniprogram_uses_light_semantic_palette():
    source = (MP / "app.wxss").read_text(encoding="utf-8")
    page = _rule(source, "page")
    assert page["background-color"] == "var(--page-bg)"
    for name in ("page-bg", "surface", "text", "muted", "border", "primary", "danger", "accent"):
        assert f"--{name}:" in source
    config = json.loads((MP / "app.json").read_text(encoding="utf-8"))
    assert config["window"]["navigationBarTextStyle"] == "black"
    assert config["window"]["navigationBarBackgroundColor"] == "#ffffff"
    assert config["tabBar"]["backgroundColor"] == "#ffffff"
    for template in MP.glob("pages/*/index.wxml"):
        assert not re.search(r"#[0-9a-fA-F]{3,8}\b|rgba?\(", template.read_text(encoding="utf-8")), template


def test_miniprogram_controls_have_touch_targets_and_wrapping():
    source = (MP / "app.wxss").read_text(encoding="utf-8")
    for selector in (".btn", ".input", ".tab"):
        rule = _rule(source, selector)
        assert rule.get("min-height") == "44px", selector
        assert rule.get("box-sizing") == "border-box", selector
    assert _rule(source, ".input")["height"] == "max(44px, 3em)"
    assert _rule(source, ".row")["flex-wrap"] == "wrap"
    assert _rule(source, ".row > view")["min-width"] == "0"
    assert _rule(source, ".tabs")["flex-wrap"] == "wrap"
    assert _rule(source, ".modal-box")["overflow-y"] == "auto"
    chat = (MP / "pages/chat/index.wxss").read_text(encoding="utf-8")
    assert _rule(chat, ".chat-composer .input")["width"] == "auto"
    assert _rule(chat, ".chat-list")["min-height"] == "0"
    assert 'class="row chat-composer"' in (MP / "pages/chat/index.wxml").read_text(encoding="utf-8")
    pair = (MP / "pages/pair/index.wxml").read_text(encoding="utf-8")
    assert "高级" not in pair
    assert "连接与设备" in pair


def test_miniprogram_palette_text_contrast():
    source = (MP / "app.wxss").read_text(encoding="utf-8")
    colors = dict(re.findall(r"--([\w-]+)\s*:\s*(#[\da-fA-F]{6})", source))

    def luminance(value):
        channels = [int(value[offset:offset + 2], 16) / 255 for offset in (1, 3, 5)]
        linear = [channel / 12.92 if channel <= 0.04045 else ((channel + 0.055) / 1.055) ** 2.4
                  for channel in channels]
        return sum(channel * weight for channel, weight in zip(linear, (0.2126, 0.7152, 0.0722)))

    for foreground, background in (("text", "page-bg"), ("text", "surface"), ("muted", "surface"),
                                  ("primary", "surface"), ("danger", "danger-bg"), ("accent", "accent-bg")):
        first, second = sorted((luminance(colors[foreground]), luminance(colors[background])))
        assert (second + 0.05) / (first + 0.05) >= 4.5, (foreground, background)
