#!/usr/bin/env python3
"""The card pack: everything a handheld's card needs from a release, in one folder and one zip.

A handheld reads three kinds of file from its card's top folder that no flasher writes: a
signed image for each kind of radio node (docs/NODE_UPDATES.md) and the makers' names
(docs/VENDOR_NAMES.md). This makes them once for a release, with a list of what each is, and
puts them on a card.

  card_pack.py --build                    build both node images, sign them, add the names, pack
  card_pack.py --make                     the same from the images the last build left
  card_pack.py --image A.bin --image B.bin    the same from images named
  card_pack.py --to FOLDER                copy the pack into a card's top folder and compare
  card_pack.py --check FOLDER             say what a card holds against the pack; writes nothing

Making a pack also makes, beside its folder and its zip, lookout-VERSION-nodes.bin: the same node
images, from the very files just signed, as the one file a handheld carries in its own flash
(tools/node_pack.py, docs/NODE_UPDATES.md). It is no part of the card's files; web/flasher/assemble.py
takes it with --nodes. The pack's list names its size and SHA-256, so the two are known to be of
one signing: an image signed again has another signature, and would make another file.

Without --pack, --to and --check use the pack this run made, or the one made before for this
version; --check falls back on the list the card itself carries. --pack takes a folder or a zip.

The images are signed by tools/node_image.py and by nothing else. The names come from --names
(a vendors.bin already made), --manuf (a `tshark -G manuf` export) or from tshark itself when
it is installed. The list is lookout_card.json: each file's size and SHA-256 and what it is.
With the names goes vendors_notice.txt: where they come from and what is known of their terms.

The card is never ejected by this tool: eject it yourself before pulling it.
"""
import argparse
import datetime
import hashlib
import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

sys.dont_write_bytecode = True                     # The tools it loads leave nothing beside themselves.
ROOT = Path(__file__).resolve().parents[1]
MANIFEST = 'lookout_card.json'
NAMES = 'vendors.bin'
NOTICE = 'vendors_notice.txt'
# The mark of a line in a notice that waits for the owner. While one is there, making a pack says so and the
# installer's folder is not made from it. The notice written today has none: its last question was settled.
UNSETTLED = 'TO BE SETTLED BY THE OWNER'
# Where the IEEE Registration Authority shows its public listing, and the day its pages were looked through for terms.
REGISTRY = 'https://regauth.standards.ieee.org/standards-ra-web/pub/view.html'
TERMS_LOOKED = '2026-12-24'
GIVEN = 'a names file given'
NODE_PROJECT = ROOT / 'firmware' / 'xiao_c5_node'
NODE_ENVS = ('node', 'node_tdongle')               # The C5 node boards. The ESP32-S31-Zero's is built by ESP-IDF (firmware/s31_zero_node), not by --build.
ZERO_IMAGE = ROOT / 'build' / 's31_zero_node' / 's31_zero_node.bin'
BOARDS = {1: 'XIAO ESP32-C5', 2: 'T-Dongle C5', 3: 'ESP32-S31-Zero'}
RELEASE_BOARDS = (1, 2, 3)
FLASH_BOARDS = (1, 2)                               # Those a handheld carries in its own flash: all three do not fit its part.
KEY_HEADER = ROOT / 'src' / 'node_update_key.h'
# A P-256 public key as openssl reads it: this, then the 65 bytes a node carries.
SPKI = bytes.fromhex('3059301306072a8648ce3d020106082a8648ce3d030107034200')
DOT_FILES = ('.DS_Store', '._.DS_Store')


class Refused(Exception):
    pass


