#!/bin/bash
#
#	build-deb.sh —— 打包墨奇输入法 fcitx5 版 deb（对标搜狗 Linux 版形态）。
#
#	产物：moqi-im-fcitx_<ver>_<arch>.deb
#	内容：fcitx5 插件 + addon/inputmethod conf + 随包 librime.so + 白霜数据
#	依赖：libc6 libstdc++6 fcitx5（Deepin 20.9 / UOS 20 基线，GCC 8 构建）
#
#	注意：词库不预编译（首部署现场编译，约数分钟——同 Windows lite 档
#	思路；后续版本可带 build/ 预编译产物，同 Windows 标准档）。
#
set -e
cd "$(dirname "$0")"

VERSION=$(grep -oE '[0-9]+\.[0-9]+\.[0-9]+' <<< "$(grep '^project(' CMakeLists.txt | head -1)")
ARCH=$(dpkg --print-architecture)
PKG=moqi-im-fcitx_${VERSION}_${ARCH}
STAGE=/tmp/${PKG}

BUILD=${BUILD:-/home/dev/github/moqi-im-fcitx/build}
RIME_LIB=${RIME_LIB:-/home/dev/github/librime/build-linux/lib/librime.so}
RIME_DATA=${RIME_DATA:-/home/dev/github/rime-frost}

# submodule（moqi-engine-core / jsoncpp）必须就位，否则 cmake 报错不直观。
if [ ! -f extern/moqi-engine-core/CMakeLists.txt ] || [ ! -f extern/jsoncpp/CMakeLists.txt ]; then
  echo "==> 初始化 submodule" >&2
  git submodule update --init --recursive
fi

echo "==> 组装目录 $PKG"
rm -rf $STAGE
mkdir -p $STAGE/DEBIAN \
         $STAGE/usr/lib/x86_64-linux-gnu/fcitx5 \
         $STAGE/usr/share/fcitx5/addon \
         $STAGE/usr/share/fcitx5/inputmethod \
         $STAGE/usr/lib/moqi-im \
         $STAGE/usr/share/moqi-im

# ---- deb 专用插件构建：宏指向 deb 的落位路径（非开发机路径）----
# 系统级 fcitx5 无 MOQI_RIME_* 环境变量，插件运行时靠这些烘焙路径找数据。
cmake -S . -B build-deb \
  -DMOQI_RIME_LIB_BUILD=/usr/lib/moqi-im/librime.so \
  -DMOQI_RIME_DATA_BUILD=/usr/share/moqi-im/rime > /tmp/moqi-deb-cmake.log 2>&1
