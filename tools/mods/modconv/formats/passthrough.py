"""Files that are the same on PC and 360, and files that are not game data."""
from ..registry import SAME, SKIP, Format

SAME_REASON = "same format on both platforms"

FORMATS = (
    Format("same", ("bxm", "evn", "sas", "sae", "seq", "gad", "bin"), SAME, reason=SAME_REASON),
    Format("readme", ("ini", "txt", "md", "png", "jpg", "jpeg", "pdf", "url", "rtf"), SKIP,
           reason="readme or preview, not game data"),
)