def load(name):
    spec = importlib.util.spec_from_file_location(name, ROOT / 'tools' / (name + '.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


node_image = load('node_image')
node_pack = load('node_pack')


def digest(data):
    return hashlib.sha256(data).hexdigest()


def version():
    return (ROOT / 'VERSION.txt').read_text().strip()


def source_commit():
    """The short commit, with a plus when tracked files had changes; 'unknown' outside a checkout."""
    try:
        git = ['git', '-C', str(ROOT)]
        commit = subprocess.check_output(git + ['rev-parse', '--short=7', 'HEAD'], text=True, stderr=subprocess.DEVNULL).strip()
        dirty = subprocess.check_output(git + ['status', '--porcelain', '--untracked-files=no'], text=True, stderr=subprocess.DEVNULL).strip()
        return commit + ('+' if dirty else '')
    except (OSError, subprocess.CalledProcessError):
        return 'unknown'


# ---- What a file is, read out of the file itself ----
def names_prefixes(data):
    """How many prefixes a names file holds, or None if it is not one (src/vendor_index.h)."""
    if len(data) < 8 or data[:4] != b'LOV1':
        return None
    count = int.from_bytes(data[4:8], 'little')
    return count if count and len(data) == 8 + 46 * count else None


def description_facts(text):
    """(board, build, size, sha256 hex) of a node image's description, or None."""
    try:
        board, build, size, sha, raw = node_image.parse(text)
    except (KeyError, ValueError):
        return None
    if not text.startswith('lookout_node_update=1\n') or len(sha) != 32 or len(raw) != 64:
        return None
    return board, build, size, sha.hex()


def holds(name, data):
    """A few words for what a card's file is, by the file's own word."""
    if name == NAMES:
        count = names_prefixes(data)
        return 'not a names file' if count is None else '%d prefixes' % count
    if name == NOTICE:
        return 'a notice of %d bytes' % len(data)
    if name.endswith('.upd'):
        facts = description_facts(data.decode('utf-8', 'replace'))
        return 'not a description' if facts is None else 'build %d' % facts[1]
    if name.endswith('.bin'):
        try:
            return 'build %d' % node_image.read_mark(data)[0]
        except node_image.Refused:
            return 'not a node image'
    return '%d bytes' % len(data)


def header_point(header):
    """The public half of the signing key, as the tracked header lists it."""
    try:
        listed = bytes(int(b, 16) for b in re.findall(r'0x[0-9a-fA-F]{2}', Path(header).read_text()))
    except OSError:
        raise Refused('the public key header is not there')
    if len(listed) != 65 or listed[0] != 4:
        raise Refused('the public key header does not hold a key')
    return listed


def signed_by(text, point):
    """True if a description's signature is the key's whose public half is `point`. No private key is read."""
    board, build, size, sha, raw = node_image.parse(text)
    with tempfile.TemporaryDirectory(prefix='lookout-card-pack-') as temp:
        temp = Path(temp)
        (temp / 'message').write_bytes(node_image.signed_bytes(board, build, size, sha))
        (temp / 'signature').write_bytes(node_image.raw_to_der(raw))
        (temp / 'public.der').write_bytes(SPKI + point)
        try:
            done = subprocess.run(['openssl', 'dgst', '-sha256', '-verify', str(temp / 'public.der'), '-keyform', 'DER',
                                   '-signature', str(temp / 'signature'), str(temp / 'message')], capture_output=True)
        except FileNotFoundError:
            raise Refused('openssl is not installed')
    return done.returncode == 0


# ---- Making the pack ----
def build_dir():
    named = os.environ.get('PLATFORMIO_BUILD_DIR')
    return Path(named) if named else NODE_PROJECT / '.pio' / 'build'


def build_images():
    pio = Path('~/.platformio/penv/bin/pio').expanduser()
    command = [str(pio if pio.exists() else 'pio'), 'run', '-d', str(NODE_PROJECT)]
    for env in NODE_ENVS:
        command += ['-e', env]
    try:
        done = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    except FileNotFoundError:
        raise Refused('PlatformIO is not installed')
    if done.returncode:
        sys.stderr.write(done.stdout[-4000:])
        raise Refused('the node build failed')
    print('built: envs=%d' % len(NODE_ENVS))


def built_images():
    found = [build_dir() / env / 'firmware.bin' for env in NODE_ENVS] + [ZERO_IMAGE]
    missing = [p for p in found if not p.exists()]
    if missing:
        raise Refused('%d of %d node images are not built: use --build, or name them with --image' % (len(missing), len(found)))
    return found


def tshark():
    for candidate in (shutil.which('tshark'), '/Applications/Wireshark.app/Contents/MacOS/tshark'):
        if candidate and Path(candidate).exists():
            return candidate
    return None


def make_names(args, made):
    """(bytes, facts for the list) of the names file, or (None, None) with --no-names."""
    if args.no_names:
        return None, None
    if args.names:
        data = args.names.read_bytes()
        when = datetime.datetime.fromtimestamp(args.names.stat().st_mtime, datetime.timezone.utc).strftime('%Y-%m-%d')
        facts = {'from': GIVEN, 'date': when, 'date_is': "the given file's own date"}
    else:
        builder = load('build_vendor_index')
        exporter_says = None
        if args.manuf:
            lines, source = args.manuf.read_text(encoding='utf-8').splitlines(), 'a tshark -G manuf export given'
        else:
            program = tshark()
            if not program:
                raise Refused('no names: give --names or --manuf, install Wireshark for tshark, or say --no-names')
            lines = subprocess.run([program, '-G', 'manuf'], capture_output=True, text=True, check=True).stdout.splitlines()
            said = subprocess.run([program, '--version'], capture_output=True, text=True).stdout.splitlines()
            number = re.search(r'\d+\.\d+\.\d+', said[0]) if said else None
            source = 'tshark %s -G manuf' % number.group(0) if number else 'tshark -G manuf'
            # What the program says of its own terms, in its own words and no one else's.
            terms = [line.strip() for line in said if line.strip().startswith('Licensed under')]
            if terms and len(terms[0]) <= 200 and terms[0].isascii() and terms[0].isprintable():
                exporter_says = terms[0]
        try:
            data = builder.build(lines)
        except ValueError as why:
            raise Refused('the names do not build: %s' % why)
        facts = {'from': source, 'date': made, 'date_is': 'the day the registry was exported'}
        if exporter_says:
            facts['exporter_says'] = exporter_says
    count = names_prefixes(data)
    if count is None:
        raise Refused('that is not a names file')
    facts['prefixes'] = count
    return data, facts


def notice_text(facts):
    """The notice that goes with the names: where they come from, and what is known of their terms.

    What Wireshark says here was read on the building computer, from the program and the files that
    come with it: its manual's words on the registry, its own line on its licence (taken anew from
    `tshark --version` each time it is run for a pack), and its file COPYING. Nothing is from memory.
    What it says of the IEEE's own listing is what a look through its pages found on the day it names; the
    names go out as other programs send them, by the owner's ruling of that day.
    """
    if facts.get('exporter_says'):
        terms = ('The program that wrote the export says of itself:\n'
                 '\n'
                 '  "%s"\n'
                 '\n'
                 'The licence it names comes with it as the file COPYING, the GNU General Public License,\n'
                 'version 2. If the export is covered by that licence, version 2 or later lets it be passed on\n'
                 "under version 3, which is Lookout's own (LICENSE and README.md in its repository)." % facts['exporter_says'])
    else:
        terms = ('The program that wrote the export was not run when this pack was made, so what it says of its\n'
                 'own terms is not quoted here.')
    if facts['from'] == GIVEN:
        made = 'This file was\ngiven to the pack ready made: how it was made from that export is not recorded here.'
    else:
        made = 'Lookout made this\nfile from that export with tools/build_vendor_index.py: the short name of each prefix, as the export has it.'
    return ('WHERE THE NAMES IN vendors.bin COME FROM\n'
            '\n'
            "vendors.bin holds a maker's name for the first 24, 28 or 36 bits of a device's address:\n"
            '%d prefixes. Lookout shows the name as VENDOR.\n'
            '\n'
            'The names are the registry of the IEEE Registration Authority as Wireshark carries it. The manual\n'
            'that comes with Wireshark 4.6.9 calls its list "official information from the IEEE Registration\n'
            'Authority", compiled into the program and written out with `tshark -G manuf`. %s\n'
            '\n'
            '  Made from: %s\n'
            '  Date:      %s (%s)\n'
            '\n'
            'To make it again: `tshark -G manuf > manuf.tsv`, then\n'
            '`python3 tools/build_vendor_index.py manuf.tsv vendors.bin` (docs/VENDOR_NAMES.md).\n'
            '\n'
            'TERMS\n'
            '\n'
            '%s\n'
            '\n'
            'The export carries no notice of its own, and no file that comes with Wireshark gives the\n'
            "registry's names terms apart from the program's.\n"
            '\n'
            'The IEEE Registration Authority shows its registry to anyone at\n'
            '%s\n'
            'A look through its pages on %s found no licence and no terms of its own for that listing.\n'
            'Lookout passes the names on as Wireshark, Nmap and Debian do. For the registry itself, go to the IEEE.\n'
            % (facts['prefixes'], made, facts['from'], facts['date'], facts['date_is'], terms, REGISTRY, TERMS_LOOKED))


def flash_name(name):
    """The file of node images for a handheld's own flash, named beside the pack it was made with."""
    return (name[:-len('-card')] if name.endswith('-card') else name) + '-nodes.bin'


def flash_file(folder, point):
    """A release's node images as the one file a handheld carries in its flash, from the signed files in
    `folder` and no others: (bytes, [(board, build, bytes)]), or (None, []) with none of those boards there."""
    pairs = []
    for board in FLASH_BOARDS:
        binary, text = node_image.card_names(board)
        if (folder / text).is_file():
            pairs.append(((folder / text).read_bytes(), (folder / binary).read_bytes()))
    if not pairs:
        return None, []
    try:
        return node_pack.pack(pairs, point, node_pack.room_in_table()[1])
    except node_pack.Refused as why:
        raise Refused('the file for the handheld\'s flash: %s' % why)


def entry(name, data, what, **facts):
    return {'name': name, 'bytes': len(data), 'sha256': digest(data), 'what': what, **facts}


def ours_to_replace(folder):
    """Refuses unless the pack's folder is free, or holds a pack made before."""
    if folder.exists():
        if not folder.is_dir():
            raise Refused('%s is in the way' % folder.name)
        there = sorted(p.name for p in folder.iterdir())
        if there and MANIFEST not in there:
            raise Refused('the folder %s holds something that is not a card pack: move it away first' % folder.name)


def make(args):
    name = args.release or 'lookout-%s-card' % version()
    if not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9._-]*', name):
        raise Refused('a pack is named in letters, digits, dots and hyphens')
    made = datetime.datetime.now(datetime.timezone.utc).strftime('%Y-%m-%d')
    point = header_point(args.key_header)
    if args.build:
        build_images()
    images = args.image or built_images()
    names, names_facts = make_names(args, made)
    ours_to_replace(args.out / name)
    # Made in a folder beside it and moved into place whole, so that a run that is refused leaves no half a pack.
    with tempfile.TemporaryDirectory(dir=args.out, prefix='.making-') as staging:
        folder = Path(staging) / name
        folder.mkdir()
        manifest, files, nodes, carried = fill(args, folder, name, made, point, images, names, names_facts)
        archive = Path(staging) / (name + '.zip')
        stamp = tuple(int(n) for n in made.split('-')) + (0, 0, 0)
        with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED) as out:
            for each in sorted(p.name for p in folder.iterdir()):
                info = zipfile.ZipInfo('%s/%s' % (name, each), stamp)
                info.compress_type = zipfile.ZIP_DEFLATED
                info.external_attr = 0o644 << 16
                out.writestr(info, (folder / each).read_bytes())
        if (args.out / name).exists():
            shutil.rmtree(args.out / name)
        os.replace(folder, args.out / name)
        os.replace(archive, args.out / (name + '.zip'))
        # The file for the handheld's flash goes beside the pack, not in it: a card has no use for it.
        (args.out / flash_name(name)).unlink(missing_ok=True)
        if nodes is not None:
            (Path(staging) / flash_name(name)).write_bytes(nodes)
            os.replace(Path(staging) / flash_name(name), args.out / flash_name(name))
    folder, archive = args.out / name, args.out / (name + '.zip')
    print('pack: %s files=%d bytes=%d source=%s' % (name, len(files) + 1, sum(f['bytes'] for f in files), manifest['source']))
    for f in files:
        print('  %-20s %8d  %s' % (f['name'], f['bytes'], said_of(f)))
    print('pack: zip sha256=%s' % digest(archive.read_bytes()))
    if (folder / NOTICE).is_file() and UNSETTLED in (folder / NOTICE).read_text():
        print('pack: %s carries a line for the owner to settle before this is shipped' % NOTICE)
    if nodes is not None:
        print('flash: %s images=%d bytes=%d sha256=%s' % (flash_name(name), len(carried), len(nodes), digest(nodes)))
        for board, build, size in carried:
            print('  board=%d build=%d bytes=%d' % (board, build, size))
    else:
        print('flash: no file for the handheld\'s flash: no image for board %s' % ' or '.join(str(b) for b in FLASH_BOARDS))
    return folder


