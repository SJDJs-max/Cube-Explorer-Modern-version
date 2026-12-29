"""Assemble the portable app, corresponding source, notices and release hashes."""
from __future__ import annotations
import hashlib
import json
import re
from pathlib import Path
import shutil
import zipfile

ROOT = Path(__file__).resolve().parents[1]
DIST = ROOT / "dist" / "CubeExplorerModern"
assert DIST.resolve().is_relative_to(ROOT.resolve())

def copy_tree(source: Path, target: Path) -> None:
    shutil.copytree(source, target, dirs_exist_ok=True)

def archive_files(output: Path, paths: list[Path], relative_to: Path) -> None:
    with zipfile.ZipFile(output, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
        for path in sorted(paths):
            archive.write(path, path.relative_to(relative_to).as_posix())

for directory in ("help", "tables"):
    copy_tree(ROOT / directory, DIST / directory)
for name in ("README.md", "README.en.md", "LICENSE", "NOTICE.txt"):
    shutil.copy2(ROOT / name, DIST / name)
# Only what a user of the program or of its source needs.
if (DIST / "docs").exists():
    shutil.rmtree(DIST / "docs")
(DIST / "docs").mkdir()
shutil.copy2(ROOT / "docs/BUILD.md", DIST / "docs/BUILD.md")
shutil.copy2(ROOT / "mcp/README.md", DIST / "docs/MCP.md")
(DIST / "README.md").write_text(
    "# Cube Explorer - Modern version\n\n基于 Herbert Kociemba 原始 Cube Explorer（C++20 / Qt · GPL-3.0）｜制作：云起Arrebol\n\n"
    "双击 `CubeExplorerModern.exe`。保留整个文件夹，无需另外安装 Python 或 Qt。\n\n"
    "中文帮助：`help/index.html`。AI 接入：`mcp-config.json` 与 `docs/MCP.md`。\n\n"
    "完整源码：`corresponding-source.zip`，构建方法见 `docs/BUILD.md`。\n\n"
    "许可、第三方出处及 Qt 源码位置：`NOTICE.txt`。校验清单：`SHA256SUMS.json`。\n", encoding="utf-8")
(DIST / "data").mkdir(exist_ok=True)
license_dir = DIST / "licenses"
for component in ("gcc", "mingw-w64", "winpthreads"):
    copy_tree(ROOT / "tools/licenses" / component, license_dir / component)
qt_source = ROOT / "tools/qtbase-source/qtbase-everywhere-src-6.12.0"
copy_tree(qt_source / "LICENSES", license_dir / "qt/LICENSES")
shutil.copy2(ROOT / "downloads/qtbase-everywhere-src-6.12.0.tar.xz", license_dir / "qt")
shutil.copy2(ROOT / "downloads/qtbase-source.sha256", license_dir / "qt")
copy_tree(ROOT / "tools/Qt/sbom", license_dir / "qt/sbom")

def mcp_config(folder: str) -> str:
    config = {"mcpServers": {"cube-explorer": {
        "command": folder + "\\mcp\\CubeExplorerMcp.exe",
        "args": ["--workspace", folder + "\\data"],
    }}}
    return json.dumps(config, ensure_ascii=False, indent=2) + "\n"

# Ready to use on this computer; the archive carries a template instead.
(DIST / "mcp-config.json").write_text(mcp_config(str(DIST)), encoding="utf-8")

# Include the complete application source plus input data required to rebuild.
# Tools can be reconstructed from the locked portable bootstrap instructions.
source_files = [ROOT / name for name in ("CMakeLists.txt", "README.md", "README.en.md", "NOTICE.txt", "LICENSE", "AGENTS.md", ".gitignore", ".clang-format")]
source_files.append(ROOT / "docs/BUILD.md")
for directory in ("include", "src", "assets", "tests", "scripts", "help", "tables"):
    source_files.extend(p for p in (ROOT / directory).rglob("*")
                        if p.is_file() and p.suffix not in {".png", ".pyc"}
                        and p.relative_to(ROOT).parts[:2] != ("scripts", "zbls"))
for path in (ROOT / "mcp").iterdir():
    if path.is_file() and path.suffix in {".py", ".md", ".lock", ".spec"}:
        source_files.append(path)
source_files.extend(p for p in (ROOT / "downloads").iterdir() if p.suffix in {".json", ".sha256"})
archive_files(DIST / "corresponding-source.zip", source_files, ROOT)

manifest = []
for path in sorted(DIST.rglob("*")):
    if path.is_file() and path.name not in {"SHA256SUMS.json", "mcp-config.json"} and "data" not in path.relative_to(DIST).parts[:1]:
        with path.open("rb") as stream:
            digest = hashlib.file_digest(stream, "sha256").hexdigest()
        manifest.append({"path": path.relative_to(DIST).as_posix(), "bytes": path.stat().st_size, "sha256": digest})
(DIST / "SHA256SUMS.json").write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
release_archive = ROOT / "dist/CubeExplorerModern-win64.zip"
archive_files(release_archive,
              [p for p in DIST.rglob("*") if p.is_file() and "data" not in p.relative_to(DIST).parts[:1]
               and p != DIST / "mcp-config.json"], DIST.parent)
with zipfile.ZipFile(release_archive, "a", zipfile.ZIP_DEFLATED) as archive:
    archive.writestr("CubeExplorerModern/mcp-config.json", mcp_config("C:\\CubeExplorerModern"))
with release_archive.open("rb") as stream:
    digest = hashlib.file_digest(stream, "sha256").hexdigest()
release_archive.with_suffix(".zip.sha256").write_text(f"{digest}  {release_archive.name}\n", encoding="utf-8")
print(json.dumps({"release": str(DIST), "files": len(manifest), "size_mb": round(sum(x["bytes"] for x in manifest) / 1048576, 1)}, ensure_ascii=False))
