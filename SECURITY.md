# 安全漏洞、版权与违规内容私密举报指南 / Security & Takedown Policy

## 1. 请勿在公开 Issue 中披露敏感信息
无论是**安全漏洞**（如 JSON MOD 解析越界、本地桥接 SSRF 风险）、**个人隐私/密钥泄露**，还是**著作权/商标权/违规内容下架请求**，请**不要**直接发到公开 Issue，以免造成二次扩散或暴露举报人信息。

## 2. 私密举报渠道
> ⚠️ **`[PRE-PUBLISH BLOCKING PLACEHOLDER]`**：以下私密渠道分两步闭环（因 GitHub 官方仅对公开仓库提供 Private Vulnerability Reporting 功能）：
> - **公开前必须完成并实测**：填入并验证第 2 项项目专用非私人联系邮箱；
> - **转为 Public 后立即完成并实测**：第一时间在 GitHub 仓库设置中启用第 1 项 Private Vulnerability Reporting。

1. **GitHub Private Vulnerability Reporting（公开后立即启用）**：
   - **维护者开启入口**：仓库设为 Public 后，立即进入仓库 `Settings` → `Advanced Security`（旧界面称 `Code security`）启用 **`Private vulnerability reporting`**；
   - **外部举报提交入口**：启用后，举报人可在仓库 `Security`（或 `Security and quality`）→ `Advisories` → **`Report a vulnerability`** 提交私密报告（按 GitHub 权限仅仓库维护者及获授权协作者可见）。
2. **项目专用非私人联系邮箱（公开前必配并实测连通，版权下架 / 隐私撤除 / 合规通知）**：
   - `[PRE-PUBLISH: 填入已实测连通的项目专用开源事务邮箱，禁止使用个人实名邮箱]`

## 3. 响应与处置说明
1. **侵权与违规文件**：维护者收到具体文件路径与权属说明并核实后，将在第一时间隐藏或从官方仓库移除相关文件；
2. **凭据或密钥误提交处置（实话实说）**：一旦发现有效密钥/Token 曾进入公开 Git 仓库，首要动作是**立即通知相关方撤销/轮换该凭据**，随后配合清理仓库历史记录——但根据 Git 分布式特性，**无法保证从外部已克隆副本或第三方缓存中彻底抹除**，因此**撤销凭据永远是第一优先**。