def fill(args, folder, name, made, point, images, names, names_facts):
    """The pack's files and its list, into an empty folder. The list, its files' entries, and the file for a handheld's flash."""
    files, boards = [], {}
    for image in images:
        data = Path(image).read_bytes()
        try:
            build, board = node_image.read_mark(data)
        except node_image.Refused as why:
            raise Refused('%s: %s' % (Path(image).name, why))
        if board in boards:
            raise Refused('two images for board %d' % board)
        boards[board] = build
        command = [sys.executable, str(ROOT / 'tools' / 'node_image.py')]
        if args.key:
            command += ['--key', str(args.key)]
        done = subprocess.run(command + ['sign', str(image), '--out', str(folder)], capture_output=True, text=True)
        if done.returncode:
            raise Refused('not signed: %s' % (done.stderr.strip() or 'the signing tool failed'))
        binary, text = node_image.card_names(board)
        description = (folder / text).read_text()
        if (folder / binary).read_bytes() != data or description_facts(description) != (board, build, len(data), digest(data)):
            raise Refused('the signed files for board %d are not of the image given' % board)
        if not signed_by(description, point):
            raise Refused('board %d is signed by a key this source does not carry: no node built from it would take the image' % board)
        about = {'board': board, 'board_name': BOARDS.get(board, 'board %d' % board), 'build': build}
        files.append(entry(binary, data, 'node image', **about))
        files.append(entry(text, description.encode(), 'node image description, signed', **about))
    missing = [b for b in RELEASE_BOARDS if b not in boards]
    if missing and not args.partial:
        raise Refused('no image for board %s: a release carries all three, or say --partial' % ' and '.join(str(b) for b in missing))
    if names is not None:
        (folder / NAMES).write_bytes(names)
        files.append(entry(NAMES, names, "makers' names", **names_facts))
        notice = notice_text(names_facts).encode('ascii')
        (folder / NOTICE).write_bytes(notice)
        files.append(entry(NOTICE, notice, "where the makers' names come from, and their terms"))
    manifest = {'lookout_card_pack': 1, 'name': name, 'version': version(), 'source': source_commit(), 'made': made, 'files': files}
    # The same images for the handheld's own flash, from the files signed above. Not a file of the card's: the
    # list names it so that the one made with this pack can be told from one made of another signing.
    nodes, carried = flash_file(folder, point)
    if nodes is not None:
        manifest['flash'] = {'name': flash_name(name), 'bytes': len(nodes), 'sha256': digest(nodes),
                             'images': [{'board': board, 'build': build, 'bytes': size} for board, build, size in carried]}
    (folder / MANIFEST).write_text(json.dumps(manifest, indent=1) + '\n')
    read_pack(folder)                              # As anyone else will read it: whole, or not made.
    return manifest, files, nodes, carried


