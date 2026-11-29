"""Entry point: take any PC input, work out what it is, convert it and write the report."""
import os

from . import inputs
from . import report as rp
from .formats import REGISTRY
from .pipeline import Pipeline
from .sources import DEFAULT_MODS, open_sources

# Input kinds with their own converter, added by later formats.
NOT_YET = {
    inputs.TEXMOD: ("texmod_pack", "TexMod packs are not converted yet"),
    inputs.SAVE: ("pc_save", "PC saves are not converted yet"),
}


def _read(path):
    with open(path, "rb") as f:
        return f.read()


def _write_outputs(out_dir, outputs):
    for rel, data in outputs.items():
        dest = os.path.join(out_dir, *rel.split("/"))
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        with open(dest, "wb") as f:
            f.write(data)


def run(input_path, out_dir=None, media_dir=None, pc_dir=None, registry=REGISTRY):
    """Convert input_path into out_dir (default <mods>/<input name>). Returns (Report, out_dir)."""
    sources = open_sources(media_dir, pc_dir)
    with inputs.open_input(input_path, sources) as mod:
        out_dir = out_dir or os.path.join(DEFAULT_MODS, mod.name)
        if mod.kind in NOT_YET:
            kind, reason = NOT_YET[mod.kind]
            items = [rp.Item(rel, rp.FAILED, kind=kind, reason=f"{rel}: {reason}") for rel in mod.files]
            outputs = {}
        else:
            outputs, items = Pipeline(sources, registry).convert(mod.files, _read)
    report = rp.Report(os.path.basename(os.path.normpath(input_path)), mod.kind, sources.has_pc, tuple(items))
    _write_outputs(out_dir, outputs)
    report.write(out_dir)
    return report, out_dir
