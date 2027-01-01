"""Drive the real first-run CLI through a native Windows console, not a pipe."""
import ctypes as c
from ctypes import wintypes as w
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

if os.name != 'nt':
    raise SystemExit('This check requires Windows')
sys.stdout.reconfigure(encoding='utf-8')   # its own code page cannot spell the signs of a list

kernel = c.WinDLL('kernel32', use_last_error=True)
INVALID_HANDLE_VALUE = c.c_void_p(-1).value

class Coord(c.Structure):
    _fields_ = [('X', c.c_short), ('Y', c.c_short)]

class Rect(c.Structure):
    _fields_ = [(name, c.c_short) for name in ('Left', 'Top', 'Right', 'Bottom')]

class ScreenInfo(c.Structure):
    _fields_ = [('size', Coord), ('cursor', Coord), ('attributes', w.WORD),
                ('window', Rect), ('maximum', Coord)]

class KeyChar(c.Union):
    _fields_ = [('UnicodeChar', w.WCHAR), ('AsciiChar', c.c_char)]

class KeyEvent(c.Structure):
    _fields_ = [('down', w.BOOL), ('repeat', w.WORD), ('key', w.WORD),
                ('scan', w.WORD), ('char', KeyChar), ('state', w.DWORD)]

class Event(c.Union):
    _fields_ = [('key', KeyEvent), ('padding', c.c_byte * 16)]

class InputRecord(c.Structure):
    _fields_ = [('type', w.WORD), ('event', Event)]

kernel.CreateFileW.argtypes = [w.LPCWSTR, w.DWORD, w.DWORD, c.c_void_p,
                               w.DWORD, w.DWORD, w.HANDLE]
kernel.CreateFileW.restype = w.HANDLE
kernel.AttachConsole.argtypes = [w.DWORD]
kernel.AttachConsole.restype = w.BOOL
kernel.GetConsoleScreenBufferInfo.argtypes = [w.HANDLE, c.POINTER(ScreenInfo)]
kernel.GetConsoleScreenBufferInfo.restype = w.BOOL
kernel.ReadConsoleOutputCharacterW.argtypes = [w.HANDLE, w.LPWSTR, w.DWORD,
                                              Coord, c.POINTER(w.DWORD)]
kernel.ReadConsoleOutputCharacterW.restype = w.BOOL
kernel.WriteConsoleInputW.argtypes = [w.HANDLE, c.POINTER(InputRecord), w.DWORD,
                                     c.POINTER(w.DWORD)]
kernel.WriteConsoleInputW.restype = w.BOOL
kernel.CloseHandle.argtypes = [w.HANDLE]
kernel.SetConsoleCtrlHandler.argtypes = [c.c_void_p, w.BOOL]
kernel.SetConsoleCtrlHandler.restype = w.BOOL
kernel.GenerateConsoleCtrlEvent.argtypes = [w.DWORD, w.DWORD]
kernel.GenerateConsoleCtrlEvent.restype = w.BOOL
kernel.GetConsoleCP.argtypes = []
kernel.GetConsoleCP.restype = w.UINT
kernel.AllocConsole.argtypes = []
kernel.AllocConsole.restype = w.BOOL

def opened(name):
    handle = kernel.CreateFileW(name, 0xC0000000, 3, None, 3, 0, None)
    if handle == INVALID_HANDLE_VALUE:
        raise c.WinError(c.get_last_error())
    return handle

def screen(handle):
    info = ScreenInfo()
    if not kernel.GetConsoleScreenBufferInfo(handle, c.byref(info)):
        raise c.WinError(c.get_last_error())
    width = info.size.X
    rows = min(info.size.Y, max(60, info.cursor.Y + 3))
    data = c.create_unicode_buffer(width * rows + 1)
    count = w.DWORD()
    if not kernel.ReadConsoleOutputCharacterW(handle, data, width * rows, Coord(0, 0), c.byref(count)):
        raise c.WinError(c.get_last_error())
    return '\n'.join(data.value[i:i + width].rstrip() for i in range(0, count.value, width))

