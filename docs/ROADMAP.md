# WanzerAR 研发路线图（ROADMAP — UE 5.9 + Zenith HW2）

> **核心锁定**：前端统一使用本地源码版 **UE 5.9.0**（`E:\GitHub\UEWorkspace\UnrealEngine`）；M0–M4 唯一聚焦 **Zenith HW2（`wap002`）** 打透多端 AR 与具身闭环。

---

## M0 — 仓库规范、UE 5.9 工程脚手架与 Zenith 无损导入（已完成 ✅）
- [x] 新建仓库 `E:\GitHub\WanzerAR`，沉淀 UE 5.9 架构方案、工程规范、协议 Schema 与 ADR
- [x] 核实本地 UE 5.9.0 源码引擎与关键插件（`AppleARKit`、`NNE`、`ControlRig`、`MotionWarping`、`StateTree`、`GeometryScripting`）全部就绪
- [x] 创建 `ue/WanzerAR.uproject`（绑定本地 UE 5.9 GUID）与 `Source/WanzerAR` C++ 模块骨架，Day-1 配置好 Desktop 与 iOS Mobile Deferred 双 Profile
- [x] 编写 `tools/export_zenith_ue.py` & `tools/import_zenith_ue.py`：从 `LeftAlive-Remake/blender/Wap02_animated.blend` 自动化导出无损 FBX + 37 张贴图，导入 UE 5.9 生成 Zenith `SK_Zenith_HW2`、`SK_Zenith_HW2_Skeleton`、`PhysicsAsset` 与全部 110 段 `AnimSequence`（共 133 `.uasset`，私有仓经 Git LFS 入库）
- [x] 实现并单测 `UWanzerCoordConvert`（UE LH Z-up cm ↔ Protocol RH Z-up m）、`UWanzerScaleConfig`（`H` 尺度归一化）与 `FWanzerProtocolCodec`（UE Automation Test 3/3 全绿）
- [x] 建立 `brain/` Python 工程骨架（FastAPI WebSocket Server + Pydantic v2 Schema 校验 + MockPlanner + `pytest` 5/5 全绿）

**DoD**：`WanzerAREditor`（UE 5.9 V8）编译通过、UE Core Automation Test `3/3` 全绿、`brain/` `pytest` `5/5` 全绿（含 Draft 2020-12 Schema 校验）、Zenith HW2（131 骨骼 / 110 动画）无损导入 UE 5.9 完成。

---

## M1 — Windows 桌面 AR 沙盒、NNE 深度遮挡与动态避障（已完成 ✅）
- [x] **Content 目录规范化 + Zenith PBR 材质还原**：`/Game/Materials/M_Wanzer_Master`（TwoSided 双面薄壁装甲校准）+ 8 个 `MI_Zenith_Part01..08`（完整绑定 `_a`/`_oc`/`_n`/`_smal`/`_e` 37 张贴图），以及 `/Game/Maps/L_Zenith_Lookdev` 棚拍验证关卡
- [x] **视频源抽象层与 NNE 实机 GPU 深度管线**：`IWanzerARProvider` & `UWanzerDesktopARProvider`（`WmfMedia` 摄像头与离线 `.mp4` 切换、`UMediaTexture` 非阻塞 `FRHIGPUTextureReadback`、ImageNet NCHW 预处理、`DA2_Metric_Indoor_Small_FP16` 在 RTX 5080 `NNERuntimeORTDml` 实测 `12.66 ms / 79.0 Hz @ 518×518`、EMA 防抖、`UpdateTextureRegions` 零重建 `PF_R32_FLOAT` 上传）
- [x] **动态碰撞网格、寻路与零滑步角色**：`AWanzerSceneMeshActor`（实时深度帧反投影建 2.5D 高度场 + `UDynamicMeshComponent` + Chaos 碰撞 + Dynamic Recast NavMesh + 桌面支撑面自动标定 + 三级障碍分级）与 `AWanzerCharacter` / `UWanzerAnimInstance`（`ARScale` 同步、Distance Matching 零滑步、CustomDepth 遮挡标记、点击桌面避障导航）
- [x] **AR 5-Pass 合成与 L2 离线视频评测闭环**：`AWanzerARCameraRig` + `M_AR_DepthOcclusion`（PostProcess `BL_SceneColorAfterTonemapping` 实时相机背景 + CustomDepth 前景水杯/人手羽化遮挡 + ShadowCatcher 接触阴影）+ `AWanzerARHUD`（FPS / NNE 延迟 / 深度 PIP / 障碍与路径可视化）+ `tools/generate_m1_replay_video.py` 离线桌面视频回放基准（UE Automation Tests `7/7` 全绿）

