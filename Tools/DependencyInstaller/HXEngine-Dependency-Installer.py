#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""HXEngine dependency installer.

A small tkinter front-end for the official installers listed in
HXEngine-Dependencies.html. It can download, run installers and extract
archives; nothing is bundled in this script.
"""

from __future__ import annotations

import os
import queue
import shutil
import subprocess
import sys
import threading
import time
import urllib.request
import webbrowser
import zipfile
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, Optional

import tkinter as tk
from tkinter import filedialog, messagebox, ttk

APP_TITLE = "HXEngine 依赖安装助手"
SCRIPT_DIR = Path(__file__).resolve().parent
DEFAULT_ROOT = Path(r"C:\HXEngineTools")


@dataclass
class Dependency:
    id: str
    name: str
    required: bool
    version: str
    desc: str
    url: str
    filename: str
    kind: str  # exe / msi / zip
    extract: str = ""
    detect: Callable[["Dependency", Path], tuple[bool, str]] = field(default=lambda d, root: (False, "未检测"))
    post: Optional[Callable[[Path, Callable[[str], None]], None]] = None


def which(name: str) -> Optional[str]:
    return shutil.which(name)


def run_text(cmd: list[str], timeout: int = 20) -> tuple[int, str]:
    try:
        result = subprocess.run(cmd, capture_output=True, text=True, errors="replace", timeout=timeout)
        return result.returncode, (result.stdout or "") + (result.stderr or "")
    except Exception as exc:  # noqa: BLE001 - report tool errors to the UI
        return -1, str(exc)


def detect_vswhere(min_version: str) -> tuple[bool, str]:
    candidates = [
        Path(r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"),
        Path(r"C:\Program Files\Microsoft Visual Studio\Installer\vswhere.exe"),
    ]
    vswhere = next((p for p in candidates if p.exists()), None)
    if not vswhere:
        return False, "未找到 vswhere.exe"
    code, text = run_text([str(vswhere), "-products", "*", "-version", min_version, "-property", "installationPath"])
    path = text.strip().splitlines()[0] if text.strip() else ""
    return (bool(path), path or "未找到匹配的 Visual Studio")


def detect_command(name: str, version_args: list[str], needle: str, extra_paths: list[Path]) -> tuple[bool, str]:
    path = which(name)
    if path:
        code, text = run_text([path] + version_args)
        if code == 0 and needle in text:
            return True, path
    for candidate in extra_paths:
        if candidate.exists():
            return True, str(candidate)
    return False, "未检测到"


def detect_jdk(_dep: Dependency, root: Path) -> tuple[bool, str]:
    java = which("java")
    if java:
        code, text = run_text([java, "-version"])
        if code == 0 and "version \"21" in text:
            return True, java
    for candidate in sorted(list(root.glob("jdk-21*")) + list(Path(r"C:\Program Files\Eclipse Adoptium").glob("jdk-21*")) + list(Path(r"C:\Program Files\Java").glob("jdk-21*"))):
        if (candidate / "bin" / "java.exe").exists():
            return True, str(candidate)
    return False, "未检测到 JDK 21"


def detect_gradle(_dep: Dependency, root: Path) -> tuple[bool, str]:
    gradle = which("gradle")
    if gradle:
        code, text = run_text([gradle, "-v"])
        if code == 0 and "Gradle 8.7" in text:
            return True, gradle
    for candidate in (root / "gradle-8.7" / "bin" / "gradle.bat", root / "gradle-8.7" / "bin" / "gradle", Path(r"C:\gradle-8.7\gradle-8.7\bin\gradle.bat"), Path(r"C:\gradle-8.7\bin\gradle.bat")):
        if candidate.exists():
            return True, str(candidate)
    return False, "未检测到 Gradle 8.7"


def detect_android(_dep: Dependency, root: Path) -> tuple[bool, str]:
    sdk = os.environ.get("ANDROID_HOME") or os.environ.get("ANDROID_SDK_ROOT") or str(root / "android-sdk")
    platform = Path(sdk) / "platforms" / "android-34"
    build_tools = Path(sdk) / "build-tools" / "34.0.0"
    if platform.exists() and build_tools.exists():
        return True, sdk
    return False, f"SDK 34 未安装：{sdk}"


def detect_ndk(_dep: Dependency, root: Path) -> tuple[bool, str]:
    candidates = []
    if os.environ.get("ANDROID_NDK_ROOT"):
        candidates.append(Path(os.environ["ANDROID_NDK_ROOT"]))
    candidates += [Path(r"C:\android-ndk-r27c"), root / "android-ndk-r27c", Path(r"E:\android-ndk-r27c")]
    for candidate in candidates:
        if (candidate / "source.properties").exists():
            return True, str(candidate)
    return False, "未检测到 NDK r27c"


def detect_wix(_dep: Dependency, root: Path) -> tuple[bool, str]:
    candidates = [
        root / "WiX Toolset v3.14" / "bin" / "candle.exe",
        Path(r"C:\Program Files (x86)\WiX Toolset v3.14\bin\candle.exe"),
        Path(r"C:\Program Files\WiX Toolset v3.14\bin\candle.exe"),
    ]
    for candidate in candidates:
        if candidate.exists():
            return True, str(candidate.parent.parent)
    return False, "未检测到 WiX 3.14"


def detect_7z(_dep: Dependency, root: Path) -> tuple[bool, str]:
    candidates = [Path(r"C:\Program Files\7-Zip\7z.exe"), Path(r"C:\Program Files (x86)\7-Zip\7z.exe")]
    for candidate in candidates:
        if candidate.exists():
            return True, str(candidate)
    return False, "未检测到 7-Zip"


def detect_cmake(_dep: Dependency, root: Path) -> tuple[bool, str]:
    return detect_command("cmake", ["--version"], "cmake version", [root / "cmake-3.29.6-windows-x86_64" / "bin" / "cmake.exe"])


def detect_vulkan(_dep: Dependency, _root: Path) -> tuple[bool, str]:
    sdk = os.environ.get("VULKAN_SDK", "")
    return (bool(sdk), sdk or "未检测到 VULKAN_SDK")


def post_android_sdk(sdk_root: Path, log: Callable[[str], None]) -> None:
    sdkmanager = sdk_root / "cmdline-tools" / "latest" / "bin" / "sdkmanager.bat"
    if not sdkmanager.exists():
        sdkmanager = sdk_root / "cmdline-tools" / "bin" / "sdkmanager.bat"
    if not sdkmanager.exists():
        log("未找到 sdkmanager.bat，跳过 Android 34 组件安装。")
        return
    log("运行 sdkmanager 安装 Android 34 组件（自动接受许可证）...")
    cmd = [
        str(sdkmanager),
        f"--sdk_root={sdk_root}",
        "platforms;android-34",
        "build-tools;34.0.0",
        "platform-tools",
    ]
    try:
        result = subprocess.run(
            cmd,
            input="y\n" * 200,
            text=True,
            capture_output=True,
            errors="replace",
            timeout=900,
        )
        tail = "\n".join(((result.stdout or "") + (result.stderr or "")).splitlines()[-25:])
        log(tail)
        log(f"sdkmanager 退出码：{result.returncode}")
    except Exception as exc:  # noqa: BLE001
        log(f"sdkmanager 失败：{exc}")


DEPS: list[Dependency] = [
    Dependency(
        "vs2022", "Visual Studio 2022 Community", True, "17.x",
        "安装时勾选“使用 C++ 的桌面开发”；用于构建 HXEditor / HXRuntime。",
        "https://aka.ms/vs/17/release/vs_community.exe", "vs_community_2022.exe", "exe",
        detect=lambda d, r: detect_vswhere("[17.0,18.0)"),
    ),
    Dependency(
        "vs2019", "Visual Studio 2019 Community", False, "16.x",
        "仅当需要 VS2019 v142 工具集时安装；可与 VS2022 共存。",
        "https://aka.ms/vs/16/release/vs_community.exe", "vs_community_2019.exe", "exe",
        detect=lambda d, r: detect_vswhere("[16.0,17.0)"),
    ),
    Dependency(
        "jdk21", "JDK 21 (Eclipse Temurin)", True, "21 LTS",
        "解压到工具目录；Gradle 8.7 / AGP 使用 JDK 21。",
        "https://api.adoptium.net/v3/binary/latest/21/ga/windows/x64/jdk/hotspot/normal/eclipse?project=jdk",
        "OpenJDK21U-jdk_x64_windows_hotspot.zip", "zip", extract="",
        detect=detect_jdk,
    ),
    Dependency(
        "android34", "Android SDK 34 命令行工具", True, "SDK 34",
        "解压后自动运行 sdkmanager 安装 platforms;android-34、build-tools;34.0.0、platform-tools。",
        "https://dl.google.com/android/repository/commandlinetools-win-11076708_latest.zip",
        "commandlinetools-win-11076708_latest.zip", "zip", extract="android-sdk",
        detect=detect_android, post=post_android_sdk,
    ),
    Dependency(
        "ndk27c", "Android NDK r27c", True, "r27c",
        "完整源码构建需要；使用安装版 Android 模板时可跳过。",
        "https://dl.google.com/android/repository/android-ndk-r27c-windows.zip",
        "android-ndk-r27c-windows.zip", "zip", extract="",
        detect=detect_ndk,
    ),
    Dependency(
        "gradle87", "Gradle 8.7", True, "8.7",
        "解压到工具目录；把 gradle-8.7\\bin 加入 PATH 或填入编辑器工具链。",
        "https://services.gradle.org/distributions/gradle-8.7-bin.zip",
        "gradle-8.7-bin.zip", "zip", extract="",
        detect=detect_gradle,
    ),
    Dependency(
        "wix314", "WiX Toolset 3.14.1", True, "3.14.1",
        "生成运行时 MSI 需要；解压到 WiX Toolset v3.14 目录。",
        "https://github.com/wixtoolset/wix3/releases/download/wix3141rtm/wix314-binaries.zip",
        "wix314-binaries.zip", "zip", extract="WiX Toolset v3.14",
        detect=detect_wix,
    ),
    Dependency(
        "sevenzip", "7-Zip 26.02 x64", True, "26.02",
        "资源包 main*.obb 的生成和运行时挂载使用。",
        "https://github.com/ip7z/7zip/releases/download/26.02/7z2602-x64.exe",
        "7z2602-x64.exe", "exe",
        detect=detect_7z,
    ),
    Dependency(
        "cmake", "CMake 3.29.6", False, "3.29.6",
        "完整源码构建可选；安装版 Android 模板不需要。",
        "https://github.com/Kitware/CMake/releases/download/v3.29.6/cmake-3.29.6-windows-x86_64.zip",
        "cmake-3.29.6-windows-x86_64.zip", "zip", extract="",
        detect=detect_cmake,
    ),
    Dependency(
        "vulkan", "Vulkan SDK (LunarG)", False, "latest",
        "Windows 源码构建需要 Vulkan SDK / glslc；运行已有程序只依赖驱动。",
        "https://sdk.lunarg.com/sdk/download/latest/windows/vulkan-sdk.exe",
        "vulkan-sdk.exe", "exe",
        detect=detect_vulkan,
    ),
]


class InstallerApp:
    def __init__(self, root: tk.Tk) -> None:
        self.root = root
        self.root.title(APP_TITLE)
        self.root.geometry("1050x720")
        self.root.minsize(850, 560)
        self.root.configure(bg="#101318")
        self.install_root = tk.StringVar(value=str(DEFAULT_ROOT))
        self.downloads = SCRIPT_DIR / "downloads"
        self.downloads.mkdir(parents=True, exist_ok=True)
        self.selected: set[str] = set(d.id for d in DEPS if d.required)
        self.status: dict[str, tuple[bool, str]] = {}
        self.queue: "queue.Queue[tuple]" = queue.Queue()
        self.busy = False
        self._build_ui()
        self.refresh()
        self.root.after(100, self.poll_queue)

    def _build_ui(self) -> None:
        style = ttk.Style(self.root)
        try:
            style.theme_use("clam")
        except Exception:  # noqa: BLE001
            pass
        style.configure("Treeview", background="#181d24", fieldbackground="#181d24", foreground="#e7edf5", rowheight=30)
        style.configure("Treeview.Heading", background="#202833", foreground="#e7edf5")
        style.configure("TButton", padding=6)
        style.configure("TLabel", background="#101318", foreground="#e7edf5")
        style.configure("TFrame", background="#101318")

        top = ttk.Frame(self.root, padding=(12, 10))
        top.pack(fill=tk.X)
        ttk.Label(top, text=APP_TITLE, font=("Microsoft YaHei UI", 15, "bold")).pack(side=tk.LEFT)
        ttk.Button(top, text="打开网页版", command=self.open_html).pack(side=tk.RIGHT, padx=(6, 0))
        ttk.Button(top, text="打开下载目录", command=lambda: webbrowser.open(str(self.downloads))).pack(side=tk.RIGHT)

        target = ttk.Frame(self.root, padding=(12, 0))
        target.pack(fill=tk.X)
        ttk.Label(target, text="安装/解压根目录：").pack(side=tk.LEFT)
        ttk.Entry(target, textvariable=self.install_root).pack(side=tk.LEFT, fill=tk.X, expand=True, padx=6)
        ttk.Button(target, text="浏览...", command=self.choose_root).pack(side=tk.LEFT)
        ttk.Button(target, text="刷新检测", command=self.refresh).pack(side=tk.LEFT, padx=6)

        buttons = ttk.Frame(self.root, padding=(12, 8))
        buttons.pack(fill=tk.X)
        ttk.Button(buttons, text="全选缺失", command=self.select_missing).pack(side=tk.LEFT)
        ttk.Button(buttons, text="全选", command=self.select_all).pack(side=tk.LEFT, padx=6)
        ttk.Button(buttons, text="全不选", command=self.select_none).pack(side=tk.LEFT)
        ttk.Button(buttons, text="下载并安装选中", command=lambda: self.start(True)).pack(side=tk.RIGHT)
        ttk.Button(buttons, text="仅下载选中", command=lambda: self.start(False)).pack(side=tk.RIGHT, padx=6)

        tree_frame = ttk.Frame(self.root, padding=(12, 0))
        tree_frame.pack(fill=tk.BOTH, expand=True)
        self.tree = ttk.Treeview(tree_frame, columns=("sel", "name", "status", "detail"), show="headings", height=13)
        self.tree.heading("sel", text="选择")
        self.tree.heading("name", text="组件")
        self.tree.heading("status", text="状态")
        self.tree.heading("detail", text="位置 / 说明")
        self.tree.column("sel", width=55, anchor=tk.CENTER, stretch=False)
        self.tree.column("name", width=250, stretch=False)
        self.tree.column("status", width=90, anchor=tk.CENTER, stretch=False)
        self.tree.column("detail", width=560)
        scroll = ttk.Scrollbar(tree_frame, orient=tk.VERTICAL, command=self.tree.yview)
        self.tree.configure(yscrollcommand=scroll.set)
        self.tree.pack(side=tk.LEFT, fill=tk.BOTH, expand=True)
        scroll.pack(side=tk.RIGHT, fill=tk.Y)
        self.tree.bind("<Button-1>", self.on_tree_click)
        self.tree.tag_configure("missing", foreground="#ffbd5c")
        self.tree.tag_configure("installed", foreground="#61d99a")

        bottom = ttk.Frame(self.root, padding=(12, 8))
        bottom.pack(fill=tk.BOTH, expand=False)
        self.progress = ttk.Progressbar(bottom, mode="determinate", maximum=100)
        self.progress.pack(fill=tk.X)
        self.log_text = tk.Text(bottom, height=8, bg="#0d1319", fg="#c9d7e6", insertbackground="#64d2ff",
                                relief=tk.FLAT, font=("Consolas", 9))
        self.log_text.pack(fill=tk.BOTH, expand=True, pady=(6, 0))

    def choose_root(self) -> None:
        chosen = filedialog.askdirectory(initialdir=self.install_root.get() or str(DEFAULT_ROOT))
        if chosen:
            self.install_root.set(chosen)
            self.refresh()

    def open_html(self) -> None:
        html = SCRIPT_DIR / "HXEngine-Dependencies.html"
        if html.exists():
            webbrowser.open(html.as_uri())
        else:
            messagebox.showwarning(APP_TITLE, f"未找到网页：{html}")

    def log(self, text: str) -> None:
        self.queue.put(("log", text))

    def refresh(self) -> None:
        root = Path(self.install_root.get() or DEFAULT_ROOT)
        self.status.clear()
        for dep in DEPS:
            try:
                ok, detail = dep.detect(dep, root)
            except Exception as exc:  # noqa: BLE001
                ok, detail = False, f"检测异常：{exc}"
            self.status[dep.id] = (ok, detail)
        self.render_tree()

    def render_tree(self) -> None:
        self.tree.delete(*self.tree.get_children())
        for dep in DEPS:
            ok, detail = self.status.get(dep.id, (False, "未检测"))
            mark = "☑" if dep.id in self.selected else "☐"
            state = "已安装" if ok else ("缺失" if dep.required else "可选")
            self.tree.insert("", tk.END, iid=dep.id,
                             values=(mark, f"{dep.name}  {dep.version}", state, detail[:180]),
                             tags=("installed" if ok else "missing",))

    def on_tree_click(self, event: tk.Event) -> None:
        row = self.tree.identify_row(event.y)
        if not row:
            return
        if row in self.selected:
            self.selected.remove(row)
        else:
            self.selected.add(row)
        self.render_tree()

    def select_missing(self) -> None:
        self.selected = {d.id for d in DEPS if not self.status.get(d.id, (False, ""))[0] and d.required}
        self.render_tree()

    def select_all(self) -> None:
        self.selected = {d.id for d in DEPS}
        self.render_tree()

    def select_none(self) -> None:
        self.selected.clear()
        self.render_tree()

    def start(self, install: bool) -> None:
        if self.busy:
            return
        items = [d for d in DEPS if d.id in self.selected]
        if not items:
            messagebox.showinfo(APP_TITLE, "请先勾选组件。")
            return
        self.busy = True
        self.progress["value"] = 0
        self.log_text.delete("1.0", tk.END)
        self.log(("下载并安装：" if install else "仅下载：") + "、".join(d.name for d in items))
        threading.Thread(target=self.worker, args=(items, Path(self.install_root.get()), install), daemon=True).start()

    def worker(self, items: list[Dependency], root: Path, install: bool) -> None:
        try:
            total = len(items)
            for index, dep in enumerate(items, start=1):
                self.log(f"\n[{index}/{total}] {dep.name}")
                self.progress["value"] = 0
                path = self.downloads / dep.filename
                self.download(dep, path)
                if install:
                    if dep.kind == "zip":
                        self.install_zip(dep, path, root)
                    elif dep.kind == "msi":
                        self.log(f"启动 MSI：{path}")
                        subprocess.Popen(["msiexec", "/i", str(path)])
                    else:
                        self.log(f"启动安装程序（请按向导完成）：{path}")
                        subprocess.Popen([str(path)])
                self.progress["value"] = int(index * 100 / total)
            self.queue.put(("refresh", None))
            self.log("\n全部任务完成。系统级安装程序需要你完成向导后重新刷新检测。")
        except Exception as exc:  # noqa: BLE001
            self.log(f"\n错误：{exc}")
            messagebox.showerror(APP_TITLE, str(exc))
        finally:
            self.queue.put(("done", None))

    def download(self, dep: Dependency, destination: Path) -> None:
        destination.parent.mkdir(parents=True, exist_ok=True)
        self.log(f"下载：{dep.url}")
        request = urllib.request.Request(dep.url, headers={"User-Agent": "HXEngine-Dependency-Installer/1.0"})
        with urllib.request.urlopen(request, timeout=60) as response, destination.open("wb") as output:
            length = int(response.headers.get("Content-Length") or 0)
            read = 0
            while True:
                chunk = response.read(1024 * 512)
                if not chunk:
                    break
                output.write(chunk)
                read += len(chunk)
                if length:
                    self.progress["value"] = min(100, int(read * 100 / length))
                    self.queue.put(("progress", self.progress["value"]))
        size_mb = destination.stat().st_size / (1024 * 1024)
        self.log(f"下载完成：{destination}（{size_mb:.1f} MB）")

    def install_zip(self, dep: Dependency, archive: Path, root: Path) -> None:
        target = root / dep.extract if dep.extract else root
        target.mkdir(parents=True, exist_ok=True)
        self.log(f"解压：{archive} -> {target}")
        with zipfile.ZipFile(archive) as zf:
            zf.extractall(target)
        if dep.id == "android34":
            cmdline = target / "cmdline-tools"
            latest = cmdline / "latest"
            if cmdline.exists() and not latest.exists():
                latest.parent.mkdir(parents=True, exist_ok=True)
                # commandlinetools zip contains cmdline-tools/{bin,lib,...}; Android expects latest/.
                latest.mkdir(exist_ok=True)
                for child in list(cmdline.iterdir()):
                    if child.name == "latest":
                        continue
                    shutil.move(str(child), str(latest / child.name))
            if dep.post:
                dep.post(target, self.log)
        self.log("解压完成。")

    def poll_queue(self) -> None:
        try:
            while True:
                kind, value = self.queue.get_nowait()
                if kind == "log":
                    self.log_text.insert(tk.END, value + "\n")
                    self.log_text.see(tk.END)
                elif kind == "progress":
                    self.progress["value"] = value
                elif kind == "refresh":
                    self.refresh()
                elif kind == "done":
                    self.busy = False
        except queue.Empty:
            pass
        self.root.after(100, self.poll_queue)


def main() -> None:
    root = tk.Tk()
    InstallerApp(root)
    root.mainloop()


if __name__ == "__main__":
    main()