def said_of(f):
    if 'build' in f:
        return '%s, %s, build %d' % (f['what'], f['board_name'], f['build'])
    if 'prefixes' in f:
        return "%s, %d prefixes, %s" % (f['what'], f['prefixes'], f['date'])
    return f['what']


# ---- Reading a pack ----
def read_manifest(text):
    try:
        manifest = json.loads(text)
        files = manifest['files']
        good = manifest['lookout_card_pack'] == 1 and isinstance(manifest['name'], str) and all(
            isinstance(f['name'], str) and re.fullmatch(r'[A-Za-z0-9_][A-Za-z0-9._-]*', f['name']) and f['name'] != MANIFEST and
            isinstance(f['bytes'], int) and re.fullmatch(r'[0-9a-f]{64}', f['sha256']) and isinstance(f['what'], str) for f in files)
    except (ValueError, KeyError, TypeError):
        good = False
    if not good or not files or len({f['name'] for f in files}) != len(files):
        raise Refused('the list (%s) does not read as one' % MANIFEST)
    return manifest


def read_pack(folder):
    """The list of a pack whose every file is there and is the size and SHA-256 the list says."""
    folder = Path(folder)
    if not (folder / MANIFEST).is_file():
        raise Refused('no card pack there: no %s' % MANIFEST)
    manifest = read_manifest((folder / MANIFEST).read_text())
    for f in manifest['files']:
        path = folder / f['name']
        if not path.is_file():
            raise Refused('the pack is not whole: %s is missing' % f['name'])
        data = path.read_bytes()
        if len(data) != f['bytes'] or digest(data) != f['sha256']:
            raise Refused('the pack is not whole: %s is not what its list says' % f['name'])
    return manifest


