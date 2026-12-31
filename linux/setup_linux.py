#!/bin/sh
''':'
# Dino Crisis ME - setup for Linux (native: the game becomes a Linux program, no Wine and no Proton).
# It lies next to DinoCrisisME_Setup.exe and takes the mod's files out of it.
#
#   double-click it (allow it to run), or in a terminal:   bash DinoCrisisME_Setup_Linux.sh
#   without a window:   bash DinoCrisisME_Setup_Linux.sh --text --disc "/path/Track 1.bin" --dir ~/Games/DinoCrisisME
#
# Needs Python 3.7 or newer. The build tools (compiler, CMake, SDL2, Vulkan, libpng, FFmpeg) come from the system's
# package manager: setup shows which ones are missing and installs them when you agree.
for p in python3 python; do
  if command -v $p >/dev/null 2>&1 && $p -c 'import sys; sys.exit(sys.version_info < (3, 7))' 2>/dev/null; then
    exec $p -I "$0" "$@"
  fi
done
echo "Dino Crisis ME setup needs Python 3.7 or newer. Install the package python3 and start this file again."
[ -t 0 ] && { printf 'Press Enter '; read -r _; }
exit 1
'''
# 31.12.2026. Built by linux/make_setup_linux.py: the texts of the Windows setup window (Setup.cs, ten languages) are put in
# the place of TEXTS below. Everything the install itself does is in installer/dcme_install_linux.py of the package.
import ctypes as C
import glob
import io
import json
import os
import queue
import re
import shlex
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import threading
import time
import zipfile

VERSION = '1.09'
ME = os.path.realpath(sys.argv[0])
HERE = os.path.dirname(ME)
TEXTS = {}  # @TEXTS@
LANGS = ['English', 'Русский', 'Deutsch', 'Español', 'Français', 'Português (BR)', '日本語', '中文 (简体)', 'Italiano', 'العربية']
FW_URL = 'https://github.com/mstan/psxrecomp/archive/f69b2dde99813a54cdc9287dd83f7c7fd035b32d.zip'
SKIP = ('mod/tools/llvm/', 'mod/tools/python/')            # the Windows compiler and the Windows Python: 340 MB nobody needs here
lang = 0
ENDED = []


def S(en):
    t = TEXTS.get(en)
    return t[lang - 1] if lang and t and t[lang - 1] else en


# ---------------------------------------------------------------- the package inside DinoCrisisME_Setup.exe
class Slice(io.RawIOBase):
    """A piece of a file as a file of its own: the package lies in the middle of the exe."""

    def __init__(self, path, start, size):
        self.f, self.start, self.size, self.at = open(path, 'rb'), start, size, 0

    def readable(self): return True
    def seekable(self): return True
    def tell(self): return self.at

    def seek(self, off, whence=0):
        self.at = max(0, off if whence == 0 else (self.at if whence == 1 else self.size) + off)
        return self.at

    def readinto(self, b):
        n = min(len(b), max(0, self.size - self.at))
        self.f.seek(self.start + self.at)
        d = self.f.read(n)
        b[:len(d)] = d
        self.at += len(d)
        return len(d)


def open_package(path):
    """The package of a DinoCrisisME_Setup.exe or of a DinoCrisisME_unpacked.zip; None when there is none in it."""
    try:
        if path.lower().endswith('.zip'):
            z = zipfile.ZipFile(path)
        else:
            size = os.path.getsize(path)
            with open(path, 'rb') as f:
                end = -1
                for back in (1 << 21, 1 << 25, size):           # the end of the zip: 0.3 MB before the end of the exe
                    f.seek(max(0, size - back))
                    tail = f.read()
                    at = tail.rfind(b'PK\x05\x06')
                    if at >= 0:
                        end = max(0, size - back) + at
                        break
                if end < 0:
                    return None
                f.seek(end)
                rec = f.read(22)
            csize, coff = struct.unpack_from('<II', rec, 12)
            start = end - csize - coff
            z = zipfile.ZipFile(io.BufferedReader(Slice(path, start, end + 22 + struct.unpack_from('<H', rec, 20)[0] - start), 1 << 20))
        z.getinfo('installer/dcme_install_linux.py')
        return z
    except (OSError, KeyError, struct.error, zipfile.BadZipFile):
        return None


def find_package(given=''):
    names = [given] if given else sorted(glob.glob(os.path.join(glob.escape(HERE), 'DinoCrisisME*[Ss]etup*.exe')), key=os.path.getmtime, reverse=True) + \
        sorted(glob.glob(os.path.join(glob.escape(HERE), 'DinoCrisisME*unpacked*.zip')), key=os.path.getmtime, reverse=True)
    for n in names:
        z = open_package(n)
        if z:
            return n, z
    return '', None


def art(path):
    """The background picture of the Windows window (bg.jpg), which lies in the exe before the package."""
    try:
        with open(path, 'rb') as f:
            head = f.read(1 << 20)
        at = head.find(b'\xff\xd8\xff')
        n = struct.unpack_from('<I', head, at - 4)[0]
        return head[at:at + n] if at > 4 and 20000 < n < len(head) - at else b''
    except (OSError, struct.error):
        return b''


def unpack(z, to, want, tell=None):
    names = [i for i in z.infolist() if want(i.filename)]
    for k, i in enumerate(names):
        p = os.path.join(to, *i.filename.split('/'))
        if '..' in i.filename.split('/') or i.filename.startswith('/'):
            continue
        if i.is_dir():
            os.makedirs(p, exist_ok=True)
            continue
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with z.open(i) as a, open(p, 'wb') as b:
            shutil.copyfileobj(a, b, 1 << 20)
        if tell and k % 16 == 0:
            tell(k / len(names))


# ---------------------------------------------------------------- the disc image
W = None                                                   # installer/dcme_install.py of the package: the disc is recognised by the same code


def load_core(z, tmp):
    global W
    unpack(z, tmp, lambda n: n.startswith('installer/') or n.startswith('mod/tools/dc_extract/') or (n.startswith('mod/versions/') and n.endswith('/version.txt')))
    sys.path.insert(0, os.path.join(tmp, 'installer'))
    sys.dont_write_bytecode = True
    import dcme_install
    W = dcme_install
    W.write_log = lambda *a, **k: None
    W.start_step = lambda *a, **k: None


