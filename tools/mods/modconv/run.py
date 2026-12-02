"""Entry point: take any PC input, work out what it is, convert it and write the report."""
import os
import zipfile

from . import inputs
from . import report as rp
from .formats import REGISTRY, save
from .pipeline import Pipeline
from .sources import DEFAULT_MODS, open_sources

# Input kinds with their own converter, added by later formats.
NOT_YET = {
    inputs.TEXMOD: ("texmod_pack", "TexMod packs are not converted yet"),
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


def _read_zip_member(path, member):
    with zipfile.ZipFile(path) as archive:
        return archive.read(member)


def _run_save(input_path, out_dir, data):
    out_dir = out_dir or save.default_out_dir(input_path)
    outputs, items = save.convert_file(data)
    report = rp.Report(os.path.basename(os.path.normpath(input_path)), inputs.SAVE, False, tuple(items))
    _write_outputs(out_dir, outputs)
    report.write(out_dir)
    return report, out_dir


def run(input_path, out_dir=None, media_dir=None, pc_dir=None, registry=REGISTRY):
    """Convert input_path into out_dir (default <mods>/<input name>). Returns (Report, out_dir)."""
    if os.path.exists(input_path):
        if inputs.is_save(input_path):
            return _run_save(input_path, out_dir, _read(input_path))
        member = inputs.save_member_in_zip(input_path)
        if member is not None:
            return _run_save(input_path, out_dir, _read_zip_member(input_path, member))
    sources = open_sources(media_dir, pc_dir)
    with inputs.open_input(input_path, sources) as mod:
        if mod.kind == inputs.SAVE:
            return _run_save(input_path, out_dir, _read(next(iter(mod.files.values()))))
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