**DoD**：在真实桌面摄像头与离线录制测试视频中，Zenith 稳固站立、被前方水杯和人手准确遮挡、点击桌面远端目标能绕过障碍走到位，稳定 60 FPS（NNE GPU 深度推理实测 `12.66 ms / 79 Hz`）。

---

## M2 — 具身大脑、完整 Locomotion AnimBP 与 VLM 闭环控制（Embodied AI MVP，已完成 ✅）
- [x] **完整 Locomotion `ABP_Zenith_HW2`（40 段 `AnimSequence`，替换 M1 SingleNode 兜底）**：
  - **助推滑步与斜向 Dash 链（10 段）**：接通 `wap_IDO_dash_st → dash_lp → dash_pre_ed / dash_ed`；利用 `BS_Zenith_DashSwing`（`wap_IDO_dash_swing_L_lp` / `dash_lp` / `dash_swing_R_lp`）与 `wap_IDO_dash_L_st / L_ed` 按速度-朝向夹角驱动左右斜向漂移，高速停稳衔接轮滑制动 `wap_IDO_dash_roller[_L]_ed`
  - **步态起停、后退与转向链（17 段）**：前进三段（`walk_f0_R → walk_f1_L/R → walk_f2_L/R`）、锁定目标后撤三段（`walk_b0_L → walk_b1_L/R → walk_b2_L/R`）以及行进/原地转向（`walk_turn0/90/180_L/R`、`turn_around`）
  - **四向微步与基础交互（13 段）**：`wap_IDO_step_F/B/L/R`（精准贴边与近距对位）、`wap_IDO_wait_lp / wait_sit_lp`（`stop` 待机/蹲坐）、`wap_BTN_pickup_L/R_st/ed`（`interact_pickup` 拾取）、`wap_BTN_wap_in_ed`（AR 桌面放置启动演出），以及 `wap_IDO_landing` / `wap_IDO_ik_foot` 预接入
- [x] **UE ↔ Brain WebSocket 协议打通**：实现 `UWanzerBrainClientSubsystem`（控制通道 + 二进制 RGB-D 关键帧通道 + `1.5s` 心跳 / `3.5s` 断线保护重连 + HUD 思维链卡片与 `T` 键视口自然语言指令输入框）
- [x] **3D Scene Graph + Set-of-Mark（SoM）**：`brain/perception` 实现 UE 二进制 RGB-D 解析、2D→3D RH Z-up 反投影与 `M1/M2/M3...` SoM 场景图融合及双向 HUD 投影同步
- [x] **System 2 Planner（可插拔后端）**：实现 `OpenAICompatibleVLMPlanner`（环境变量 `WANZER_PLANNER=vlm` 一键接入本地 RTX 5080 `Qwen3-VL-8B` Ollama/vLLM 或云端 VLM API，异常自动安全降级）与多步场景感知 `MockPlannerBackend`
- [x] **UE 技能闭环与重规划**：实现 `UWanzerSkillController` 60 Hz 确定性执行全部 8 个正交技能原语；实机 PIE 验证中文复合指令（“绕过杯子斜向冲刺走到右侧，然后朝目标开肩炮”）与 `PATH_BLOCKED` 自动闭环重规划（UE Automation Tests `9/9` + `brain/` `pytest` `10/10` 全绿）

**DoD**：`ABP_Zenith_HW2` 在步行起停、后撤、转身、斜向 Dash（实测 `44.7°` 漂移触发 `dash_swing_L_lp` 与 `dash_roller_L_ed`）与微步对位中全程零滑步且平滑 0.14s Crossfade；UE ↔ Brain 实时 WebSocket 闭环、SoM 标注与 `PATH_BLOCKED` 重规划全部通过自动化与 PIE 实机验证。

---

## M3 — Control Rig 攀爬（Climb/Mantle）、战斗 AimOffset、掩体与 AR 物理反馈
- [ ] **Svarog (`wap004`) 跳跃动画重定向**：通过 UE `IKRig` / `IKRetargeter` 将 `wap_IDO_jump_*` 重定向至 Zenith 骨架
- [ ] **三级攀爬系统**：
  - `≤ 0.25 H`：Autostep + Control Rig Foot Placement IK 贴地抬脚（结合 `wap_IDO_ik_foot` 基准）
  - `0.25 H ~ 1.2 H`：自动提取 `LedgeAnchor` 与动态 NavLink → **Motion Warping + Control Rig FBIK 双手抓缘 + 背部 Niagara 喷射跃升 + `wap_IDO_landing` 着陆**
  - `> 1.2 H`：多级跳板路径搜索与超限智能拒答
