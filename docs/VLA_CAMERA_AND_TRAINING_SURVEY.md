# 主流 VLA 与具身机器人相机配置及训练范式调研（Survey & WanzerAR 选型）

> 版本：v0.1（2026-12）  
> 调研范围：ALOHA / Mobile ALOHA、Physical Intelligence `π0 / π0.5`（`OpenPI`）、NVIDIA `Isaac GR00T N1 / N1.5 / N1.7`、Hugging Face `SmolVLA`（`LeRobot`）、`OpenVLA-OFT`  
> 关联文档：[`docs/3DGS_VLA_PIPELINE.md`](3DGS_VLA_PIPELINE.md) · [`docs/REAL2SIM_3DGS_VS_MESH_SURVEY.md`](REAL2SIM_3DGS_VS_MESH_SURVEY.md) · [`docs/adr/003-3dgs-interactive-world-vla-loop.md`](adr/003-3dgs-interactive-world-vla-loop.md) · [`docs/ROADMAP.md`](ROADMAP.md)

---

## 1. 核心调研结论

在当代具身智能（Embodied AI）与端到端 VLA（Vision-Language-Action）系统中，视觉输入与训练管线已高度收敛到四条工程共识：

1. **多相机互补是标配而非可选项**：主流方案几乎全部采用 **“1 路外部/高位全局视角（Exo-centric）+ 1~2 路随动近距视角（Ego-centric / Wrist）”** 的多路配置——全局视角负责空间拓扑与大局避障，随动视角与执行器动作坐标系天然对齐，大幅提升精细对准精度与样本效率。
2. **通过 `image_mask` / `empty_cameras` 实现跨视角与跨本体兼容**：以 `OpenPI (π0/π0.5)` 和 `LeRobot (SmolVLA)` 为代表，模型接口为多相机预留标准槽位并配备布尔掩码（Mask），缺失相机填零并屏蔽 Attention，使同一套模型能无缝兼容 1 路、2 路或 3 路相机输入。
3. **训练目标全面转向“连续 Action Chunk + Flow Matching / 并行回归”**：相比早期 OpenVLA 自回归逐 Token 解码（~4 Hz），当前主流全部预测未来 \(K = 8\text{–}50\) 步连续动作块（Action Chunking），采用 **Flow Matching（流匹配）** 或 **双向并行 L1 回归**，兼顾多模态动作分布表达与 `10–100 Hz` 高频控制。
4. **“人类观察相机”与“策略观测相机”必须彻底解耦**：在仿真/3DGS 环境中，开发者自由观察的 Viewport 相机（带 HUD、自由飞行、可变宽高比）绝不能直接作为 VLA 输入；策略输入应由独立离屏传感器（固定分辨率 `224×224`、干净无 UI、按相机类型区分数据增强）采集。

---

## 2. 主流 VLA / 机器人框架横向对比

