#!/usr/bin/env python3
"""Packages the Unreal Engine plugin with the core libraries into a zip, as it is given to users in a release.

The zip has one folder, Fudo/, which goes into the Plugins folder of a project.
What goes where in that folder is listed in plugin-layout.json, next to this script:
each mapping puts a folder or a file of the repository ("from") at a path in the plugin ("to"),
and the mapping whose "to" is "" is the plugin itself.
The core libraries go under Source/FudoEngine, where the FudoEngine module of the plugin compiles them.
Projects that take the plugin from this repository in other ways (such as a sync script) read the same file,
so the layout is written in one place.
Only the files tracked by git are packaged, so the editor's build outputs of a working copy are left out.

Usage:
    python Integrations/Unreal/package_plugin.py --output out
    python Integrations/Unreal/package_plugin.py --output out --tag v0.1.0

With --tag, the tag has to be "v" followed by the VersionName of Fudo.uplugin, and the zip is named after that version.
Without it, the zip is named after the version and the commit, for trying a build that is not released.

Requires Python 3.8+ and git.
"""

import argparse
import json
import subprocess
import sys
import zipfile
from pathlib import Path, PurePosixPath

REPOSITORY_DIR = Path(__file__).resolve().parent.parent.parent
LAYOUT_PATH = Path(__file__).resolve().parent / "plugin-layout.json"
PLUGIN_NAME = "Fudo"


class PackageError(Exception):
    """A failure to report to the user, without a stack trace."""


def run_git(args):
    result = subprocess.run(["git", *args], cwd=REPOSITORY_DIR, capture_output=True, text=True)
    if result.returncode != 0:
        raise PackageError(f"git {' '.join(args)} failed: {result.stderr.strip()}")
    return result.stdout


def list_tracked_files():
    return [PurePosixPath(path) for path in run_git(["ls-files", "-z"]).split("\0") if path != ""]


def load_mappings():
    """The mappings of plugin-layout.json, as (path in the repository, path in the plugin)."""
    with LAYOUT_PATH.open(encoding="utf-8") as file:
        mappings = [(PurePosixPath(mapping["from"]), PurePosixPath(mapping["to"])) for mapping in json.load(file)["mappings"]]
    plugin_dirs = [source for source, target in mappings if target == PurePosixPath("")]
    if len(plugin_dirs) != 1:
        raise PackageError(f'exactly one mapping of {LAYOUT_PATH.name} must have "to": "" (the plugin itself)')
    return mappings, plugin_dirs[0]


def read_plugin_version(plugin_dir):
    with (REPOSITORY_DIR / plugin_dir / f"{PLUGIN_NAME}.uplugin").open(encoding="utf-8") as file:
        version = json.load(file).get("VersionName", "")
    if version == "":
        raise PackageError(f"{PLUGIN_NAME}.uplugin has no VersionName")
    return version


def map_files(mappings, tracked_files):
    """Where each packaged file goes in the zip: (path in the repository, path in the zip)."""
    root = PurePosixPath(PLUGIN_NAME)
    mapped = []
    for source, target in mappings:
        # A mapping is either one file or a folder, of which every tracked file is packaged
        matched = [path for path in tracked_files if path == source or source in path.parents]
        if len(matched) == 0:
            raise PackageError(f"{source} in {LAYOUT_PATH.name} has no tracked files")
        mapped.extend((path, root / target / path.relative_to(source)) for path in matched)
    targets = [str(target) for _, target in mapped]
    if len(set(targets)) != len(targets):
        raise PackageError(f"the mappings of {LAYOUT_PATH.name} put more than one file at the same path")
    return sorted(mapped, key=lambda item: str(item[1]))


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--output", required=True, type=Path, help="the folder to write the zip into")
    parser.add_argument("--tag", default="", help='the release tag, which must be "v" followed by the plugin version')
    args = parser.parse_args()

    mappings, plugin_dir = load_mappings()
    version = read_plugin_version(plugin_dir)
    if args.tag != "":
        if args.tag != f"v{version}":
            raise PackageError(f'the tag {args.tag} does not match the VersionName of {PLUGIN_NAME}.uplugin ({version}), which needs "v{version}"')
        label = version
    else:
        label = f"{version}-dev.{run_git(['rev-parse', '--short=12', 'HEAD']).strip()}"

    mapped = map_files(mappings, list_tracked_files())
    args.output.mkdir(parents=True, exist_ok=True)
    zip_path = args.output / f"{PLUGIN_NAME}-{label}.zip"
    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        for source, target in mapped:
            archive.write(REPOSITORY_DIR / source, str(target))
    print(f"Packaged {len(mapped)} files into {zip_path}")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except PackageError as error:
        print(f"error: {error}", file=sys.stderr)
        sys.exit(1)