- [x] **战斗分层、原生 AimOffset 与掩体防御（46 段 `AnimSequence`）**：
  - **上下身 61/70 骨骼分层 + 原生 AimOffset**：基于 `wap_ATK_shot_hand_downup` / `rightleft`、`wap_ATK_bothshot_atk_downup`、`wap_ATK_railgun_downup` 构建 UE 2D 零侧倾 AimOffset，实现移动/斜向 Dash 中实时瞄准 3D 目标
  - **全远程与近战/冲刺近战蒙太奇（37 段，含上述 4 段 AimOffset）**：接入单手速射（`ATK_shot_*`）、肩炮（`ATK_shoulder_*`）、双炮齐射（`ATK_bothshot_*`）、轨炮（`ATK_railgun_*`）以及徒手/打桩机/电击棒的常规与冲刺近战链（`ATK_strike[_pile|_rod][_dash|_hit]_L/R`、`ATK_tackle_ed`）
  - **掩体与举盾（9 段）**：`take_cover` 障碍背面隐蔽探头与左右滑移（`wap_CVR_move_L/R_st/lp/ed`）及 `defend` 独立左臂举盾（`wap_DEF_hand_st/lp/ed`）
  - **物理级 AR 战斗特效**：武器射线命中真实深度网格法线触发 **Niagara 碰撞火花 + DBuffer 灼痕 Decal + 空间音效**
- [x] **AR 现实物理交互与受击反馈系统（24 段 `AnimSequence`）**：
  - **动态障碍撞击与受击硬直**：冲刺/闪避中遇人手/物体突发阻挡触发 `wap_DMG_wall_F/B` 与弹性反冲；支持轻击退/头部受击（`DMG_knockback_small_F/B` 烘焙 `RootDmgFwd` 零滑步击退、`DMG_S_head` 上半身分层受击）、冲撞受击（`DMG_tackle_F/B_st/lp/ed`）与定时 EMP 瘫痪演出（`DMG_EMP_st/lp/ed`）
  - **部位破损与战损残缺态**：接入 `DMG_break_hand_L/R` / `break_leg`、独立 `DefectAdditive` 槽位 `DMG_defect_body/hand_L/hand_R/leg` 持久战损叠加层与 `DMG_destroy_F / F_air / PC_F` 击毁倒地保持态（按 `N` 一键维修重置）

**DoD**：全部 110 段 Zenith 原生动画在 `ABP_Zenith_HW2` 状态机与蒙太奇槽位均有清晰调用路径；在真实桌面上用自然语言完成“斜向滑步绕障 → 爬上书堆/收纳盒 → 在物体后掩体探头 → 移动瞄准用肩炮/轨炮或冲刺近战攻击指定目标 → 跳下返回”连续复合演示。

---

## M4 — macOS 与 iOS 原生 ARKit/LiDAR 实机部署
- [ ] **iOS `UWanzerARKitProvider` 落地**：接入 `AppleARKit` 60 Hz 6DoF VIO、`EARSceneReconstruction::MeshWithClassification`（LiDAR 真实三维碰撞网格）、硬件级 SceneDepth / Person Occlusion 与 `AREnvironmentProbeAnchor` 环境反射
- [ ] **iOS Mobile Deferred 专项优化**：Metal PSO 预缓存、贴图流送与 LOD 裁剪，实机达成稳定 60 FPS 与可控发热/内存占用
- [ ] **局域网 mDNS 自动发现**：iPhone 真机自动发现并连接局域网内 Windows/macOS 上的 Python Brain Server（亦支持切换云端 API）
- [ ] **macOS 适配**：验证 Apple Silicon Metal 渲染、`AvfMedia`（含 iPhone Continuity Camera）与 `NNERuntimeCoreML` 深度推理
- [ ] **iOS 触屏操作层**：场景手势 + 屏幕按钮对齐桌面全套快捷键，详见 [`docs/IOS_TOUCH_INPUT.md`](IOS_TOUCH_INPUT.md)

**DoD**：iPhone 真机在桌面/客厅稳定 60 FPS 运行，真实家具与人手精准遮挡 Zenith，语音指挥完成绕障、攀爬矮箱/沙发边缘与攻击交互；macOS 原生包可正常构建运行。

