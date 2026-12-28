# iOS 触屏键位映射

> 状态：已实施。Windows 可用 `wanzer.ForceTouchControls 1` 在 PIE 预览；iOS 真机 Cook / 打包仍在 Mac 上进行。  
> 范围：iPhone / iPad 触屏操作层。桌面键鼠 IMC 保持不变。  
> 启动地图：iOS 打包仍进入 `/Game/Maps/L_AR_DesktopSandbox`（`GameDefaultMap`）。

---

## 1. 目标

在保留现有桌面键鼠映射的前提下，为 iOS 补齐触屏操作，使桌面全套快捷键都能在真机上触发。

约束：

- 触屏与键鼠共用同一套 `IA_*` Enhanced Input 动作，不在业务回调里再写一套逻辑。
- 不把 `Touch1` 直接绑到 `IA_Navigate`。点按与长按共用同一根手指，必须等抬起或超时才能区分，否则一点就会先走出导航。
- `DefaultInput.ini` 保持 `bUseMouseForTouch=False`，避免触点与鼠标导航双发。
- 不启用默认虚拟摇杆。本作为点选导航，不是双摇杆移动。

---

## 2. 现状缺口

当前 IMC 只绑了键鼠，没有 `IMC_Wanzer_Touch`，也没有 `Touch1` / `Touch2` 映射。

| 缺口 | 说明 |
|---|---|
| 无触屏 IMC | `DA_Wanzer_InputConfig` 仅挂 Core / Locomotion / Combat / ARDebug / ObserverCamera |
| 指针查询依赖鼠标 | 导航、开火、瞄准走 `GetHitResultUnderCursor`；iOS 默认触点不会变成光标 |
| HUD 无触屏按钮 | 只有键位提示和 `T` 键指令框；指令提交依赖 Enter |

桌面键位仍由 [`tools/build_m2_input_assets.py`](../tools/build_m2_input_assets.py) 生成，运行时由 [`AWanzerARPlayerController`](../ue/Source/WanzerAR/Private/AR/WanzerARPlayerController.cpp) 挂载。

---

## 3. 方案

触屏不模拟整套虚拟键盘，而是把同一套 `IA_*` 接到两类输入上：

```mermaid
flowchart LR
  tap[SceneTap] --> gesture[TouchGesture]
  hold[SceneLongPress] --> gesture
  drag[LookPinchDrag] --> gesture
  buttons[OnScreenButtons] --> inject[InjectInputForAction]
  gesture --> actions[Existing_IA_Actions]
  inject --> actions
  actions --> pc[WanzerARPlayerController]
```

- **场景手势**：点按 = 左键导航，长按 = 右键锁朝向导航；FreeFly / Orbit 下单指拖动转向、双指捏合缩放。
- **屏幕按钮**：每个桌面快捷键对应一个中文按钮，按下后 `InjectInputForAction` 注入现有 InputAction。
- **按住类**：Dash、防御与观察移动用 `StartContinuousInputInjectionForAction`，对应 Shift / G / 观察移动按住；切换抽屉或销毁面板时自动清理对应持续注入，避免卡死。
- **喷步按键**：触屏「左喷步 / 右喷步」为独立按钮，单点即可直接触发（不要求玩家双指跨区先按住 Dash）。
- **指令输入**：按钮打开现有 Slate 输入框，并补「发送」「关闭」，避免依赖 Enter；窄屏下自动收缩宽度并放在 `SSafeZone` 内，打开时自动收起抽屉。

Windows PIE 可通过 `wanzer.ForceTouchControls 1` 预览触屏层；此时鼠标左键模拟单指手势，键鼠快捷键仍可用。

---

## 4. 触屏对照表

### 4.1 场景手势

| 触屏 | 对齐桌面 | 行为 |
|---|---|---|
| 单指点按 | LMB | 导航到触点 |
| 单指长按 | RMB | 锁朝向导航 |
| FreeFly / Orbit 单指拖动 | 中键或右键拖动 | 观察转向 |
| FreeFly / Orbit 双指捏合 | 滚轮 | 缩放 / 飞行速度 |
| 瞄准开启后点按 | Z 模式光标瞄准 | 同时更新瞄准点 |

点在按钮或指令框上时，不触发场景导航。

