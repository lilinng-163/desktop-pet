# 桌宠 · 全局按键与鼠标映射

一个 Windows 桌面宠物程序，本体是一只会在桌面上走动、眨眼、跟着你的鼠标看的猫；
真正的功能是它同时是一个**全局按键 / 鼠标重映射工具** —— 按下一个键或鼠标键，
由它替你发送另一个按键、组合键或鼠标动作。

用 **Qt 6 + C++17 + Win32 底层钩子** 写成，不依赖任何图片资源（整只猫是 `QPainter`
程序化画出来的）。

![桌宠](docs/screenshot.png)

---

## 1. 功能

### 1.1 按键 / 鼠标映射（核心）

在**所有程序里全局生效**，规则按从上到下的顺序匹配，命中第一条即停止。

| 触发（你按下） | 支持 |
| --- | --- |
| 键盘按键 | 任意键，可要求同时按住 Ctrl / Alt / Shift / Win |
| 鼠标按键 | 左键、右键、中键、侧键 1、侧键 2，同样可叠加修饰键 |
| 鼠标滚轮 | 向上 / 向下，可叠加修饰键 |

| 动作（宠物替你做） | 参数 |
| --- | --- |
| 发送按键 | 目标键 + 可叠加 Ctrl / Alt / Shift / Win |
| 鼠标点击 | 左/右/中/侧键，1–20 次（比如「中键 → 双击左键」） |
| 鼠标移动 | 相对位移 dx / dy |
| 鼠标滚轮 | 方向 + 格数 |

每条规则还带两个开关：

* **启用** —— 临时关掉某条规则而不删掉它；
* **拦截原始事件** —— 打开后，你按下的那个键不会传给上层程序（真正的「改键」）；
  关掉则是「你按键 + 宠物额外补一个动作」。
  被拦截的键，它的**抬起事件也会一起拦截**，不会漏一个孤立的 key-up 给当前窗口。

菜单里还有一个**映射总开关**，一键暂停全部映射。

### 1.2 内置的默认规则

装好即可用，不需要先配置：

| 触发 | 动作 | 说明 |
| --- | --- | --- |
| `CapsLock` | `Esc` | 最经典的改键 |
| 鼠标中键 | 双击左键 | 纯鼠标映射示例 |
| 鼠标侧键 1 | `Ctrl+C` | 复制 |
| 鼠标侧键 2 | `Ctrl+V` | 粘贴 |
| `Ctrl` + 滚轮向上 | 滚轮上 3 格 | 默认**关闭**，是个口味问题 |

### 1.3 桌宠本体

* 无边框、逐像素透明、始终置顶、不进任务栏、**永不抢焦点**（这点对桌宠很重要，
  否则你点它一下，正在打字的窗口就失焦了）；
* 会自己沿着屏幕底部慢慢走动，走累了就站着，长时间没人理就睡着（冒 `z z z`）；
* 瞳孔跟着真实鼠标指针转；
* 左键拖动可以搬走，单击是「摸摸它」，双击会吓一跳；
* 右键菜单 + 托盘图标（同一个菜单对象，不会不同步）；
* 三种大小（小 / 中 / 大）；
* **鼠标穿透**模式：开启后点击直接落到下层的窗口上，宠物变成纯装饰
  （此时从托盘图标操作）；
* 映射规则命中时，宠物会跳一下并冒出气泡告诉你「什么 → 什么」。

---

## 2. 编译

### 2.1 依赖

| 组件 | 本机路径 | 版本 |
| --- | --- | --- |
| Qt | `D:\lib\Qt\6.11.1\mingw_64` | 6.11.1 |
| MinGW-w64 | `D:\lib\Qt\Tools\mingw1310_64` | GCC 13.1.0 |
| CMake | `C:\CMakev4.3\bin\cmake.exe` | 4.3 |
| Ninja | `E:\MinGW\w64devkit\bin\ninja.exe` | — |

工具不在这些位置时，用环境变量覆盖：`QT_ROOT` / `MINGW_BIN` / `CMAKE_BIN` / `NINJA_BIN`。

### 2.2 一键构建

```bash
./build.sh --deploy --run      # Git Bash
build.bat --deploy --run       # cmd.exe
```

只构建：`./build.sh`。清理重建：`./build.sh --clean`。

产物在 `build/bin/DesktopPet.exe`；加 `--deploy` 会把 Qt 运行时 DLL 拷到它旁边，
之后直接双击 exe 就能跑。

### 2.3 为什么构建脚本要绕一个 junction

本项目目录名带中文（`桌宠`）。CMake 的自动 moc 步骤
（`cmake -E cmake_autogen`）是**按 Windows ANSI 代码页**把路径交给 `moc.exe` 的，
中文路径会在这一环被重新编码成乱码，报：

```
moc: Cannot create E:/demo/<乱码>/build/.../moc_PetWindow.cpp. Error: No such file or directory
```

Ninja 和 GCC 本身处理 UTF-8 路径没问题，坏只坏在 `cmake -E cmake_autogen` 调 moc 这一步。
所以脚本会建一个 ASCII 的目录联接（junction，不需要管理员权限，也不复制任何文件）：

```
E:\demo\desktop-pet  --Junction-->  E:\demo\桌宠
```

然后从联接路径构建。如果你的检出路径本身就是纯 ASCII，脚本会自动跳过这一步。

想手动构建的话：

