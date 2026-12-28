#!/usr/bin/env python3
"""Node images for the handheld's own flash: one file made of the signed images, for its `nodes` part.

A handheld that carries this file beside its program updates its nodes with no card
(docs/NODE_UPDATES.md). The file is the images tools/node_image.py signed, each with its
description as that tool wrote it, behind one sector that says what is where (src/node_pack.h).

  node_pack.py pack FOLDER --out FILE   FOLDER holds lookout_node_<board>.bin and .upd, as `sign` wrote them
  node_pack.py list FILE                what a pack holds, each image checked again

Nothing is signed here and the private key is not read: each image's signature is checked
against the public half the firmware carries (src/node_update_key.h), and an image that is not
the one its description says, or not signed by that key, stops the pack. The same signed files
make the same pack, byte for byte. Prints counts only.
"""
import argparse
import hashlib
import importlib.util
import re
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HEADER = ROOT / 'src' / 'node_update_key.h'
TABLE = ROOT / 'firmware' / 'ws_c5_35' / 'partitions_ota_16mb.csv'
MAGIC = b'LKNODES1'
SECTOR, MOST, FIRST_ENTRY, ENTRY, MOST_TEXT = 4096, 8, 16, 16, 1024
PART = 'nodes'
# A P-256 public key as openssl reads it: these bytes, then the 65 the firmware carries.
SPKI = bytes.fromhex('3059301306072a8648ce3d020106082a8648ce3d030107034200')

_spec = importlib.util.spec_from_file_location('node_image', Path(__file__).with_name('node_image.py'))
node_image = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(node_image)
Refused = node_image.Refused


def public_point(header):
    """The 65 bytes of the public key, out of the header the firmware is built with."""
    found = re.search(r'nodeUpdateKey\[65\]\s*=\s*\{([^}]*)\}', Path(header).read_text())
    point = bytes(int(b, 16) for b in re.findall(r'0x[0-9a-fA-F]{2}', found.group(1))) if found else b''
    if len(point) != 65 or point[0] != 4:
        raise Refused('the key header holds no public key')
    return point


def signed_by(point, board, build, size, digest, raw):
    """True if `raw` is the key's signature over what a node is offered."""
    if len(raw) != 64:
        return False
    with tempfile.TemporaryDirectory(prefix='lookout-node-pack-') as temp:
        temp = Path(temp)
        (temp / 'message').write_bytes(node_image.signed_bytes(board, build, size, digest))
        (temp / 'signature').write_bytes(node_image.raw_to_der(raw))
        (temp / 'public').write_bytes(SPKI + point)
        try:
            done = subprocess.run(['openssl', 'dgst', '-sha256', '-verify', str(temp / 'public'), '-keyform', 'DER', '-signature',
                                   str(temp / 'signature'), str(temp / 'message')], capture_output=True)
        except FileNotFoundError:
            raise Refused('openssl is not installed')
    return done.returncode == 0


def checked(description, image, point):
    """(board, build) of an image that is the one its description says and is signed by the key."""
    try:
        text = description.decode('ascii')
        board, build, size, digest, raw = node_image.parse(text)
    except (KeyError, ValueError, UnicodeDecodeError):
        raise Refused('a description does not read')
    if not 0 < len(description) <= MOST_TEXT:
        raise Refused('a description is too long')
    if size != len(image) or digest != hashlib.sha256(image).digest():
        raise Refused('the image for board %d is not the one its description says' % board)
    if node_image.read_mark(image) != (build, board):
        raise Refused('the image for board %d carries another mark than its description' % board)
    if not signed_by(point, board, build, size, digest, raw):
        raise Refused('the image for board %d is not signed by the key the firmware carries' % board)
    return board, build


def room_in_table(table=TABLE):
    """(offset, size) of the `nodes` part in the handheld's partition table."""
    for line in Path(table).read_text().splitlines():
        fields = [f.strip() for f in line.split('#')[0].split(',')]
        if len(fields) >= 5 and fields[0] == PART:
            return int(fields[3], 0), int(fields[4], 0)
    raise Refused('the partition table has no part named %s' % PART)


