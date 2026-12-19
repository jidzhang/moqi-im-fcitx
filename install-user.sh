#!/bin/bash
# 墨奇输入法 fcitx5 版 —— 用户级安装（Deepin 20.9 / UOS 20）
# 用 fcitx5 的环境变量机制实现无 root 安装：
#   FCITX_DATA_DIRS  → conf 扫描（addon/ + inputmethod/）
#   FCITX_ADDON_DIRS → .so 库搜索
#   MOQI_RIME_LIB    → librime.so 位置
#   MOQI_RIME_DATA   → 白霜数据
set -e

PREFIX=$HOME/.local
APPDATA_DIR=$HOME/.local/lib/moqi-im   # 程序数据（对齐 Windows 安装目录 vs %APPDATA% 分离）
BUILD=/home/dev/github/moqi-im-fcitx/build
RIME_DATA=/home/dev/github/rime-frost
RIME_LIB=/home/dev/github/librime/build-linux/lib/librime.so

# 1) fcitx5 插件 + conf
mkdir -p $PREFIX/lib/fcitx5 $PREFIX/share/fcitx5/addon $PREFIX/share/fcitx5/inputmethod $PREFIX/share/fcitx5/themes/moqi $HOME/.local/share/fcitx5/themes/moqi $HOME/.config/fcitx5/conf
cp $BUILD/libfcitx5-moqi.so $PREFIX/lib/fcitx5/
sed 's/@MOQI_VERSION@/0.1.0/' /home/dev/github/moqi-im-fcitx/data/moqi.conf.in > $PREFIX/share/fcitx5/addon/moqi.conf
sed 's/@MOQI_VERSION@/0.1.0/' /home/dev/github/moqi-im-fcitx/data/moqi-inputmethod.conf.in > $PREFIX/share/fcitx5/inputmethod/moqi.conf
cp /home/dev/github/moqi-im-fcitx/data/themes/moqi/theme.conf $PREFIX/share/fcitx5/themes/moqi/theme.conf
cp /home/dev/github/moqi-im-fcitx/data/themes/moqi/theme.conf $HOME/.local/share/fcitx5/themes/moqi/theme.conf
mkdir -p $HOME/.local/share/icons/hicolor/32x32/apps
cp /home/dev/github/moqi-im-fcitx/data/icons/moqi.png $HOME/.local/share/icons/hicolor/32x32/apps/moqi.png
printf 'Theme=moqi\nFullWidthHighlight=False\nFont=Noto Sans CJK SC 14\n' > $HOME/.config/fcitx5/conf/classicui.conf

# 2) 引擎与数据（用户目录，不污染系统）
# lite 口径（对齐 Windows lite 档）：无预编译词库（首跑现场编译）、
# 整句 grammar 模型：自训 lite 版（1.1MB），实测能过滤垃圾组句而上游
# 7.3MB 版无此效果（无头驱动 A/B，2026-12-19）——随安装部署到用户目录。
# 换模型：重新训练后替换 /home/dev/github/zh-moqi-lite.gram 即可。
GRAM=${GRAM:-/home/dev/github/zh-moqi-lite.gram}
mkdir -p $APPDATA_DIR
cp $RIME_LIB $APPDATA_DIR/librime.so
if [ ! -f $APPDATA_DIR/rime/rime_frost.schema.yaml ]; then
  rm -rf $APPDATA_DIR/rime
  cp -r $RIME_DATA $APPDATA_DIR/rime
  rm -rf $APPDATA_DIR/rime/.github $APPDATA_DIR/rime/others