def open_pack(path, keep):
    """A pack's folder from a folder or a zip. A zip is unpacked into `keep`, a folder that is thrown away."""
    path = Path(path)
    if path.is_dir():
        return path
    if not path.is_file() or not zipfile.is_zipfile(path):
        raise Refused('no card pack at %s' % path.name)
    with zipfile.ZipFile(path) as archive:
        for info in archive.infolist():
            base = info.filename.rsplit('/', 1)[-1]
            if not base or info.is_dir():
                continue
            if info.filename.count('/') > 1 or not re.fullmatch(r'[A-Za-z0-9_][A-Za-z0-9._-]*', base) or info.file_size > 64 * 1024 * 1024:
                raise Refused('that zip is not a card pack')
            (Path(keep) / base).write_bytes(archive.read(info))
    return Path(keep)


# ---- A card ----
def card_folder(folder):
    folder = Path(folder)
    if not folder.is_dir():
        raise Refused('%s is not a folder: is the card in?' % folder)
    return folder


def strays(folder, manifest):
    """Node images and descriptions on the card that the pack does not carry."""
    listed = {f['name'] for f in manifest['files']}
    return sorted(p.name for p in folder.iterdir() if re.fullmatch(r'lookout_node_\d+\.(bin|upd)', p.name) and p.name not in listed and p.is_file())


