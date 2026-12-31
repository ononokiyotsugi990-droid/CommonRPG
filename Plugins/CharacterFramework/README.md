# Character Framework

UE 5.9 角色插件。可以单独使用角色数据和规则，也可以接入骨骼网格，在游戏运行时调整比例、外貌与穿搭。插件不附带角色模型、场景或本地视觉模型。

**全链路开源声明**　本插件源码、单元测试与文档均由多 AI 依据发起人核心想法协作生成、经多方独立审查并由发起人审阅拍板，采用根目录 `LICENSE`（`MPL-2.0`）开源（详见根目录 [`PROVENANCE.md`](../../PROVENANCE.md)）。欢迎社区开发者与 AI 按 `MPL-2.0` 自由二创与深度改造。

## 先看边界

```text
宿主项目
├─ 角色控制、交互、碰撞、UI、阵营名称、改装目录、MOD 目录、本地视觉观察
├─ 调用 CharacterRuntime  ── 骨骼、分件、材质、Morph、比例变形
│            ↓
└─ 调用 CharacterCore     ── Schema、预设、能力、特征、社交、MOD 校验
```

[CharacterCore](Source/CharacterCore/Public) 依赖 Core、CoreUObject，私有依赖 Json。规则无需 UWorld、Actor 或具体资源。文件接口接收宿主指定的目录。[CharacterRuntime](Source/CharacterRuntime/Public/CharacterAppearance.h) 依赖 Engine 和 CharacterCore。宿主提供输入、渲染资产和游戏规则的使用方式，插件对宿主工程零反向依赖。

### 五条接入约束

| 约束 | 实现和检查方法 |
| --- | --- |
| I03 分侧能力与修饰器隔离 | `FCharacterDerivedStats::Evaluate` 从源参数算出基础属性。`FCharacterAugmentSpec::Apply` 修改派生副本。实现 `ICharacterCapabilityProvider` 时按动作、左右侧过滤 `FCharacterModifier`，同一侧的同一 `SourceId` 仅计一次。验证右臂增强时左臂不变。 |
| I05 普通界面隐藏精确 kg | 玩家看到“够不到”“提不动”“已拿起”等反馈。精确重量、输出和距离留在诊断日志、测试报告或开发工具中。 |
| I07 双槽只持久化源数据 | `FCharacterPreset::Save` 轮换两个 JSON 槽位，`Load` 选代数最高的有效槽。不要把改装、临时增强、能力、评语或声誉塞进 `Values`。 |
| I11 本地视觉模型只读观察 | 宿主 `FStudioVisual` 仅向本机回环服务发起观察并禁止重定向。`FCharacterVisualNote` 只供展示。参考图捏人走独立的提案、清洗、预览和确认流程，模型无法直接调用存档或社交接口。 |
| X5 根缩放只算一次 | 触及距离为 `(参考臂链长度 × 该侧臂长比例 + PalmOffsetCm) × ActorWorldScale`。最终根缩放已含身高与腿长补偿。不要再乘 `Preset.Scale`。 |

## 接入新角色

1. 将插件放在项目 `Plugins/CharacterFramework`，在项目中启用。在使用方的 `Build.cs` 中加入模块依赖。只需要预设和计算时只加 `CharacterCore`。若公开头文件暴露这些类型，就将相应依赖放到 `PublicDependencyModuleNames`。
2. 创建 `UCharacterDefinition` 数据资产。为 `Body` 指定主骨骼网格和唯一槽名。`BaseParts` 存放头、发等常驻分件，与身体共享参考骨架。第一人称需要隐藏的分件勾选 `bHideInFirstPerson`。一体头部使用 `bIntegratedHead` 和 `HeadBone`。
3. 配置 `Outfits` 和 `Palettes`，各列表首项作为默认。衣物可覆盖同槽常驻件，不能覆盖身体。衣物缺网格时按表顺序寻找首个同槽有效件。`Surfaces` 的 `Index` 选择材质槽，`Channel` 对应配色表，`Parameter` 指定向量参数。勾选 `bFaceLighting` 后用 `SetKeyLightDirection` 更新 `HeadLight`。
4. 配好下述骨链与参数后，宿主创建 `UCharacterAppearance`，赋予 `Definition`。在 `BeginPlay` 调用 `InitializeParts(身体骨骼组件)`。成功后用 `FCharacterPreset::Defaults(Appearance->Schema())` 创建初始预设，每次编辑后调用 `ApplyPreset`。宿主同步更新胶囊、根缩放、相机和派生能力。可用 `SetFirstPerson` 和 `SetOutline` 改变显示。
5. 换模型时先用新定义的 `MakeSchema()` 在预设副本上尝试 `Migrate`，校验新骨链后调用 `ChangeDefinition`。仅在成功后切换预设、重新计算能力并用新 Schema 重读 MOD。分件采用硬引用与主姿态跟随，独立发骨动画、按需串流及自动裁剪需要另行实现。