def cue_to_bin(cue):
    """A .cue names the .bin of every track; Track 1 is the first FILE line. A renamed dump may keep the old name in its .cue."""
    folder = os.path.dirname(cue)
    try:
        here = {n.casefold(): n for n in os.listdir(folder)}
        with open(cue, encoding='utf-8', errors='replace') as f:
            for line in f:
                m = re.match(r'\s*FILE\s+(?:"([^"]+)"|(\S+))', line, re.I)
                if m:
                    n = here.get(os.path.basename((m.group(1) or m.group(2)).replace('\\', '/')).casefold())
                    if n:
                        return os.path.join(folder, n)
                    break
        n = here.get((os.path.splitext(os.path.basename(cue))[0] + '.bin').casefold())
        return os.path.join(folder, n) if n else ''
    except OSError:
        return ''


def recognise(disc):
    """(state, text) of a disc image: 'ok', 'sbi' - the subchannel file is missing, 'bad' - unknown, '' - no such file."""
    if not os.path.isfile(disc):
        return '', ''
    W.S.ru, W.O.disc_path = lang == 1, disc
    try:
        v = W.find_game_version({'python': sys.executable})
    except W.InstallError as e:
        if 'LibCrypt' in str(e):
            return 'sbi', S("Needs the disc's subchannel file next to the image: {0}").format(W.get_subchannel_bases(disc)[0] + '.sbi')
        return 'bad', S('Unknown disc image')
    except Exception as e:
        return 'bad', S('Unknown disc image') + ' (%s)' % e
    t = S('Recognised: {0}').format(W.get_version_name(v))
    if v.get('subchannel', '').lower() == 'sbi':
        t += '\n' + S('Subchannel file: {0}').format(os.path.basename(W.find_subchannel_file(disc, v['exe'])))
    return 'ok', t


# ---------------------------------------------------------------- the build tools of the system
PKG = {                                                    # what is missing -> the package of each package manager
    'compiler':      {'apt': 'build-essential clang', 'dnf': 'clang gcc-c++', 'pacman': 'base-devel clang', 'zypper': 'clang gcc-c++'},
    'cmake':         {'*': 'cmake'},
    'ninja':         {'apt': 'ninja-build', 'dnf': 'ninja-build', '*': 'ninja'},
    'pkg-config':    {'apt': 'pkg-config', 'dnf': 'pkgconf-pkg-config', 'pacman': 'pkgconf', 'zypper': 'pkg-config'},
    'sdl2':          {'apt': 'libsdl2-dev', 'pacman': 'sdl2'},
    'vulkan':        {'apt': 'libvulkan-dev', 'pacman': 'vulkan-icd-loader vulkan-headers'},
    'libpng':        {'apt': 'libpng-dev', 'pacman': 'libpng'},
    'libavformat':   {'apt': 'libavformat-dev', 'pacman': 'ffmpeg'},
    'libavcodec':    {'apt': 'libavcodec-dev', 'pacman': 'ffmpeg'},
    'libavutil':     {'apt': 'libavutil-dev', 'pacman': 'ffmpeg'},
    'libswscale':    {'apt': 'libswscale-dev', 'pacman': 'ffmpeg'},
    'libswresample': {'apt': 'libswresample-dev', 'pacman': 'ffmpeg'},
}
MODULES = ('sdl2', 'vulkan', 'libpng', 'libavformat', 'libavcodec', 'libavutil', 'libswscale', 'libswresample')
# Nothing of the player's system is ever removed for these packages: apt gets --no-remove; dnf, pacman and zypper stop at a conflict.
INSTALL = {'apt': 'apt-get update; DEBIAN_FRONTEND=noninteractive apt-get install -y --no-remove %s', 'dnf': 'dnf install -y %s',
           'pacman': 'pacman -S --needed --noconfirm %s', 'zypper': 'zypper --non-interactive install %s'}
BOX, BOX_IMAGE = 'dcme', 'docker.io/library/ubuntu:24.04'
have = shutil.which


def missing_tools():
    out = []
    if not ((have('clang') and have('clang++')) or (have('gcc') and have('g++'))):
        out.append('compiler')
    if not have('cmake'):
        out.append('cmake')
    if not (have('ninja') or have('ninja-build') or have('make')):
        out.append('ninja')
    pc = have('pkg-config') or have('pkgconf')
    if not pc:
        out.append('pkg-config')
    for m in MODULES:
        if not pc or subprocess.call([pc, '--exists', m], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL):
            out.append(m)
    return out


def manager():
    for name, exe in (('apt', 'apt-get'), ('dnf', 'dnf'), ('pacman', 'pacman'), ('zypper', 'zypper')):
        if have(exe):
            return name
    return ''


def read_only():
    """The system partition is not written to (SteamOS, Bazzite, Silverblue): the tools cannot be installed into it."""
    try:
        rel = open('/etc/os-release', encoding='utf-8', errors='replace').read()
    except OSError:
        rel = ''
    try:
        ro = bool(os.statvfs('/usr').f_flag & os.ST_RDONLY)
    except (OSError, AttributeError):
        ro = False
    return bool(re.search(r'^ID="?steamos', rel, re.M)) or os.path.exists('/run/ostree-booted') or ro


def packages(miss, pm):
    out = []
    for m in miss:
        t = PKG[m].get(pm) or PKG[m].get('*') or 'pkgconfig(%s)' % m      # dnf and zypper find the package by the module it brings
        out += [x for x in t.split() if x not in out]
    return ' '.join(shlex.quote(x) for x in out)


def tools_command(miss):
    pm = manager()                                         # zenity: the sign-in window of RetroAchievements (or kdialog)
    return INSTALL[pm] % (packages(miss, pm) + ('' if have('zenity') or have('kdialog') else ' zenity')) if pm else ''


def as_root(cmd, window):
    if os.geteuid() == 0:
        return ['sh', '-c', cmd]
    if window and have('pkexec'):
        return ['pkexec', 'sh', '-c', cmd]
    if have('sudo') and (not window or os.path.exists('/run/.containerenv')):
        return ['sudo', 'sh', '-c', cmd]
    return []


def box_commands(setup):
    """SteamOS and the like: a container of Ubuntu (distrobox) holds the tools and the game's libraries; the game starts through it."""
    make = ['distrobox', 'create', '--yes', '--name', BOX, '--image', BOX_IMAGE] + (['--nvidia'] if have('nvidia-smi') else [])
    pk = INSTALL['apt'] % (packages(list(PKG), 'apt') + ' python3 mesa-vulkan-drivers libvulkan1 libcurl4 fonts-dejavu-core zenity')
    return [make, ['distrobox', 'enter', BOX, '--', 'sudo', 'sh', '-c', pk]]


