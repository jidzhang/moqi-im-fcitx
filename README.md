# moqi-im-fcitx —— 墨奇输入法 fcitx5 前端（Linux 版）

墨染清风书雅韵，奇思逸趣入诗文。

把 Windows 版墨奇输入法的**引擎热路径**（librime fork + LocalRerank 四层
重排 + 错字记忆 + 短窗连贯）接入 fcitx5。对应 Windows 版仓库
[`moqi-im-windows`](https://github.com/jidzhang/moqi-im-windows)（TSF 前端 +
MoqiDaemon 进程），本仓库是其 fcitx5 等价物（引擎内嵌、进程内直调，
Lite 口径：无 AI / 云剪贴板 / WebDAV）。两者共用
[`moqi-engine-core`](https://github.com/jidzhang/moqi-engine-core)。

## 架构

```
fcitx5 (UI/候选窗)
  └─ fcitx5-moqi.so（本仓库，addon）
       ├─ enginecore      ← DaemonEngine.cpp 热路径子集（数字/空格重映射、
       │                    箭头回退、raw 跟踪、rerank 流水线）
       ├─ moqi_rime_linux ← RimeCore.cpp 加载器契约的 Linux 实现
       │                    （dlopen 随包 librime.so，可选导出降级）
       ├─ moqi-engine-core ← 静态库 submodule（候选重排 / 短窗连贯 / 错字记忆，
       │                    与 moqi-im-windows / moqi-daemon 共享同一份调优参数）
       └─ librime.so      ← jidzhang/librime fork 构建（含 octagram+lua 插件）
```

引擎核心不在本仓库：重排 / 连贯 / 错字记忆来自 [`moqi-engine-core`](https://github.com/jidzhang/moqi-engine-core)
（`extern/moqi-engine-core` submodule），Windows / Linux 两个前端共享同一份代码与调优参数。

## 构建

依赖（源码 submodule 优先）：

| 依赖 | 来源 | 说明 |
|---|---|---|
| fcitx5 dev | apt `libfcitx5core-dev`（5.0.21，UOS/Deepin 20 源） | 唯一系统包 |
| boost ≥1.83 | 源码构建（GitHub release tarball） | 只需 regex 静态库 |
| librime fork | `jidzhang/librime`（master） | `make -f deps.mk` 先编 vendor 依赖 |
| octagram/lua | 放入 `librime/plugins/{octagram,lua}` 合并构建 | 白霜必需 |
| jsoncpp | `extern/jsoncpp` submodule（`jidzhang/jsoncpp`） | add_subdirectory |
| engine-core | `extern/moqi-engine-core` submodule | 静态库 |
| 白霜数据 | `gaboolic/rime-frost`（上游保留） | 作为 rime shared_data_dir |

```bash
# 1. boost 1.83（仅 regex 静态库）
curl -fLO https://github.com/boostorg/boost/releases/download/boost-1.83.0/boost-1.83.0.tar.gz
tar xf boost-1.83.0.tar.gz && cd boost-1.83.0
./bootstrap.sh --with-libraries=regex --prefix=$PWD/../boost-install
./b2 --with-regex link=static threading=multi -j4 --prefix=$PWD/../boost-install install

# 2. librime fork（vendor 依赖 + octagram + lua 合并进单个 librime.so）
cd ../librime
make -f deps.mk leveldb marisa-trie opencc yaml-cpp
cp -r ../librime-octagram plugins/octagram    # 已克隆
# plugins/lua: git clone --depth 1 https://github.com/hchunhui/librime-lua.git plugins/lua
#   && (cd plugins/lua && bash action-install.sh)   # 拉 thirdparty/lua5.4
cmake . -B build -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_MERGED_PLUGINS=ON -DENABLE_EXTERNAL_PLUGINS=OFF -DBUILD_TEST=OFF \
  -DBoost_NO_BOOST_CMAKE=TRUE -DBOOST_ROOT=/path/to/boost-install \
  -DBoost_USE_STATIC_LIBS=ON
cmake --build build -j4
# 产物：build/lib/librime.so（含 default/lua/octagram 模块）

# 3. 本插件
cd ../moqi-im-fcitx
cmake -S . -B build \
  -DMOQI_RIME_LIB_BUILD=../librime/build/lib/librime.so \
  -DMOQI_RIME_DATA_BUILD=../rime-frost
cmake --build build

# 4. 安装（开发机直装测试）
sudo cmake --install build
```

## 运行时数据布局

| 目录 | 用途 | dev | deb 落位 |
|---|---|---|---|
| shared_data_dir | 白霜方案+词库+zh-bigram.tsv | `$MOQI_RIME_DATA` / 构建期路径 | `/usr/share/moqi-im/rime` |
| user_data_dir | Rime 用户目录（一次部署） | `~/.local/share/moqi-im/rime` | 同左 |
| librime.so | 引擎动态库 | `$MOQI_RIME_LIB` / 构建期路径 | `/usr/lib/moqi-im/librime.so` |

`default.custom.yaml`（用户目录）限启 `rime_frost` 单方案加速首部署。
librime 搜索顺序：`$MOQI_RIME_LIB` → 构建期路径 → `/usr/lib/moqi-im/librime.so`
→ 系统路径（与 Windows 版"随包 rime.dll 优先"一致）。

## lite 档（发行形态，与 Windows lite 同口径）

- **无预编译词库**（首跑现场编译，约数分钟）
- **无 gram**：整句效果弱化；想要整句效果，把 `.gram` 放入
  `~/.local/share/moqi-im/rime/` 即自动启用（同 Windows 档升级路径）
- 剔除清单对齐 `moqi-ime/scripts/build.ps1`（2026-11-08 审计版）：
  `others/`、内置 gram、android/patches/calibration、死 schema×6；
  保留 `radical_pinyin`/`rime_frost_aux`/`cangjie5`/`stroke`/`luna_pinyin`
  （拆字反查/辅码/音形依赖，不可删）
- 产物：`moqi-im-fcitx_0.1.0_amd64.deb` ≈ 31MB
- rerank 大表 `zh-bigram.tsv`（3.3MB）随包，落位 = shared_data_dir 根

## 与 Windows 版的语义对齐清单

- 数字/空格"显示序→引擎序"重映射（LocalRerank 重排后选词不错位）
- 箭头高亮回退（引擎忽略 Up/Down 时前端自移）
- Return/Shift/CapsLock 消费回退
- raw input 跟踪（字母/撇号入串、退格弹出、空格/回车/数字快照、ESC 双清）
- TypoMemory 错字提顶（displayPerm 同步旋转，2026-11-02 修复语义保留）
- ContextualLift / BigramRerank / MixedPairRerank / CollocationRerank 四层
- 短窗连贯（8s 窗口、最近 2 条）
- 可选导出降级（HighlightCandidate/ChangePage 缺失时不崩）

Lite 剔除项（Windows 版 `-DMOQI_LITE` 同口径）：AI、云剪贴板、WebDAV、
剪贴板监听、置顶短语/超级简拼 overlay、数字直通（TSF 特有）、分号次选。

## 已知限制（v0.1）

- 候选 comment（编码提示）未显示（fcitx5 5.0.x CandidateWord 无 comment 槽）
- 翻页按钮走 Page_Up/Down 键路径（未用 changePage 可选导出）
- 托盘菜单/皮肤系统/配置 GUI 未做（fcitx5 原生 UI + 墨奇主题）
- 每 IC 独立 session，中英状态不跨应用同步

## 视觉规格（v0.1 冻结，2026-12-17 调优定稿）

主题 `data/themes/moqi/theme.conf`，配色取自 Windows 版
`MoqiCandidateWindow.cpp` 常量：

| 项 | 值 | 备注 |
|---|---|---|
| 候选窗背景 / 边框 | 白底 / `#969696` 1px | `kWindowBackground` / `kWindowBorder` |
| 首候选高亮 | `#c6ddf9` 蓝底黑字 | `kSelectedBackground`；`FullWidthHighlight=False` |
| 高亮块外扩 | Left/Right=12，Top=6，Bottom=7 | 左右贴线不压线，向下延伸到底边内侧 |
| 拼音串 | 仅下划线无背景，只显示在候选窗（不嵌入应用） | `Spacing=7` 分隔拼音串与候选 |
| 字体 | `Font=Noto Sans CJK SC 14` | ⚠ 字体必须写在 `conf/classicui.conf`（classicui 配置层），主题里的 `Font` 在 5.0.21 不生效 |
| 候选数 | `menu/page_size: 5` | `default.custom.yaml` |

⚠ **patch 覆写列表的教训**：`data/rime/rime_frost.custom.yaml`
覆写 `engine/translators` 时必须包含 `punct_translator`（rime 标点上屏
机制依赖，见文件头注释）——2026-12-17 曾因漏掉它导致所有标点滞留
组字串（punctuator 的 punctuation_is_translated 恒 false）。

lua 杂项 translator（数字/金额、计算器、日期、农历、Unicode）已按
用户要求剔除，纠错/自动大写等 lua 增强保留。