def input_line(handle, value):
    for char in value + '\r':
        record = InputRecord()
        record.type = 1
        record.event.key.down = True
        record.event.key.repeat = 1
        record.event.key.key = 13 if char == '\r' else 27 if char == '\x1b' else ord('Z') if char == '\x1a' else ord(char.upper())
        record.event.key.char.UnicodeChar = char
        record.event.key.state = 8 if char == '\x1a' else 0  # LEFT_CTRL_PRESSED for EOF
        count = w.DWORD()
        if not kernel.WriteConsoleInputW(handle, c.byref(record), 1, c.byref(count)):
            raise c.WinError(c.get_last_error())
        assert count.value == 1

QUESTION = 'There is no mcpp home yet. Where is it to be?'

def ready(text, numbered):
    return '[1-2] (1)' in text if numbered else QUESTION in text and 'enter select' in text

def check_layout(text, numbered):
    """The question, the two homes in one column, the first of them with the cursor."""
    lines = text.splitlines()
    first = next(i for i, line in enumerate(lines) if 'D:\\mcpp' in line)
    # The console breaks a row of plain text that is longer than its window.
    second = next(line for line in lines[first + 1:] if 'C:\\' in line)
    assert lines[first].index('D:\\mcpp') == second.index('C:\\'), text
    if numbered:
        assert lines[first].split()[0] == '1' and second.split()[0] == '2', text
        assert any(QUESTION in line and '[1-2] (1)' in line for line in lines[first + 2:]), text
        return
    # The console window has no font for the dots: the cursor is the ASCII one. Each row has the digit that answers it.
    assert lines[first].split()[:2] == ['>', '1'] and second.split()[0] == '2' and '>' not in second, text
    question = next(i for i, line in enumerate(lines) if QUESTION in line)
    assert question == first - 2 and not lines[question + 1].strip(), text
    assert lines[question].index('There') == lines[first].index('1  D:\\mcpp'), text

