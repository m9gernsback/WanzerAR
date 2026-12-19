# ADR-002：具身智能驱动架构——分层 VLM/技能架构与可插拔 VLA 槽位

- **状态**：已采纳（2026-12）
- **决策者**：WanzerAR 项目初始化架构设计

---

## 背景与约束

用户希望 Wanzer 由 **VLA 或其他具身智能模型**驱动，能够在真实摄像头场景中识别任意日常物体，并理解开放自然语言指令，执行**避障、攀爬、掩体、攻击、防御**等动作。

现实技术约束：
1. **本体（Embodiment）不匹配**：2026 年主流开源 VLA 模型（如 `OpenVLA`、`π0/π0.5`、`GR00T N1.7`、`Qwen-VLA`）主要在双臂操作台（ALOHA/Franka/WidowX）或特定人形机器人（Unitree G1/GR-1）上预训练，无法直接零样本输出 131 根骨骼虚构重型机甲（Wanzer）的关节控制信号。
2. **原生动画与物理特性**：首发目标 **Zenith HW2（`wap002`）** 已有 110 段高质量原厂战斗/移动动画（含 `_st/_lp/_ed` 语法），但缺失原生攀爬动作；AR 桌面/室内交互对**零穿模、零滑步、实时 60 FPS 响应**要求极高。
3. **硬件算力现实**：本地 RTX 5080 16GB VRAM 可流畅并行运行 `Depth Anything 3` + 8B 量化多模态大模型（如 `Qwen3-VL-8B`），但实时 50 Hz 端到端大模型闭环仍受限于显存与训练数据缺失。

---

## 备选方案对比

| 方案 | 优点 | 缺点 | 结论 |
|---|---|---|---|
| **方案 1：Day-1 端到端关节 VLA** | 理论上最“纯正”的端到端范式 | 缺少 Wanzer 演示数据无法零样本驱动；缺乏物理安全兜底易摔倒/穿模；无法在 M1–M2 阶段验证开放词汇 AR 交互 | ❌ 否决（作为 M5 演进目标） |
| **方案 2：纯规则状态机 + 固定物体检测** | 延迟极低、确定性高 | 无法理解开放自然语言指令（如“躲在那个白色马克杯后面打玩偶”），缺乏真正具身智能推理能力 | ❌ 否决 |
| **方案 3：三层分层具身架构（3D Scene Graph + System 2 VLM 规划器 + System 1 60Hz 技能/IK/物理控制器）+ 预留 VLA Action Chunk 协议槽位** | Day-1 即具备强开放词汇空间理解与复杂指令拆解能力；60 Hz 本地技能层保障零滑步、精确避障、可靠抓缘攀爬与多武器分层渲染；天然在运行中沉淀 `(RGB-D, Instruction, Action)` 轨迹数据，为 M5 微调专属 VLA 与 RL WBC 铺路 | 初期动作表现受限于技能原语覆盖度，需要精心设计 8 个正交技能原语与程序化 IK | ✅ **采纳** |

---

## 决策内容

采纳 **方案 3**（与 2026 年 `Gemini Robotics 1.5/2.5`、`GR00T 2` 的 Orchestrator + Executor 分层思想一致）：
1. **Tier 1（15–60 Hz，UE 端内执行）**：iOS `AppleARKit` LiDAR / Win&Mac `UE NNE (NNERuntimeRDG / ORT / CoreML)` 实时几何重建 + Python Brain 开放词汇 2D→3D 反投影，构建包含可通行面、障碍物、可攀爬边缘（`LedgeAnchor`）与可攻击目标的 `SceneGraph3D`；
2. **Tier 2（0.5–2 Hz 异步，Python Brain）**：可插拔 `PlannerBackend`（本地 `Qwen3-VL-8B` / 云端 VLM API），接收带 Set-of-Mark 编号的关键帧与 `SceneGraph3D`，输出结构化 `SkillPlan` 并在收到失败码后闭环重规划；
3. **Tier 3（60 Hz 确定性，UE 5.9 C++ / StateTree / Control Rig）**：UE 客户端本地执行 8 个核心 `Skill Primitives`（Dynamic Recast NavMesh 避障、Motion Warping + Control Rig FBIK 三级攀爬、AnimBP 上下半身分层战斗动画与真实表面 Niagara VFX）；
4. **演进预留**：在 `PROTOCOL.md` 中预留 `vla_action_chunk` 连续动作块扩展接口，并从 M2 起自动录制标准化轨迹数据集，待 M5 接入微调 VLA 或 UE `LearningAgents` / MuJoCo / Isaac Lab 物理全身控制策略。
