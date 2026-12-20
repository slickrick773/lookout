#!/usr/bin/env python3
"""Node images for updates over the air: the signing key, and a signed image for the card.

A handheld offers a node a new image by its board, build, size and SHA-256, signed
(docs/NODE_UPDATES.md). The node carries the public half of the key and takes nothing the
private half did not sign. The private half stays on the computer that builds the images, in a
file outside the repository; only the public half is tracked, as src/node_update_key.h.

  node_image.py key                  make the key if there is none, and write the header
  node_image.py sign IMAGE --out DIR  write lookout_node_<board>.bin and .upd for the card

The board and the build are read out of the image itself (the mark the firmware carries), so
what is signed cannot disagree with what the image is. Prints counts only.
"""
import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_KEY = Path(os.environ.get('LOOKOUT_NODE_KEY', '~/.lookout/node_update_key.pem')).expanduser()
HEADER = ROOT / 'src' / 'node_update_key.h'
MARK = re.compile(rb'LOOKOUT-NODE-IMAGE build=(\d{1,5}) board=(\d{1,3})\x00')
SIGNED_MAGIC = b'SNU1'


class Refused(Exception):
    pass


def openssl(*args, data=None):
    try:
        done = subprocess.run(['openssl', *args], input=data, capture_output=True)
    except FileNotFoundError:
        raise Refused('openssl is not installed')
    if done.returncode:
        raise Refused('openssl %s failed' % args[0])
    return done.stdout


def make_key(path):
    """A new P-256 key at `path`, readable by its owner alone. Never replaces one."""
    path = Path(path)
    if path.exists():
        raise Refused('a key is already there')
    if not path.parent.exists():
        path.parent.mkdir(parents=True, mode=0o700)
    pem = openssl('genpkey', '-algorithm', 'EC', '-pkeyopt', 'ec_paramgen_curve:P-256')
    handle = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(handle, 'wb') as out:
        out.write(pem)


def public_point(key):
    """The public half as the node holds it: 65 bytes, 04 then X then Y."""
    der = openssl('pkey', '-in', str(key), '-pubout', '-outform', 'DER')
    point = der[-65:]
    if len(der) != 91 or point[0] != 4:
        raise Refused('not a P-256 key')
    return point


def header_text(point):
    rows = [', '.join('0x%02x' % b for b in point[i:i + 13]) for i in range(0, 65, 13)]
    return ('#pragma once\n'
            '// The public half of the key node images are signed with (tools/node_image.py key).\n'
            '// Written by that tool: do not edit. It is not a secret. The private half is on the\n'
            '// computer that builds the images, outside this repository; without it no image can\n'
            '// be offered to a node that carries this one, and such a node is then updated by USB.\n'
            '#include <cstdint>\n'
            'namespace lookout {\n'
            'inline constexpr uint8_t nodeUpdateKey[65] = {\n    ' + ',\n    '.join(rows) + '};\n'
            '}\n')


def read_mark(image):
    """(build, board) from the one mark an image carries."""
    found = MARK.findall(image)
    if len(found) != 1:
        raise Refused('the image carries %d marks, not one' % len(found))
    build, board = int(found[0][0]), int(found[0][1])
    if not 0 < build < 65536 or not 0 < board < 256:
        raise Refused('the mark names no build or no board')
    return build, board


def signed_bytes(board, build, size, digest):
    """What the signature is over, as the frame carries it (Skateboard, core/node_link.h)."""
    return SIGNED_MAGIC + bytes([board]) + build.to_bytes(2, 'little') + size.to_bytes(4, 'little') + digest


def der_to_raw(der):
    """An ECDSA signature from DER (two integers in a sequence) to r then s, 32 bytes each."""
    def integer(at):
        if der[at] != 2:
            raise Refused('not a signature')
        length = der[at + 1]
        value = int.from_bytes(der[at + 2:at + 2 + length], 'big')
        return value, at + 2 + length
    if len(der) < 8 or der[0] != 0x30 or der[1] != len(der) - 2:
        raise Refused('not a signature')
    r, at = integer(2)
    s, at = integer(at)
    if at != len(der):
        raise Refused('not a signature')
    return r.to_bytes(32, 'big') + s.to_bytes(32, 'big')


