"""실제 Client와 ClientEditor의 숨긴 창에서 모니터 DPI, 내부 크기, 리사이즈를 비교한다."""
import argparse
import ctypes as ct
from ctypes import wintypes as win
import os
from pathlib import Path
import subprocess
import time
import xml.etree.ElementTree as ET


class MonitorInfo(ct.Structure):
    _fields_ = [("cbSize", win.DWORD), ("rcMonitor", win.RECT), ("rcWork", win.RECT), ("dwFlags", win.DWORD)]


ROOT = Path(__file__).resolve().parents[2]
user = ct.WinDLL("user32", use_last_error=True)
user.MonitorFromWindow.restype = win.HANDLE
user.GetMonitorInfoW.argtypes = [win.HANDLE, ct.POINTER(MonitorInfo)]
user.GetWindowThreadProcessId.argtypes = [win.HWND, ct.POINTER(win.DWORD)]
user.SetWindowPos.argtypes = [win.HWND, win.HWND, ct.c_int, ct.c_int, ct.c_int, ct.c_int, win.UINT]
user.PostMessageW.argtypes = [win.HWND, win.UINT, win.WPARAM, win.LPARAM]
user.SendMessageTimeoutW.argtypes = [win.HWND, win.UINT, win.WPARAM, win.LPARAM, win.UINT, win.UINT,
                                     ct.POINTER(ct.c_size_t)]
user.SendMessageTimeoutW.restype = win.LPARAM
enum_window = ct.WINFUNCTYPE(win.BOOL, win.HWND, win.LPARAM)


def check_runtime(configuration):
    """Client 프로젝트가 이번에 컴파일한 객체와 편집기가 링크할 COFF 멤버를 바이트 단위로 비교한다."""
    project = ET.parse(ROOT / "Client/Default/Client.vcxproj")
    sources = project.findall(".//{*}ClCompile[@Include]")
    expected = {Path(row.attrib["Include"]).stem + ".obj" for row in sources}
    if len(expected) != len(sources):
        raise AssertionError("Client 프로젝트에 같은 이름의 오브젝트가 있습니다.")
    expected.remove("WinMain.obj")
    objects = ROOT / "Build/Obj/Client" / configuration
    library = ROOT / "Build/Bin" / configuration / "ClientRuntime.lib"
    names, found = b"", set()
    with library.open("rb") as archive:
        if archive.read(8) != b"!<arch>\n":
            raise ValueError(library)
        # MSVC의 앞쪽 두 / 멤버는 심볼 표, // 멤버는 긴 경로를 담은 문자열 표다.
        while header := archive.read(60):
            if header[58:] != b"\x60\n":
                raise ValueError("잘못된 COFF 헤더")
            key, size = header[:16].rstrip(), int(header[48:58])
            data = archive.read(size)
            if len(data) != size:
                raise ValueError("잘린 COFF 멤버")
            if size % 2:
                archive.read(1)
            if key == b"/":
                continue
            if key == b"//":
                names = data
                continue
            path = names[int(key[1:]):].split(b"\0", 1)[0] if key.startswith(b"/") else key.rstrip(b"/")
            name = Path(os.fsdecode(path)).name
            if name in found or name not in expected or (objects / name).read_bytes() != data:
                raise AssertionError(f"Client와 ClientRuntime.lib 불일치: {name}")
            found.add(name)
    if expected != found:
        raise AssertionError(f"ClientRuntime.lib 누락: {sorted(expected - found)}")
    print(f"ClientRuntime.lib: {len(found)}/{len(expected)} game objects byte-identical, WinMain excluded")


def owned(process, hwnd):
    pid = win.DWORD()
    user.GetWindowThreadProcessId(hwnd, ct.byref(pid))
    return pid.value == process.pid and process.poll() is None


def find_window(process, name, title=None, opened=True):
    windows = []

    @enum_window
    def visit(hwnd, _):
        if owned(process, hwnd):
            window_class = ct.create_unicode_buffer(128)
            user.GetClassNameW(hwnd, window_class, len(window_class))
            if window_class.value == name:
                if title:
                    caption = ct.create_unicode_buffer(128)
                    user.GetWindowTextW(hwnd, caption, len(caption))
                    if caption.value != title or not user.IsWindowVisible(hwnd):
                        return True
                windows.append(hwnd)
        return True

    deadline = time.monotonic() + 12
    while time.monotonic() < deadline and process.poll() is None:
        user.EnumWindows(visit, 0)
        if bool(windows) == opened:
            return windows[0] if opened else None
        windows.clear()
        time.sleep(.05)
    raise RuntimeError(f"{title or name} 창 {'열기' if opened else '닫기'} 실패 ({process.poll()})")


def measure(hwnd, function):
    rect = win.RECT()
    if not function(hwnd, ct.byref(rect)):
        raise ct.WinError(ct.get_last_error())
    return rect.right - rect.left, rect.bottom - rect.top