### 模型适配器

在 `UCharacterDefinition.Adapter` 填写 [FCharacterModelAdapter](Source/CharacterCore/Public/CharacterPreset.h)。每行三个骨骼必须是参考骨架上连续的直接父子，左右手末端要不同。

| 字段 | 顺序 | 默认骨名 |
| --- | --- | --- |
| `Left` | Upper → Lower → Hand | `upperarm_l → lowerarm_l → hand_l` |
| `Right` | Upper → Lower → Hand | `upperarm_r → lowerarm_r → hand_r` |
| `LeftLeg` | Thigh → Calf → Foot | `thigh_l → calf_l → foot_l` |
| `RightLeg` | Thigh → Calf → Foot | `thigh_r → calf_r → foot_r` |

`PalmOffsetCm` 是手骨到掌握点的未缩放补偿，默认 8 cm，必须有限且非负。`ResolveArms` 按参考姿态计算肩点及两段臂长。`PrepareRig` 按已启用的长度参数校验相应骨链。若中间夹有扭转骨，需要先调整适配方案。开启双侧控制后分别测试最短、最长、非对称比例和手脚末端缩放。

### 滑块与存档

`FCharacterParameter` 的 `Id` 需要稳定且唯一，`Minimum < Maximum`，`Initial` 在范围内。`Scale` 最多一项，基准取正的 `ScaleReference`，否则取 `Initial`。`BoneLength` 的 `Target` 为 `ArmLength` 或 `LegLength`，100 表示原长。分侧覆盖键为 `body.arm_length_l` 和 `body.arm_length_r`，`LinkArms()` 清除覆盖。`Morph` 的对称范围且初值为零时保留负权重，其余按 0–1 映射。`Color` 在 `Low` 和 `High` 间插值。`Slot` 留空时应用至各可用分件。

读写使用相同目录、Schema 和文件前缀。默认前缀 `Studio` 保持旧调用兼容，其他宿主可显式传入自己的前缀。v1 根键仅有 `version`、`generation`、`id`、`outfit`、`palette`、`parameters`。白模默认有九项参数，解开臂长联动可另有分侧键。旧档缺少新增可选参数时补初值，缺少 `bRequiredInV1` 参数则拒绝该槽。已保存的非活动参数可随模型迁移保留，MOD 模板只能使用当前 Schema 注册的参数。

## 写一个可热加载的 MOD

在示例项目根目录新建 `Saved/Mods/mod.json`，用 UTF-8 保存以下完整示例。它使用白模的滑块和特征，不需要安装视觉模型。

```json
{
  "augments": [
    {
      "Id": "demo.grip",
      "Name": "红隼辅臂",
      "Slot": "RightArm",
      "OutputBonusKg": 14,
      "LegSupportBonus": 0,
      "AgilityDelta": -2
    }
  ],
  "npcs": [
    {
      "Id": "demo.guide",
      "Name": "巡山向导",
      "FactionId": "demo.trail",
      "Weights": {
        "Balanced": 4
      },
      "FavorAt": 3,
      "WaryAt": -3
    }
  ],
  "templates": [
    {
      "Id": "demo.runner",
      "Name": "山地跑者",
      "Values": {
        "body.build": 35,
        "body.leg_length": 108
      }
    }
  ]
}
```

运行示例宿主 `-game -StudioBlank`，启动时会扫描目录。游戏运行中改完文件按 **F8** 重新加载。测试模式 `-StudioS5Check` 会使用独立目录，其余回归测试不读取用户 MOD。