---

## M5 — 物理全身控制（WBC）与 Wanzer 专属 VLA 微调（进阶探索）
- [ ] **具身轨迹数据飞轮**：UE 与 Brain 自动录制 `(RGB-D, Proprioception, Instruction, Skill/Action Trace)` 标准数据集（含 3DGS 交互世界 LeRobot 数据集，详见 [`docs/3DGS_VLA_PIPELINE.md`](3DGS_VLA_PIPELINE.md)）
- [ ] **物理全身控制策略**：基于 UE 5.9 内置 **`LearningAgents`**（或导出 URDF/MJCF 到 MuJoCo / Isaac Lab）以 110 段原生动画作为运动先验，训练抗扰动复杂地形行走与攀爬策略
- [ ] **专属 VLA Action Expert 接入**：微调轻量 `3B` 级 VLA / `Qwen-VLA` / `GR00T` / `π0.5`，通过协议预留的 `vla_action_chunk`（12 维 `H`-归一化连续动作块，详见 [ADR-003](adr/003-3dgs-interactive-world-vla-loop.md)）直接驱动 UE AnimBP / Control Rig / Chaos WBC，并在 L2 Benchmark 与实拍摄像头 Zero-Shot 场景上与 M2/M3 基线量化对比

**DoD**：完成至少 1 组非结构化真实场景下的连续动作 VLA/WBC 闭环对比评测。

---

## 并行专项（G0–G4）：视频 3DGS 交互世界与端到端 VLA 闭环

> 详细 Review 与技术规划见 [`docs/3DGS_VLA_PIPELINE.md`](3DGS_VLA_PIPELINE.md)、[`docs/VLA_CAMERA_AND_TRAINING_SURVEY.md`](VLA_CAMERA_AND_TRAINING_SURVEY.md)、[`docs/REAL2SIM_3DGS_VS_MESH_SURVEY.md`](REAL2SIM_3DGS_VS_MESH_SURVEY.md) 及 [`docs/adr/003-3dgs-interactive-world-vla-loop.md`](adr/003-3dgs-interactive-world-vla-loop.md)。该专项与 M3/M4 主线解耦并行，采取 **“先基于现成精品 3DGS 场景（`Back to the future cafe`, 997k splats）前置验证混合渲染与 Niagara 交互（G0–G1），再补齐自拍视频重建（G2）与端到端 VLA 训练（G3–G4）”** 的敏捷路径。