def check(folder, pack, manifest, own_list=False):
    """What a card holds against a pack. Writes nothing. True if every file is the pack's."""
    folder = card_folder(folder)
    same = 0
    print('check: against %s%s' % (manifest['name'], ', by the list on the card itself' if own_list else ''))
    for f in manifest['files']:
        path = folder / f['name']
        if not path.is_file():
            print('  %-20s missing     (pack: %s)' % (f['name'], said_of(f)))
            continue
        data = path.read_bytes()
        if digest(data) == f['sha256']:
            same += 1
            print('  %-20s same        %s' % (f['name'], said_of(f)))
        else:
            print('  %-20s differs     card: %s; pack: %s' % (f['name'], holds(f['name'], data), said_of(f)))
    if not own_list:
        on_card = folder / MANIFEST
        wanted = (Path(pack) / MANIFEST).read_bytes()
        print('  %-20s %s' % (MANIFEST, 'missing' if not on_card.is_file() else 'same' if on_card.read_bytes() == wanted else 'differs     the card was filled from another pack'))
    for name in strays(folder, manifest):
        print('  %-20s not in the pack: %s' % (name, holds(name, (folder / name).read_bytes())))
    print('check: same=%d of=%d' % (same, len(manifest['files'])))
    return same == len(manifest['files'])


def copy_file(source, target):
    """One file onto the card, whole or not at all, and waited for."""
    part = target.with_name(target.name + '.part')
    try:
        with open(source, 'rb') as read, open(part, 'wb') as write:
            shutil.copyfileobj(read, write, 1024 * 1024)
            write.flush()
            os.fsync(write.fileno())
        os.replace(part, target)
    finally:
        part.unlink(missing_ok=True)


