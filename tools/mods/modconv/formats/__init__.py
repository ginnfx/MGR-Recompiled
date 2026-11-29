"""Every format the converter knows. Add a format module here to register it."""
from ..registry import Registry
from . import dat, mot, passthrough, sop, texture, unsupported, wmb

REGISTRY = Registry(dat.FORMATS + texture.FORMATS + wmb.FORMATS + sop.FORMATS + mot.FORMATS
                    + passthrough.FORMATS + unsupported.FORMATS)
