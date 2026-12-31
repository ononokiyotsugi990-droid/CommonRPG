# CommonRPG 权属溯源与多 AI 共创声明 / Provenance & AI Generation Record

## 1. 全链路公开声明（请所有使用者与贡献者知悉）
**本项目的开源方案、框架源码、自动化工具、开源文档及后续合规开源资产，均由多 AI 依据发起人的核心想法协作生成，经由多方独立交叉审查，最终由发起人审阅拍板定案。**

发起人为零编程基础的游戏玩家，负责提出核心创意、架构目标、审美标准、取舍裁决与最终实机体验验收；多 AI 分别承担架构与编码实现、独立静态审查、合规与盲审复核及技术文档整理。

---

## 2. 开源授权权属基础（对应 `MPL-2.0` 第 2.5 节 Representation）
为使本仓库发布的框架代码与文档在 `MPL-2.0` 第 2.5 节下具备可追溯的生成与核验留痕（注：人类拍板本身不替代版权与条款核查，须配合下方逐项记录）：
1. **人类主导与决策留痕**：所有里程碑目标、协议选型、架构取舍与版本放行均由发起人明确拍板并记录决策编号（内部项目决策台账 + 多方盲审裁决单）。
2. **源码生成与独立核查**：
   - Phase A 导出 `Plugins/CharacterFramework` 前，逐文件核查源码仅引用标准 C++ 与 Unreal Engine 公开模块接口，并留存本批代码的生成工具批次、第三方相似性人工复核记录及人工验收留痕（不作脱离核查证据的绝对法律保证）；
   - 所有受 `MPL-2.0` 覆盖的自研源码与脚本文件须加注标准许可标识（`SPDX-License-Identifier: MPL-2.0` 或 Mozilla Exhibit A 声明头），并与根目录 `LICENSE` 与 `NOTICE` 一致。
3. **第三方资产与上游 AI 工具确权隔离**：
   - **Phase A（`v0.1-preview`）不包含任何 3D 网格、贴图或音频资产**；
   - Phase B 及以后拟纳入公开仓的任何原创或 AI 辅助生成的 3D/2D/音频资产，必须先在 `ASSET_LICENSES.md` 中逐件登记生成工具、对应版本服务条款（ToS）对开源再分发的权属核查结论与哈希值，未经核清绝不入仓。
4. **外部社区贡献者**：提交 PR 即确认贡献者具备所提交内容的合法授权并同意按 `MPL-2.0` 开放（详见 [`CONTRIBUTING_RFC.md`](CONTRIBUTING_RFC.md)）。

---

## 3. 版本发布溯源登记表（仓内记录受测基线；最终发布 SHA 与终扫留证记于仓外 Release 记录）

> 注：为避免 Git 提交自引用自身 SHA 的逻辑矛盾，本表仅记录**受测源码提交 SHA**与 **`Plugins/CharacterFramework` 目录树哈希**；实际推送的**最终发布 Commit SHA**、**两提交插件目录树哈希一致核验**、全文件清单哈希以及对最终发布 SHA 的全历史 `redact_check.py --git-all` 扫描结果，统一登记在**提交外部的 GitHub Release 验证说明**中并锁定推送目标 SHA。

| 发布版本 | 受测源码 Commit SHA | `Plugins/CharacterFramework` 目录树哈希 | 生成工具与条款核查批次 | 第三方相似性/人工核验记录 | 外置 Release 验证记录 | 发起人拍板状态 |
| --- | --- | --- | --- | --- | --- | --- |
| `v0.1-preview`（待导出） | `[PRE-PUBLISH]` | `[PRE-PUBLISH: git rev-parse <SHA>:Plugins/CharacterFramework]` | `[PRE-PUBLISH: 登记所用模型/工具与当时条款核查]` | `[PRE-PUBLISH: 0 受限代码/0 3D 资产/0 .uasset]` | 发布时记于 GitHub Release Notes（最终推送 SHA + 树哈希一致核验 + 终扫 PASS） | 待 Phase A 实际导出与编译验证后最终拍板 |
