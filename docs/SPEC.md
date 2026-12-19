# WanzerAR 工程规范与硬性契约（SPEC）

本文档定义仓库内所有模块必须遵守的坐标系、尺度归一化、资产管线、代码边界、性能预算与质量验证标准。

---

## 1. 首发目标机体与坐标系/尺度归一化规范

### 1.0 首发目标机体锁定
- **M0–M4 唯一首发目标**：**Zenith HW2（`wap002` / `playerOldWAP`）**。
- 所有默认配置、材质校准（8 材质槽 `part_001`~`part_008`）、骨骼链定义（131 根骨骼，含 `J_[LR]_tire_*` 轮滑组件与 `J_[LR]_wrist_weapon_800/801` 武器挂点）、IK 参数、iOS USDZ 产物与 L2 评测基准均以 `Zenith HW2 (wap002)` 为唯一验收对象。
- 架构上保留 `mechId` 扩展位，待 Zenith 全链路闭环完成后再按需引入 `Volk (wap001)`、`Svarog (wap004)` 与 `Zhelanie P3 (wap003)`。

### 1.1 世界坐标系约定
- **右手坐标系，Y-up，单位：米（m）**。
- 与 `LeftAlive-Remake` 导出的 `.glb`、Three.js、Rapier3D、ARKit / RealityKit 保持完全一致，避免跨端轴翻转。
- Zenith HW2（`wap002`）原生朝向为 **`+Z`（前方）**，脚底位于局部 **`y = 0`**，原生身高 **`H_native = 9.3 m`**（由运行时包围盒实测覆盖）。

### 1.2 `arScale` 与机甲身高单位 `H`（核心规范）
在 AR 场景中，机甲既可能以 23 cm 的模型比例走在书桌上，也可能以 1.2 m 比例走在客厅地板上。

- **唯一缩放入口**：只能对 Wanzer 根节点施加均匀缩放 `arScale`（预设：`tabletop = 0.025`、`room = 0.13`、`outdoor = 1.0`，允许用户双指/滑块连续调整 `[0.015, 1.0]`）。
- **有效身高**：`H = H_native * arScale`。
- **禁止硬编码物理/导航米制常量**：以下所有参数必须以 `H` 的倍数表达：

| 参数 | 规范公式 | 桌面比例 (`H=0.23m`) 示例 | 室内比例 (`H=1.2m`) 示例 |
|---|---|---:|---:|
| 胶囊碰撞体半径 `colliderRadius` | `0.16 * H` | `3.7 cm` | `19.2 cm` |
| 胶囊碰撞体半高 `colliderHalfHeight` | `0.34 * H` | `7.8 cm` | `40.8 cm` |
| 自动迈步上限 `autostepMaxHeight` | `0.25 * H` | `5.8 cm` | `30.0 cm` |
| 单次攀爬高度区间 `climbHeightRange` | `[0.25 * H, 1.20 * H]` | `5.8 ~ 27.6 cm` | `30 ~ 144 cm` |
| 平台最小落脚直径 `minLandingDiameter` | `0.65 * H` | `15.0 cm` | `78.0 cm` |
| 步行基准速度 `walkSpeed` | `(measuredStride / clipDur) * arScale` | 约 `3.5 cm/s`（视觉零滑步） | 约 `18 cm/s` |
| 冲刺基准速度 `dashSpeed` | `0.55 * H / s`（可调倍率） | `12.6 cm/s` | `66 cm/s` |
| 近战有效距离 `meleeRange` | `0.85 * H` | `19.5 cm` | `102 cm` |
| 远程标准射程 `rangedRange` | `[1.2 * H, 12.0 * H]` | `0.28 ~ 2.76 m` | `1.4 ~ 14.4 m` |
| 重力加速度 `gravity` | `-3.2 * H / s^2`（保持与视觉比例协调的落地节奏） | `-0.74 m/s^2` | `-3.84 m/s^2` |

---

