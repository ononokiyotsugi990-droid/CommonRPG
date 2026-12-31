# 编译与单元测试上手指南 / Build & Test Quickstart (`v0.1-preview`)

> 本指南面向希望在 5 分钟内验证或贡献 `Plugins/CharacterFramework` 的人类开发者与 AI 开发者。

---

## 1. 参考开发环境（Reference Environment）
- **操作系统**：Windows 11 64-bit
- **游戏引擎**：Unreal Engine **5.9.0**（请通过 Epic Games 官方合法安装，本仓不包含引擎文件）
- **C++ 工具链**：Visual Studio 2022（17.14+，MSVC v143 / `14.44+`）与 Windows 11 SDK (`10.0.26100.0`+)
- **脚本工具**：Python 3.10+（仅用于运行零依赖的 `tools/redact_check.py` 脱敏自检脚本）

---

## 2. 将 `CharacterFramework` 接入空白 UE 5.9 C++ 工程
1. 在 Unreal Engine 5.9.0 中新建一个空白 C++ 工程（例如 `CommonRPGDemo`）；
2. 将本仓库中的 `Plugins/CharacterFramework/` 完整复制到 `<YourProject>/Plugins/CharacterFramework/`；
3. 使用 UnrealBuildTool 编译编辑器目标：
   ```powershell
   & "<UE59_ROOT>\Engine\Build\BatchFiles\Build.bat" <YourProject>Editor Win64 Development `
     -Project="<YourProject>\<YourProject>.uproject" -WaitMutex -FromMsBuild
   ```
4. 确认 `CharacterCore` 与 `CharacterRuntime` 两个模块均编译 0 错误。

---

## 3. 运行自动化单元测试（无头模式）
编译完成后，通过 `UnrealEditor-Cmd.exe` 运行插件内置自动化单元测试（示例含 `300s` 超时控制，须同时验收**进程退出码 `= 0`** 且日志中实际执行单测数 `Passed > 0`、`Failed = 0`）：
```powershell
$p = Start-Process -FilePath "<UE59_ROOT>\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" `
  -ArgumentList @(
    "`"<YourProject>\<YourProject>.uproject`"",
    "-ExecCmds=`"Automation RunTests CommonRPG.CharacterCore`"",
    "-TestExit=`"Automation Test Queue Empty`"",
    "-unattended", "-nop4", "-nosplash", "-NullRHI", "-stdout"
  ) -NoNewWindow -PassThru
if (-not $p.WaitForExit(300000)) { $p.Kill(); throw "Automation test timed out (>300s)" }
if ($p.ExitCode -ne 0) { throw "Automation test failed with exit code $($p.ExitCode)" }
```

### Phase A 空白工程官方实测留证表（`v0.1-preview` 已实跑回填）
| 字段 | 实测记录 |
| --- | --- |
| 受测源码 Commit SHA | `fd5fd939d3ee763c981e822d2f64e571b6a8fc68` |
| `Plugins/CharacterFramework` 目录树哈希 | `b9ded684bd639415c1141c02e8f1277800bc5d59` |
| 测试套件精确前缀 | `CommonRPG.CharacterCore`（5 项：`DerivedStatsAndCapabilities`、`DualSlotSaveRotation`、`ModPackValidation`、`PresetSchemaAndMigration`、`TraitsAndReputation`） |
| 编译结果（`CharacterCore` + `CharacterRuntime`） | 空白 UE 5.9.0 宿主 `CommonRPGHostEditor Win64 Development`：`ExitCode = 0`，`0` 编译错误 |
| 自动化单测退出码与计数（Exit / Passed / Failed） | `ExitCode = 0` · **`5 Passed / 0 Failed`** · `0 Fatal / 0 Error`（超时上限 `300s`） |

---

## 4. 提交日志/PR 前强制本地脱敏辅助检查
在将任何编译或测试日志贴入公开 Issue / PR 前，运行辅助扫描脚本（并配合人工复核确认无残留隐私）：
```bash
python tools/redact_check.py --root <待检查目录或日志文件>
```
确认输出 `PASS (0 findings)` 后再上传（该工具对命中项做打码与路径脱敏处理，辅助降低二次泄密风险）。
