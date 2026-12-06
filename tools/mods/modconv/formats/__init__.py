"""Every format the converter knows. Add a format module to _MODULES to register it.

Format modules load on first use: texture and wmb need numpy, and save conversion must work
without it (the app's mod tools download is optional).
"""
import functools
import importlib

from ..registry import Registry

_MODULES = ("dat", "texture", "wmb", "sop", "mot", "est", "wem", "passthrough", "unsupported")


@functools.cache
def registry():
    """The Registry of every format module, imported on the first call."""
    modules = [importlib.import_module(f".{name}", __name__) for name in _MODULES]
    return Registry(fmt for module in modules for fmt in module.FORMATS)


def __getattr__(name):
    if name == "REGISTRY":
        return registry()
    raise AttributeError(f"module {__name__!r} has no attribute {name!r}")