fi
rm -f $APPDATA_DIR/rime/zh-moqi.gram   # 移除上游稀疏版（rime-frost 自带）
cp "$GRAM" $APPDATA_DIR/rime/zh-moqi-lite.gram
# lua 脚本强制补齐（librime-lua autoload 搜索 <shared_data_dir>/lua/）
[ -d $APPDATA_DIR/rime/lua ] || cp -r $RIME_DATA/lua $APPDATA_DIR/rime/lua
# rerank 大表（LocalRerank 读 $MOQI_RIME_DATA/zh-bigram.tsv）
cp /home/dev/github/moqi-ime/input_methods/rime/zh-bigram.tsv $APPDATA_DIR/rime/zh-bigram.tsv
cp /home/dev/github/moqi-im-fcitx/data/rime/rime_frost.custom.yaml $APPDATA_DIR/rime/rime_frost.custom.yaml
cp /home/dev/github/moqi-im-fcitx/data/rime/lua/shift_commit.lua $APPDATA_DIR/rime/lua/shift_commit.lua
# GB18030-2022 覆盖词典移出 import_tables（详见 build-deb.sh 同名 sed 注释）:
# 生僻字登记非普通话音节（𫸴 U+2BB34 读 "fe"）会精确命中并吞掉 fei 补全，
# 且候选窗字体无 Ext-E 字形时显示为方块（2026-12-19 用户反馈）。
sed -i '/cn_dicts\/GB18030-2022/d' $APPDATA_DIR/rime/rime_frost.dict.yaml
# octagram 运行时从用户目录加载 gram
mkdir -p $HOME/.local/share/moqi-im/rime
cp "$GRAM" $HOME/.local/share/moqi-im/rime/zh-moqi-lite.gram
mkdir -p $HOME/.config/fcitx5
cp /home/dev/github/moqi-im-fcitx/data/fcitx5/config $HOME/.config/fcitx5/config

# 3) fcitx5 profile：默认输入法 moqi
mkdir -p $HOME/.config/fcitx5
cat > $HOME/.local/share/moqi-im/rime/default.custom.yaml << 'EOF'
patch:
  schema_list:
    - schema: rime_frost             # 全拼（默认）
    - schema: rime_frost_double_pinyin        # 双拼·自然码
    - schema: rime_frost_double_pinyin_flypy  # 双拼·小鹤
    - schema: rime_frost_double_pinyin_mspy   # 双拼·微软
    - schema: rime_frost_double_pinyin_sogou  # 双拼·搜狗
    - schema: rime_frost_wubi86               # 五笔86
  menu/page_size: 5
EOF
# 双拼方案与全拼共享 engine/词典（同一份补丁适用；Control+grave 选单切换）
for DP in rime_frost_double_pinyin rime_frost_double_pinyin_flypy \
          rime_frost_double_pinyin_mspy rime_frost_double_pinyin_sogou; do
  cp /home/dev/github/moqi-im-fcitx/data/rime/rime_frost.custom.yaml $APPDATA_DIR/rime/$DP.custom.yaml
done
cat > $HOME/.config/fcitx5/profile << 'EOF'
[Groups/0]
Name=Default
Default Layout=us
DefaultIM=moqi

[Groups/0/Items/0]
Name=keyboard-us
Layout=

[Groups/0/Items/1]
Name=moqi

[GroupOrder]
0=Default
EOF

# 4) 启动包装脚本（fcitx5 需要这些环境变量才认用户级安装）
cat > $PREFIX/bin/start-moqi-fcitx5 << EOF
#!/bin/bash
export FCITX_DATA_DIRS="$PREFIX/share:/usr/share"
# 用户目录必须排在系统目录前：addonloader 对同名库 locateAll 按目录顺序逐个尝试，
# 先加载成功者胜（fcitx5 addonloader.cpp）。排后则用户级 .so 永远被 deb 版覆盖。
export FCITX_ADDON_DIRS="$PREFIX/lib/fcitx5:/usr/lib/x86_64-linux-gnu/fcitx5"
export MOQI_RIME_LIB="$APPDATA_DIR/librime.so"
export MOQI_RIME_DATA="$APPDATA_DIR/rime"
export MOQI_RIME_LIB_PATH_UNUSED=1
export QT_IM_MODULE=fcitx5
export GTK_IM_MODULE=fcitx5
export XMODIFIERS=@im=fcitx5
pkill -f "/usr/bin/fcitx5" 2>/dev/null
sleep 1
exec fcitx5 --disable=fcitx4frontend,xim "\$@"
EOF
chmod +x $PREFIX/bin/start-moqi-fcitx5

echo "安装完成。启动测试："
echo "  \$HOME/.local/bin/start-moqi-fcitx5 -d   （首次部署需编译词库数分钟）"
echo "  然后打开 deepin-editor 输入 nihong 查看候选"