| 框架 / 平台 | 典型相机配置 | 分辨率 & 每帧 Token | 缺失视角兼容机制 | VLM 主干 & 动作头 | 动作表示 & Chunk 长度 | 典型控制频率 & 显存/算力画像 |
|---|---|---|---|---|---|---|
| **ALOHA / Mobile ALOHA**（Stanford） | **3~4 路**：静态版 `cam_high` + `cam_low` + 双腕；移动版 `cam_high` + 双腕 | `480×640`（降采样至 `224×224` 或 ResNet 编码） | 固定本体，通常不缺视角 | ResNet/ViT + ACT (CVAE) / Diffusion Policy | 连续关节角，\(K = 50\text{–}100\) | `25–50 Hz`；单卡消费级 GPU 可训 ACT/DP |
| **`π0` / `π0.5`**（Physical Intelligence / `OpenPI`） | **3 路标准槽位**：`base_0_rgb`（全局）+ `left_wrist_0_rgb` + `right_wrist_0_rgb` | `224×224`（`resize_with_pad`）；SigLIP 视觉 Token 拼接 | 原生 **`image_mask`** 字典；缺失相机填零且 `mask=False` | PaliGemma (3B) + 300M Flow-Matching Action Expert（`π0.5` 改用离散状态 Token + `adaRMSNorm` 注入时间步） | 连续动作块，\(K = 50\)（`π0.5` 微调常用 `16`），\(\text{dim} \le 32\) | `10–50 Hz`；LoRA 微调需 16–24 GB+ VRAM（视 batch/精度） |
| **`Isaac GR00T N1 / N1.5 / N1.7`**（NVIDIA） | **跨本体变长多视角**：人形用头部 `ego_view`（+双腕）；桌面臂用 `exterior` + 腕部 | `224×224` + Pixel Shuffle 压缩至 **64 tokens / 帧** | 可变相机数量：将所有视角图像 Token 拼入统一序列 | `N1/N1.5`: Eagle-2/2.5 VLM（冻结）+ Flow-Matching DiT（AdaLN）；`N1.7`: Cosmos-Reason2-2B (Qwen3-VL) | 连续动作块，\(K = 16\)；按 `embodiment_id` 分发独立 State/Action MLP | `20 Hz` 典型遥操；`N1.5-3B` 支持冻结 VLM 仅微调 DiT + FLARE 世界模型对齐 |
| **`SmolVLA`**（Hugging Face / `LeRobot`） | **最多 3 路**：`camera1`、`camera2`、`camera3`（支持 `--rename_map` 任意映射） | 全局图 + Pixel Shuffle 压缩至 **64 tokens / 帧**（禁用 Tiling 提速） | 原生 **`--policy.empty_cameras=N`** 自动补空槽并 Mask | **450M 总参**：SmolVLM-2（跳层至 \(L/2\) 减半计算）+ ~100M 交错 Cross/Self-Attn Flow Matching Expert | 连续动作块，\(K = 50\) | 高吞吐（消费级单卡可实时）；**单卡 RTX 5080 16GB 极友好**（20k 步 ~数小时） |
| **`OpenVLA-OFT`**（Stanford） | **单路升级为多路**：`full_image`（第三人称）+ `wrist_image`（单/双腕）+ FiLM 调制 | `224×224`；双视觉编码器每视角 256 patch tokens | 按任务配置拼接视角（如 LIBERO 2-cam / ALOHA 3-cam） | 7B VLM + 双向注意力并行解码（Parallel Decoding）+ 连续 L1 回归 | 连续动作块，\(K = 8\)（LIBERO）/ \(K = 25\)（ALOHA） | `71.4–109.7 Hz`（A100，较原版 4.2 Hz 提速 26×）；7B LoRA 显存门槛较高（3-cam ~38 GB） |

---

## 3. 关键架构与训练细节拆解