def check_panels(process, main):
    def responsive(hwnd):
        # WM_NULL은 처리 결과가 0이다. 시간 내 전달 여부는 SendMessageTimeout의 반환값으로 판정한다.
        result = ct.c_size_t()
        if not owned(process, hwnd) or not user.SendMessageTimeoutW(hwnd, 0, 0, 0, 0x23, 2000, ct.byref(result)):
            raise RuntimeError(f"ClientEditor {process.pid} HWND {hwnd:#x} 응답 없음")

    def toggle(opened):
        responsive(main)
        # 실제 키보드나 현재 포커스에 입력하지 않고 검사 창의 ImGui 입력 큐에만 F1을 보낸다.
        for message, flags in ((0x0100, 0x003B0001), (0x0101, 0xC03B0001)):
            if not owned(process, main) or not user.PostMessageW(main, message, 0x70, flags):
                raise RuntimeError("검사 창에 F1 전달 실패")
        return find_window(process, "ImGui Platform", "DNF Developer Tools", opened)

    for cycle in (1, 2):
        panel = toggle(True)
        width, height = measure(panel, user.GetWindowRect)
        size = max(240, width - 32), max(240, height - 48)
        # HWND_BOTTOM + SWP_NOACTIVATE. 보조 창이 멈춰도 SetWindowPos 자체에서 대기하지 않는다.
        if not owned(process, panel) or not user.SetWindowPos(panel, 1, 0, 0, *size, 0x4012):
            raise RuntimeError("보조 창 크기 변경 요청 실패")
        for _ in range(4):
            time.sleep(.25)
            responsive(main)
            responsive(panel)
        if measure(panel, user.GetWindowRect) != size:
            raise AssertionError(f"보조 창 크기 변경 실패 {size}")
        toggle(False)
        responsive(main)
        print(f"F1 panel {cycle}/2: resize, WM_NULL and close OK")


def check_window(exe, profile, panels=False):
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = 0
    with subprocess.Popen([str(exe), profile], cwd=ROOT, startupinfo=startup,
                          env={**os.environ, "VOYAGE_HOST": "127.0.0.1"}) as process:
        try:
            hwnd = find_window(process, "DNF" + exe.stem)
            monitor = MonitorInfo()
            monitor.cbSize = ct.sizeof(monitor)
            if not user.GetMonitorInfoW(user.MonitorFromWindow(hwnd, 2), ct.byref(monitor)):
                raise ct.WinError(ct.get_last_error())
            work = monitor.rcWork
            dpi = user.GetDpiForWindow(hwnd)
            width, height = measure(hwnd, user.GetClientRect)
            outer_width, outer_height = measure(hwnd, user.GetWindowRect)
            # 바깥 사각형은 절대 좌표다. 중앙 배치 시 왼쪽·위쪽 이동량으로 내부 크기가 줄어들면 안 된다.
            border_x, border_y = outer_width - width, outer_height - height
            unit = min(round(1280 * dpi / 96) // 16, (work.right - work.left - border_x) // 16,
                       (work.bottom - work.top - border_y) // 9)
            expected = unit * 16, unit * 9
            if (width, height) != expected:
                raise AssertionError(f"{exe} {dpi} DPI {width}×{height}, expected {expected}")
            for x, y in ((1024, 768), (1280, 720)):
                # 창을 활성화하거나 이동하지 않고 게임 스레드에 크기 변경만 요청한다.
                flags = 0x4016 if panels else 0x0016
                if not owned(process, hwnd) or not user.SetWindowPos(hwnd, None, 0, 0, x + border_x, y + border_y, flags):
                    raise ct.WinError(ct.get_last_error())
                time.sleep(.4)
                if measure(hwnd, user.GetClientRect) != (x, y):
                    raise AssertionError(f"{exe} resize {x}×{y}")
            if panels:
                check_panels(process, hwnd)
            if not owned(process, hwnd) or not user.PostMessageW(hwnd, 0x0010, 0, 0):  # WM_CLOSE
                raise RuntimeError("검사 창 종료 요청 실패")
            if process.wait(timeout=12):
                raise RuntimeError(f"{exe} exit {process.returncode}")
            print(f"{exe.name} {dpi} DPI {width}×{height}, resize and close OK")
        finally:
            if process.poll() is None:
                process.terminate()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("configuration", choices=["Debug", "Release"])
    parser.add_argument("--panels", action="store_true", help="ClientEditor F1 보조 창의 응답과 크기 변경을 두 번 확인")
    args = parser.parse_args()
    check_runtime(args.configuration)
    # 실제 사용자가 저장한 해상도는 건드리지 않는다.
    slot = next((f"p{i}" for i in range(1, 5) if not (ROOT / f"Save/Window-p{i}.json").exists()), None)
    if slot is None:
        raise RuntimeError("네 프로필 모두 저장된 해상도가 있어 기본 창을 검사할 수 없습니다.")
    user.SetProcessDpiAwarenessContext(ct.c_void_p(-4))
    folder = ROOT / ("Bin/Debug" if args.configuration == "Debug" else "Bin")
    if not args.panels:
        check_window(folder / "Client.exe", slot)
    check_window(folder / "ClientEditor.exe", slot, args.panels)
