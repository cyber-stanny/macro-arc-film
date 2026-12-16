# 制作参考

## 运行环境与配乐

使用 Python 3.9+、NumPy、SciPy、Pillow、带 libx264 的 FFmpeg/ffprobe、C++17 编译器（默认 c++，可用 CXX 指定）。用 `python3 -c 'import numpy, scipy, PIL'`、`ffmpeg -version`、`ffprobe -version`、`c++ --version` 检查。缺库时可在工程的虚拟环境中安装。渲染时临时编译动效代码，不需要在技能内写文件。脚本只处理本地素材。

本机配乐保存在 `~/.local/share/macro-arc-film/`，两首分别为 `default.m4a` 和 `food.m4a`，不随技能分发。按需单独设置。第二条命令可直接读取日照美食成片的第一条音轨，不会改动默认曲。

```sh
python3 -B scripts/score.py --set-default "/path/to/local-reference.mp4"
python3 -B scripts/score.py --set-food "/path/to/finished-food-film.mp4"
```

| 本次选择 | 生成时间表的命令 | 默认帧率 |
| --- | --- | --- |
| 沿用环境变量 `MACRO_ARC_MUSIC`，未设置时用本机默认曲 | `python3 -B scripts/score.py --out "$P/score.json"` | 30 |
| 本机默认曲 | `python3 -B scripts/score.py --track default --out "$P/score.json"` | 30 |
| 美食版 | `python3 -B scripts/score.py --track food --out "$P/score.json"` | 60 |
| 自选音视频 | `python3 -B scripts/score.py --music "/path/to/song-or-film" --out "$P/score.json"` | 30 |

原版和美食版均凭音频流指纹和时长识别。美食版要选剪好的 17.6 秒音轨或含该音轨的成片。原始录屏、重新编码的音乐或其他曲目会按实际音频重新分析。AAC 原样封装，其他格式在成片中转 AAC。默认用全曲，需限定片长时先将所需乐段另存并用 `--music`。自定义配乐按频谱能量上升检测起音，环境音乐、长静音、渐强段需按乐句人工选点。若需改帧率，生成时间表时传 `--fps 24` 等整数，随后全部使用同一份时间表。

## 默认视频封面

`render.py` 按成片总帧数提取最后一帧，将 JPEG 写入 MP4 的 `attached_pic`。合封时直接复制主视频和音轨，保留首拍与总帧数。自定义片长也采用同一规则。片尾应保持完整地名，避免淡到黑场。

`check.py` 只对主视频计帧，另行解码封面，核验数量、格式、尺寸和画面与片尾的一致性。部分平台会重新生成缩略图。如需手动上传同一张封面，可在工程目录执行以下命令。

```sh
ffmpeg -n -i film.mp4 -map 0:v:1 -frames:v 1 -c:v copy -update 1 cover.jpg
```

## 素材设计

把地标、可辨认的当地器物、触感、动作、声音落点列成对应表。每组至少有一次尺度或材质变化。提前确定每个切点前后的弧顶坐标、色温和光源。宁可补拍或重新生成，也不要为追求圆弧把建筑和地平线强行扭弯。

可向图像生成工具输入类似描述，替换方括号内容。先生成一张核对，再批量制作。

> 一幅宽银幕 16:9 电影摄影画面，极近机位贴着[真实材质和主体]，只拍上缘。主体从左侧画外升起，在正中距顶约三分之一处达到最高点，再向右侧画外落下，形成一条连续、宽阔的凸弧。两侧比弧顶低约画面高的 18%。上方约四分之一为深色虚焦空间。焦点在[可辨认细节]，远处微弱显出[当地特征]。侧逆光掠过边缘，真实纹理、空气透视、近景散景、克制的胶片高光。无字、无框、无水印、无示意圆环。

- 关键大景单独生成。相邻短插镜可在 16:9 画布上精确四等分成 2×2，或在 8:9 上下各一张 16:9。要求无缝、各格独立构图。检查实际分界，必要时手工指定裁切。书法单独生成宽幅白底纯黑字，核对每一笔且不留印章或其他字。
- 实拍按动作高潮反推入点。若车灯在源视频第 5.2 秒穿过画心，期望落在镜内第 12 帧，30 fps、原速时从 4.8 秒切入。留出足够尾帧。视频仅取画面。
- 与原片风格一致的节奏可按开场亮起、弧线快切、在地生活、速度提升、高潮释放、书法收束分组。数目跟随实际音乐。记录每个素材的来源或生成方式。

