#!/usr/bin/env python3
"""Apply the ordered PXA patch series to an out-of-tree WAMR source overlay."""

from __future__ import annotations

import argparse
import dataclasses
import hashlib
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile


ROOT = pathlib.Path(__file__).resolve().parents[2]
DEFAULT_METADATA = ROOT / "config/wamr.json"
DEFAULT_SERIES = ROOT / "platforms/esp-idf/wamr/patches/series"
HUNK_PATTERN = re.compile(r"^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@")


@dataclasses.dataclass
class Hunk:
    old_start: int
    old_count: int
    new_start: int
    new_count: int
    lines: list[str]


@dataclasses.dataclass
class FilePatch:
    path: pathlib.PurePosixPath
    hunks: list[Hunk]


class PatchError(RuntimeError):
    pass


def git(source: pathlib.Path, *arguments: str) -> str:
    process = subprocess.run(
        ["git", "-C", str(source), *arguments], text=True,
        stdout=subprocess.PIPE, stderr=subprocess.PIPE,
    )
    if process.returncode != 0:
        raise PatchError(process.stderr.strip() or "git command failed")
    return process.stdout.strip()


def parse_patch(path: pathlib.Path) -> list[FilePatch]:
    lines = path.read_text(encoding="utf-8").splitlines(keepends=True)
    files: list[FilePatch] = []
    current: FilePatch | None = None
    index = 0
    while index < len(lines):
        line = lines[index]
        if line.startswith("+++ b/"):
            relative = pathlib.PurePosixPath(line[6:].rstrip("\n"))
            if relative.is_absolute() or ".." in relative.parts:
                raise PatchError(f"unsafe path in {path.name}: {relative}")
            current = FilePatch(relative, [])
            files.append(current)
            index += 1
            continue
        match = HUNK_PATTERN.match(line)
        if match:
            if current is None:
                raise PatchError(f"hunk without file header in {path.name}")
            hunk = Hunk(
                int(match.group(1)), int(match.group(2) or 1),
                int(match.group(3)), int(match.group(4) or 1), [],
            )
            index += 1
            while index < len(lines):
                body = lines[index]
                if body.startswith(("diff --git ", "@@ ", "--- ", "+++ ")):
                    break
                if body.startswith("\\ No newline at end of file"):
                    index += 1
                    continue
                if not body.startswith((" ", "+", "-")):
                    raise PatchError(f"unsupported patch line in {path.name}: {body.rstrip()}")
                hunk.lines.append(body)
                index += 1
            current.hunks.append(hunk)
            continue
        index += 1
    if not files or any(not item.hunks for item in files):
        raise PatchError(f"no complete file patches found in {path.name}")
    return files


def apply_hunks(original: list[str], hunks: list[Hunk], label: str) -> list[str]:
    output: list[str] = []
    source_index = 0
    for hunk in hunks:
        target_index = hunk.old_start - 1
        if target_index < source_index or target_index > len(original):
            raise PatchError(f"invalid hunk position in {label}")
        output.extend(original[source_index:target_index])
        source_index = target_index
        old_seen = 0
        new_seen = 0
        for line in hunk.lines:
            marker, content = line[0], line[1:]
            if marker in (" ", "-"):
                if source_index >= len(original) or original[source_index] != content:
                    actual = "<eof>" if source_index >= len(original) else original[source_index].rstrip()
                    raise PatchError(
                        f"patch context mismatch in {label} at source line "
                        f"{source_index + 1}: found {actual!r}"
                    )
                source_index += 1
                old_seen += 1
            if marker in (" ", "+"):
                output.append(content)
                new_seen += 1
        if old_seen != hunk.old_count or new_seen != hunk.new_count:
            raise PatchError(f"hunk count mismatch in {label}")
    output.extend(original[source_index:])
    return output


def check_checkout(source: pathlib.Path, metadata_path: pathlib.Path) -> None:
    metadata = json.loads(metadata_path.read_text(encoding="utf-8"))
    expected_commit = metadata["commit"]
    actual_commit = git(source, "rev-parse", "HEAD")
    if actual_commit != expected_commit:
        raise PatchError(f"WAMR is {actual_commit}; expected {expected_commit}")
    if git(source, "status", "--porcelain", "--untracked-files=no"):
        raise PatchError("WAMR submodule has tracked local changes")


def series_patches(series: pathlib.Path) -> list[pathlib.Path]:
    entries = [line.strip() for line in series.read_text(encoding="utf-8").splitlines()
               if line.strip() and not line.lstrip().startswith("#")]
    if not entries:
        raise PatchError(f"WAMR patch series is empty: {series}")
    for entry in entries:
        relative = pathlib.PurePosixPath(entry)
        if relative.is_absolute() or ".." in relative.parts:
            raise PatchError(f"unsafe patch series entry: {entry}")
    return [series.parent / entry for entry in entries]


def build_patches(metadata: pathlib.Path, profile: str) -> list[pathlib.Path]:
    root = metadata.parent.parent
    directory = root / "tools/wamr/patches"
    patches = [directory / "pxa-runtime.patch"]
    if profile == "compiler":
        patches.extend((directory / "pxa-compiler.patch",
                        directory / "pxa-rv32-byte-swap.patch",
                        directory / "pxa-xtensa-s3-linear-access.patch",
                        directory / "pxa-rv32-saturating-conversion.patch",
                        directory / "pxa-rv32-scaled-index.patch",
                        directory / "pxa-runtime-intrinsic-table.patch"))
    else:
        patches.extend(series_patches(directory / "series"))
        if profile == "esp-idf":
            patches.extend(series_patches(root / "platforms/esp-idf/wamr/patches/series"))
    return patches