- [x] **G0 — 现成 3DGS 场景导入与 UE 5.9 混合渲染验证（已完成 ✅）**：启用内置 `GaussianSplat` + `Niagara` 插件，导入 `assets/local/3dgs/Back to the future cafe.zip`（`scene.ply`，`997,391` splats / SH3 / CC-BY 4.0，导入耗时 `0.84 s`，量化资产 `58.03 MB`）至 `L_3DGS_CafeSandbox`；落地 `M_3DGS_ContactShadow`（`AfterDOF BLEND_MODULATE` 无深度冲突接触阴影）、46 个点云提取隐藏碰撞代理与 `bInvertToneCurve=true` + `r.GaussianSplat.Depth=2` + `r.GaussianSplat.Velocity=1`；RTX 5080 DX12 7,945 帧实测稳态 **`3.86 ms / 258.8 FPS`（GPU `3.44 ms`）**，15/15 UE 自动化测试全绿；源码实证并记录 `TileRendering=1` 与 `bInvertToneCurve=true` 互斥约束
- [x] **G1 — 3DGS 局部物体切分与 Niagara 实时破坏闭环（已完成 ✅）**：落地 `tools/split_ply_prop.py`，从 `scene.ply` 拆分并局部归零 `prop_jukebox.ply`（`18,794` splats，1950 年代 Wurlitzer 点唱机）与 `prop_table_caddy.ply`（`3,206` splats，1 号卡座桌面餐巾盒/调料瓶组），并克隆邻域棋盘格地板（`+4,075` splats）与桌面（`+167` splats）无缝补平 `background.ply`（`979,633` splats）；UE 实现 `AWanzerInteractiveSplatPropActor`（不可见 Chaos 刚体代理 + `bCastHiddenShadow=true`）与编辑器自动化构建器 `UWanzerSplatNiagaraBuilder`，生成 `/Game/VFX/NS_Wanzer_SplatPropDeform`（Emitter 1：`UNiagaraDataInterfaceGaussianSplatReader → GPU SimStage Custom HLSL 塑性压瘪/焦黑灼烧/瞬时火光/高能爆裂（保留 SH0–SH3）→ Writer`，静止自动休眠满足 R4；Emitter 2：`UNiagaraSplatRendererProperties` 高斯碎屑与火花飞溅）；启用 `r.GaussianSplat.TileRendering=1` 并校准 `+0.35 EV` 曝光实现多 Proxy 零告警精确排序；接入 `AWanzerCharacter` 武器射线/冲刺碰撞、`UWanzerBrainClientSubsystem` 动态场景图同步（位移 `> 0.15 H` 即时上报）与 Brain 中文点唱机/调料瓶自然语言攻击规划（`N` 键一键复位）；RTX 5080 DX12 1,621 帧实测稳态 **`~172.6 FPS / 5.79 ms`**，UE 自动化测试 **`17/17`**（含真实 DX12 GPU RHI 校验）与 `brain/` `pytest` **`11/11`** 全绿
- [ ] **G2 — 视频输入 → 3DGS 自动化语义重建与度量网格管线**：落地 `tools/gs_reconstruct/`（1~2 min 多高度实拍视频 → `COLMAP` 位姿 + `ARKit/ChArUco/DA3` 度量标定 → `PGSR/2DGS + TSDF` 双资产重建 → Grounded-SAM2 多视角实例分割与底面补洞 → 导出 `scene_bundle.json` + 对齐碰撞/导航网格 + 物理与视锥覆盖门禁报告），无缝复用 G0/G1/G3 运行时。选型依据见 [`docs/REAL2SIM_3DGS_VS_MESH_SURVEY.md`](REAL2SIM_3DGS_VS_MESH_SURVEY.md)：外观层保持 3DGS，网格作为碰撞/导航/刚体的一等资产
- [x] **G3 — 协议升级、双路策略相机与 Domain Randomization、LeRobot 采数与端到端 VLA 微调（已完成 ✅）**（不阻塞于 G2，基于 `L_3DGS_CafeSandbox` 递进落地，详见 `docs/3DGS_VLA_PIPELINE.md §4.3`）：
  - [x] **Step 0 — 观察相机与离屏双路策略传感器解耦**（`AWanzerObserverCameraActor` + `AWanzerPolicyCameraRig` `exo_ar`/`head_ego` `224×224` + `image_mask` + Domain Randomization，commit `92427db`）
  - [x] **Step 1 — 协议与双端类型正式化**（`wanzer_12d_h_norm` 12D `vla_action_chunk`、10D `proprioception`、`PolicyImageMask`、`SceneObject.propState` + UE/Python 编解码与双端单测 `12/12 + 20/20`）
  - [x] **Step 2 — UE 60 Hz 连续动作执行器（Temporal Ensembling）与 10D/12D Oracle 真值采样器**（`UWanzerVlaActionExecutor` + `WanzerAR.G3.VlaActionExecutorAndOracleSampler`）
  - [x] **Step 3 — 3DGS 多任务随机化（自动 Reset + Oracle Rollout）与 LeRobot v2+ 双路视频流采数管线**（`AWanzerVlaDatasetRecorderActor` + `tools/export_lerobot_dataset.py` + 200-Episode 正式批采 `192/200` 成功、`11,519` 帧、`0.0 ms` 同步偏差）
  - [x] **Step 4 — RTX 5080 单卡微调 `SmolVLA (450M)` + `brain/` `VLAActionExpertBackend` 实时闭环与三组评测**（`tools/train_smolvla.py` + `tools/eval_vla_closed_loop.py` + `brain/src/wanzer_brain/vla/` + 异步解耦 VLA 推流与重连防踩踏，commit `9fd009f`；3,000 步全量微调实测峰值显存 `6,872 MB`、`~208 ms/chunk`、Seen/Unseen/单目 Dropout L1 **`0.03504 / 0.04631 / 0.04904`**）
- [ ] **G4 — Real-Camera Zero-Shot 迁移评测、打包运行时加载与 iOS 验证**：通过 `image_mask` 关闭 `head_ego`、仅喂 `exo_ar` 将 G3 模型切回 M1/M4 实时摄像头进行 Real-to-Sim-to-Real 迁移对比与 DAgger 纠偏；落地 `RegisterExternalProxySource` 运行时 `.ply` 加载与 iOS Mobile Deferred（`≤ 350k splats`）60 FPS 压测