### 4.2 常驻按钮

冲刺（按住 / Shift）、开火（F）、近战（Space）、防御（按住 / G）、指令（T）、观察相机（Tab）。

### 4.3 分组抽屉

| 分组 | 按钮 | 对齐桌面键 |
|---|---|---|
| 移动 | 坐下、拾取、左转、右转、左喷步、右喷步、桌面尺度、室内尺度、室外尺度 | X、P、Q、E、Shift+Q、Shift+E、1、2、3 |
| 战斗 | 切武器、近战风格、掩体、光标瞄准、硬直、EMP、拆件、修复 | R、H、K、Z、J、U、I、N |
| 系统 | 连接 Brain、演示指令 1、演示指令 2 | B、F1、F2 |
| 调试 | 回放、摄像头、遮挡、Debug HUD、网格模式、标定平面、Policy PIP、随机 exo、head_ego Mask | V、W、O、D、M、C、F3、F5、F6 |
| 观察 | 仅 FreeFly / Orbit 显示平移与升降 | WASD、Q/E 升降 |

Shipping 包继续默认关闭 AR Debug IMC，调试抽屉隐藏。Development iOS 包保留调试按钮，便于真机验收。

---

## 5. 代码改动

### 5.1 输入配置

- 扩展 [`UWanzerInputConfigDataAsset`](../ue/Source/WanzerAR/Public/AR/WanzerInputConfigDataAsset.h)：增加 `TouchMappingContext`，`IsComplete()` 将其计入完整性。
- 更新 [`tools/build_m2_input_assets.py`](../tools/build_m2_input_assets.py)，生成 `/Game/Wanzer/Input/IMC_Wanzer_Touch`。该 IMC 只登记触屏上下文，不把 `Touch1` 直接绑到导航。
- 在 Editor 中运行该脚本，回写 `DA_Wanzer_InputConfig` 与 IMC `.uasset`。

### 5.2 触控与指针

[`AWanzerARPlayerController`](../ue/Source/WanzerAR/Private/AR/WanzerARPlayerController.cpp)：

- iOS / 触屏设备挂载 Touch 层与屏幕按钮。
- 用最近一次触点做 `GetHitResultAtScreenPosition` / `DeprojectScreenPositionToWorld`（无触点时回退屏幕中心），替换导航、开火、瞄准里的鼠标查询。
- 触屏手势容差（TapSlop）、单指转向与双指捏合均按视口 DPI 缩放归一化；使用多指映射表跟踪任意 `FingerIndex`。
- 点在按钮、工具栏背景或指令框上时（已换算 Slate 绝对坐标），不触发场景导航，也不污染最近一次场景触点。
- 增加 `wanzer.ForceTouchControls`，便于 Windows PIE 预览。
- 桌面继续使用现有 5 套键鼠 IMC。

### 5.3 HUD / 按钮层

- 新增 Slate 触屏面板，沿用现有指令框的 Viewport Widget 做法。模块已依赖 Slate / UMG。
- 按钮文案用中文，并标注对应桌面键，例如「开火 F」。
- iOS 上将 HUD 底部键鼠提示改成触屏提示；调试大面板在窄屏上默认收起，避免挡住按钮。
- 指令框增加「发送」「关闭」，提交逻辑复用 `HandleCommandTextCommitted`。

### 5.4 配置

- [`DefaultInput.ini`](../ue/Config/DefaultInput.ini) 保持 `bUseMouseForTouch=False`。
- 不启用默认虚拟摇杆。

---

## 6. 测试与验证

自动化：

- 更新 `WanzerAR.M2.EnhancedInputConfigComplete`，断言 Touch IMC 已挂上。
- 新增触屏配置测试：Touch 上下文存在，且导航仍由手势处理，而不是 `Touch1` 直接触发。

本机 Windows：

1. 编译 `WanzerAREditor Win64 Development`
2. 跑 `WanzerAR` Automation Tests
3. PIE 打开 `L_AR_DesktopSandbox`，设 `wanzer.ForceTouchControls 1`，确认点按导航、长按锁朝向、按钮开火 / 冲刺 / 指令可用，且键鼠仍可用

iOS 真机 Cook / 打包仍在 Mac 上进行。本文先锁定触屏映射与 Windows 可验证路径。