```bash
cmd //c "mklink /J E:\demo\desktop-pet E:\demo\桌宠"
cd /e/demo/desktop-pet
C:/CMakev4.3/bin/cmake -S . -B build -G Ninja \
    -DCMAKE_MAKE_PROGRAM=E:/MinGW/w64devkit/bin/ninja.exe \
    -DCMAKE_PREFIX_PATH=D:/lib/Qt/6.11.1/mingw_64 \
    -DCMAKE_CXX_COMPILER=D:/lib/Qt/Tools/mingw1310_64/bin/g++.exe \
    -DCMAKE_BUILD_TYPE=Release
C:/CMakev4.3/bin/cmake --build build
```

### 2.4 自检

GUI 程序没有控制台，所以内置了一个自检入口：

```bash
build/bin/DesktopPet.exe --selftest
```

会打印并写出（`%LOCALAPPDATA%\DesktopPet\DesktopPet\selftest.log`）四组检查：

1. 键名表往返（`vkName` / `vkFromName`）；
2. 规则 JSON 往返（存盘再读回来要一致）；
3. **规则匹配语义** —— 17 项，覆盖触发、拦截、抬起也拦截、修饰键精确匹配、
  鼠标按键、滚轮方向、禁用/暂停；
4. `SendInput` 是否被系统接受（进程被策略或完整性级别挡住时，这一步会失败）。

全部通过时退出码为 0。

---

## 3. 使用

启动后宠物出现在主屏右下角，托盘里出现一个猫头图标。

* **左键拖动** 搬走宠物（位置会记住）；**单击**摸摸它；**双击**吓它一跳
* **右键宠物** 或 **右键托盘图标** 打开同一个菜单
* **编辑映射规则…** 打开规则表：

  * 表格列出「启用 / 名称 / 触发 / 动作」，双击一行即可编辑；
  * 「添加…」新建规则：先选触发类型，按提示「点击后按下键盘按键」直接按键捕获
    （捕获时按 `Esc` 取消）；
  * 编辑规则对话框会挡住无效规则（比如没设触发键、发送键为空、位移全 0），
    不会让它进到引擎里变成一个「吞掉按键却什么也不做」的规则。

> 打开规则编辑器时映射会被自动暂停，否则你没法输入想要配置的那些键。

配置文件在 `%LOCALAPPDATA%\DesktopPet\DesktopPet\config.json`，
规则、位置、大小、各开关都存在里面；删掉它就会回到默认规则。
运行日志在同目录的 `runtime.log`。

---

## 4. 实现要点

### 4.1 文件结构

```
src/
  main.cpp            入口、--selftest
  Win32Header.h       唯一引入 <windows.h> 的地方
  MappingRule.*       规则数据模型 + 键名表 + JSON 序列化
  InputSimulator.*    SendInput 封装（键盘 / 鼠标 / 滚轮）
  MappingEngine.*     规则匹配与动作分派（加锁，供钩子线程调用）
  InputHook.*         WH_KEYBOARD_LL / WH_MOUSE_LL 全局钩子线程
  PetRenderer.*       猫的绘制（纯 QPainter，无图片资源）
  PetWindow.*         无边框透明窗口、动画、托盘菜单、配置
  MappingDialog.*     规则表 + 规则编辑对话框 + 按键捕获按钮
```

### 4.2 三个值得说明的设计

**钩子跑在自己的线程上。**
`WH_KEYBOARD_LL` / `WH_MOUSE_LL` 是唯一不需要 DLL 就能在 exe 里装的钩子族 ——
Windows 把事件**投递到安装钩子的那个线程**去执行回调。所以这里有一个手工写
`GetMessage` 循环的 `QThread`，而**匹配规则和执行动作都在这个线程上直接完成**，
不绕道 UI 线程：既避免了低层钩子的超时（Windows 会悄悄摘掉太慢的钩子），
也让动作延迟不受主线程事件循环的影响。给 UI 的通知走队列信号，并且**限流到 30ms
一次**，再快的连按也不会把主线程的事件队列灌爆。

**靠注入标记区分「自己人」。**
规则「CapsLock → Esc」执行时会 `SendInput` 一个 Esc。这个 Esc 会再次经过我们自己的钩子 ——
如果不加判断，只要有人再给 Esc 配一条规则就会无限递归。
做法是检查 `KBDLLHOOKSTRUCT::flags` 里的 `LLKHF_INJECTED`（鼠标是 `LLMHF_INJECTED`），
凡是我们自己合成的事件一律直接放行。

**修饰键用精确匹配，并排除触发键自己。**
规则「`C` → `X`」（不要求修饰键）在按住 Ctrl 时**不应该**触发 —— 那是 Ctrl+C 的语义。
所以比较的是 `实际修饰键 == 规则要求的修饰键`，而不是「包含」。
同时，如果触发键本身就是修饰键（比如把 `Ctrl` 映射成别的），
要把这个键自己对应的那一位排除掉，否则 `GetAsyncKeyState` 在钩子回调里
已经报告 Ctrl 按下，规则永远匹配不上。

### 4.3 已知限制

* **只支持 Windows。** 钩子和 `SendInput` 都是 Win32 API。
* **无法注入到更高完整性级别的进程。** 以管理员身份运行的程序（任务管理器等）
  不会接受普通权限进程发来的 `SendInput`；宠物自己也以管理员运行时则没有这个限制。
* **UAC 安全桌面、锁屏界面收不到钩子**，这是 Windows 的有意设计。
* 全局钩子会被部分带内核级防护的游戏 / 反作弊拦下。

---

## 5. 许可

Qt 6 为 LGPLv3，本程序以动态链接方式使用它（`windeployqt` 拷贝的是 DLL），
自有代码可自行处置。
