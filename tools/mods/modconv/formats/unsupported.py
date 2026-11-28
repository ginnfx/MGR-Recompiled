"""Known formats that cannot be converted yet, each with the reason the report shows."""
from ..registry import UNSUPPORTED, Format

FORMATS = (
    Format("hkx", ("hkx",), UNSUPPORTED, "havok_physics", "Havok physics/collision conversion is not supported yet"),
    Format("bnk", ("bnk",), UNSUPPORTED, "audio_bank", "PC audio banks use Vorbis; the 360 build needs XMA2",
           align=2048),
    Format("wem", ("wem",), UNSUPPORTED, "audio_bank", "PC audio uses Vorbis; the 360 build needs XMA2"),
    Format("usm", ("usm",), UNSUPPORTED, "movie", "PC movies cannot be converted to the 360 movie format yet"),
    Format("code", ("asi", "dll", "exe"), UNSUPPORTED, "code_mod",
           "x86 code mods cannot run here; the change needs a port to the app"),
    Format("effects", ("eff", "eft", "scr", "ctx"), UNSUPPORTED, "format_not_converted",
           "this file type is not converted yet", align=4096),
)
