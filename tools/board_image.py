#!/usr/bin/env python3
"""The 4.3" board's own images for updates without the cable: its key, and a signed description.

The board takes a new image of its own firmware from its card or from the release page only if the
image's description is signed by the key whose public half the running firmware carries
(src/manager_ota.h). That key is this board's own, not the nodes'
(tools/node_image.py), and what it signs begins with other letters, so nothing signed for a node is
ever taken for a board. The cable and the browser flasher write any image, signed or not: nothing
is burned into the chip.

  board_image.py key                      make the key, once. Never replaces one.
  board_image.py pub                      write src/board_update_key.h from it: the public half only
  board_image.py describe IMAGE --out DIR write lookout_board_<n>.bin and .upd, for a card or a release
  board_image.py check UPD IMAGE          is this pair the one the key in the header signed?

The private half stays on the computer that builds, in a file outside the repository, beside the
nodes' key. Keep a copy of it somewhere safe: without it no image can be given to a board that
carries its public half except by cable. Somebody building their own firmware makes their own key
with the same command; their boards then take their images and nobody else's.

The board, the version and the commit are read out of the image itself (the mark the firmware
carries), so what is signed cannot disagree with what the image is. An image built from a tree
with changes not committed is refused. Prints counts, a fingerprint and where the key is: never
the key.
"""
import argparse
import hashlib
import importlib.util
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def _node_image():
    """tools/node_image.py: the key's making, its public half and a signature's two forms are the same work."""
    wrote, sys.dont_write_bytecode = sys.dont_write_bytecode, True     # Nothing is left beside the tools.
    try:
        spec = importlib.util.spec_from_file_location('node_image', Path(__file__).resolve().parent / 'node_image.py')
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
    finally:
        sys.dont_write_bytecode = wrote
    return module


node_image = _node_image()
Refused = node_image.Refused
# Beside the nodes' key, wherever that is; LOOKOUT_BOARD_KEY names another place.
DEFAULT_KEY = Path(os.environ.get('LOOKOUT_BOARD_KEY') or node_image.DEFAULT_KEY.parent / 'board_update_key.pem').expanduser()
HEADER = ROOT / 'src' / 'board_update_key.h'
MARK = re.compile(rb'LOOKOUT-BOARD-IMAGE board=(\d{1,3}) build=([0-9A-Za-z.+-]{1,40})\x00')
STAMP = re.compile(r'(\d{1,5})\.(\d{1,5})\.(\d{1,5})-([0-9A-Fa-f]{7})')
SIGNED_MAGIC = b'LBU1'
FIRST_LINE = 'lookout_board_update=1'
DESCRIPTION_MOST = 1023                      # As the board reads it (src/manager_ota.h, descriptionMost).
NAMES = ('lookout_board_update', 'board', 'version', 'commit', 'size', 'sha256', 'signature')


def fingerprint(point):
    """A public key in sixteen hex digits, for telling one from another by eye. Not a secret."""
    return hashlib.sha256(point).hexdigest()[:16]


def header_text(point):
    rows = [', '.join('0x%02x' % b for b in point[i:i + 13]) for i in range(0, 65, 13)]
    return ('#pragma once\n'
            '// The public half of the key this board\'s own images are signed with (tools/board_image.py pub).\n'
            '// Written by that tool: do not edit. It is not a secret. The private half is on the computer that\n'
            '// builds the images, outside this repository; without it no image can be given to a board that\n'
            '// carries this one except by cable. A key of this board\'s own, not the nodes\' (src/node_update_key.h).\n'
            '// Fingerprint: %s\n'
            '#include <cstdint>\n'
            'namespace lookout {\n'
            'inline constexpr uint8_t boardUpdateKey[65] = {\n    ' % fingerprint(point) + ',\n    '.join(rows) + '};\n'
            '}\n')


def header_point(header):
    """The 65 bytes of the public key in a header, or None for the placeholder (all zeros, which is no key)."""
    found = re.search(r'boardUpdateKey\[65\]\s*=\s*\{([^}]*)\}', Path(header).read_text())
    if not found:
        raise Refused('the key header holds no key')
    listed = bytes(int(b, 16) for b in re.findall(r'0x[0-9a-fA-F]{2}', found.group(1)))
    if not listed:
        return None
    if len(listed) != 65 or listed[0] != 4 or not any(listed[1:]):
        raise Refused('the key header holds no public key')
    return listed