### 3.1 为什么“全局视角 + 随动视角”效果显著优于单视角？
以 `OpenVLA-OFT` 在 LIBERO-Long 上的消融实验为例（[arXiv:2502.19645](https://arxiv.org/abs/2502.19645)）：
- 仅单视角第三人称 + 并行连续动作块：成功率 `90.7%`；
- **加入腕部随动相机 + 本体状态（Proprioception）后**：成功率进一步跃升至 **`94.5%`**，且吞吐仍保持 `71.4 Hz`。

本质原因有三点：
1. **消除手眼/机体遮挡**：外部视角经常被机器人自身躯干或周围障碍挡住交互接触点；随动相机直接贴近执行末端或机甲正前方，提供无遮挡近距细节。
2. **坐标系对齐（Egocentric-Action Alignment）**：随动视角的画面中心天然对应本体前方/执行方向，模型无需从纯外部视角反复隐式求解复杂的相机-机体相对旋转矩阵，**样本效率显著提高**。
3. **全局拓扑不丢失**：单靠第一人称视野狭窄（强 POMDP），容易撞到侧后方障碍或丢失远端目标；外部全局视角补全空间布局与路径信息。

### 3.2 差异化数据增强与视觉 Token 压缩（工程最佳实践）
- **对外部视角与随动视角区别做空间增强**（源自 `OpenPI` `src/openpi/models/model.py`）：
  - **非腕部/外部视角**：施加 `RandomCrop(95%) + Resize + Rotate(±5°) + ColorJitter(brightness=0.3, contrast=0.4, saturation=0.5)`，提升抗相机安装偏移与光照变化能力；
  - **腕部/随动视角**：**只做 ColorJitter，不做随机裁剪和旋转**，避免破坏随动视角与动作方向的精确几何对齐！
- **视觉 Token 预算控制**：
  - `GR00T N1/N1.5` 与 `SmolVLA` 均通过 **Pixel Shuffle** 将每路 `224×224` 图像压缩至 **64 tokens / 帧**（且禁用高分辨率分块 Tiling），使 **2 路相机仅需 128 visual tokens**，大幅压低 VLM Prefill 延迟与显存占用，是 `10–20 Hz` 实时闭环的关键。
- **冻结 VLM 主干 + 跳层特征（Layer Skipping）**：
  - `GR00T N1.5` 实证表明，在预训练与微调期**冻结 VLM 主干**反而显著提升了语言指令遵循与新物体泛化能力；
  - `SmolVLA` 仅取 VLM 前一半层（\(N = L/2\)）的特征喂给 Action Expert，在几乎不损精度的前提下将 VLM 与动作头推理开销减半。

### 3.3 动作生成目标：Flow Matching 成为当前绝对主流
`π0 / π0.5`、`GR00T N1 / N1.5` 与 `SmolVLA` 均采用 **Conditional Flow Matching（条件流匹配）** 训练连续 Action Expert：
- **训练期**：采样高斯噪声 \(\epsilon \sim \mathcal{N}(0, I)\) 与时间步 \(t \sim \text{Beta}(1.5, 1)\)（或均匀分布），构造插值噪声动作块 \(x_t = t \cdot \epsilon + (1 - t) \cdot A\)，目标速度场 \(u_t = \epsilon - A\)，最小化均方误差 \(\|v_\theta(x_t, t, o_t) - u_t\|^2\)。
- **推理期**：从纯噪声出发，用欧拉法迭代 **4–10 步**去噪即生成完整的连续动作块 \(A_t = [a_t, \dots, a_{t+K-1}]\)，兼顾多峰轨迹表达（如从左侧或右侧绕过同一障碍物不会平均成“迎头撞上去”）与毫秒级低延迟。
- **世界模型联合对齐（FLARE，GR00T N1.5）**：在 Flow Matching 损失之外加入 `0.2` 权重的未来隐表征预测对齐损失（Future Latent Representation Alignment），使模型还能从无动作标注的纯人类第一人称视频中汲取物理交互先验。

### 3.4 LeRobot 多路视频流数据标准（v2+）
Hugging Face `LeRobot` 已成为开源 VLA 数据集的事实标准，原生支持多路相机流与严格时间戳对齐：

```text
datasets/wanzer_vla_v1/
├── meta/
│   ├── info.json                                   # 特征 Schema、FPS、相机列表与视频编解码信息
│   ├── episodes.jsonl                              # 每条 Episode 的指令、场景 ID、任务成败元数据
│   └── tasks.jsonl                                 # 自然语言指令索引表
├── data/chunk-000/
│   └── episode_000000.parquet                      # timestamp, observation.state, action, image_mask 等标量/向量列
└── videos/chunk-000/
    ├── observation.images.exo_ar/episode_000000.mp4     # 路 1：外部 AR 第三人称随机视角（224×224 / 384×384）
    └── observation.images.head_ego/episode_000000.mp4   # 路 2：Zenith 头部第一人称随动视角（224×224）
```

微调不同模型时无需重录数据，只需通过映射即可接入：
- **SmolVLA**：`--rename_map='{"observation.images.exo_ar":"observation.images.camera1","observation.images.head_ego":"observation.images.camera2"}' --policy.empty_cameras=1`
- **OpenPI (`π0 / π0.5`)**：将 `exo_ar → base_0_rgb`、`head_ego → left_wrist_0_rgb`、`right_wrist_0_rgb → zeros (image_mask=False)`。

---

## 4. 面向 WanzerAR（Zenith HW2）的落地架构选型

结合 `WanzerAR` 的双重运行形态——**形态 1：UE 5.9 3DGS 交互世界（自由视角）** 与 **形态 2：G4 真实手机/桌面单摄像头 AR（仅外部第三人称视角）**——确定如下设计方案：

### 4.1 观察相机与策略相机彻底解耦
1. **Observer Viewport Camera（人类观察/调试主视口）**：
   - 与 VLA 训练和推理**完全无关**；
   - 升级为可自由切换的观察系统（`FreeFly` 自由飞行 / `Orbit` 环绕 Zenith / `HeadPreview` 头部预览 / `FixedAR` 固定验收机位），开发者可任意拉近观察 Niagara 压瘪、火星与机甲动作，不污染模型输入。
2. **Policy Sensor Cameras（独立离屏 `USceneCaptureComponent2D`）**：
   - 直接采集干净的 `224×224` RGB 渲染目标（**无 HUD 文字、无调试线、无宽高比畸变**），包含两路：
     - **`exo_ar`（主视角，必选）**：放置在 3DGS 原始拍摄覆盖视锥包络内的外部第三人称相机；每个 Episode 做位置/俯仰/焦距 **Domain Randomization**，与 M1/M4 手机及桌面摄像头分布对齐。
     - **`head_ego`（辅助随动视角，可选）**：挂载于 Zenith 头部骨骼挂点，随上身瞄准朝向转动，直接对齐机体局部动作坐标系；为规避 3DGS 在极低贴地机位的外推伪影，优先在 `room` 尺度或高质量多角度重建场景启用，并在近距裁剪与视锥边界内校验画质。

### 4.2 用 `image_mask` + View Dropout 统一 3DGS 双视角与 G4 单目实拍 AR
- **训练期（G3）**：借鉴 `OpenPI` 的 `image_mask` 机制，在 LeRobot 数据加载器中对 `head_ego` 实施 **View Dropout（30%–50% 概率将 `head_ego` 置零且 `image_mask["head_ego"] = False`）**；数据增强遵循 OpenPI 规范——对 `exo_ar` 做轻度裁剪/旋转/色彩抖动，对 `head_ego` 仅做色彩抖动以保真瞄准几何。
- **推理期**：
  - **在 3DGS 交互世界运行时**：双路全开（`exo_ar=True, head_ego=True`），发挥“全局绕障 + 第一人称精确瞄准/遮挡判断”的最强性能；
  - **在 G4 切回真实手机/桌面单摄像头 AR 时**：仅传入真实摄像头融合画面 `exo_ar`（`head_ego` 置零且 `mask=False`），**同一套 VLA 权重直接 Zero-Shot 退化运行**，无需维护两套割裂模型。

### 4.3 RTX 5080 16GB 单卡训练选型路线（两档递进）
| 阶段 | 推荐基线模型 | 参数量 | 选择理由 |
|---|---|---|---|
| **G3 Phase A（快速打通闭环）** | **`SmolVLA`（`lerobot/smolvla_base`）** | `450M`（350M VLM + 100M Flow-Matching Expert） | 原生适配 LeRobot 多路视频流与 `empty_cameras`；每帧 64 tokens，双相机仅 128 tokens；RTX 5080 16GB 可全量微调 Action Expert，数小时跑通首版 10–20 Hz 闭环 |
| **G3 Phase B（强语义泛化升级）** | **`GR00T-N1.5-3B` 或 `π0.5 (3B)` QLoRA / 冻结 VLM 微调** | `~3B` | 更强的开放词汇空间理解与长程指令泛化；冻结 VLM 仅训 DiT / LoRA 适配层可在 RTX 5080 16GB 单卡微调，且具备向云端 A100/H100 无缝扩容能力 |

---

## 5. 参考资料

1. **Physical Intelligence — OpenPI (`π0` / `π0.5`)**：[github.com/Physical-Intelligence/openpi](https://github.com/Physical-Intelligence/openpi)（`src/openpi/models/model.py`、`pi0_config.py`）
2. **NVIDIA — Isaac GR00T N1 / N1.5**：[GR00T N1 Paper (arXiv:2503.14734)](https://arxiv.org/abs/2503.14734)、[GR00T N1.5 Research Page](https://research.nvidia.com/labs/gear/gr00t-n1_5/)、[HuggingFace `nvidia/GR00T-N1.5-3B`](https://huggingface.co/nvidia/GR00T-N1.5-3B)
3. **Hugging Face — SmolVLA & LeRobot**：[SmolVLA Paper (arXiv:2506.01844)](https://arxiv.org/abs/2506.01844)、[LeRobot SmolVLA Docs](https://huggingface.co/docs/lerobot/smolvla)、[Rename Map & Empty Cameras](https://huggingface.co/docs/lerobot/rename_map)
4. **Stanford — OpenVLA-OFT**：[Fine-Tuning Vision-Language-Action Models: Optimizing Speed and Success (arXiv:2502.19645)](https://arxiv.org/abs/2502.19645)
5. **Stanford — ALOHA / Mobile ALOHA**：Action Chunking with Transformers (ACT) & Bimanual Multi-Camera Manipulation
