"""Collect the car-tested build outputs into installer/payload (+ manifest.json with SHA-256 per file).
Usage: python installer/make_payload.py [version]
       python installer/make_payload.py [version] --built build/qnx-build-<time> [--pem-dir <folder>]
version: as given; without it build_version() (user 2026-12-07): <date>-<commit>+CLEAN or +DIRTY.
The payload contains binaries; it is not committed (see .gitignore) but bundled into the
release builds. Slots (user 2026-12-06): the files of one version (the real plugin libNbtWiredAutoMain.so, its XML and
texts, boot.sh and the programs) are in slot/ and have the target {slot}/<name>, which the installer puts into
NbtWiredAutoRT/slot-a or slot-b; plugin/ holds only the loader libNbtWiredAuto.so and the manifest, the files of
Plugins/NbtWiredAuto. --built: the scripts/build_all.py run with the programs and plugin files; --pem-dir: the head
unit's certificate, key and CA for Android Auto (never committed).
"""
import argparse
import hashlib
import json
import shutil
import subprocess
import time
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
OUT = REPO / 'installer' / 'payload'
RT = '/var/opt/hmi/data/rw/NbtWiredAutoRT'
PLUGIN = '/var/opt/hmi/data/rw/Plugins/NbtWiredAuto'
SLOT = '{slot}'   # the installer's slot folder, NbtWiredAutoRT/slot-a or slot-b
# (payload name, target folder on the car, mode); the target's file name is the payload's
FILES = [
    ('slot/native_service', SLOT, '700'),
    ('slot/nbt_knob', SLOT, '700'),
    ('slot/nbt_cluster', SLOT, '700'),
    ('slot/accessory_window', SLOT, '700'),
    ('slot/boot.sh', SLOT, '700'),
    ('slot/restart.sh', SLOT, '700'),
    ('slot/gpu-watch.sh', SLOT, '700'),
    ('slot/nbt_androidauto', SLOT, '700'),
    ('slot/cert.pem', SLOT, '600'),
    ('slot/key.pem', SLOT, '600'),
    ('slot/ca.pem', SLOT, '600'),
    ('slot/nbt_reset', SLOT, '700'),
    ('slot/libNbtWiredAutoMain.so', SLOT, '755'),
    ('slot/NbtWiredAuto.xml', SLOT, '644'),
    ('slot/NbtWiredAuto_ALL_Texts.zip', SLOT, '644'),
    ('slot/NbtWiredAuto_ALL_Images.zip', SLOT, '644'),
    ('plugin/libNbtWiredAuto.so', PLUGIN, '755'),
    ('plugin/NbtWiredAuto.manifest', PLUGIN, '644'),
]


def built_files(built, pem_dir):
    """(source, payload name, target path on the car, mode) for FILES, from a scripts/build_all.py output folder."""
    programs, resources = built / 'programs', built / 'plugin-resources'
    result = []
    for name, folder, mode in FILES:
        leaf = Path(name).name
        if leaf.startswith('NbtWiredAuto'):   # the XML, the manifest, the texts and images
            source = resources / leaf
        elif leaf.endswith('.pem'):
            source = pem_dir / leaf
        elif leaf.endswith('.sh'):
            source = REPO / 'src' / 'service' / SCRIPTS[leaf]
        else:
            source = programs / leaf
        result.append((source, name, folder + '/' + leaf, mode))
    return result


SCRIPTS = {'boot.sh': 'nbt-aa-boot.sh', 'restart.sh': 'nbt-aa-restart.sh', 'gpu-watch.sh': 'nbt-gpu-watch.sh'}


def git(*args):
    """git's output in the repository, stripped; None when git fails or is missing."""
    try:
        r = subprocess.run(['git', *args], cwd=str(REPO), capture_output=True, text=True)
    except OSError:
        return None
    return r.stdout.strip() if r.returncode == 0 else None


def build_version(base=None):
    """The package's version (user 2026-12-07), shown in iDrive's Settings > About: the release builds' name,
    <UTC date>.<run number>-<8 characters of the commit> (the workflow passes it as base), or here
    <UTC date>-<commit>; then +CLEAN when the working tree has no change (no modified or new file git sees) and the
    commit is on the remote (a remote branch contains it), else +DIRTY (also without git)."""
    commit = git('rev-parse', '--short=8', 'HEAD')
    if not base:
        base = time.strftime('%Y.%m.%d', time.gmtime()) + ('-' + commit if commit else '')
    clean = bool(commit) and git('status', '--porcelain') == '' and bool(git('branch', '-r', '--contains', 'HEAD'))
    return base + ('+CLEAN' if clean else '+DIRTY')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('version', nargs='?', help='the package version (default: build_version())')
    parser.add_argument('--built', type=Path, required=True, help='output folder of scripts/build_all.py')
    parser.add_argument('--pem-dir', type=Path, default=REPO / 'local' / 'pem',
                        help='folder with cert.pem, key.pem, ca.pem (the Android Auto identity)')
    parser.add_argument('--decoder', type=Path,
                        help='nbt_decoder to include (decoder mode). Default: the one --built has '
                             '(src/video/)')
    args = parser.parse_args()
    version = args.version or build_version()
    files = built_files(args.built.resolve(), args.pem_dir.resolve())
    if not args.decoder and args.built:
        args.decoder = args.built.resolve() / 'programs' / 'nbt_decoder'
    if args.decoder and args.decoder.is_file():
        files = list(files) + [(args.decoder, 'slot/nbt_decoder', SLOT + '/nbt_decoder', '700')]
        print('including', args.decoder, '(decoder mode)')
    if OUT.exists():
        shutil.rmtree(OUT)
    entries = []
    for source, name, target, mode in files:
        data = source.read_bytes()
        if name.endswith('.sh'):
            data = data.replace(b'\r\n', b'\n')     # the car's shell does not accept CR
        destination = OUT / name
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(data)
        entries.append({'source': name, 'target': target, 'mode': mode, 'size': len(data),
                        'sha256': hashlib.sha256(data).hexdigest()})
        print('%-42s %8d' % (name, len(data)))
    # layout "slots": the installer refuses a payload without it (and an older installer this one, as its targets
    # name {slot})
    (OUT / 'manifest.json').write_text(json.dumps({'version': version, 'layout': 'slots', 'files': entries}, indent=2),
                                       encoding='utf-8')
    print('payload', version, '->', OUT)


if __name__ == '__main__':
    main()
