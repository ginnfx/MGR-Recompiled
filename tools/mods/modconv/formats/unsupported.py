"""Known formats that cannot be converted yet, each with the reason the report shows."""
from ..registry import UNSUPPORTED, Format

FORMATS = (
    Format("hkx", ("hkx",), UNSUPPORTED, "havok_physics", "PC .hkx files are Havok tagfiles and the 360 reads 2010.2.0-r1 packfiles; writing a packfile needs the Havok class layouts, which are not converted yet"),
    Format("bnk", ("bnk",), UNSUPPORTED, "audio_bank", "whole sound banks need a HIRC object schema that is not written yet; Vorbis .wem files inside are converted on their own, XMA2 sources need an XMA2 encoder",
           align=2048),
    Format("usm", ("usm",), UNSUPPORTED, "movie", "the 360 plays CRI Sofdec .usm streams; PC movies use a different video codec and there is no encoder here, supply a 360-format .usm instead"),
    Format("code", ("asi", "dll", "exe"), UNSUPPORTED, "code_mod",
           "x86 code mods cannot run here; the change needs a port to the app"),
    Format("scripts", ("scr", "ctx"), UNSUPPORTED, "format_not_converted",
           "this file type is not converted yet", align=4096),
)