source = Path(os.environ['MCPP']).resolve()
with tempfile.TemporaryDirectory(prefix='mcpp-console-menu-') as temporary:
    root = Path(temporary)
    # `target` deliberately excludes portable-home resolution. Each profile is fresh.
    binary = root / 'target' / 'bin' / 'mcpp.exe'
    binary.parent.mkdir(parents=True)
    shutil.copy2(source, binary)

    # `numbered`: the list an agent gets, whose answer is typed; else the one the keys move in.
    def run_case(name, choice, numbered=False):
        profile = root / name
        profile.mkdir()
        env = os.environ.copy()
        env.pop('MCPP_HOME', None)
        env.update(USERPROFILE=str(profile), HOME=str(profile), MCPP_OFFLINE='1')
        for variable in ('AI_AGENT', 'CLAUDE_CODE_CHILD_SESSION', 'CODEX_SANDBOX_NETWORK_DISABLED', 'CURSOR_AGENT',
                         'GEMINI_CLI', 'TERM', 'TERM_PROGRAM', 'WT_SESSION', 'ConEmuANSI', 'LC_ALL', 'LC_CTYPE', 'LANG'):
            env.pop(variable, None)
        if numbered:
            env['AI_AGENT'] = 'menu-check'
        # A CI shell can leave its descendants ignoring Ctrl-C. Give this
        # native-console fixture an ordinary interactive launch context.
        if kernel.GetConsoleCP() == 0 and not kernel.AllocConsole():
            raise c.WinError(c.get_last_error())
        if not kernel.SetConsoleCtrlHandler(None, False):
            raise c.WinError(c.get_last_error())
        proc = subprocess.Popen([str(binary), 'self', 'init'], env=env, cwd=root,
                                creationflags=subprocess.CREATE_NEW_CONSOLE)
        output = stdin = None
        ignored_interrupt = False
        try:
            if choice is None:
                # A native console is still attached to the child. The former
                # drive-only check waits for input here and hits this timeout.
                code = proc.wait(timeout=10)
                assert code in (0, 1), code
                assert (profile / '.mcpp' / 'config.toml').is_file()
                assert not (profile / '.mcpp' / 'home.toml').exists()
                return
            kernel.FreeConsole()
            until = time.monotonic() + 10
            while not kernel.AttachConsole(proc.pid):
                if proc.poll() is not None or time.monotonic() >= until:
                    raise AssertionError('Could not attach the native child console')
                time.sleep(.02)
            output, stdin = opened('CONOUT$'), opened('CONIN$')
            while True:
                text = screen(output)
                if ready(text, numbered):
                    break
                if proc.poll() is not None or time.monotonic() >= until:
                    raise AssertionError(text or 'No home menu appeared')
                time.sleep(.02)
            check_layout(text, numbered)
            if name == 'interrupt':
                # The controller shares the child's console; only it ignores
                # this broadcast. The child was spawned before the ignore flag.
                if not kernel.SetConsoleCtrlHandler(None, True):
                    raise c.WinError(c.get_last_error())
                ignored_interrupt = True
                if not kernel.GenerateConsoleCtrlEvent(0, 0):  # CTRL_C_EVENT
                    raise c.WinError(c.get_last_error())
            else:
                input_line(stdin, choice)
            code = proc.wait(timeout=20)
            text = screen(output)
            print(name, 'exit', code, '\n' + text, flush=True)
            if name in ('unknown', 'leave', 'eof', 'interrupt'):
                if name == 'interrupt':
                    assert code in (1, -1073741510, 3221225786), (code, text)
                else:
                    assert code == 1 and 'mcpp self init --home' in text, (code, text)
                if name == 'unknown':  # asked again, not taken for another answer
                    assert text.count('[1-2] (1)') == 2, text
                assert not (profile / '.mcpp' / 'home.toml').exists()
                assert not (profile / '.mcpp' / 'config.toml').exists()
            else:
                assert code in (0, 1), text  # offline initialization can lack tools
                data = subprocess.run([str(binary), 'self', 'env', '--format', 'json'],
                                      env=env, cwd=root, capture_output=True, text=True,
                                      encoding='utf-8', timeout=10, check=True)
                home = Path(json.loads(data.stdout)['data']['mcppHome'])
                expected = profile / '.mcpp' if name in ('user', 'down') else Path('D:/mcpp')
                assert os.path.samefile(home, expected), data.stdout
                assert (expected / 'config.toml').is_file(), text
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait(timeout=5)
            for handle in (stdin, output):
                if handle is not None:
                    kernel.CloseHandle(handle)
            kernel.FreeConsole()
            if ignored_interrupt:
                kernel.SetConsoleCtrlHandler(None, False)

    # This check runs on an ephemeral hosted Windows runner. Refuse an existing
    # D:\mcpp rather than touching a home this test did not create.
    default = Path('D:/mcpp')
    assert Path('D:/').is_dir(), 'The native-menu lane requires its hosted D drive'
    default.mkdir()  # exclusive reservation; an existing home is a test setup error
    marker = default / '.mcpp-console-fixture'
    marker.write_text('owned by this isolated CI test', encoding='utf-8')
    try:
        run_case('unknown', '3\r\x1a', numbered=True)
        run_case('eof', '\x1a', numbered=True)
        run_case('user', '2', numbered=True)
        run_case('leave', '\x1b')
        run_case('interrupt', '')
        run_case('down', 'j')
        run_case('drive', '1', numbered=True)
        run_case('default', '')
        shutil.rmtree(default)  # this test exclusively reserved the directory
        target = root / 'junction-target'
        target.mkdir()
        subprocess.run(['cmd', '/d', '/c', 'mklink', '/J', str(default), str(target)],
                       capture_output=True, text=True, check=True, timeout=5)
        try:
            run_case('reparse', None)
            assert not list(target.iterdir()), 'the suggestion followed a reparse point'
        finally:
            default.rmdir()  # remove the junction, retaining its target
    finally:
        if marker.is_file():
            shutil.rmtree(default)
print('PASS: native Windows menu layout, input, cancellation, default, and reparse exclusion')