def compiler_patch_key(metadata: pathlib.Path) -> str:
    signature = hashlib.sha256()
    for patch in build_patches(metadata, "compiler"):
        signature.update(hashlib.sha256(patch.read_bytes()).digest())
    return signature.hexdigest()[:16]


def collect_patches(
    source: pathlib.Path, patches: list[pathlib.Path],
) -> dict[pathlib.PurePosixPath, list[str]]:
    staged: dict[pathlib.PurePosixPath, list[str]] = {}
    for patch_path in patches:
        if not patch_path.is_file():
            raise PatchError(f"missing patch in series: {patch_path.name}")
        for file_patch in parse_patch(patch_path):
            source_path = source.joinpath(*file_patch.path.parts)
            if file_patch.path not in staged:
                if not source_path.is_file():
                    raise PatchError(f"patched WAMR source is missing: {file_patch.path}")
                staged[file_patch.path] = source_path.read_text(encoding="utf-8").splitlines(keepends=True)
            staged[file_patch.path] = apply_hunks(
                staged[file_patch.path], file_patch.hunks,
                f"{patch_path.name}:{file_patch.path}",
            )
    return staged


def write_patched(output: pathlib.Path,
                  staged: dict[pathlib.PurePosixPath, list[str]]) -> list[pathlib.Path]:
    written: list[pathlib.Path] = []
    for relative, content in staged.items():
        destination = output.joinpath(*relative.parts)
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_text("".join(content), encoding="utf-8")
        written.append(destination)
    return written


def prepare_files(source: pathlib.Path, output: pathlib.Path,
                  metadata: pathlib.Path, series: pathlib.Path) -> list[pathlib.Path]:
    selected = series_patches(series)
    base = metadata.parent.parent / "tools/wamr/patches/pxa-runtime.patch"
    # Old immutable archives still carry a fork pin and need no base patch.
    staged = collect_patches(source, ([base] if base.exists() else []) + selected)
    selected_paths = {patch.path for path in selected for patch in parse_patch(path)}
    if output.exists():
        shutil.rmtree(output)
    return write_patched(output, {path: lines for path, lines in staged.items()
                                  if path in selected_paths})


def prepare(source: pathlib.Path, output: pathlib.Path,
            metadata_path: pathlib.Path, series_path: pathlib.Path) -> list[pathlib.Path]:
    check_checkout(source, metadata_path)
    written = prepare_files(source, output, metadata_path, series_path)
    check_checkout(source, metadata_path)
    return written


def materialize(source: pathlib.Path, output: pathlib.Path, metadata: pathlib.Path,
                profile: str, extras: tuple[pathlib.Path, ...] = ()) -> None:
    if output.is_relative_to(source) or source.is_relative_to(output):
        raise PatchError("Prepared WAMR source must be outside the input source tree")
    patches = build_patches(metadata, profile)
    signature = hashlib.sha256()
    for path in (metadata, pathlib.Path(__file__), *patches, *extras):
        signature.update(hashlib.sha256(path.read_bytes()).digest())
    marker = output / ".pxa-source"
    key = signature.hexdigest() + "\n"
    if marker.is_file() and marker.read_text() == key:
        return
    staged = collect_patches(source, patches)
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".pxa-wamr-", dir=output.parent) as directory:
        prepared = pathlib.Path(directory) / "wamr"
        prepared.mkdir()
        inputs = ["CMakeLists.txt", "core", "build-scripts", "LICENSE"]
        inputs += [name for name in ("ATTRIBUTIONS.md", "idf_component.yml")
                   if (source / name).is_file()]
        if profile == "compiler":
            inputs.append("wamr-compiler")
        for name in inputs:
            path = source / name
            if path.is_dir():
                shutil.copytree(path, prepared / name)
            else:
                shutil.copy2(path, prepared / name)
        write_patched(prepared, staged)
        for patch in extras:
            process = subprocess.run(
                ["git", "apply", str(patch.resolve())], cwd=prepared,
                env={**os.environ, "GIT_CEILING_DIRECTORIES": str(prepared.parent)},
                text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            )
            if process.returncode != 0:
                raise PatchError(f"Cannot apply {patch.name}: {process.stderr.strip()}")
        (prepared / marker.name).write_text(key)
        if output.exists():
            if not marker.is_file():
                raise PatchError(f"Refusing to replace an unrecognized source tree: {output}")
            shutil.rmtree(output)
        prepared.rename(output)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", type=pathlib.Path, required=True)
    parser.add_argument("--output", type=pathlib.Path, required=True)
    parser.add_argument("--metadata", type=pathlib.Path, default=DEFAULT_METADATA)
    parser.add_argument("--series", type=pathlib.Path, default=DEFAULT_SERIES)
    parser.add_argument("--profile", choices=("runtime", "esp-idf", "compiler"))
    parser.add_argument("--extra-patch", type=pathlib.Path, action="append", default=[])
    arguments = parser.parse_args()
    try:
        source, output, metadata = (p.resolve() for p in
            (arguments.source, arguments.output, arguments.metadata))
        if arguments.profile:
            check_checkout(source, metadata)
            materialize(source, output, metadata, arguments.profile, tuple(arguments.extra_patch))
        else:
            written = prepare(source, output, metadata, arguments.series.resolve())
    except (OSError, KeyError, json.JSONDecodeError, PatchError) as error:
        print(f"PXA WAMR patch error: {error}", file=sys.stderr)
        return 1
    if arguments.profile:
        print(f"Prepared WAMR {arguments.profile} source at {output}")
    else:
        print(f"Prepared WAMR overlay at {output} ({len(written)} files)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