1. 在工坊的“离线模板”点击“山地跑者”。体格预览为 35，腿长为 108%。点击“撤销 AI 捏人”恢复首次预览前的快照，或点击“确认预览”后再保存。连续切换模板都以同一快照为起点。
2. 按 **Tab** 进入房间。只装这一个包时，从未安装状态按四次 **U** 切至红隼辅臂，下一次卸下。默认白模右臂输出增加 14 kg，左臂不变。用 **G** 切到近重箱，按 **E** 右手拿起或放下，**Q** 测左手。
3. 从尚未拜访状态按五次 **N** 找到巡山向导。**Y** 切换策略，**H** 执行。默认白模触发 `Balanced`，权重 4 达到好感阈值 3。友好搭话按总分 60 判定成功，连续两次得分应为 72、80。`demo.trail` 声誉由 0 变为 8、16。

### 文件格式与失败处理

[解析器](Source/CharacterCore/Private/CharacterModPack.cpp) 只接受纯数据。根对象可包含 `augments`、`npcs`、`templates` 中的一种或多种，至少一个条目，每个数组最多 32 条。每条都要有 `Id` 和 `Name`，下表列出的其他字段也必须提供。不要添加脚本、资源路径或额外字段。

| 类型 | 其他必填字段与范围 |
| --- | --- |
| 改装 | `Slot` 取 `RightArm`、`BothArms` 或 `Legs`。`OutputBonusKg` 每臂 −20 到 40，`LegSupportBonus` 为 0 到 80，`AgilityDelta` 为 −30 到 30。臂槽的腿部加成必须为 0，腿槽的臂输出必须为 0。 |
| NPC | `FactionId` 指定声誉组。`Weights` 给 1 至 32 个特征 ID 设置有符号 32 位整数权重，读入时限制到 −20 至 20。`FavorAt` 为 1 至 100 的整数，`WaryAt` 为 −100 至 −1 的整数。未命中特征时无感。 |
| 模板 | `Values` 是当前角色的滑块 ID 到有限数值的映射，至少一项。超出定义范围或包含未知键就拒绝。解析时先在默认预设副本上执行 `ApplyProposalSafely`，按滑块取整。预览仍经 `FCharacterProposalPreview`，不直接合并 JSON 到存档。 |

- `Id`、`FactionId` 和权重键长度 1–48，以 ASCII 字母开头，后续可用 ASCII 字母、数字、点、下划线和连字符。禁用 `None`、连续点和末尾点。建议以作者或包名作前缀。条目 ID 跨类型按 `FName` 比较，忽略大小写。共用 `FactionId` 会共用声誉。`FCharacterReputationState` 使用 `Get`、`Change`、`Reset` 和只读 `GetScores`，读写都限制在 −100 到 100。
- `Name` 不能全为空白，最多 48 个 UTF-16 码元。建议使用简短的中英文，避免控制字符、双向格式符和代理对。数字不能用引号包裹。对象内不允许重复键，嵌套最多四层，读取上限为 4096 个 JSON 记号。
- `FCharacterModPack::Load(Directory, Leaf, Schema, Diagnostics)` 由宿主指定可信目录和单个文件名。文件名最多 120 字符，只用字母、数字、下划线、连字符和点，不能含连续点。只读非空、最大 256 KiB 的 UTF-8 JSON，可带 BOM。Windows 读取器要求本机固定磁盘，拒绝路径穿越、重解析点、多硬链接和非普通文件。打开后用 `GetFinalPathNameByHandleW` 核对完整路径，并从同一句柄读取。其他平台当前拒绝导入。
- 单文件失败时保留调用方原有的包并向 `TArray<FString> Diagnostics` 追加原因。宿主目录管理器可每次从内置内容重建，仅扫描顶层按文件名排序的前 32 个 JSON。总计最多新增 32 件改装、4 名 NPC、8 个模板。与内置 ID 或已接纳条目冲突、以及超过容量的文件会整包跳过，其他文件独立处理。
- 将文件移出目录再按 **F8** 即可卸载。重载会卸下当前改装，若涉及自定义 NPC 且房间交互已开启，还会重建交互物件。失效文件的条目不会保留。声誉只在当前交互实例内存中，已经确认并保存的滑块值不依赖 MOD 文件。

## 编译和自测

请参见仓库根目录 [`BUILD.md`](../../BUILD.md)，将本插件目录放入任意空白 Unreal Engine 5.9 C++ 工程的 `Plugins/CharacterFramework/` 下即可完成编译并运行插件内置自动化单元测试（无宿主依赖、不依赖任何私有资产或本地视觉模型）。
