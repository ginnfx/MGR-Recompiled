"""Entry point: take any PC input, work out what it is, convert it and write the report."""
import os
import zipfile

from . import inputs
from . import report as rp
from . import formats
from .formats import save
from .pipeline import Pipeline
from .sources import DEFAULT_MODS, open_sources


def _read(path):
    with open(path, "rb") as f:
        return f.read()


def _write_outputs(out_dir, outputs):
    for rel, data in outputs.items():
        dest = os.path.join(out_dir, *rel.split("/"))
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        with open(dest, "wb") as f:
            f.write(data)


def _finish(report, out_dir, outputs):
    _write_outputs(out_dir, outputs)
    report.write(out_dir)
    return report, out_dir


def _read_zip_member(path, member):
    with zipfile.ZipFile(path) as archive:
        return archive.read(member)


def _run_save(input_path, out_dir, data):
    out_dir = out_dir or save.default_out_dir(input_path)
    outputs, items = save.convert_file(data)
    report = rp.Report(os.path.basename(os.path.normpath(input_path)), inputs.SAVE, False, tuple(items))
    return _finish(report, out_dir, outputs)


def _run_texmod(input_path, out_dir, sources, name):
    from .texmod.apply import apply
    from .texmod.index import build_index
    from .texmod.tpf import read_pack

    entries = read_pack(input_path)
    game = sources.x360_with_extras()  # title update and DLC included, like the game
    files, applied = apply(entries, build_index(game), game)
    status = {"applied": rp.CONVERTED, "partial": rp.PARTIAL, "skipped": rp.FAILED}
    items = [rp.Item(item.name, status.get(item.status, rp.FAILED), "texmod", reason=item.reason)
             for item in applied]
    items += [rp.Item(path, rp.CONVERTED, "dat") for path in sorted(files)]
    report = rp.Report(name, inputs.TEXMOD, False, tuple(sorted(items, key=lambda item: item.path)))
    return _finish(report, out_dir or os.path.join(DEFAULT_MODS, name), files)


def run(input_path, out_dir=None, media_dir=None, pc_dir=None, registry=None):
    """Convert input_path into out_dir (default <mods>/<input name>). Returns (Report, out_dir).

    Saves convert before the format registry loads, so they work without numpy.
    """
    if os.path.exists(input_path):
        if inputs.is_save(input_path):
            return _run_save(input_path, out_dir, _read(input_path))
        member = inputs.save_member_in_zip(input_path)
        if member is not None:
            return _run_save(input_path, out_dir, _read_zip_member(input_path, member))
    registry = registry or formats.registry()
    sources = open_sources(media_dir, pc_dir)
    with inputs.open_input(input_path, sources) as mod:
        if mod.kind == inputs.SAVE:
            return _run_save(input_path, out_dir, _read(next(iter(mod.files.values()))))
        if mod.kind == inputs.TEXMOD:
            return _run_texmod(next(iter(mod.files.values())), out_dir, sources, mod.name)
        out_dir = out_dir or os.path.join(DEFAULT_MODS, mod.name)
        outputs, items = Pipeline(sources, registry).convert(mod.files, _read)
    report = rp.Report(os.path.basename(os.path.normpath(input_path)), mod.kind, sources.has_pc, tuple(items))
    return _finish(report, out_dir, outputs)
