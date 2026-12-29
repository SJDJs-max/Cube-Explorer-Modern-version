# 从源码构建（Windows x64）

在源码根目录打开 PowerShell，依次执行：

```powershell
# 1. 准备便携工具链和剪枝表（首次需要联网下载）
.\scripts\bootstrap.ps1

# 2. 编译并运行全部测试，同时构建 MCP 程序
.\scripts\build.ps1 -Test -BuildMcp -InstallMcpDependencies

# 3. 生成便携版目录和压缩包
.\scripts\package.ps1
```

工具、缓存、临时文件和产物都放在源码目录内，不安装到系统，也不修改系统 PATH。

## 工具版本

| 工具 | 版本 |
|---|---|
| GCC / MinGW-w64 | 15.1.0（Qt 官方匹配包） |
| CMake | 3.30.5 |
| Ninja | 1.12.1 |
| Qt Base | 6.12.0，Windows x64 MinGW |
| CPython（仅用于 MCP） | 3.13.17 x64 |

下载地址和 SHA-256 固定在 `downloads` 目录的锁定文件中，摘要不符时立即停止。MCP 的 Python 依赖版本见 `mcp\requirements.lock`。

`downloads` 的锁定文件和 `tables\original` 的剪枝表不在 Git 仓库里，它们随发布包中的 `corresponding-source.zip` 提供。从 Git 仓库构建时，请先把这两个目录从该压缩包复制到源码根目录。

## 剪枝表

普通求解使用原版 Cube Explorer 的四份表，放在 `tables\original`：

| 文件 | 字节数 | SHA-256 |
|---|---:|---|
| `RawFlipSlice` | 257720 | `74968A47A6A81EEE2C02FC3455880D675ED4F99BCC75284827B5DC08DED480C1` |
| `flipUDslice.move` | 6958440 | `9826AAEDE5395CAD22CA38BA2282B204E0A9D0E7C068330B8847CC24D940AF86` |
| `phase1PF.prun` | 28181682 | `E80A287108DE80BF5318B545955D400B5A5139C62BBA2D5E207F905D6DA89832` |
| `phase2PF.prun` | 22321152 | `7D12DDB25A087E8CEACE34FAC61B52668C489846B9296DFC6F05D49233831831` |

表缺失时，也可以从已有的原版程序目录复制：

```powershell
.\scripts\bootstrap.ps1 -OriginalTableDirectory '原版程序所在目录'
```

## 其他入口

- `scripts\build-core.ps1 -Test`：只编译并测试 C++ 核心，不需要 Qt。
- `scripts\bootstrap.ps1 -Offline -VerifyOnly`：只检查工具和表是否齐全。
- `scripts\package.ps1 -Rebuild`：先构建和测试，再打包。
