"""Replaces a Windows exe's icon resources with an .ico file's.

  python -I tools/release/set_exe_icon.py <exe> <ico>

stage.py runs it on the staged SWBFO.exe (a copy of Godot's release template,
which carries Godot's icon): the exe's file icon, its pinned-taskbar and
shortcut icons and its taskbar button before the window sets its own (the
window then sets project.godot's application/config/windows_native_icon) all
become the site's mark. Every RT_ICON and RT_GROUP_ICON in the exe is removed
and the .ico's images are added as one group under the first group's old name
and language, so nothing else in the exe changes.
"""
import ctypes
import struct
import sys
from ctypes import wintypes

RT_ICON = 3
RT_GROUP_ICON = 14
LOAD_LIBRARY_AS_DATAFILE = 0x2

k32 = ctypes.WinDLL("kernel32", use_last_error=True)
ENUMNAMEPROC = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HMODULE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p)
ENUMLANGPROC = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HMODULE, ctypes.c_void_p, ctypes.c_void_p,
                                  wintypes.WORD, ctypes.c_void_p)
k32.LoadLibraryExW.argtypes = [wintypes.LPCWSTR, wintypes.HANDLE, wintypes.DWORD]
k32.LoadLibraryExW.restype = wintypes.HMODULE
k32.FreeLibrary.argtypes = [wintypes.HMODULE]
k32.EnumResourceNamesW.argtypes = [wintypes.HMODULE, ctypes.c_void_p, ENUMNAMEPROC, ctypes.c_void_p]
k32.EnumResourceLanguagesW.argtypes = [wintypes.HMODULE, ctypes.c_void_p, ctypes.c_void_p, ENUMLANGPROC,
                                       ctypes.c_void_p]
k32.BeginUpdateResourceW.argtypes = [wintypes.LPCWSTR, wintypes.BOOL]
k32.BeginUpdateResourceW.restype = wintypes.HANDLE
k32.UpdateResourceW.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_void_p, wintypes.WORD,
                                ctypes.c_void_p, wintypes.DWORD]
k32.EndUpdateResourceW.argtypes = [wintypes.HANDLE, wintypes.BOOL]


def res_id(p):
    """An enumerated resource name: an int id (IS_INTRESOURCE) or a string."""
    return p if p >> 16 == 0 else ctypes.wstring_at(p)


def as_ptr(name):
    return ctypes.c_void_p(name) if isinstance(name, int) else ctypes.c_wchar_p(name)


def existing(exe):
    """[(type, name, lang)] of the exe's icon and icon-group resources."""
    found = []
    mod = k32.LoadLibraryExW(exe, None, LOAD_LIBRARY_AS_DATAFILE)
    if not mod:
        raise OSError(ctypes.get_last_error(), "can't open " + exe)
    try:
        for rtype in (RT_GROUP_ICON, RT_ICON):
            names = []

            @ENUMNAMEPROC
            def on_name(_m, _t, name, _p):
                names.append(res_id(name))
                return True

            k32.EnumResourceNamesW(mod, rtype, on_name, None)  # fails (no error) when there are none
            for name in names:
                @ENUMLANGPROC
                def on_lang(_m, _t, _n, lang, _p):
                    found.append((rtype, name, lang))
                    return True

                k32.EnumResourceLanguagesW(mod, rtype, as_ptr(name), on_lang, None)
    finally:
        k32.FreeLibrary(mod)
    return found


def read_ico(path):
    """[(width, height, colors, planes, bitcount, image bytes)] of an .ico file."""
    data = open(path, "rb").read()
    reserved, kind, count = struct.unpack_from("<HHH", data, 0)
    if reserved != 0 or kind != 1:
        sys.exit(path + " is not an .ico file")
    images = []
    for i in range(count):
        w, h, colors, _r, planes, bits, size, offset = struct.unpack_from("<BBBBHHII", data, 6 + 16 * i)
        images.append((w, h, colors, planes, bits, data[offset:offset + size]))
    return images


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__.split("\n\n")[1])
    exe, ico = sys.argv[1], sys.argv[2]
    images = read_ico(ico)
    old = existing(exe)
    groups = [(n, lang) for t, n, lang in old if t == RT_GROUP_ICON]
    group_name, lang = groups[0] if groups else (1, 1033)

    h = k32.BeginUpdateResourceW(exe, False)
    if not h:
        raise OSError(ctypes.get_last_error(), "can't update " + exe)
    ok = False
    try:
        for rtype, name, lng in old:
            if not k32.UpdateResourceW(h, rtype, as_ptr(name), lng, None, 0):
                raise OSError(ctypes.get_last_error(), "removing a resource")
        # The new images take ids from 1 up; the old ones are all removed above.
        group = struct.pack("<HHH", 0, 1, len(images))
        for i, (w, hgt, colors, planes, bits, blob) in enumerate(images, 1):
            buf = ctypes.create_string_buffer(blob, len(blob))
            if not k32.UpdateResourceW(h, RT_ICON, ctypes.c_void_p(i), lang, buf, len(blob)):
                raise OSError(ctypes.get_last_error(), "adding icon image %d" % i)
            group += struct.pack("<BBBBHHIH", w, hgt, colors, 0, planes, bits, len(blob), i)
        gbuf = ctypes.create_string_buffer(group, len(group))
        if not k32.UpdateResourceW(h, RT_GROUP_ICON, as_ptr(group_name), lang, gbuf, len(group)):
            raise OSError(ctypes.get_last_error(), "adding the icon group")
        ok = True
    finally:
        if not k32.EndUpdateResourceW(h, not ok) and ok:
            raise OSError(ctypes.get_last_error(), "writing " + exe)
    print("%s: %d icon images (replaced %d icon resources, group %r)" % (exe, len(images), len(old), group_name))


if __name__ == "__main__":
    main()
