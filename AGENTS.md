# AGENTS.md — WanzerAR 项目硬约束与开发守则

本文档记录所有开发者与 AI Agent 在本仓库工作时**必须遵守的红线**。

---

## 1. 目标与资产红线

0. **首发目标锁定 Zenith HW2（`wap002`）**：M0–M4 期间所有资产导入、骨骼/Control Rig 绑定、武器挂点、攀爬参数与评测基准均以 **Zenith HW2 (`wap002`)** 为唯一验收目标；不在早期为多机型分摊复杂度（仅 M3 允许从 Svarog `wap004` 重定向跳跃动画至 Zenith）。
1. **禁止提交原始导出源文件与原始模型权重（私有仓用 Git LFS 追踪 UE 导入资产）**：本仓库为 **Private**。严禁将原始/中间导出资产（`.fbx`、`.glb`、`.gltf`、`.blend`、`.usd*`、`.dds`、`.tga`、`.ply`）、本地清单（`assets/manifest.json`）以及原始 AI 权重（`.onnx`、`.engine`、`.safetensors`、`.pt`、`.pth`、`.gguf`、`.mlpackage`）提交到 Git。允许并要求提交以下已导入 UE 的 `.uasset`，以便 macOS / iOS 打包机 `git pull` 后即可 Cook：
   - `ue/Content/Wanzer/Imported/`（Zenith 网格、贴图、动画、武器；含工具脚本烘焙的 Distance 曲线与 Sync Markers）
   - `ue/Content/AI/Models/`（NNE `UNNEModelData`，不含原始 `.onnx`）
   - `ue/Content/3DGS/Local/`（导入后的 `UGaussianSplat`，不含原始 `.ply`）
   上述 UE 二进制资产必须通过 **Git LFS** 入库（规则见仓库根目录 `.gitattributes`）。克隆或拉取后执行 `git lfs install` 与 `git lfs pull`。源资产仍通过本地 `assets/manifest.json` 挂载自 `LeftAlive-Remake` 并由 `tools/` 脚本导入。
2. **优先从 Blender 源场景导出无损 FBX/USD**：不要在 UE 中导入为 Web 压缩的 `*.meshopt.glb`（避免量化精度损失与绑定姿势空间偏移）；直接从 `LeftAlive-Remake/blender/Wap02_animated.blend` 导出无损骨架与 110 段动画，并校验 `bpy.data.images` 中无 `0x0` 失效贴图。
3. **PBR 金属质感与 IBL 强制要求**：Zenith 装甲金属度约为 `0.55`（来自 `_smal` 通道），场景必须启用实时 SkyLight / Reflection Capture（iOS 对接 `AREnvironmentProbeAnchor`，桌面端由相机画面生成低频环境反射球），避免金属装甲死黑或高光过曝。

---

## 2. UE 5.9 工程与跨平台（Win / macOS / iOS）红线

1. **绑定本地引擎版本**：工程关联本地源码版 **UE 5.9.0**（`E:\GitHub\UEWorkspace\UnrealEngine`，`EngineAssociation: {D02CB842-4AB4-427E-A8C7-42A6EF8E5676}`）。
2. **Day-1 锁定 iOS 性能与渲染配置**：
   - iOS 必须使用 **Mobile Deferred Renderer**，禁用 Lumen / Nanite / Virtual Shadow Maps；
   - 所有自定义材质与 Niagara 特效必须兼顾 Mobile ES3.1 / Metal 特性级，并在 Shader 复杂度与贴图流送池上设硬上限。
3. **唯一坐标系转换入口**：
   - UE 内部为 **左手系、Z-up、厘米（cm）、默认前向 `+X`**；
   - 协议与 Python Brain 为 **右手系、Z-up、米（m）**；
   - 所有跨端坐标与朝向转换**必须且只能**通过 C++ 的 `FWanzerCoordConvert` 工具类完成，禁止在业务代码中手写散落的 `* 100` 或取反符号。
4. **尺度归一化（`H` 单位）**：
   - Zenith 原生高度 `930 cm (9.3 m)`；在 AR 中通过根节点 `ARScale`（桌面默认 `0.025` ≈ `23.2 cm`、室内 `0.13` ≈ `1.2 m`）缩放；
   - 所有胶囊尺寸、步高、攀爬阈值、射程、寻路半径必须以当前有效身高 `H` 的倍数参数化，禁止硬编码厘米常量。

---

## 3. 架构边界与频率域隔离

1. **严格区分频率域**：
   - UE 渲染 / Control Rig / Motion Warping / Chaos 物理：`60 FPS / 60 Hz`（绝对禁止在 GameThread 同步阻塞等待网络或 VLM 推理）；
   - 深度感知（iOS ARKit / Win&Mac UE NNE `INNERuntimeRDG`）：`15–60 Hz` GPU 异步管线，零 CPU 回读或低分辨率异步回读建碰撞网格；
   - Python Brain 开放词汇 Grounding 与 System 2 VLM/VLA 规划：`0.5–2 Hz` 异步 WebSocket 通信。
2. **Protocol 是 UE 与 Python 唯一契约**：修改消息结构前必须先更新 `schemas/protocol.schema.json` 与 `docs/PROTOCOL.md`，再同步更新 UE C++ `USTRUCT` 与 Python `Pydantic` 模型。
3. **客户端不直连大模型 SDK**：UE 客户端严禁直接写死 OpenAI/Gemini/Ollama HTTP 请求，所有智能决策统一经由 `brain/` 服务流转，确保可录制、可回放、可替换本地/云端/VLA 模型。

---

## 4. 代码与验证规范

- **语言规范**：源码注释（C++ / Python）、日志字段与标识符一律英文，注释重点解释 **why**；用户可见 UI 文案、文档（`docs/`）与沟通使用中文。
- **验证要求**：
  - 协议与坐标转换必须有自动化单元测试（UE Automation Test + `pytest`）；
  - AR 感知与具身任务必须能通过**离线录制视频回放（MediaPlayer File Source）**可复现验证，禁止只靠“对着摄像头目测”。