cmake --build build-deb --target fcitx5-moqi >> /tmp/moqi-deb-cmake.log 2>&1
cp build-deb/libfcitx5-moqi.so $STAGE/usr/lib/x86_64-linux-gnu/fcitx5/
mkdir -p $STAGE/usr/share/fcitx5/themes/moqi $STAGE/usr/lib/moqi-im
cp data/themes/moqi/theme.conf $STAGE/usr/share/fcitx5/themes/moqi/theme.conf
mkdir -p $STAGE/usr/share/icons/hicolor/32x32/apps
cp data/icons/moqi.png $STAGE/usr/share/icons/hicolor/32x32/apps/moqi.png
sed "s/@MOQI_VERSION@/$VERSION/" data/moqi.conf.in > $STAGE/usr/share/fcitx5/addon/moqi.conf
sed "s/@MOQI_VERSION@/$VERSION/" data/moqi-inputmethod.conf.in > $STAGE/usr/share/fcitx5/inputmethod/moqi.conf
cp $RIME_LIB $STAGE/usr/lib/moqi-im/librime.so
# ---- 数据 staging：对齐 moqi-ime/scripts/build.ps1 发货剔除清单 ----
# rime-frost 为根布局（方案/词典在根，无 data/），对应 Windows 包里
# input_methods/rime/data/。tsv 落根目录 = RerankData 读取路径。
mkdir -p $STAGE/etc/xdg/fcitx5/conf
printf 'Theme=moqi\nFullWidthHighlight=False\nFont=Noto Sans CJK SC 14\n' > $STAGE/etc/xdg/fcitx5/conf/classicui.conf
cp -r $RIME_DATA $STAGE/usr/share/moqi-im/rime
RIME=$STAGE/usr/share/moqi-im/rime
rm -rf $RIME/.github $RIME/.git $RIME/README.md $RIME/LICENSE $RIME/others               # 96MB 文档图片/参考表
# 整句 grammar 模型：自训 lite 版（1.1MB）替换上游稀疏版（7.3MB）。无头驱动 A/B
# 实测（2026-12-19）：lite 能过滤垃圾组句（如"现在事件不造"），上游版无此效果；
# 上游注释"几乎不起作用"描述的是其自身模型，不适用于高质量语料训练的模型。
# octagram 运行时从用户目录加载，postinst 负责播种到用户目录。
GRAM=${GRAM:-/home/dev/github/zh-moqi-lite.gram}
rm -f $RIME/zh-moqi.gram            # 移除上游稀疏版（模型改由配置指定 zh-moqi-lite）
cp "$GRAM" $RIME/zh-moqi-lite.gram  # 模型以原名随包，grammar/language 指向它
rm -f  $RIME/zh-bigram.tsv
mkdir -p $RIME/data
cp /home/dev/github/moqi-ime/input_methods/rime/zh-bigram.tsv $RIME/zh-bigram.tsv
cp data/rime/rime_frost.custom.yaml $RIME/rime_frost.custom.yaml
cp data/rime/lua/shift_commit.lua $RIME/lua/shift_commit.lua
mkdir -p $STAGE/etc/xdg/fcitx5
cp data/fcitx5/config $STAGE/etc/xdg/fcitx5/config
cat > $RIME/default.custom.yaml << 'EOF'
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
  cp data/rime/rime_frost.custom.yaml $RIME/$DP.custom.yaml
done
# 死 schema（无引用者；radical_pinyin/rime_frost_aux/cangjie5/stroke/luna_pinyin
# 不可删——拆字反查/辅码/音形依赖，见 build.ps1 审计注释）
rm -f $RIME/bopomofo.schema.yaml $RIME/bopomofo_express.schema.yaml \
      $RIME/bopomofo_tw.schema.yaml $RIME/cangjie5_express.schema.yaml \
      $RIME/rime_frost_double_pinyin_abc.schema.yaml \
      $RIME/rime_frost_double_pinyin_ziguang.schema.yaml

# GB18030-2022 覆盖词典移出 import_tables（上游标注“按需启用”却默认启用）。
# 它给生僻字登记非普通话音节（如 𫸴 U+2BB34 读 "fe"，weight 0）——“fe” 精确
# 命中该音节后吞掉 fei 补全，生僻字成为首候选；候选窗字体无 Ext-E 字形时
# 显示为方块（2026-12-19 用户反馈，无头驱动实测确认）。删词典一次性解决
# 整类劫持；生僻字仍可拆字反查输入。
sed -i '/cn_dicts\/GB18030-2022/d' $RIME/rime_frost.dict.yaml

