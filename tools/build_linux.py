#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Build Mega Man 9 on Linux from your own WAD and key, without the Wii Menu.

Uses the engine's own build unchanged (wiillr/tools/build.py). Only the way the
original program is read is replaced, because the engine's way
  - wants a BootMii backup of a Wii with system 4.3 (only for the key and the Wii Menu)
  - refuses a WAD whose ticket was rewritten by a WAD tool
Every byte is still checked against the fingerprints in product.json.
The key is only read. It is never copied, printed or stored.

  python tools/build_linux.py --wad GAME.wad --key KEYFILE --work FOLDER [--jobs N]

KEYFILE: the 16-byte common key, or keys.bin / a NAND dump with its keys (BootMii or nanddumper).
Instead of --wad and --key:  --content FOLDER  with the installed 0000000a.app and 0000000c.app.
"""
import argparse, hashlib, json, os, shutil, sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
ENGINE = REPO / 'wiillr'
PRODUCT = REPO / 'product-eote.json'


def common_key(path: Path) -> bytes:
    size = path.stat().st_size
    with path.open('rb') as f:
        if size == 16:
            key = f.read(16)
        elif size == 0x400 or size == 0x21000400:      # 0x100 header, then OTP: key after the 20-byte boot1 hash
            f.seek(size - 0x400 + 0x114)
            key = f.read(16)
        else:
            raise ValueError('The key file has to be 16 bytes, a 1024-byte keys.bin or a NAND dump with keys')
    if len(key) != 16 or len(set(key)) < 2:
        raise ValueError('There is no key in this file')
    return key


def wad_contents(wad: Path, key: bytes, wanted: dict) -> dict:
    """index -> decrypted content, each checked against the WAD's own list."""
    from install_wad import decrypt, signature_base
    from wii_inputs import wad_metadata
    info = wad_metadata(wad)
    raw = wad.read_bytes()
    ticket = raw[info['sections']['ticket']['offset']:][:info['sections']['ticket']['size']]
    base = signature_base(ticket)
    title = int(info['title_id'], 16)
    title_key = decrypt(key, title.to_bytes(8, 'big') + bytes(8), ticket[base + 0x7f:base + 0x8f])
    offset = info['sections']['content']['offset']
    out = {}
    for item in info['contents']:
        amount = (item['size'] + 15) & ~15
        if item['index'] in wanted:
            data = decrypt(title_key, item['index'].to_bytes(2, 'big') + bytes(14), raw[offset:offset + amount])[:item['size']]
            if hashlib.sha1(data).hexdigest() != item['sha1']:
                raise ValueError('The key does not open this WAD, or the WAD is damaged')
            out[item['index']] = data
        offset += (amount + 63) & ~63
    out['boot_index'] = info['boot_index']
    out['title_id'] = info['title_id']
    return out


PLAY = '''#!/bin/sh
# Our own save folder: the author's version and Wine keep theirs.
here=$(cd "$(dirname "$0")" && pwd)
export WIILLR_USER_DIR="${WIILLR_USER_DIR:-${XDG_DATA_HOME:-$HOME/.local/share}/megaman9-eote}"
mkdir -p "$WIILLR_USER_DIR"
exec "$here/Mega Man 9" "$@"
'''


