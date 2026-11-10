"""Minimal ctypes driver for the ngspice 47 shared library (in-process timing).

Only the calls needed by the IEEE Access measurement scripts:
ngSpice_Init, ngSpice_Command, ngGet_Vec_Info and ngSpice_CurPlot. Commands
run synchronously in the calling thread (no `bg_*` commands are used).
"""
import ctypes
import os
import sys


class _Complex(ctypes.Structure):
    _fields_ = [("real", ctypes.c_double), ("imag", ctypes.c_double)]


class _VecInfo(ctypes.Structure):
    _fields_ = [("v_name", ctypes.c_char_p), ("v_type", ctypes.c_int),
                ("v_flags", ctypes.c_short),
                ("v_realdata", ctypes.POINTER(ctypes.c_double)),
                ("v_compdata", ctypes.POINTER(_Complex)),
                ("v_length", ctypes.c_int)]


_PRINT = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_void_p)
_STAT = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_void_p)
_EXIT = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_int, ctypes.c_bool, ctypes.c_bool,
                         ctypes.c_int, ctypes.c_void_p)
_BGRUN = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_bool, ctypes.c_int, ctypes.c_void_p)


class NgShared:
    def __init__(self, libpath):
        self.lib = ctypes.CDLL(libpath)
        self.out = []
        self.capture = True

        def _p(s, i, u):
            if self.capture:
                self.out.append(s.decode(errors="replace"))
            return 0

        def _s(s, i, u):
            return 0

        def _e(status, unload, quit_, i, u):
            return 0

        def _b(running, i, u):
            return 0

        self._cb = (_PRINT(_p), _STAT(_s), _EXIT(_e), _BGRUN(_b))
        self.lib.ngSpice_Init.argtypes = [_PRINT, _STAT, _EXIT, ctypes.c_void_p,
                                          ctypes.c_void_p, _BGRUN, ctypes.c_void_p]
        self.lib.ngSpice_Command.argtypes = [ctypes.c_char_p]
        self.lib.ngGet_Vec_Info.argtypes = [ctypes.c_char_p]
        self.lib.ngGet_Vec_Info.restype = ctypes.POINTER(_VecInfo)
        self.lib.ngSpice_CurPlot.restype = ctypes.c_char_p
        rc = self.lib.ngSpice_Init(self._cb[0], self._cb[1], self._cb[2], None, None,
                                   self._cb[3], None)
        if rc != 0:
            raise RuntimeError("ngSpice_Init failed")

    def cmd(self, text):
        rc = self.lib.ngSpice_Command(text.encode())
        if rc != 0:
            raise RuntimeError(f"ngspice command failed: {text}")

    def version(self):
        self.out.clear()
        self.cmd("version -f")
        return "".join(self.out)

    def vec(self, name):
        p = self.lib.ngGet_Vec_Info(name.encode())
        if not p:
            raise KeyError(name)
        v = p.contents
        n = v.v_length
        if v.v_compdata:
            return [complex(v.v_compdata[k].real, v.v_compdata[k].imag) for k in range(n)]
        return [v.v_realdata[k] for k in range(n)]

    def curplot(self):
        return self.lib.ngSpice_CurPlot().decode()


def default_libpath(repo):
    name = "libngspice.0.dylib" if sys.platform == "darwin" else "libngspice.so.0"
    return os.path.join(repo, "third_party", "ngspice47-reference", "shared", "lib", name)


def cpu_affinity():
    """Sorted CPU ids this process may use; None where the OS has no affinity API (macOS)."""
    getter = getattr(os, "sched_getaffinity", None)
    return sorted(getter(0)) if getter else None