def raw_to_der(raw):
    def integer(value):
        body = value.to_bytes(33, 'big').lstrip(b'\x00') or b'\x00'
        if body[0] & 0x80:
            body = b'\x00' + body
        return b'\x02' + bytes([len(body)]) + body
    body = integer(int.from_bytes(raw[:32], 'big')) + integer(int.from_bytes(raw[32:], 'big'))
    return b'\x30' + bytes([len(body)]) + body


def sign(image, key):
    """The description that goes on the card beside the image, as text."""
    build, board = read_mark(image)
    digest = hashlib.sha256(image).digest()
    message = signed_bytes(board, build, len(image), digest)
    with tempfile.TemporaryDirectory(prefix='lookout-node-image-') as temp:
        text = Path(temp) / 'message'
        text.write_bytes(message)
        raw = der_to_raw(openssl('dgst', '-sha256', '-sign', str(key), str(text)))
    return board, build, ('lookout_node_update=1\nboard=%d\nbuild=%d\nsize=%d\nsha256=%s\nsignature=%s\n'
                          % (board, build, len(image), digest.hex(), raw.hex()))


def parse(description):
    fields = dict(line.split('=', 1) for line in description.splitlines() if '=' in line)
    return (int(fields['board']), int(fields['build']), int(fields['size']),
            bytes.fromhex(fields['sha256']), bytes.fromhex(fields['signature']))


def verify(description, image, key):
    """True if the description is of this image and signed by this key."""
    board, build, size, digest, raw = parse(description)
    if size != len(image) or digest != hashlib.sha256(image).digest() or len(raw) != 64:
        return False
    with tempfile.TemporaryDirectory(prefix='lookout-node-image-') as temp:
        temp = Path(temp)
        (temp / 'message').write_bytes(signed_bytes(board, build, size, digest))
        (temp / 'signature').write_bytes(raw_to_der(raw))
        (temp / 'public').write_bytes(openssl('pkey', '-in', str(key), '-pubout'))
        done = subprocess.run(['openssl', 'dgst', '-sha256', '-verify', str(temp / 'public'), '-signature',
                               str(temp / 'signature'), str(temp / 'message')], capture_output=True)
    return done.returncode == 0


def card_names(board):
    return 'lookout_node_%d.bin' % board, 'lookout_node_%d.upd' % board


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--key', type=Path, default=DEFAULT_KEY, help='the private key (default: LOOKOUT_NODE_KEY, or a file in the home folder)')
    commands = parser.add_subparsers(dest='command', required=True)
    key = commands.add_parser('key', help='make the key if there is none, and write the header')
    key.add_argument('--header', type=Path, default=HEADER)
    signing = commands.add_parser('sign', help='a signed image for the card')
    signing.add_argument('image', type=Path)
    signing.add_argument('--out', type=Path, required=True, help='the folder to write the two files into')
    args = parser.parse_args(argv)
    try:
        if args.command == 'key':
            made = not args.key.exists()
            if made:
                make_key(args.key)
            text = header_text(public_point(args.key))
            changed = not args.header.exists() or args.header.read_text() != text
            if changed:
                args.header.write_text(text)
            print('key: made=%d header_written=%d' % (made, changed))
            return 0
        if not args.key.exists():
            raise Refused('there is no key: run the key command first')
        image = args.image.read_bytes()
        board, build, description = sign(image, args.key)
        if not verify(description, image, args.key):
            raise Refused('the signature just made does not verify')
        args.out.mkdir(parents=True, exist_ok=True)
        binary, text = card_names(board)
        shutil.copyfile(args.image, args.out / binary)
        (args.out / text).write_text(description)
        print('signed: board=%d build=%d bytes=%d files=2' % (board, build, len(image)))
        return 0
    except Refused as why:
        print('refused: %s' % why, file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