def stage(product: dict, work: Path) -> Path:
    """Put the finished files where the launcher expects them. Saves live elsewhere."""
    made = json.loads((work / 'build/build-products.json').read_text())
    play = work / 'play'
    play.mkdir(exist_ok=True)

    def put(source, target):
        fresh = target.with_name(target.name + '.new')      # the running game keeps its old file
        shutil.copy2(source, fresh)
        os.replace(fresh, target)

    put(made['native_exe'], play / product['name'])
    put(made['gx_library'], play / Path(made['gx_library']).name)
    for library in made['runtime_libraries']:
        put(library, play / Path(library).name)
    shutil.copytree(made['assets'], play / 'assets', dirs_exist_ok=True)
    package = dict(product['package'], DisableHomeMenu=1)
    (play / 'game.ini').write_text('[Game]\nName=' + product['name'] + '\n' + ''.join(f'{k}={v}\n' for k, v in package.items())
        + 'Graphics=' + Path(made['gx_library']).name + '\nDspRom=hle\nDspCoef=hle\n')
    (play / 'play.sh').write_text(PLAY)
    (play / 'play.sh').chmod(0o755)
    return play


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--wad', type=Path)
    p.add_argument('--key', type=Path)
    p.add_argument('--content', type=Path)
    p.add_argument('--work', type=Path, required=True)
    p.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) - 2))
    p.add_argument('--configure-only', action='store_true')
    a = p.parse_args()
    if bool(a.content) == bool(a.wad) or bool(a.wad) != bool(a.key):
        p.error('Give --wad and --key together, or --content alone')
    work = a.work.resolve()
    if work.is_relative_to(REPO):
        p.error('--work has to be outside of the game folder: it will hold the game\'s own code')
    if not (ENGINE / 'tools/build.py').is_file():
        p.error('The engine is missing: git submodule update --init --recursive')
    sys.path.insert(0, str(ENGINE / 'tools'))
    import source_inputs, build
    product = json.loads(PRODUCT.read_text())
    original = product['original']
    index = original['program']['content_index']
    boot_index = int(Path(product['package']['Boot']).stem, 16)      # 0a

    if a.content:
        boot = (a.content / '0000000a.app').read_bytes()
        packed = (a.content / '0000000c.app').read_bytes()
        source = a.content / '0000000c.app'
    else:
        got = wad_contents(a.wad, common_key(a.key), {index, boot_index})
        boot, packed, source = got[got['boot_index']], got[index], a.wad
    if hashlib.sha1(boot).hexdigest() != original['boot_sha1'] or hashlib.sha1(packed).hexdigest() != original['program']['sha1']:
        raise ValueError('This is not the supported game (USA, WR9E)')
    print('The game is the right one, its program is unlocked.', flush=True)

    # prepare() takes its channel route for a file called .wad; it only hashes and names it for us.
    everything, engine_run = source_inputs.original_programs, source_inputs.run

    def only_this_game(value, directory, providers=None):
        return everything(value, directory, {})

    def run(command, *rest, **more):
        if len(command) > 1 and command[1] in ('import', 'import-system-key'):
            return None                                              # no system backup is used
        return engine_run(command, *rest, **more)

    def program(_source, _key, output, expected_title, expected_boot, description=None):
        output.write_bytes(source_inputs.decode_program(packed, description))
        return {'kind': 'wad', 'sha256': source_inputs.digest(source), 'title_id': expected_title,
                'boot_sha256': source_inputs.digest(output)}

    # Easy on the Eyes: our additions to the graphics library (eyes/gpu.cmake).
    build_run = build.run

    def run_with_eyes(command, *rest, **more):
        if '-S' in command and command[command.index('-S') + 1] == str(ENGINE / 'cmake/gpu'):
            command = [*command, '-DEOTE_ROOT=' + REPO.as_posix(),
                       '-DCMAKE_PROJECT_wiillr_graphics_INCLUDE=' + (REPO / 'eyes/gpu.cmake').as_posix()]
        return build_run(command, *rest, **more)

    build.run = run_with_eyes
    source_inputs.original_programs = only_this_game
    source_inputs.run = run
    source_inputs.original_wad_boot = program
    marker = work / 'game.wad'
    work.mkdir(parents=True, exist_ok=True)
    marker.write_text('Only a name for the engine\'s build. The game was read from ' + source.name + '\n')
    arguments = ['--product', product['engine_product'], '--product-file', str(PRODUCT), '--source', str(marker),
                 '--system-backup', str(marker), '--build-dir', str(work / 'build'), '--cache-dir', str(work / 'cache'),
                 '--output-dir', str(work / 'dist'), '--jobs', str(a.jobs), '--no-package']
    if a.configure_only:
        arguments.append('--configure-only')
    result = build.main(arguments)
    if result or a.configure_only:
        return result
    play = stage(product, work)
    print('\nREADY. The game is in ' + str(play) + '\nStart it with:  ' + str(play / 'play.sh'))
    return 0


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (ValueError, OSError) as error:
        print('Build stopped: ' + str(error), file=sys.stderr)
        raise SystemExit(1)