# ---- 预编译词库（标准档：安装即可用，无首跑编译，对齐 Windows 标准档）----
# 打包期无头部署一次，产物收进 deb 的 /usr/share/moqi-im/rime/build/。
# 运行期 librime 资源解析器在用户 build 缺失时自动回退该目录
#（service.cc: fallback_root_path = prebuilt_data_dir），首键即用。
echo "==> 预编译词库（约 3~5 分钟）"
PREBUILT_TMP=$(mktemp -d)
g++ -std=c++17 tests/rime_deploy_tool.cpp src/enginecore.cpp \
    extern/moqi-engine-core/src/LocalRerank.cpp \
    -I src -I extern/moqi-engine-core/include -I extern/jsoncpp/include \
    -I /home/dev/github/librime/src extern/jsoncpp/src/lib_json/*.cpp \
    -lpthread -ldl -o /tmp/rime_deploy_tool
/tmp/rime_deploy_tool "$RIME_LIB" "$RIME" "$PREBUILT_TMP"
mkdir -p $RIME/build
cp -a $PREBUILT_TMP/build/. $RIME/build/
rm -rf $PREBUILT_TMP /tmp/rime_deploy_tool

cat > $STAGE/DEBIAN/control << EOF
Package: moqi-im-fcitx
Version: $VERSION
Architecture: $ARCH
Maintainer: Moqi Team <moqi@example.com>
Depends: libc6 (>= 2.28), libstdc++6 (>= 8), fcitx5 (>= 5.0), im-config
Provides: input-method
Section: utils
Priority: optional
Description: Moqi Input Method for fcitx5 (librime-based, baishuang pinyin)
 墨奇输入法 fcitx5 版：白霜拼音方案、四层候选重排、错字记忆、
 短窗连贯。引擎（librime fork）随包发布，独立于系统 librime。
EOF

cat > $STAGE/DEBIAN/postinst << 'EOF'
#!/bin/sh
set -e
# ---- 自动切换默认输入法框架到 fcitx5（搜狗同款体验）----
# 1) 系统级会话启动链：所有用户注销重登后由 im-launch 启动 fcitx5
if command -v im-config > /dev/null 2>&1 && [ "$(id -u)" = "0" ]; then
    im-config -n fcitx5 > /dev/null 2>&1 || \
        printf "run_im fcitx5\n" > /etc/X11/xinit/xinputrc
fi
# 2) 新用户默认输入法列表含 moqi（系统级 profile，用户 ~/.config 可覆盖）
if [ -d /etc/xdg ]; then
    mkdir -p /etc/xdg/fcitx5
    cat > /etc/xdg/fcitx5/profile << 'PROFILE'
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
PROFILE
fi
# 3) 当前执行安装的桌面用户：个人 profile + xinputrc 立即就位
if [ -n "$SUDO_USER" ] && [ "$SUDO_USER" != "root" ]; then
    USERHOME=$(getent passwd "$SUDO_USER" | cut -d: -f6)
    if [ -n "$USERHOME" ] && [ -d "$USERHOME" ]; then
        if [ -d /etc/xdg/fcitx5 ]; then
            mkdir -p "$USERHOME/.config/fcitx5"
            cp /etc/xdg/fcitx5/profile "$USERHOME/.config/fcitx5/profile"
            chown "$SUDO_USER":"$SUDO_USER" "$USERHOME/.config/fcitx5/profile" 2>/dev/null || true
        fi
        printf "run_im fcitx5\n" > "$USERHOME/.xinputrc"
        chown "$SUDO_USER":"$SUDO_USER" "$USERHOME/.xinputrc" 2>/dev/null || true
    fi
fi
# ---- 预编译词库部署到当前用户目录（标准档：安装即可用）----
# 覆盖式拷贝：升级时旧 build 产物与新词典源不一致会触发首键重编，
# 这里直接刷成 deb 内置的预编译产物，升级同样免编译。userdb（用户
# 词频）在另一目录，不受影响。
if [ -n "$SUDO_USER" ] && [ "$SUDO_USER" != "root" ]; then
    USERHOME=$(getent passwd "$SUDO_USER" | cut -d: -f6)
    if [ -n "$USERHOME" ] && [ -d "$USERHOME" ] && [ -d /usr/share/moqi-im/rime/build ]; then
        mkdir -p "$USERHOME/.local/share/moqi-im/rime"
        # 用户目录的 rime 配置必须同步刷新：librime 部署时用户目录的
        # *.custom.yaml 优先级高于系统目录，旧版残留（如指向已移除模型
        # zh-moqi 的 grammar/language）会覆盖 deb 的预编译 schema 并触发
        # 重新部署——引擎加载失败、按键漏出（2026-12-19 升级实测）。
        # 这些是本包管理的文件，覆盖即正确语义；用户词典 userdb 不在此列。
        for f in rime_frost.custom.yaml default.custom.yaml \
                 rime_frost_double_pinyin.custom.yaml rime_frost_double_pinyin_flypy.custom.yaml \
                 rime_frost_double_pinyin_mspy.custom.yaml rime_frost_double_pinyin_sogou.custom.yaml; do
            [ -f "/usr/share/moqi-im/rime/$f" ] && cp "/usr/share/moqi-im/rime/$f" "$USERHOME/.local/share/moqi-im/rime/$f" 2>/dev/null || true
        done
        cp -a /usr/share/moqi-im/rime/build "$USERHOME/.local/share/moqi-im/rime/" 2>/dev/null || true
        cp /usr/share/moqi-im/rime/zh-moqi-lite.gram "$USERHOME/.local/share/moqi-im/rime/" 2>/dev/null || true
        chown -R "$SUDO_USER":"$SUDO_USER" "$USERHOME/.local/share/moqi-im/rime/build" \
             "$USERHOME/.local/share/moqi-im/rime/zh-moqi-lite.gram" \
             "$USERHOME/.local/share/moqi-im/rime/"*.custom.yaml 2>/dev/null || true
    fi
fi
# ---- 重启正在运行的 fcitx5（必须）：dpkg 只换了磁盘上的 .so 与数据，
# 安装前已在运行的旧进程仍用内存里的旧插件跑在新数据上——引擎异常、
# 按键直接漏进编辑器（2026-12-19 实测：装完立刻打字拼音串上屏）。
# 以桌面用户身份重启（不用 -r，避免重置用户配置）。
if [ -n "$SUDO_USER" ] && [ "$SUDO_USER" != "root" ]; then
    pkill -x fcitx5 2>/dev/null || true
    sleep 1
    # DISPLAY 从用户进程环境里取（postinst 跑在 root 环境，通常为空）。
    UDISPLAY=$(cat /proc/$(pgrep -u "$SUDO_USER" -x dde-desktop 2>/dev/null | head -1)/environ 2>/dev/null | tr '\0' '\n' | grep '^DISPLAY=' | cut -d= -f2)
    [ -z "$UDISPLAY" ] && UDISPLAY=":0"
    if command -v sudo >/dev/null 2>&1; then
        sudo -u "$SUDO_USER" env DISPLAY="$UDISPLAY" XDG_RUNTIME_DIR="/run/user/$(id -u "$SUDO_USER")" \
            DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$(id -u "$SUDO_USER")/bus" \
            fcitx5 -d >/dev/null 2>&1 || true
    fi
fi
echo "moqi-im: 默认输入法框架已切换为 fcitx5。"
echo "moqi-im: 请【注销并重新登录】使 fcitx5 成为会话输入法，然后即可使用墨奇拼音。"
echo "moqi-im: 整句增强：将 .gram 文件放入 ~/.local/share/moqi-im/rime/ 即自动启用。"
EOF

cat > $STAGE/DEBIAN/prerm << 'EOF'
#!/bin/sh
# 卸载不清理用户词库（~/.local/share/moqi-im）——与 Windows 版卸载行为一致
exit 0
EOF

chmod 755 $STAGE/DEBIAN/postinst $STAGE/DEBIAN/prerm

echo "==> dpkg-deb 打包"
dpkg-deb --build --root-owner-group $STAGE .
rm -rf $STAGE

echo "==> 产物:"
ls -lh moqi-im-fcitx_${VERSION}_${ARCH}.deb
echo "安装：sudo dpkg -i moqi-im-fcitx_${VERSION}_${ARCH}.deb"
echo "目标系统：Deepin 20.9 / UOS 20（fcitx5 5.0.21 源可用）/ UOS V23（需按 5.1.x 重编插件）"