## 2. 资产管线与版权规范

### 2.1 版权隔离与挂载
- 仓库内**绝不提交**来自 LEFT ALIVE 的 `.glb`、`.blend`、`.usdz`、`.dds`、`.obj` 或解包贴图。
- 所有客户端与工具脚本通过环境变量 `WANZER_ASSETS_MANIFEST`（默认读取仓库根目录未跟踪的 `assets/manifest.json`）定位本地资产路径。
- 桌面开发服务（Vite）通过本地开发中间件或符号链接映射 `sourceRoot`，不复制多份 80 MB 级模型文件。

### 2.2 GLB 加载与渲染硬约束（继承自 `LeftAlive-Remake`）
1. 优先加载 `*.meshopt.glb`（6.2–8.6 MB，使用 `MeshoptDecoder`），失败自动回退到 plain `*.glb`。
2. **禁止调用 `skeleton.pose()`**：任何需要采样动作（如步幅测量、IK 绑定姿势缓存）的逻辑必须手动快照并恢复骨骼的 `position / quaternion / scale`。
3. 所有 `SkinnedMesh` 必须强制设置 `frustumCulled = false`。
4. 材质管线必须保证 IBL 环境贴图在线且开启 `AgXToneMapping`（参考 exposure `1.12`）。

### 2.3 iOS USDZ 资产导出规范（M4）
- 统一由脚本调用本地 Blender 5.1 从 `LeftAlive-Remake/blender/Wap02_animated.blend` 导出 `.usdz` 到 `assets/local/usdz/`（gitignored）；
- 导出前必须校验 `bpy.data.images` 中无 `0x0` 失效贴图，确保 `_smal`（粗糙度/金属度）与 `_e`（自发光）正确映射到 Apple MaterialX / UsdPreviewSurface；
- 若单 USDZ 含全部 110 段动画导致 RealityKit 加载过慢，则拆分为 **基础骨骼模型 USDZ + 按动作族分组的动画 USDZ 包**（locomotion / combat / reaction）。

---

## 3. 模块边界与依赖方向

```text
schemas/protocol.schema.json   (唯一跨语言契约源)
        |
        +---> packages/protocol-types   (TS 类型 + Zod 校验)
        +---> packages/sim-core         (纯逻辑: 物理/导航/技能FSM/H尺度计算; 严禁 import three / DOM)
        +---> packages/anim-core        (Three.js 动画目录/分层/IK/距离匹配; 依赖 sim-core 类型)
        +---> clients/desktop           (Vite + Three.js + Tauri + 摄像头/视频回放 + Depth Occlusion)
        +---> clients/ios               (Swift + ARKit + RealityKit; Codable 对齐 schema)
        +---> brain/                    (Python 3.12+ + FastAPI/WS + Pydantic 对齐 schema + DA3 + VLM/VLA)
```

**强制边界规则**：
1. `packages/sim-core` 必须在纯 Node 环境下通过单元测试，且包含一条自动化守卫测试：**若 `packages/sim-core` 内任意文件出现 `three` 或 `window`/`document` 引用，测试直接失败**。
2. `clients/*` 不得直接调用外部大模型 SDK（如 OpenAI / Gemini / Ollama），所有智能决策必须经由 `brain/` 服务与 `PROTOCOL.md` 约定接口流转，保证多端行为一致且可录制回放。
3. `brain/` 内部必须隔离三大接口：
   - `DepthBackend`（DA3 / ONNX / Mock / Passthrough-ARKit）
   - `GroundingBackend`（Qwen3-VL / Grounded-SAM2 / CloudVLM）
   - `PlannerBackend`（LocalVLM / CloudVLM / VLAActionExpert / ScriptedMock）

---

## 4. 性能与延迟预算