def read_mark(image):
    """(board, (major, minor, patch), commit as seven capital hex digits) from the one mark an image carries."""
    found = set(MARK.findall(image))
    if len(found) != 1:
        raise Refused('the image carries %d board marks, not one' % len(found))
    board, build = found.pop()
    board, build = int(board), build.decode()
    if build.endswith('+'):
        raise Refused('the image was built from a tree with changes not committed (%s): commit, and build it again' % build)
    stamp = STAMP.fullmatch(build)
    if not stamp:
        raise Refused('the image says it is build %s, which names no version and commit' % build)
    numbers = tuple(int(n) for n in stamp.group(1, 2, 3))
    if not 0 < board < 256 or max(numbers) > 65535:
        raise Refused('the mark names no board, or a version out of range')
    return board, numbers, stamp.group(4).upper()


def signed_bytes(board, numbers, commit, size, digest):
    """What the signature is over, as src/manager_ota.h's signedBytes() has it."""
    return (SIGNED_MAGIC + bytes([board]) + b''.join(n.to_bytes(2, 'little') for n in numbers) +
            int(commit, 16).to_bytes(4, 'little') + size.to_bytes(4, 'little') + digest)


def describe(image, key):
    """(board, build as text, the description) for an image, signed with the private key at `key`."""
    board, numbers, commit = read_mark(image)
    if not image or image[0] != 0xE9:
        raise Refused('that is not an image this chip starts')
    digest = hashlib.sha256(image).digest()
    with tempfile.TemporaryDirectory(prefix='lookout-board-image-') as temp:
        message = Path(temp) / 'message'
        message.write_bytes(signed_bytes(board, numbers, commit, len(image), digest))
        raw = node_image.der_to_raw(node_image.openssl('dgst', '-sha256', '-sign', str(key), str(message)))
    version = '%d.%d.%d' % numbers
    text = ('%s\nboard=%d\nversion=%s\ncommit=%s\nsize=%d\nsha256=%s\nsignature=%s\n'
            % (FIRST_LINE, board, version, commit, len(image), digest.hex(), raw.hex()))
    return board, '%s-%s' % (version, commit), text


def parse(description):
    """(board, numbers, commit, size, digest, signature) as the board reads a description: each name once,
    no other line, well formed. Refused otherwise."""
    if len(description.encode()) > DESCRIPTION_MOST:
        raise Refused('the description is longer than the board reads')
    fields = {}
    for line in description.splitlines():
        if not line:
            continue
        name, equals, value = line.partition('=')
        if not equals or name not in NAMES or name in fields:
            raise Refused('the description has a line the board does not take')
        fields[name] = value
    if set(fields) != set(NAMES) or fields['lookout_board_update'] != '1':
        raise Refused('that is not a description of a board image')
    try:
        numbers = tuple(int(n) for n in fields['version'].split('.'))
        commit = fields['commit']
        board, size = int(fields['board']), int(fields['size'])
        digest, raw = bytes.fromhex(fields['sha256']), bytes.fromhex(fields['signature'])
    except ValueError:
        raise Refused('the description does not read')
    if (len(numbers) != 3 or min(numbers) < 0 or max(numbers) > 65535 or not re.fullmatch(r'[0-9A-Fa-f]{7}', commit) or
            not 0 < board < 256 or not 0 < size < 1 << 32 or len(digest) != 32 or len(raw) != 64):
        raise Refused('the description does not read')
    return board, numbers, commit.upper(), size, digest, raw