# ---------------------------------------------------------------- one install, window or not
class Job:
    """say(kind, text): step n/all, ok, warn, err, part 0..1, note, line - and at the end 'done' or 'fail'."""

    def __init__(self, z, disc, folder, recomp='', shortcut=True, say=None, window=True, keep=False):
        self.z, self.disc, self.folder, self.recomp, self.shortcut, self.say, self.window, self.keep = z, disc, folder, recomp, shortcut, say, window, keep
        self.p, self.stopped, self.hold, self.lines, self.tail = None, False, False, [], 0

    def stop(self):
        self.stopped = True
        p = self.p
        if p and p.poll() is None and not self.hold:         # the system's package manager is never cut off in the middle
            try:
                os.killpg(p.pid, signal.SIGTERM)
            except OSError:
                pass

    def run(self, cmd, show=False, env=None):
        if self.stopped:
            return 130
        self.lines.append('> ' + ' '.join(shlex.quote(c) for c in cmd))
        try:
            self.p = subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True, env=env)
        except OSError as e:
            self.lines.append(str(e))
            return 127
        if self.stopped:
            self.stop()
        for raw in io.TextIOWrapper(self.p.stdout, encoding='utf-8', errors='replace'):
            for s in raw.rstrip('\n').split('\r'):
                self.lines.append(s)
                self.read(s.strip(), show)
        return self.p.wait()

    def read(self, t, show):
        if not t:
            return
        m = re.match(r'==\s*(?:Step|Шаг)\s+(\d+)\s+(?:of|из)\s+(\d+):\s*(.+)$', t)
        if m:
            return self.say('step', m.group(3), int(m.group(1)), int(m.group(2)))
        m = re.match(r'\[(\d+)/(\d+)\]', t)                  # ninja, run_plan: files built so far
        if m:
            return self.say('part', '', int(m.group(1)) / max(1, int(m.group(2))))
        m = re.match(r'\[(OK|WARN|ERROR)\]\s*(.*)$', t)         # dcme_cli.py without a terminal
        if m:
            self.tail = 8 if m.group(1) == 'ERROR' else 0
            return self.say({'OK': 'ok', 'WARN': 'warn', 'ERROR': 'err'}[m.group(1)], m.group(2))
        if show or self.tail > 0:                            # the last lines of the tool that failed
            self.tail -= 1
            self.say('line', t[:200])

    def unpacked(self, x):
        if self.stopped:
            raise InterruptedError
        self.say('part', '', x)

    def work(self):
        files = os.path.join(self.folder, '.setup-files')
        try:
            os.makedirs(self.folder, exist_ok=True)
            self.say('note', S('Unpacking installer contents...'))
            shutil.rmtree(files, ignore_errors=True)
            unpack(self.z, files, lambda n: not n.startswith(SKIP), self.unpacked)
            self.say('head', S('Mod contents unpacked'))
            ok = self.tools(files)
            if ok:
                ok = self.build(files)
        except Exception as e:
            self.lines.append(repr(e))
            if not self.stopped:
                self.say('err', str(e))
            ok = False
        if not self.keep:
            shutil.rmtree(files, ignore_errors=True)
        if self.stopped:                                     # nothing hidden stays behind: the build tree is up to 2 GB
            shutil.rmtree(os.path.join(self.folder, '.build-src'), ignore_errors=True)
            try:
                os.rmdir(self.folder)                        # only an empty folder goes, not a game that was there before
            except OSError:
                pass
            return self.say('stopped', '')
        if not ok:
            try:
                with open(os.path.join(self.folder, 'install-log.txt'), 'w', encoding='utf-8') as f:
                    f.write('\n'.join(self.lines) + '\n')
            except OSError:
                pass
        self.say('done' if ok else 'fail', '')

    def tools(self, files):
        self.box = False
        miss = missing_tools()
        if not miss:
            return True
        self.say('tools', S('installing...'))
        if read_only():
            if not have('distrobox'):
                self.say('err', S('The system partition is read-only. Install distrobox and start setup again.'))
                return False
            self.box = True
            self.say('head', S('The system partition is read-only: the build tools go into a container (distrobox).'))
            cmds = box_commands(files)
        else:
            c = tools_command(miss)
            r = as_root(c, self.window) if c else []
            if not r:
                self.say('err', S('Install these programs, then press Install again:') + '\n' + ('sudo sh -c ' + shlex.quote(c) if c else ', '.join(miss)))
                self.say('tools', S('could not install'))
                return False
            self.say('head', S('Build tools') + ': ' + packages(miss, manager()))
            cmds = [r]
        for c in cmds:
            if not self.window and c[0] == 'sudo':             # sudo asks for the password: it needs the terminal itself
                self.lines.append('> ' + ' '.join(c))
                code = subprocess.call(c)
            else:
                self.hold = not self.box
                code = self.run(c, show=True)
                self.hold = False
            if self.stopped:
                return False
            if code and not (c[:2] == ['distrobox', 'create'] and any('already exists' in x for x in self.lines[-12:])):
                self.say('err', S('could not install') + ' (%d)' % code)
                self.say('tools', S('could not install'))
                return False
        miss = [] if self.box else missing_tools()
        if miss:
            self.say('err', S('could not install') + ': ' + ', '.join(miss))
            self.say('tools', S('could not install'))
            return False
        self.say('tools', S('installed'))
        return True

    def build(self, files):
        cmd = (['distrobox', 'enter', BOX, '--', 'python3'] if self.box else [sys.executable]) + ['-I', os.path.join(files, 'installer', 'dcme_install_linux.py')]
        cmd += ['-DiscPath', self.disc, '-InstallPath', self.folder, '-Lang', 'ru' if lang == 1 else 'en'] + ([] if self.shortcut else ['-NoShortcut'])
        cmd += ['-RecompZip', self.recomp] if self.recomp else []
        game = os.path.join(self.folder, 'DinoCrisisME')
        was = os.stat(game).st_mtime if os.path.exists(game) else None
        self.say('note', S('Starting...'))
        code = self.run(cmd + ['--verbose'])
        if code == 0 and os.path.exists(game) and os.stat(game).st_mtime != was:
            if self.shortcut:
                self.desktop()
            return True
        return False

    def desktop(self):
        """The menu entry the install made, on the desktop too."""
        try:
            entry = os.path.join(os.environ.get('XDG_DATA_HOME') or os.path.expanduser('~/.local/share'), 'applications', 'dinocrisis-me.desktop')
            d = subprocess.run(['xdg-user-dir', 'DESKTOP'], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL).stdout.decode().strip() if have('xdg-user-dir') else os.path.expanduser('~/Desktop')
            if d and os.path.isdir(d) and os.path.realpath(d) != os.path.realpath(os.path.expanduser('~')) and os.path.isfile(entry):
                to = os.path.join(d, 'dinocrisis-me.desktop')
                shutil.copyfile(entry, to)
                os.chmod(to, 0o755)
                if have('gio'):
                    subprocess.call(['gio', 'set', to, 'metadata::trusted', 'true'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        except OSError:
            pass


def default_folder():
    """As on Windows: the folder DinoCrisisME next to setup; where the game already is, there the update goes."""
    own, old = os.path.join(HERE, 'DinoCrisisME'), os.path.expanduser('~/Games/DinoCrisisME')
    for p in (HERE, own, old):
        if os.path.exists(os.path.join(p, 'dcme_data.pak')):
            return p
    temp = os.path.realpath(tempfile.gettempdir())
    return own if os.access(HERE, os.W_OK) and not (HERE + '/').startswith((temp + '/', '/run/user/')) else old


def start_game(folder):
    for n in ('DinoCrisisME-host.sh', 'DinoCrisisME.sh'):
        p = os.path.join(folder, n)
        if os.path.exists(p):
            subprocess.Popen([p], cwd=folder, start_new_session=True, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            return


# ---------------------------------------------------------------- the window: GTK 3 of the system, no extra packages
V, I, U, D, B = C.c_void_p, C.c_int, C.c_uint, C.c_double, C.c_char_p
API = {'gtk': {
    'init_check': (I, V, V), 'main': (None,), 'main_quit': (None,), 'events_pending': (I,), 'main_iteration': (I,),
    'window_new': (V, I), 'window_set_title': (None, V, B), 'window_set_default_size': (None, V, I, I), 'window_set_position': (None, V, I),
    'window_set_icon_from_file': (I, V, B, V), 'window_set_resizable': (None, V, I), 'window_set_transient_for': (None, V, V), 'window_set_modal': (None, V, I),
    'window_present': (None, V), 'container_add': (None, V, V), 'container_set_border_width': (None, V, U), 'widget_show_all': (None, V), 'widget_destroy': (None, V),
    'widget_set_sensitive': (None, V, I), 'widget_set_size_request': (None, V, I, I), 'widget_get_style_context': (V, V), 'widget_set_name': (None, V, B),
    'widget_grab_focus': (None, V), 'widget_set_halign': (None, V, I), 'widget_set_valign': (None, V, I), 'widget_set_margin_top': (None, V, I), 'widget_hide': (None, V), 'widget_show': (None, V),
    'style_context_add_class': (None, V, B), 'style_context_remove_class': (None, V, B), 'style_context_add_provider_for_screen': (None, V, V, U),
    'css_provider_new': (V,), 'css_provider_load_from_data': (I, V, B, C.c_ssize_t, V),
    'box_new': (V, I, I), 'box_pack_start': (None, V, V, I, I, U), 'label_new': (V, B), 'label_set_text': (None, V, B), 'label_set_xalign': (None, V, C.c_float),
    'label_set_line_wrap': (None, V, I), 'label_set_width_chars': (None, V, I), 'label_set_max_width_chars': (None, V, I), 'label_set_selectable': (None, V, I),
    'entry_new': (V,), 'entry_set_text': (None, V, B), 'entry_get_text': (B, V), 'editable_set_editable': (None, V, I), 'editable_set_position': (None, V, I),
    'button_new_with_label': (V, B), 'button_set_label': (None, V, B), 'check_button_new_with_label': (V, B), 'toggle_button_get_active': (I, V), 'toggle_button_set_active': (None, V, I),
    'combo_box_text_new': (V,), 'combo_box_text_append_text': (None, V, B), 'combo_box_set_active': (None, V, I), 'combo_box_get_active': (I, V),
    'progress_bar_new': (V,), 'progress_bar_set_fraction': (None, V, D), 'scrolled_window_new': (V, V, V), 'scrolled_window_set_policy': (None, V, I, I),
    'text_view_new': (V,), 'text_view_set_editable': (None, V, I), 'text_view_set_cursor_visible': (None, V, I), 'text_view_set_wrap_mode': (None, V, I), 'text_view_get_buffer': (V, V),
    'text_view_set_left_margin': (None, V, I), 'text_view_set_top_margin': (None, V, I), 'text_view_scroll_mark_onscreen': (None, V, V),
    'text_buffer_get_end_iter': (None, V, V), 'text_buffer_insert_markup': (None, V, V, B, I), 'text_buffer_set_text': (None, V, B, I), 'text_buffer_get_insert': (V, V), 'text_buffer_place_cursor': (None, V, V),
    'file_chooser_native_new': (V, B, V, I, B, B), 'native_dialog_run': (I, V), 'native_dialog_destroy': (None, V), 'file_chooser_get_filename': (V, V), 'file_chooser_set_current_folder': (I, V, B),
    'file_chooser_add_filter': (None, V, V), 'file_filter_new': (V,), 'file_filter_set_name': (None, V, B), 'file_filter_add_pattern': (None, V, B),
    'message_dialog_new': (V, V, I, I, I, B, B), 'dialog_run': (I, V), 'clipboard_get_default': (V, V), 'clipboard_set_text': (None, V, B, I), 'show_uri_on_window': (I, V, B, U, V),
}, 'gdk': {'screen_get_default': (V,), 'display_get_default': (V,)}, 'g': {'timeout_add': (U, U, V, V), 'free': (None, V), 'signal_connect_data': (C.c_ulong, V, B, V, V, V, I)}}
CB, CB_EVENT, CB_TIME = C.CFUNCTYPE(None, V, V), C.CFUNCTYPE(I, V, V, V), C.CFUNCTYPE(I, V)

CSS = '''
window, dialog { background-color: #1c1c1e; color: #dcdcdc; }
#main { %s background-size: cover; background-position: center; }
label { color: #dcdcdc; } label:disabled { color: #6e6e74; }
.title { font-size: 20px; font-weight: bold; } .key { font-size: 16px; font-weight: bold; color: #6ee4d0; } .small { font-size: 11px; }
.good { color: #78dc78; } .care { color: #f0c85a; } .bad { color: #ff6e6e; } .big { font-size: 21px; font-weight: bold; color: #78dc78; } .tick { font-size: 44px; color: #78dc78; }
entry, combobox button, button { background-image: none; background-color: #2d2d30; color: #dcdcdc; border: 1px solid #5a5a5e; border-radius: 0; box-shadow: none; text-shadow: none; min-height: 25px; padding: 0 8px; }
entry:disabled { background-color: #252527; color: #6e6e74; } button { background-color: #3c3c40; padding: 1px 12px; } button:hover { background-color: #4a4a50; } button:disabled { background-color: #2a2a2d; color: #6e6e74; } button:disabled label { color: #6e6e74; }
button.go { background-color: #00643c; } button.go:hover { background-color: #007a4a; } button.go:disabled { background-color: #243a30; }
combobox cellview { color: #dcdcdc; } checkbutton { color: #dcdcdc; padding: 0; } checkbutton check { background-image: none; background-color: #2d2d30; color: #6ee4d0; border: 1px solid #8a8a8e; box-shadow: none; }
progressbar trough { min-height: 24px; background-image: none; background-color: rgba(20,20,22,0.8); border: 1px solid #8a8a8e; border-radius: 0; } progressbar progress { min-height: 24px; background-image: none; background-color: #2fa88f; border: none; border-radius: 0; }
textview, textview text { background-color: rgba(18,18,20,0.72); color: #dcdcdc; font-family: monospace; font-size: 12px; } scrolledwindow { border: 1px solid #8a8a8e; }
'''


class Window:
    def __init__(self):
        os.environ.setdefault('GTK_THEME', 'Adwaita:dark')            # the same look on every desktop
        for v in ('GTK_MODULES', 'GTK3_MODULES'):
            os.environ.pop(v, None)
        libs = {'gtk': C.CDLL('libgtk-3.so.0'), 'gdk': C.CDLL('libgdk-3.so.0'), 'g': C.CDLL('libgobject-2.0.so.0')}
        glib = C.CDLL('libglib-2.0.so.0')
        for lib, fs in API.items():
            for n, sig in fs.items():
                f = getattr(glib if lib == 'g' and n != 'signal_connect_data' else libs[lib], lib + '_' + n)
                f.restype, f.argtypes = sig[0], sig[1:]
                setattr(self, n if lib == 'gtk' else lib + '_' + n, f)
        self.keep, self.q, self.job, self.finished = [], queue.Queue(), None, False
        if not self.init_check(None, None):
            raise OSError('no display')

    # ---- small helpers
    def on(self, w, sig, fn, kind=CB):
        def safe(*a):
            try:
                r = fn(*a)
                return int(r) if isinstance(r, int) else 0
            except Exception as e:
                sys.stderr.write('%s: %r\n' % (sig, e))
                return 0
        cb = kind(safe if kind is not CB else (lambda *a: (safe(*a), None)[1]))
        self.keep.append(cb)
        self.g_signal_connect_data(w, sig.encode(), C.cast(cb, V), None, None, 0)

    def cls(self, w, *names): [self.style_context_add_class(self.widget_get_style_context(w), n.encode()) for n in names]; return w
    def uncls(self, w, *names): [self.style_context_remove_class(self.widget_get_style_context(w), n.encode()) for n in names]

    def text(self, t='', *c):
        w = self.label_new(t.encode())
        self.label_set_xalign(w, 0.0)
        return self.cls(w, *c)

    def row(self, *ws):                                    # (widget, takes the free width)
        r = self.box_new(0, 10)
        for w, grow in ws:
            self.box_pack_start(r, w, grow, grow, 0)
        return r

    def button(self, fn, width=100, *c):
        b = self.button_new_with_label(b'')
        self.widget_set_size_request(b, width, 27)
        self.on(b, 'clicked', lambda *a: fn())
        return self.cls(b, *c)

    def field(self, value='', fixed=False):
        e = self.entry_new()
        self.entry_set_text(e, value.encode())
        self.editable_set_editable(e, not fixed)
        return e

    def get(self, e): return (self.entry_get_text(e) or b'').decode('utf-8', 'replace').strip()

    def check(self, on):
        w = self.check_button_new_with_label(b'')
        self.toggle_button_set_active(w, on)
        return w

    def ask(self, text, yesno=False, kind=1):
        d = self.message_dialog_new(self.win, 3, kind, 4 if yesno else 1, b'%s', text.encode())
        self.window_set_title(d, b'Dino Crisis ME')
        r = self.dialog_run(d)
        self.widget_destroy(d)
        return r == -8

    def choose(self, title, folder=False, kinds=()):
        d = self.file_chooser_native_new(title.encode(), self.win, 2 if folder else 0, None, None)
        for name, pats in kinds:
            f = self.file_filter_new()
            self.file_filter_set_name(f, name.encode())
            for p in pats:
                self.file_filter_add_pattern(f, p.encode())
            self.file_chooser_add_filter(d, f)
        self.file_chooser_set_current_folder(d, HERE.encode())
        out = ''
        if self.native_dialog_run(d) == -3:
            p = self.file_chooser_get_filename(d)
            if p:
                out = os.fsdecode(C.cast(p, B).value)
                self.g_free(p)
        self.native_dialog_destroy(d)
        return out

    # ---- the window
    def build(self, a, tmp, picture):
        self.a = a
        p = self.css_provider_new()
        css = (CSS % (('background-image: linear-gradient(rgba(28,28,30,0.84), rgba(28,28,30,0.84)), url("file://%s");' % picture) if picture else '')).encode()
        self.css_provider_load_from_data(p, css, len(css), None)
        self.style_context_add_provider_for_screen(self.gdk_screen_get_default(), p, 800)
        self.win = self.window_new(0)
        self.widget_set_name(self.win, b'main')
        self.window_set_default_size(self.win, 760, 660)
        self.window_set_position(self.win, 1)
        self.icon = os.path.join(tmp, 'installer', 'dc_icon_source_512.png')
        self.window_set_icon_from_file(self.win, self.icon.encode(), None)
        v = self.box_new(1, 6)
        self.container_set_border_width(v, 18)
        self.container_add(self.win, v)
        put = lambda w, grow=False, top=0: (self.widget_set_margin_top(w, top), self.box_pack_start(v, w, grow, grow, 0))

        self.langs = self.combo_box_text_new()
        for n in LANGS:
            self.combo_box_text_append_text(self.langs, n.encode())
        self.combo_box_set_active(self.langs, lang)
        self.on(self.langs, 'changed', lambda *x: self.language())
        self.lang_lbl = self.text('', 'small')
        lb = self.box_new(1, 2)
        self.box_pack_start(lb, self.lang_lbl, 0, 0, 0)
        self.box_pack_start(lb, self.langs, 0, 0, 0)
        put(self.row((self.text('Dino Crisis Modern Edition', 'title'), True), (lb, False)))

        self.disc_lbl, self.disc = self.text('', 'key'), self.field(a.disc)
        self.disc_btn = self.button(self.pick_disc)
        self.ver = self.text('')
        self.label_set_line_wrap(self.ver, 1)
        self.widget_set_size_request(self.ver, -1, 34)
        put(self.disc_lbl), put(self.row((self.disc, True), (self.disc_btn, False))), put(self.ver)
        self.path_lbl, self.path = self.text('', 'key'), self.field(a.dir or default_folder())
        self.path_btn = self.button(self.pick_folder)
        put(self.path_lbl), put(self.row((self.path, True), (self.path_btn, False)))

        self.fw = self.check(not a.recomp)
        self.url, self.copy = self.field(FW_URL, True), self.button(self.copy_url)
        self.zip_lbl, self.zip, self.zip_btn = self.text(''), self.field(a.recomp), self.button(self.pick_zip)
        put(self.fw, top=6), put(self.row((self.url, True), (self.copy, False))), put(self.row((self.zip_lbl, False), (self.zip, True), (self.zip_btn, False)))
        self.tools_lbl, self.tools = self.text(''), self.text('')
        put(self.row((self.tools_lbl, False), (self.tools, True)), top=4)
        self.link = self.check(not a.no_shortcut)
        put(self.link)

        self.go, self.shut, self.bar = self.button(self.install, 150, 'go'), self.button(self.close, 100), self.progress_bar_new()
        self.widget_set_valign(self.bar, 3)
        put(self.row((self.go, False), (self.shut, False), (self.bar, True)), top=6)
        self.log, sc = self.text_view_new(), self.scrolled_window_new(None, None)
        self.text_view_set_editable(self.log, 0), self.text_view_set_cursor_visible(self.log, 0), self.text_view_set_wrap_mode(self.log, 2)
        self.text_view_set_left_margin(self.log, 8), self.text_view_set_top_margin(self.log, 6)
        self.scrolled_window_set_policy(sc, 2, 1)
        self.container_add(sc, self.log)
        self.widget_set_size_request(sc, -1, 130)
        put(sc, True, 6)
        self.status, self.note = self.text(''), self.text('', 'small')
        for w in (self.status, self.note):
            self.label_set_line_wrap(w, 1)
        put(self.status), put(self.note)

        self.on(self.disc, 'changed', lambda *x: self.look_disc())
        self.on(self.fw, 'toggled', lambda *x: self.fw_row())
        self.on(self.win, 'delete-event', lambda *x: not self.may_close(), CB_EVENT)
        self.on(self.win, 'destroy', lambda *x: self.main_quit())
        self.state, self.step, self.seen = ('', ''), (0, 1), None
        self.retell()
        self.fw_row()
        self.widget_show_all(self.win)
        self.look_disc()
        self.look_tools()
        self.tick = CB_TIME(lambda *x: self.poll())
        self.g_timeout_add(60, C.cast(self.tick, V), None)

    def language(self):
        global lang
        lang = self.combo_box_get_active(self.langs)
        self.retell()
        self.seen = None
        self.look_disc()
        self.look_tools()

    def retell(self):
        self.window_set_title(self.win, S('Dino Crisis ME - mod setup').encode())
        for w, t in ((self.disc_lbl, 'Game disc image:'), (self.path_lbl, 'Install to:'), (self.zip_lbl, 'Downloaded .zip:'), (self.lang_lbl, 'Installer language'),
                     (self.note, 'Fan mod, not made or endorsed by Capcom. Dino Crisis belongs to Capcom: you need your own disc image.')):
            self.label_set_text(w, S(t).encode())
        self.label_set_text(self.tools_lbl, (S('Build tools') + ':').encode())
        for w, t in ((self.disc_btn, 'Browse...'), (self.path_btn, 'Browse...'), (self.zip_btn, 'Browse...'), (self.copy, 'Copy'), (self.go, 'Install'), (self.shut, 'Close'),
                     (self.fw, 'Download the recompiler framework from the address below'), (self.link, 'Create a desktop shortcut')):
            self.button_set_label(w, S(t).encode())
        self.label_set_text(self.status, S('Ready to install.').encode())

    def fw_row(self):
        own = not self.toggle_button_get_active(self.fw)
        for w in (self.zip_lbl, self.zip, self.zip_btn):
            self.widget_set_sensitive(w, own)

    def copy_url(self):
        self.clipboard_set_text(self.clipboard_get_default(self.gdk_display_get_default()), FW_URL.encode(), -1)
        self.label_set_text(self.status, S('Link copied.').encode())

    def pick_disc(self):
        p = self.choose(S('Dino Crisis disc image - Track 1 (.bin) or its .cue'), kinds=(('*.bin *.img *.iso *.cue', ('*.[bB][iI][nN]', '*.[iI][mM][gG]', '*.[iI][sS][oO]', '*.[cC][uU][eE]')), ('*', ('*',))))
        if p:
            self.entry_set_text(self.disc, p.encode())
            self.editable_set_position(self.disc, -1)

    def pick_folder(self):
        p = self.choose(S('Where to install Dino Crisis ME'), True)
        if p:
            self.entry_set_text(self.path, p.encode())

    def pick_zip(self):
        p = self.choose(S('The psxrecomp archive you downloaded'), kinds=(('*.zip', ('*.zip',)), ('*', ('*',))))
        if p:
            self.entry_set_text(self.zip, p.encode())

    def look_disc(self):
        p = clean(self.get(self.disc))
        if p.lower().endswith('.cue') and os.path.isfile(p):
            b = cue_to_bin(p)
            if b:
                self.entry_set_text(self.disc, b.encode())
                self.editable_set_position(self.disc, -1)
                return
        if p == self.seen:
            return
        self.seen, self.state = p, ('', '')
        self.label_set_text(self.ver, b'')
        if os.path.isfile(p):
            self.label_set_text(self.ver, S('checking...').encode())
            self.uncls(self.ver, 'good', 'care')
            threading.Thread(target=lambda: self.q.put(('disc', p, recognise(p))), daemon=True).start()

    def look_tools(self):
        threading.Thread(target=lambda: self.q.put(('have', '', missing_tools())), daemon=True).start()

    def say(self, t, colour):
        it = C.create_string_buffer(256)
        b = self.text_view_get_buffer(self.log)
        self.text_buffer_get_end_iter(b, it)
        t = t.replace('&', '&amp;').replace('<', '&lt;').replace('>', '&gt;')
        self.text_buffer_insert_markup(b, it, ('<span foreground="%s">%s</span>\n' % (colour, t)).encode(), -1)
        self.text_buffer_get_end_iter(b, it)
        self.text_buffer_place_cursor(b, it)
        self.text_view_scroll_mark_onscreen(self.log, self.text_buffer_get_insert(b))

    def fraction(self, part):
        n, every = self.step
        self.progress_bar_set_fraction(self.bar, min(1.0, max(0.0, (max(0, n - 1) + part) / max(1, every))))

    def poll(self):
        if ENDED:                                            # the session closes: nothing of ours stays in /tmp
            if self.job:
                self.job.stop()
            self.main_quit()
        for _ in range(200):
            try:
                e = self.q.get_nowait()
            except queue.Empty:
                break
            try:
                self.event(*e)
            except Exception as x:
                sys.stderr.write('window: %r\n' % x)
        return 1

    def event(self, kind, text, *more):
        if kind == 'disc':
            if text == self.seen:
                self.state = more[0]
                self.uncls(self.ver, 'good', 'care')
                self.cls(self.ver, 'good' if self.state[0] == 'ok' else 'care')
                self.label_set_text(self.ver, self.state[1].encode())
        elif kind == 'have':
            self.uncls(self.tools, 'good', 'care')
            self.cls(self.tools, 'care' if more[0] else 'good')
            self.label_set_text(self.tools, (S('some are missing - setup will install them') if more[0] else S('installed')).encode())
        elif kind == 'tools':
            self.uncls(self.tools, 'good', 'care')
            self.cls(self.tools, 'good' if text == S('installed') else 'care')
            self.label_set_text(self.tools, text.encode())
        elif kind == 'step':
            self.step = more
            self.fraction(0)
            self.label_set_text(self.status, text.encode())
            self.say('> ' + text, '#5ac8ff')
        elif kind == 'part':
            self.fraction(more[0])
        elif kind == 'note':
            self.label_set_text(self.status, text.encode())
        elif kind in ('head', 'ok', 'warn', 'err', 'line'):
            self.say({'head': '> ', 'ok': '    + ', 'warn': '    ! ', 'err': '    x ', 'line': '      '}[kind] + text,
                     {'head': '#5ac8ff', 'ok': '#78dc78', 'warn': '#f0c85a', 'err': '#ff6e6e', 'line': '#8c8c92'}[kind])
        elif kind in ('done', 'fail', 'stopped'):
            self.job = None
            self.lock(False)
            if kind == 'done':
                self.progress_bar_set_fraction(self.bar, 1.0)
                self.label_set_text(self.status, S('Setup finished.').encode())
                self.done()
            elif kind == 'fail':
                self.label_set_text(self.status, S('Setup failed - see the last lines of the log.').encode())
                self.ask(S('Setup was interrupted.\n\nThe reason is in the last lines of the log.\nFull log: install-log.txt in the install folder.'), kind=3)
                self.look_tools()
            else:
                self.widget_destroy(self.win)

    def lock(self, on):
        for w in (self.disc, self.path, self.disc_btn, self.path_btn, self.fw, self.link, self.langs, self.go):
            self.widget_set_sensitive(w, not on)
        self.button_set_label(self.go, S('Installing...' if on else 'Install').encode())
        if on:
            for w in (self.zip_lbl, self.zip, self.zip_btn):
                self.widget_set_sensitive(w, 0)
        else:
            self.fw_row()

    def install(self):
        disc, folder, own = clean(self.get(self.disc)), clean(self.get(self.path)), clean(self.get(self.zip))
        if not os.path.isfile(disc):
            return self.ask(S('Point at the game disc image (the Track 1 .bin file).'))
        if disc != self.seen or not self.state[0]:
            self.state = recognise(disc)
        if self.state[0] == 'sbi':
            return self.ask(self.state[1])
        if self.state[0] != 'ok':
            return self.ask(S('Unknown disc image.'))
        if not folder:
            return self.ask(S('Choose where to install.'))
        down = self.toggle_button_get_active(self.fw)
        if not down and not os.path.isfile(own):
            return self.ask(S('Point at the psxrecomp archive you downloaded, or tick the box above to let setup download it.'))
        self.text_buffer_set_text(self.text_view_get_buffer(self.log), b'', 0)
        self.step = (0, 1)
        self.fraction(0)
        self.lock(True)
        self.folder = os.path.abspath(folder)
        self.job = Job(self.a.z, disc, self.folder, '' if down else own, bool(self.toggle_button_get_active(self.link)), lambda k, t, *m: self.q.put((k, t) + m), True, self.a.keep)
        threading.Thread(target=self.job.work, daemon=True).start()

    def may_close(self):
        if self.job:
            if not self.ask(S('Setup is still running. Abort?'), True, 2):
                return False
            if self.job:
                self.job.stop()
                return False                                 # the window goes when the job has stopped
        return True

    def close(self):
        if self.may_close():
            self.widget_destroy(self.win)

    def done(self):
        w = self.window_new(0)
        self.window_set_title(w, b'Dino Crisis ME')
        self.window_set_transient_for(w, self.win), self.window_set_modal(w, 1), self.window_set_resizable(w, 0), self.window_set_position(w, 4)
        v = self.box_new(1, 8)
        self.container_set_border_width(v, 24)
        self.container_add(w, v)
        t = self.box_new(1, 6)
        path = self.text(self.folder)
        self.label_set_line_wrap(path, 1), self.label_set_max_width_chars(path, 60)
        self.box_pack_start(t, self.text(S('Installation complete'), 'big'), 0, 0, 0), self.box_pack_start(t, path, 0, 0, 0)
        self.box_pack_start(v, self.row((self.text('\u2714', 'tick'), False), (t, True)), 0, 0, 0)
        play = self.button(lambda: (start_game(self.folder), self.widget_destroy(w), self.widget_destroy(self.win)), 130, 'go')
        show = self.button(lambda: self.show_uri_on_window(w, ('file://' + self.folder).encode(), 0, None), 150)
        shut = self.button(lambda: self.widget_destroy(w), 110)
        for b, s in ((play, 'Play'), (show, 'Open folder'), (shut, 'Close')):
            self.button_set_label(b, S(s).encode())
        r = self.row((play, False), (show, False), (shut, False))
        self.widget_set_halign(r, 2), self.widget_set_margin_top(r, 14)
        self.box_pack_start(v, r, 0, 0, 0)
        self.widget_show_all(w)
        self.widget_grab_focus(play)


# ---------------------------------------------------------------- without a window
def text_mode(a):
    tty = sys.stdin.isatty()

    def ask(q, d=''):
        if not tty:
            return d
        try:
            return input('%s%s: ' % (q, ' [%s]' % d if d else '')).strip() or d
        except EOFError:
            return d
    print('Dino Crisis Modern Edition %s - %s\n' % (VERSION, S('Dino Crisis ME - mod setup').split(' - ')[-1]))
    disc = clean(a.disc or ask(S('Dino Crisis disc image - Track 1 (.bin) or its .cue')))
    if disc.lower().endswith('.cue'):
        disc = cue_to_bin(disc) or disc
    if not os.path.isfile(disc):
        print(S('Point at the game disc image (the Track 1 .bin file).'))
        return 1
    st, t = recognise(disc)
    print(t)
    if st != 'ok':
        return 1
    folder = os.path.abspath(clean(a.dir or ask(S('Where to install Dino Crisis ME'), default_folder())))
    miss = missing_tools()
    if miss:
        c = tools_command(miss)
        print('\n%s: %s' % (S('Build tools'), ', '.join(miss)))
        if not read_only() and c:
            print('  sudo sh -c ' + shlex.quote(c))
        if not a.yes and ask('Install them now? (y/n)' if lang != 1 else 'Поставить их сейчас? (y/n)', 'y').lower()[:1] not in ('y', 'д'):
            return 1

    def say(kind, t, *m):
        if kind == 'step':
            print('== %d/%d %s' % (m[0], m[1], t), flush=True)
        elif kind == 'part':
            if tty:
                sys.stdout.write('\r   %3d %% \r' % (m[0] * 100)), sys.stdout.flush()
        elif t:
            print({'ok': '   + ', 'warn': '   ! ', 'err': '   x ', 'line': '     '}.get(kind, '> ') + t, flush=True)
        say.end = kind
    j = Job(a.z, disc, folder, clean(a.recomp), not a.no_shortcut, say, False, a.keep)
    try:
        j.work()
    except KeyboardInterrupt:
        j.stop()
        return 130
    ok = say.end == 'done'
    start = [os.path.join(folder, n) for n in ('DinoCrisisME-host.sh', 'DinoCrisisME.sh') if os.path.exists(os.path.join(folder, n))]
    print('\n' + (S('Installation complete') + ': ' + start[0] if ok else S('Setup failed - see the last lines of the log.') + '\n' + os.path.join(folder, 'install-log.txt')))
    return 0 if ok else 1


def clean(p):
    p = p.strip().strip('"\'')
    if p.startswith('file://'):
        from urllib.parse import unquote
        p = unquote(p[7:])
    return os.path.expanduser(p)


def in_terminal(argv):
    """Started from the file manager on a system without GTK 3: a terminal window for the questions."""
    line = [sys.executable, '-I', ME, '--text', '--hold'] + argv
    for t, how in (('x-terminal-emulator', ['-e']), ('konsole', ['-e']), ('gnome-terminal', ['--']), ('kgx', ['--']), ('xfce4-terminal', ['-x']), ('alacritty', ['-e']), ('kitty', []), ('foot', []), ('xterm', ['-e'])):
        if have(t):
            subprocess.Popen([t] + how + line, start_new_session=True)
            return True
    return False


def main():
    global lang
    import argparse
    p = argparse.ArgumentParser(prog=os.path.basename(ME), description='Dino Crisis ME %s - setup for Linux' % VERSION)
    p.add_argument('--text', action='store_true', help='no window, questions in the terminal')
    p.add_argument('--disc', default='', help='the disc image (Track 1 .bin or its .cue)')
    p.add_argument('--dir', default='', help='where to install')
    p.add_argument('--lang', default='', help='en ru de es fr pt ja zh it ar')
    p.add_argument('--recomp', default='', help='the psxrecomp archive you downloaded')
    p.add_argument('--package', default='', help='DinoCrisisME_Setup.exe or DinoCrisisME_unpacked.zip (by default the one next to this file)')
    p.add_argument('--no-shortcut', action='store_true')
    p.add_argument('--yes', action='store_true', help='install the missing build tools without asking')
    p.add_argument('--keep', action='store_true', help=argparse.SUPPRESS)
    p.add_argument('--hold', action='store_true', help=argparse.SUPPRESS)
    a = p.parse_args()
    codes = ['en', 'ru', 'de', 'es', 'fr', 'pt', 'ja', 'zh', 'it', 'ar']
    if a.lang[:2] in codes:
        lang = codes.index(a.lang[:2])
    win, code = None, 1
    if not a.text and (os.environ.get('DISPLAY') or os.environ.get('WAYLAND_DISPLAY')):
        try:
            win = Window()
        except (OSError, AttributeError) as e:
            sys.stderr.write('no window: %s\n' % e)
    if not win and not a.text and not sys.stdin.isatty() and in_terminal(sys.argv[1:]):
        return 0
    where, a.z = find_package(clean(a.package))
    if not a.z:
        t = S('DinoCrisisME_Setup.exe is not here. Put it next to this file and start again.')
        if win:
            win.win = None
            win.ask(t, kind=3)
        else:
            print(t)
        return 1
    tmp = tempfile.mkdtemp(prefix='dcme-setup-')
    try:
        load_core(a.z, tmp)
        if win:
            pic = art(where)
            if pic:
                with open(os.path.join(tmp, 'bg.jpg'), 'wb') as f:
                    f.write(pic)
            win.build(a, tmp, os.path.join(tmp, 'bg.jpg') if pic else '')
            win.main()
            code = 0
        else:
            code = text_mode(a)
            if a.hold:
                input('\nEnter ')
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    return code


if __name__ == '__main__':
    signal.signal(signal.SIGTERM, lambda *a: ENDED.append(1))
    sys.exit(main())