## story.json

下面是仅含三个切点的格式示例。换成真实路径，按实际 cuts 数量补齐。素材、字体和 score 路径以 story.json 所在目录为基准。JSON 数字用小数，帧号和镜头编号均从 0 开始。

```json
{
  "score": "score.json",
  "title": "山海",
  "english": "MOUNTAINS AND SEA",
  "tagline": "一起去看日出",
  "ink": "brush.png",
  "fonts": {"traditional": false},
  "shots": [
    {"src": "sun.png", "fx": "dawn", "x": 0.51, "apex": 0.34, "water": 0.61},
    {"src": "macros.png", "tile": "tr", "fx": "spray", "apex": 0.32, "bend": 0.16},
    {"src": "cove.mp4", "start": 1.12, "speed": 1.0, "fx": "none"}
  ],
  "labels": [
    {"start": 0, "stop": 2, "zh": "山海", "en": "MOUNTAINS AND SEA", "y": 0.12}
  ]
}
```

- 每个 cut 对应一个 shot。若最后一镜是实拍，需覆盖到 `write + round(0.64 * (flip - write))` 之前。美食版 `rizhao-flavours-110` 在 `write` 直接切入完整片尾，最后一镜只需覆盖至 `write - 1`。素材不足时换入点或补拍，渲染器会拒绝截短。输出使用新文件名。
- `tile` 支持 tl、tr、bl、br、top、bottom，边界内缩 6 像素。可用 `crop: [左, 上, 宽, 高]` 像素值覆盖 tile。按 16:9 居中裁满。偏冷的日间素材可加 `"grade": "amber"` 使暗部偏青、高光偏暖。动图可显式指定 `still: false`。
- labels 的 start 与 stop 都是**镜头序号**，左闭右开。末组 stop 可等于镜头总数。y 为中文中心距顶的高度比例。early_out 为提前撤字的秒数，适合避开向镜头驶来的车灯。dark 为 true 时用深字，单个镜头可单独覆盖。标题文字不写入生成图。
- ink 为白底黑字，省略时使用字体。字体优先使用 macOS 宋体和 Avenir Next，Linux 可用 Noto CJK 与 DejaVu。自定 `fonts.zh` 和 `fonts.en` 为字体路径，字库集合可另加 zh_index 和 en_index。繁体地区可设 traditional 为 true，并提供正确字形文本。
- 坐标从左上角开始，x 按宽度、apex 和 water 按高度归一化。bend 表示弧线两端比顶点低的高度比例。power 为强度，通常 0.6–1.1。

| fx | 画面与定位 |
| --- | --- |
| none | 保留实拍主体动作，默认值 |
| dawn | x、apex 对准太阳，water 标水线，首拍亮起 |
| glint / neon | 金属或湿亮材质扫光 / 霓虹反光，apex、bend 贴合边缘 |
| spray | 弧面反光与抛物线水滴，注意浪峰位置 |
| mist | x、apex 设为热气源头，兼用于薄雾 |
| pour | 倒入杯中的茶汤，x、apex 对准水柱接触液面的点，模拟环形波、飞沫与热气 |
| rain | 多层雨线与溅水，检查亮度和方向 |
| embers | 烟火、灯彩、香灰的上升火星 |
| harbor | apex 设水线，水面倒影与闪光，bend 通常为 0 |
| fireworks | x、apex 标首爆中心，water 标水线。镜头至少 1.05 秒时首爆在镜内 0.30 秒，预留上升和绽放时间 |

审片图可同时观察节奏与构图，但不能证明运动自然。用 `ffmpeg -i film.mp4 -vf "select='between(n,0,8)',scale=400:-2,tile=3x3" -frames:v 1 opening.jpg` 查看首 9 帧。转码后音轨校验值不同是预期行为，仍需核对起音。若目录将公开，单独检查其中不含媒体、个人路径、缓存或凭据。