def pack(pairs, point, room):
    """The pack, from (description, image) pairs. Images in the order of their boards."""
    found = sorted((checked(description, image, point) + (description, image) for description, image in pairs), key=lambda f: f[0])
    if not found or len(found) > MOST:
        raise Refused('a pack holds 1 to %d images, not %d' % (MOST, len(found)))
    if len({f[0] for f in found}) != len(found):
        raise Refused('two images are for one board')
    text_at, image_at = FIRST_ENTRY + ENTRY * len(found), SECTOR
    entries, texts, images = b'', b'', b''
    for board, build, description, image in found:
        entries += struct.pack('<BBHIIHH', board, 0, build, image_at, len(image), text_at, len(description))
        texts += description
        images += image + b'\xff' * (-len(image) % SECTOR)
        text_at += len(description)
        image_at += len(image) + -len(image) % SECTOR
    if text_at > SECTOR - 4:
        raise Refused('the descriptions do not fit the first sector')
    last = found[-1]
    whole = image_at - (-len(last[3]) % SECTOR)          # The pack ends with its last image, not with that image's sector.
    head = MAGIC + bytes([len(found), 0, 0, 0]) + struct.pack('<I', whole) + entries + texts
    head += b'\xff' * (SECTOR - 4 - len(head))
    head += struct.pack('<I', zlib.crc32(head))
    out = (head + images)[:whole]
    if len(out) > room:
        raise Refused('the pack is %d bytes and the part has room for %d' % (len(out), room))
    return out, [(board, build, len(image)) for board, build, _, image in found]


def unpack(data, point):
    """[(board, build, bytes)] of a pack, each image checked as when it was packed."""
    return [(board, build, len(image)) for board, build, image in images_of(data, point)]


def images_of(data, point):
    """[(board, build, image)] of a pack, each image checked as when it was packed."""
    if len(data) < SECTOR or data[:8] != MAGIC or zlib.crc32(data[:SECTOR - 4]) != struct.unpack_from('<I', data, SECTOR - 4)[0]:
        raise Refused('not a pack')
    count, whole = data[8], struct.unpack_from('<I', data, 12)[0]
    if not 0 < count <= MOST or whole != len(data):
        raise Refused('not a whole pack')
    found = []
    for i in range(count):
        board, zero, build, image_at, size, text_at, text_bytes = struct.unpack_from('<BBHIIHH', data, FIRST_ENTRY + ENTRY * i)
        if zero or image_at % SECTOR or image_at + size > whole or text_at + text_bytes > SECTOR - 4:
            raise Refused('the pack names an image outside itself')
        said = checked(data[text_at:text_at + text_bytes], data[image_at:image_at + size], point)
        if said != (board, build):
            raise Refused('the pack names another board or build than the description')
        found.append((board, build, data[image_at:image_at + size]))
    return found


def pairs_in(folder):
    folder = Path(folder)
    found = []
    for description in sorted(folder.glob('lookout_node_*.upd')):
        if description.name == 'lookout_node_3.upd':
            continue                    # The ESP32-S31-Zero's goes on the card: beside the C5s' two it does not fit the part.
        image = description.with_suffix('.bin')
        if not image.exists():
            raise Refused('%s has no image beside it' % description.name)
        found.append((description.read_bytes(), image.read_bytes()))
    if not found:
        raise Refused('no signed image in that folder')
    return found


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--key-header', type=Path, default=HEADER, help='the header with the public key (default: the one the firmware is built with)')
    commands = parser.add_subparsers(dest='command', required=True)
    packing = commands.add_parser('pack', help='one file of the signed images in a folder')
    packing.add_argument('folder', type=Path)
    packing.add_argument('--out', type=Path, required=True)
    packing.add_argument('--room', type=lambda text: int(text, 0), help='bytes the part has (default: read from the handheld\'s partition table)')
    listing = commands.add_parser('list', help='what a pack holds')
    listing.add_argument('file', type=Path)
    args = parser.parse_args(argv)
    try:
        point = public_point(args.key_header)
        if args.command == 'pack':
            room = args.room if args.room is not None else room_in_table()[1]
            data, found = pack(pairs_in(args.folder), point, room)
            if unpack(data, point) != found:
                raise Refused('the pack just made does not read back')
            args.out.parent.mkdir(parents=True, exist_ok=True)
            args.out.write_bytes(data)
            for board, build, size in found:
                print('image: board=%d build=%d bytes=%d' % (board, build, size))
            print('packed: images=%d bytes=%d room=%d left=%d sha256=%s' % (len(found), len(data), room, room - len(data), hashlib.sha256(data).hexdigest()))
            return 0
        data = args.file.read_bytes()
        for board, build, size in unpack(data, point):
            print('image: board=%d build=%d bytes=%d' % (board, build, size))
        print('pack: bytes=%d sha256=%s' % (len(data), hashlib.sha256(data).hexdigest()))
        return 0
    except Refused as why:
        print('refused: %s' % why, file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