def signed_by(point, description):
    """True if the description is signed by the key whose public half is `point` (65 bytes)."""
    board, numbers, commit, size, digest, raw = parse(description)
    # A public key as openssl reads one: the fixed opening of a P-256 key, then the point.
    der = bytes.fromhex('3059301306072a8648ce3d020106082a8648ce3d030107034200') + point
    with tempfile.TemporaryDirectory(prefix='lookout-board-image-') as temp:
        temp = Path(temp)
        (temp / 'message').write_bytes(signed_bytes(board, numbers, commit, size, digest))
        (temp / 'signature').write_bytes(node_image.raw_to_der(raw))
        (temp / 'public').write_bytes(der)
        try:
            done = subprocess.run(['openssl', 'dgst', '-sha256', '-verify', str(temp / 'public'), '-keyform', 'DER', '-signature',
                                   str(temp / 'signature'), str(temp / 'message')], capture_output=True)
        except FileNotFoundError:
            raise Refused('openssl is not installed')
    return done.returncode == 0


def verify(description, image, point):
    """Why this pair is not one the key signed, or '' when it is: the image its description says, and signed."""
    board, numbers, commit, size, digest, _ = parse(description)
    if size != len(image) or digest != hashlib.sha256(image).digest():
        return 'the image is not the size or the SHA-256 its description says'
    if read_mark(image) != (board, numbers, commit):
        return 'the image is not the board and build its description says'
    if not signed_by(point, description):
        return 'the description is not signed by this key'
    return ''


def card_names(board):
    return 'lookout_board_%d.bin' % board, 'lookout_board_%d.upd' % board


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--key', type=Path, default=DEFAULT_KEY, help='the private key (default: LOOKOUT_BOARD_KEY, or a file beside the nodes\' key)')
    parser.add_argument('--header', type=Path, default=HEADER, help='the header the firmware is built with (default: src/board_update_key.h)')
    commands = parser.add_subparsers(dest='command', required=True)
    commands.add_parser('key', help='make the key, once')
    commands.add_parser('pub', help='write the header from the key: the public half only')
    describing = commands.add_parser('describe', help='a signed description for a built image')
    describing.add_argument('image', type=Path)
    describing.add_argument('--out', type=Path, required=True, help='the folder to write the two files into')
    checking = commands.add_parser('check', help='is this pair the one the key in the header signed?')
    checking.add_argument('description', type=Path)
    checking.add_argument('image', type=Path)
    args = parser.parse_args(argv)
    try:
        if args.command == 'key':
            node_image.make_key(args.key)                 # Refused if one is there: never replaced.
            print('key: made=1 at=%s fingerprint=%s' % (args.key, fingerprint(node_image.public_point(args.key))))
            return 0
        if args.command in ('pub', 'describe') and not args.key.exists():
            raise Refused('there is no key: run the key command first')
        if args.command == 'pub':
            point = node_image.public_point(args.key)
            text = header_text(point)
            changed = not args.header.exists() or args.header.read_text() != text
            if changed:
                args.header.write_text(text)
            print('pub: header_written=%d fingerprint=%s' % (changed, fingerprint(point)))
            return 0
        if args.command == 'describe':
            image = args.image.read_bytes()
            board, build, description = describe(image, args.key)
            point = node_image.public_point(args.key)
            why = verify(description, image, point)
            if why:
                raise Refused('what was just signed does not verify: %s' % why)
            args.out.mkdir(parents=True, exist_ok=True)
            binary, text = card_names(board)
            if args.image.resolve() != (args.out / binary).resolve():
                shutil.copyfile(args.image, args.out / binary)
            (args.out / text).write_text(description)
            # Whether a board built from this tree would take it: the header is what it carries.
            carried = header_point(args.header) if args.header.exists() else None
            print('described: board=%d build=%s bytes=%d files=2 fingerprint=%s header_matches=%d'
                  % (board, build, len(image), fingerprint(point), carried == point))
            return 0
        point = header_point(args.header)
        if point is None:
            raise Refused('the header is the placeholder: it holds no key, and a board built with it takes nothing')
        description, image = args.description.read_text(), args.image.read_bytes()
        why = verify(description, image, point)
        if why:
            raise Refused(why)
        board, numbers, commit, size, _, _ = parse(description)
        print('good: board=%d build=%d.%d.%d-%s bytes=%d fingerprint=%s' % (board, *numbers, commit, size, fingerprint(point)))
        return 0
    except Refused as why:
        print('refused: %s' % why, file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
