"""Entry point: take any PC input, work out what it is, convert it and write the report."""
import contextlib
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


def _inside(root, path):
    return os.path.commonpath([root, path]) == root


def _destinations(out_dir, outputs):
    """{rel: absolute path}; refuses any name that would land outside out_dir (checked before writing)."""
    root = os.path.realpath(out_dir)
    dests = {}
    for rel in outputs:
        parts = rel.replace("\\", "/").split("/")
        if not rel or rel.startswith("/") or "" in parts or ".." in parts:
            raise inputs.InputError(f"{rel}: output path is not inside the output folder")
        dest = os.path.realpath(os.path.join(root, *parts))
        if not _inside(root, dest) or dest == root:
            raise inputs.InputError(f"{rel}: output path is not inside the output folder")
        dests[rel] = dest
    return root, dests


def _write_outputs(out_dir, outputs):
    root, dests = _destinations(out_dir, outputs)
    for rel, data in outputs.items():
        os.makedirs(os.path.dirname(dests[rel]), exist_ok=True)
        if not _inside(root, os.path.realpath(os.path.dirname(dests[rel]))):
            raise inputs.InputError(f"{rel}: output path is not inside the output folder")
        with open(dests[rel], "wb") as f:
            f.write(data)


def _check_out_dir(out_dir, input_path, force):
    """Refuse an output folder that overlaps the input, or holds files when force is off."""
    out, source = os.path.realpath(out_dir), os.path.realpath(input_path)
    if _inside(out, source) or (os.path.isdir(source) and _inside(source, out)):
        raise inputs.InputError(f"{out_dir}: the output folder must be separate from the input")
    if not force and os.path.isdir(out) and os.listdir(out):
        raise inputs.InputError(f"{out_dir} is not empty; pass --force to convert into it anyway")


def _drop_stale_report(out_dir):
    with contextlib.suppress(FileNotFoundError):
        os.remove(os.path.join(out_dir, rp.REPORT_NAME))


def _finish(report, out_dir, outputs, input_path=None, force=True):
    if input_path is not None:
        _check_out_dir(out_dir, input_path, force)
    _drop_stale_report(out_dir)
    _write_outputs(out_dir, outputs)
    report.write(out_dir)
    return report, out_dir


def _read_zip_member(path, member):
    with zipfile.ZipFile(path) as archive:
        if archive.getinfo(member).file_size > inputs.PC_SAVE_SIZE:
            raise inputs.InputError(f"{os.path.basename(path)}: {member} is bigger than a PC save")
        return archive.read(member)


def _run_save(input_path, out_dir, data, force=True):
    out_dir = out_dir or save.default_out_dir(input_path)
    outputs, items = save.convert_file(data)
    report = rp.Report(os.path.basename(os.path.normpath(input_path)), inputs.SAVE, False, tuple(items))
    return _finish(report, out_dir, outputs, input_path, force)


def _run_texmod(input_path, out_dir, sources, name, force=True):
    from .texmod.apply import apply
    from .texmod.index import build_index
    from .texmod.tpf import PackError, read_pack

    try:
        entries = read_pack(input_path)
    except PackError as err:
        raise inputs.InputError(str(err)) from err
    game = sources.x360_with_extras()  # title update and DLC included, like the game
    files, applied = apply(entries, build_index(game), game)
    status = {"applied": rp.CONVERTED, "partial": rp.PARTIAL, "skipped": rp.FAILED}
    items = [rp.Item(item.name, status.get(item.status, rp.FAILED), "texmod", reason=item.reason)
             for item in applied]
    items += [rp.Item(path, rp.CONVERTED, "dat") for path in sorted(files)]
    report = rp.Report(name, inputs.TEXMOD, False, tuple(sorted(items, key=lambda item: item.path)))
    return _finish(report, out_dir or os.path.join(DEFAULT_MODS, name), files, input_path, force)


def run(input_path, out_dir=None, media_dir=None, pc_dir=None, registry=None, force=True):
    """Convert input_path into out_dir (default <mods>/<input name>). Returns (Report, out_dir).

    force=False refuses an out_dir that already holds files (the CLI default).

    Saves convert before the format registry loads, so they work without numpy.
    """
    if os.path.exists(input_path):
        if out_dir:
            _check_out_dir(out_dir, input_path, force)
            _drop_stale_report(out_dir)
        if inputs.is_save(input_path):
            return _run_save(input_path, out_dir, _read(input_path), force)
        member = inputs.save_member_in_zip(input_path)
        if member is not None:
            return _run_save(input_path, out_dir, _read_zip_member(input_path, member), force)
    registry = registry or formats.registry()
    sources = open_sources(media_dir, pc_dir)
    with inputs.open_input(input_path, sources) as mod:
        if mod.kind == inputs.SAVE:
            return _run_save(input_path, out_dir, _read(next(iter(mod.files.values()))), force)
        if mod.kind == inputs.TEXMOD:
            return _run_texmod(next(iter(mod.files.values())), out_dir, sources, mod.name, force)
        out_dir = out_dir or os.path.join(DEFAULT_MODS, mod.name)
        outputs, items = Pipeline(sources, registry).convert(mod.files, _read)
        items = list(items) + [rp.Item(name, rp.FAILED, kind=inputs.UNSAFE_PATH, reason=f"{name}: not converted, {why}")
                               for name, why in mod.skipped]
    report = rp.Report(os.path.basename(os.path.normpath(input_path)), mod.kind, sources.has_pc,
                       tuple(sorted(items, key=lambda i: i.path)))
    return _finish(report, out_dir, outputs, input_path, force)