def copy_to(folder, pack, manifest):
    """The pack's files into a card's top folder, each read back and compared. True if all compare."""
    folder, pack = card_folder(folder), Path(pack)
    print('card: taking %s' % manifest['name'])
    replaced = new = same = wrong = 0
    listed = manifest['files'] + [{'name': MANIFEST, 'sha256': digest((pack / MANIFEST).read_bytes()), 'what': 'the list'}]
    for f in listed:
        name, target = f['name'], folder / f['name']
        before = target.read_bytes() if target.is_file() else None
        if before is not None and digest(before) == f['sha256']:
            same += 1
            print('  %-20s same' % name)
        else:
            copy_file(pack / name, target)
            now = holds(name, (pack / name).read_bytes()) if name != MANIFEST else manifest['name']
            if before is None:
                new += 1
                print('  %-20s new         %s' % (name, now))
            else:
                replaced += 1
                was = holds(name, before) if name != MANIFEST else 'another pack'
                print('  %-20s replaced    %s, was %s' % (name, now, was))
        if not target.is_file() or digest(target.read_bytes()) != f['sha256']:
            wrong += 1
            print('  %-20s NOT THE SAME on the card after the copy' % name)
    removed = 0
    for name in [n for f in listed for n in ('._' + f['name'], '._' + f['name'] + '.part')] + list(DOT_FILES):
        path = folder / name
        if path.is_file() and not path.is_symlink():
            path.unlink()
            removed += 1
    for name in strays(folder, manifest):
        print('  %-20s left alone: not in the pack' % name)
    print('card: new=%d replaced=%d same=%d dot_files_removed=%d compared=%d equal=%d' % (new, replaced, same, removed, len(listed), len(listed) - wrong))
    print('card: not ejected. Eject it yourself before pulling it.')
    return wrong == 0


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--build', action='store_true', help='build both node images first (PlatformIO)')
    parser.add_argument('--make', action='store_true', help='make the pack from the node images already built')
    parser.add_argument('--image', type=Path, action='append', help="a built node image (firmware.bin); once for each board")
    parser.add_argument('--names', type=Path, help='a vendors.bin already made')
    parser.add_argument('--manuf', type=Path, help='a `tshark -G manuf` export to make the names from')
    parser.add_argument('--no-names', action='store_true', help='a pack with no names file')
    parser.add_argument('--partial', action='store_true', help='a pack without every node board')
    parser.add_argument('--release', help='the name of the pack (default: lookout-VERSION-card)')
    parser.add_argument('--out', type=Path, default=ROOT / 'build' / 'card-pack', help='where the folder and the zip go')
    parser.add_argument('--pack', type=Path, help='a pack already made, a folder or a zip, for --to and --check')
    parser.add_argument('--to', type=Path, metavar='FOLDER', help="copy the pack into a card's top folder and compare")
    parser.add_argument('--check', type=Path, metavar='FOLDER', help='say what a card holds against the pack; writes nothing')
    parser.add_argument('--key', type=Path, help='the private key, passed on to tools/node_image.py')
    parser.add_argument('--key-header', type=Path, default=KEY_HEADER, help=argparse.SUPPRESS)
    args = parser.parse_args(argv)
    making = args.make or args.build or args.image or args.names or args.manuf
    try:
        if args.pack and making:
            raise Refused('either make a pack or name one with --pack, not both')
        if not making and not args.to and not args.check:
            raise Refused('nothing asked: --build, --make, --image, --to or --check')
        with tempfile.TemporaryDirectory(prefix='lookout-card-pack-') as unpacked:
            pack, own_list = None, False
            if making:
                args.out.mkdir(parents=True, exist_ok=True)
                pack = make(args)
            elif args.pack:
                pack = open_pack(args.pack, unpacked)
            else:
                usual = args.out / (args.release or 'lookout-%s-card' % version())
                if usual.is_dir():
                    pack = usual
                elif args.check and not args.to and (args.check / MANIFEST).is_file():
                    own_list = True                # No pack here: the card's own list, against the card.
                else:
                    raise Refused('no pack: make one, or name one with --pack')
            manifest = read_manifest((args.check / MANIFEST).read_text()) if own_list else read_pack(pack)
            good = True
            if args.to:
                good = copy_to(args.to, pack, manifest) and good
            if args.check:
                good = check(args.check, pack, manifest, own_list) and good
            return 0 if good else 1
    except (Refused, node_image.Refused) as why:
        print('refused: %s' % why, file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
