# 桌宠 · 键鼠可视化

一只会跟随键盘和鼠标动作的 Windows 桌面小猫，适合直播、录屏和日常桌面装饰。

项目使用 **Qt 6、C++17 和 Win32 全局输入钩子**开发。猫咪、键盘、鼠标垫与动画均由
`QPainter` 实时绘制，不依赖外部贴图。

![桌宠预览](docs/screenshot.png)

## 功能

- 实时显示键盘按键、鼠标位置和鼠标按键状态
- 猫爪会移动到最后按下的可见按键，并带有平滑动画
- 瞳孔跟随系统光标，支持呼吸、眨眼和点击互动
- 三种可切换的键盘样式：
  - **游戏区**：WASD 及周围常用按键，同时保留鼠标区域
  - **主键区**：完整字母主键区，不显示方向键
  - **完整键盘**：主键区与方向键全部显示
- 四种可切换的猫咪配色主题：晴空蓝白（默认）、奶油橘猫、奶牛黑猫、樱花奶油
- 根据当前屏幕尺寸自动缩放，支持小 / 中 / 大三档
- 支持拖动位置、窗口置顶和鼠标穿透
- 全屏游戏或视频时可自动隐藏，编辑器与终端可继续显示
- 可选按键与鼠标映射功能，默认关闭
- 支持开机自动启动

键盘朝向猫咪，因此从观看者角度看是旋转 180° 的；这与猫咪坐在桌子对面打字的视角一致。

## 使用方法

启动 `DesktopPet.exe` 后，桌宠默认显示在主屏右下角，系统托盘会出现猫头图标。

| 操作 | 效果 |
| --- | --- |
| 输入键盘或操作鼠标 | 猫爪、键帽和鼠标同步响应 |
| 左键拖动桌宠 | 调整位置并自动保存 |
| 左键单击 | 猫咪开心 |
| 左键双击 | 猫咪受到惊吓 |
| 右键桌宠 | 打开设置菜单 |
| 右键托盘图标 | 打开同一个设置菜单 |

开启鼠标穿透后，请通过系统托盘图标打开菜单。

### 切换键盘样式

右键桌宠或托盘图标，进入 **键盘样式**，选择：

1. 游戏区（WASD + 鼠标）
2. 主键区（无方向键）
3. 完整键盘

选择结果会自动保存，下次启动时继续使用。

### 主要菜单项

- **显示桌宠**：显示或隐藏桌宠
- **键盘样式**：切换三种键盘布局
- **猫咪配色**：切换晴空蓝白、奶油橘猫、奶牛黑猫、樱花奶油主题
- **显示大小**：选择小、中、大尺寸
- **窗口置顶**：保持桌宠位于其他窗口上方
- **鼠标穿透**：让点击落到桌宠下方的窗口
- **全屏时自动隐藏**：在全屏游戏或视频中暂时隐藏
- **开机自动启动**：随 Windows 登录启动
- **启用按键 / 鼠标映射**：开启可选改键功能
- **编辑映射规则**：管理改键规则

## 可选改键功能

桌宠默认只显示输入，不会改变键盘和鼠标行为。只有主动开启 **启用按键 / 鼠标映射** 后，
映射规则才会生效。

支持的触发方式：

- 键盘按键，可组合 Ctrl / Alt / Shift / Win
- 鼠标左键、右键、中键和侧键
- 鼠标滚轮向上或向下

支持的动作：

- 发送键盘按键与组合键
- 执行鼠标点击
- 移动鼠标
- 模拟鼠标滚轮

每条规则可以独立启用、禁用，并可选择是否拦截原始输入。编辑器打开期间，映射会自动暂停。

## 构建

### 环境要求

- Windows 10 或 Windows 11
- Qt 6（MinGW 64 位）
- MinGW-w64
- CMake
- Ninja
- NSIS（仅制作安装程序时需要）

如果工具不在构建脚本的默认搜索位置，可以设置以下环境变量：

- `QT_ROOT`
- `MINGW_BIN`
- `CMAKE_BIN`
- `NINJA_BIN`

### Windows 命令提示符或 PowerShell

```bat
build.bat
build.bat --deploy
build.bat --deploy --run
```

### Git Bash

```bash
./build.sh
./build.sh --clean
./build.sh --deploy --run
```

构建产物位于：

```text
build/bin/DesktopPet.exe
```

`--deploy` 会把运行所需的 Qt DLL 与插件复制到程序目录，便于直接运行或分发。

### 制作安装程序

```bash
./package.sh
./package.sh --no-build
./package.sh --install
```

安装包输出到 `build/` 目录。安装后可通过 Windows“已安装的应用”或开始菜单卸载。

## 命令行工具

```bash
# 运行自检
build/bin/DesktopPet.exe --selftest

# 离屏渲染桌宠场景
build/bin/DesktopPet.exe --render preview.png

# 渲染指定按键和鼠标状态
build/bin/DesktopPet.exe --render preview.png --keys "W,A,S,D" --buttons "left"

# 选择键盘样式：wasd / left / full
build/bin/DesktopPet.exe --render preview.png --keyboard wasd

# 选择猫咪配色：blue / ginger / tuxedo / cream
build/bin/DesktopPet.exe --render preview.png --theme ginger

# 指定不透明背景色
build/bin/DesktopPet.exe --render preview.png --bg "#F4F7FB"

# 模拟归一化光标位置
build/bin/DesktopPet.exe --render preview.png --mouse "0.25,0.75"

# 渲染映射设置窗口
build/bin/DesktopPet.exe --render-settings settings.png

# 生成程序图标
build/bin/DesktopPet.exe --icon resources/desktop-pet.ico
```

`--keys` 接受逗号分隔的键名；`--buttons` 支持 `left`、`right`、`middle`、`x1` 和 `x2`。

## 配置与日志

用户配置和运行日志位于：

```text
%LOCALAPPDATA%\DesktopPet\DesktopPet\
```

主要文件：

- `config.json`：窗口位置、显示大小、键盘样式和映射规则
- `runtime.log`：运行日志
- `selftest.log`：最近一次自检结果

当屏幕分辨率、DPI 或显示器数量变化时，桌宠会重新计算尺寸，并将窗口保持在可见区域内。

## 项目结构

```text
src/
  main.cpp             程序入口与命令行工具
  KeyboardLayout.*     键盘布局数据
  PetRenderer.*        猫咪与桌面场景绘制
  PetWindow.*          窗口、动画、菜单与配置
  InputHook.*          键盘和鼠标全局钩子
  MappingEngine.*      映射规则匹配
  InputSimulator.*     输入模拟
  MappingDialog.*      映射规则编辑器
  ForegroundWatcher.*  前台窗口与全屏检测
  AutoStart.*          开机启动设置
resources/             图标与 Windows 资源
installer/             NSIS 安装脚本
```

## 平台说明

- 当前仅支持 Windows
- UAC 安全桌面与锁屏界面不会向普通应用提供全局输入事件
- 某些带反作弊或输入保护的程序可能限制全局钩子
- 改键功能受 Windows 进程权限级别限制

## 许可

Qt 6 以动态链接方式使用，遵循 Qt 对应的 LGPLv3 条款。