| 子系统 | 运行频率 | 目标耗时预算 | 超时/降级策略 |
|---|---:|---:|---|
| 客户端主渲染（Desktop / iOS） | `60 FPS` | `< 16.6 ms` | 动态降低后处理 Bloom 分辨率或阴影贴图尺寸 |
| 客户端物理 & 技能控制循环 | `60 Hz` 固定步长 | `< 4.0 ms` | 单帧最大追赶 3 个步长，防止螺旋卡顿 |
| 桌面端深度估计（RTX 5080） | `15–30 Hz` | `< 33 ms` | 降低输入分辨率（如 518×392），时间域 EMA 缓冲平滑防闪烁 |
| 3D 场景图与碰撞网格同步 | `5–10 Hz` 增量 | `< 15 ms` | 仅同步变化块（Dirty Heightfield Tiles / Changed Anchors） |
| System 2 VLM 任务规划 | `0.5–2 Hz` 异步 | `< 1500 ms`（首 token 流式 `< 500 ms`） | 客户端保持当前安全动作（`idle` / `guard` / 继续当前路径），超时自动提示并在 UI 显示规划状态 |

---

## 5. 代码风格与仓库规范

### 5.1 语言与工具链规范
- **TypeScript (`packages/*`, `clients/desktop`)**：
  - `strict: true`，禁止新增隐式 `any` 或 `@ts-ignore`；
  - 包管理使用 `npm`（Node 22+/24+）；
  - 使用 Vite + TypeScript 编译检查 `npx tsc --noEmit`。
- **Python (`brain/`)**：
  - Python 3.12+（当前环境 3.13），全类型标注（`mypy` / `pyright` 友好）；
  - 使用 `pydantic v2` 定义与 `schemas/protocol.schema.json` 一致的数据模型；
  - 格式化与静态检查使用 `ruff`。
- **Swift (`clients/ios`)**：
  - Swift 6 严格并发模式，ARKit Session 与 RealityKit Update 线程隔离；
  - 使用 `Codable` 模型严格对齐 `schemas/protocol.schema.json`。

### 5.2 Git 提交与分支规范
- 使用 Conventional Commits：`feat(scope): ...`、`fix(scope): ...`、`docs(scope): ...`、`refactor(scope): ...`、`test(scope): ...`、`chore(scope): ...`。
- 常用 `scope`：`sim`、`anim`、`ar`、`brain`、`perception`、`planner`、`protocol`、`ios`、`desktop`、`assets`。
- 任何涉及协议或架构方向变更的提交，需同步更新 `docs/PROTOCOL.md` / `schemas/protocol.schema.json` 或新增 `docs/adr/NNN-*.md`。

---

## 6. 测试与可复现验证规范（Eval-First）

AR + Embodied AI 项目最容易陷入“对着摄像头手测、无法复现”的泥潭。本项目从 M1 起强制执行三层自动化测试：

1. **L1 单元测试（每次提交必跑）**：
   - `sim-core`：A\* 避障、攀爬高度判定、Ledge Graph 建图、Rapier 碰撞、H 尺度换算、无 Three.js 依赖守卫；
   - `brain`：JSON Schema 校验、3D 反投影几何精度、VLM 异常输出容错解析、SkillPlan 合法性校验。
2. **L2 录制视频回放评测（Recorded Video / RGB-D Replay Benchmark）**：
   - 收集 5~10 段固定真实场景录制片段（如：`desk_books_mug.mp4`、`room_chair_box.mp4`）与对应标定参数；
   - 使用相同指令集（如“绕过水杯走到键盘旁”“爬上那本白书”“攻击绿色水杯”）在桌面端自动回放跑通，量化记录：**目标 3D 定位误差、路径规划成功率、攀爬完成率、端到端响应延迟、零控制台错误**。
3. **L3 实机与无头渲染烟雾测试**：
   - 无头浏览器验证渲染管线正常（将 Wanzer 坐标投影至 NDC 证实机甲可见、draw call 正常、console/page error 为 0）；
   - iOS 真机验证 ARKit 平面锁定、LiDAR 遮挡与局域网 Brain 重连恢复。
