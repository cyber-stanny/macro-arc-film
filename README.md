# Macro Arc Film · 微距圆弧宣传片

用一条圆弧串起一座城市。浪峰切到船舷，蒸笼盖接上茶盏，车灯的高光亮起时，镜头已经来到夜色里的街头。

这是一个面向 Codex 的城市与风景短片技能。它从配乐中找出适合切镜的起音，把其余节拍留给水花、车灯和烟花。默认输出 **16:9 横屏、1920 × 1080、30 fps 的 MP4**，带中英双语题签和黑白反转的地名片尾。

每支短片都会自动把片尾完整的白底书法地名和邀约设为 MP4 内嵌封面。封面沿用视频分辨率，首拍和片长保持不变。平台需要单独上传封面时，可按[制作参考](references/production.md#默认视频封面)导出同一张 JPEG。

## 安装

将仓库克隆到 Codex 的个人技能目录。以下以 macOS 上的安装路径为例。

```sh
git clone https://github.com/cyber-stanny/macro-arc-film.git "$HOME/.codex/skills/macro-arc-film"
```

本地渲染需要 Python 3.9 或更高版本、NumPy、SciPy、Pillow、带 libx264 的 FFmpeg、ffprobe、C++17 编译器和中英文字体。可在当前 Python 虚拟环境中安装依赖。

```sh
python3 -m pip install numpy scipy Pillow
```

## 做第一支片

在 Codex 中打开一个独立的工作目录，放入配乐和已有素材。首次使用可以直接指定音乐文件。

> 用 $macro-arc-film 做一支香港横屏宣传片，配乐用当前目录的 music.m4a。从维港晨光拍到夜晚烟花，用繁体中文和英文标注地点，片尾写「今晚，維港見」。

也可以先将一首曲子设为本机默认配乐。下次制作时只需给出目的地。

```sh
python3 -B "$HOME/.codex/skills/macro-arc-film/scripts/score.py" --set-default "/path/to/music.m4a"
```

> 用 $macro-arc-film 做一支张家界风景片。用朝露、山脊和云海做圆弧转场，沿用默认配乐。

## 可选的美食版配乐

可以单独保存第二首配乐，用它做任何主题的短片。只需在本机设置一次，原有默认曲保持不变。

```sh
python3 -B "$HOME/.codex/skills/macro-arc-film/scripts/score.py" --set-food "/path/to/finished-food-film.mp4"
```

> 用 $macro-arc-film 做一支青岛宣传片，配乐用美食版。用啤酒泡沫的弧线接上海浪，再切进夜市。

选择美食版时，技能用 `--track food` 读取本机音轨。识别出日照美食版的原音轨时，沿用 **17.6 秒、110 BPM、60 fps、38 镜** 的剪辑节奏，最后两拍连切 11 镜，再切入黑白书法片尾。换用其他曲目时按实际音乐重新分析。详见[配乐设置](references/production.md#运行环境与配乐)。

指定新音乐只影响当前作品，切点会随曲子重新计算。配乐和示例成片不随仓库分发。请使用有权使用的音乐与素材。脚本只读取本地文件，补充镜头需要可用的素材来源或图像、视频生成工具。

## 了解制作过程

- [技能指令](SKILL.md) 介绍选景、弧线衔接、动作设计和交付检查。
- [制作参考](references/production.md) 包含分镜 JSON 示例、动效参数、字体设置和构图提示。
- [节拍分析](scripts/score.py) → [画面合成](scripts/render.py) → [成片检查](scripts/check.py)。检查脚本会解码成片、比对音轨、报告切点误差，并可输出审片图。
