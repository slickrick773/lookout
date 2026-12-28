"""The board image tool on a made-up image and keys made for the test and thrown away; then what it writes
checked by the board's own rules (src/manager_ota.h), built at the desk once for each key header.

No key outside the test's own temporary folder is made, looked for, read or printed: every command here
names its key and its header."""
from pathlib import Path
import contextlib
import hashlib
import importlib.util
import io
import os
import re
import stat
import subprocess
import sys
import tempfile
sys.dont_write_bytecode=True

root=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('board_image',root/'tools/board_image.py')
tool=importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)
node=tool.node_image

def image(build=b'0.4.0-0A1B2C3',board=1,extra=b''):
    return b'\xe9'+bytes(range(200))*40+b'LOOKOUT-BOARD-IMAGE board=%d build=%s\x00'%(board,build)+b'made-up image'+extra

def run(*args):
    out,err=io.StringIO(),io.StringIO()
    with contextlib.redirect_stdout(out),contextlib.redirect_stderr(err):
        code=tool.main([str(a) for a in args])
    return code,out.getvalue(),err.getvalue()

# The key's own place is beside the nodes' key and outside the repository; the test never goes there.
assert tool.DEFAULT_KEY.name=='board_update_key.pem' or os.environ.get('LOOKOUT_BOARD_KEY')
assert root not in tool.DEFAULT_KEY.parents
assert tool.DEFAULT_KEY!=node.DEFAULT_KEY

with tempfile.TemporaryDirectory(prefix='lookout-board-image-test-') as temp:
    temp=Path(temp);key=temp/'keys'/'board.pem';header=temp/'mine'/'board_update_key.h';header.parent.mkdir();out=temp/'out'
    common=('--key',key,'--header',header)

    # Nothing without a key, and nothing made by asking for anything but the key.
    for command in (('pub',),('describe',temp/'none.bin','--out',out)):
        code,said,err=run(*common,*command)
        assert code==1 and said=='' and 'there is no key' in err and not key.exists()

    # The key: made once, for its owner alone, and never replaced. Only where it is and its fingerprint are said.
    code,said,err=run(*common,'key')
    point=node.public_point(key);mark=tool.fingerprint(point)
    assert code==0 and said=='key: made=1 at=%s fingerprint=%s\n'%(key,mark) and err=='',said
    assert stat.S_IMODE(key.stat().st_mode)==0o600 and stat.S_IMODE(key.parent.stat().st_mode)==0o700
    first=key.read_bytes()
    assert len(mark)==16 and b'PRIVATE KEY' in first and 'PRIVATE' not in said and first.decode().split('\n')[1] not in said
    code,said,err=run(*common,'key')
    assert code==1 and said=='' and 'already there' in err and key.read_bytes()==first      # A second asking changes nothing.
    assert not header.exists()                                                              # Making a key writes no header.

    # The header: the public half only, written when it differs, and read back to the same 65 bytes.
    code,said,_=run(*common,'pub')
    assert code==0 and said=='pub: header_written=1 fingerprint=%s\n'%mark,said
    text=header.read_text()
    assert tool.header_point(header)==point and 'PRIVATE' not in text and 'boardUpdateKey[65]' in text and mark in text
    assert bytes(int(b,16) for b in re.findall(r'0x[0-9a-f]{2}',text))==point
    code,said,_=run(*common,'pub');assert code==0 and said=='pub: header_written=0 fingerprint=%s\n'%mark
    # The tracked header is still the placeholder, and reads as no key. (The owner's `pub` is what changes it.)
    tracked=root/'src'/'board_update_key.h'
    placeholder=tool.header_point(tracked) is None

    # What is signed: the four letters, the board, the three numbers and the commit low byte first, the size, the SHA-256.
    assert tool.signed_bytes(1,(0,4,0),'0A1B2C3',0x00287F10,b'\xaa'*32)==b'LBU1\x01\x00\x00\x04\x00\x00\x00\xc3\xb2\xa1\x00\x10\x7f\x28\x00'+b'\xaa'*32
    assert len(tool.signed_bytes(1,(0,4,0),'0A1B2C3',1,b'\0'*32))==51 and tool.SIGNED_MAGIC!=node.SIGNED_MAGIC

    # An image described: two files, named for the board, the image copied whole.
    source=temp/'built.bin';source.write_bytes(image())
    code,said,err=run(*common,'describe',source,'--out',out)
    assert code==0 and said=='described: board=1 build=0.4.0-0A1B2C3 bytes=%d files=2 fingerprint=%s header_matches=1\n'%(len(image()),mark),(said,err)
    assert sorted(p.name for p in out.iterdir())==['lookout_board_1.bin','lookout_board_1.upd']
    assert (out/'lookout_board_1.bin').read_bytes()==image()
    description=(out/'lookout_board_1.upd').read_text()
    assert description.splitlines()[0]=='lookout_board_update=1' and len(description)<=tool.DESCRIPTION_MOST
    board,numbers,commit,size,digest,raw=tool.parse(description)
    assert (board,numbers,commit,size)==(1,(0,4,0),'0A1B2C3',len(image())) and digest==hashlib.sha256(image()).digest() and len(raw)==64
    assert first.decode().split('\n')[1] not in description                                 # Nothing of the private half.
    # A commit in small letters in the mark is the same build.
    source.write_bytes(image(b'0.4.0-0a1b2c3'))
    code,said,_=run(*common,'describe',source,'--out',temp/'small');assert code==0 and 'build=0.4.0-0A1B2C3' in said
    source.write_bytes(image())

    # check: the pair against the header's key.
    # The handheld's, board 2: files of its own, by the same key, and never taken for the other board's.
    hand=temp/'hand.bin';hand.write_bytes(image(board=2));code,said,_=run(*common,'describe',hand,'--out',temp/'hand')
    assert code==0 and 'board=2' in said and sorted(p.name for p in (temp/'hand').iterdir())==['lookout_board_2.bin','lookout_board_2.upd']
    assert run('--header',header,'check',temp/'hand'/'lookout_board_2.upd',temp/'hand'/'lookout_board_2.bin')[0]==0
    assert run('--header',header,'check',temp/'hand'/'lookout_board_2.upd',out/'lookout_board_1.bin')[0]==1
    code,said,_=run('--header',header,'check',out/'lookout_board_1.upd',out/'lookout_board_1.bin')
    assert code==0 and said=='good: board=1 build=0.4.0-0A1B2C3 bytes=%d fingerprint=%s\n'%(len(image()),mark),said
    other=temp/'other.pem';node.make_key(other);otherHeader=temp/'theirs'/'board_update_key.h';otherHeader.parent.mkdir()
    assert run('--key',other,'--header',otherHeader,'pub')[0]==0
    def refused(header_,upd,bin_,why):
        code,said,err=run('--header',header_,'check',upd,bin_)
        assert code==1 and said=='' and why in err,(why,err)
    refused(otherHeader,out/'lookout_board_1.upd',out/'lookout_board_1.bin','not signed by this key')
    changed=bytearray(image());changed[10]^=1;(temp/'changed.bin').write_bytes(bytes(changed))
    refused(header,out/'lookout_board_1.upd',temp/'changed.bin','not the size or the SHA-256')
    (temp/'longer.bin').write_bytes(image(extra=b'!'))
    refused(header,out/'lookout_board_1.upd',temp/'longer.bin','not the size or the SHA-256')
    def altered(old,new):
        path=temp/'altered.upd';path.write_text(description.replace(old,new));return path
    refused(header,altered('version=0.4.0','version=0.5.0'),out/'lookout_board_1.bin','not the board and build')
    refused(header,altered('board=1','board=2'),out/'lookout_board_1.bin','not the board and build')
    turned=bytearray(raw);turned[40]^=1
    refused(header,altered(raw.hex(),bytes(turned).hex()),out/'lookout_board_1.bin','not signed by this key')
    refused(header,altered('size=','unknown=1\nsize='),out/'lookout_board_1.bin','a line the board does not take')
    refused(header,altered('board=1\n','board=1\nboard=1\n'),out/'lookout_board_1.bin','a line the board does not take')
    refused(header,altered('lookout_board_update=1','lookout_board_update=2'),out/'lookout_board_1.bin','not a description of a board image')
    if placeholder:
        refused(tracked,out/'lookout_board_1.upd',out/'lookout_board_1.bin','placeholder')
    assert tool.signed_by(point,description) and not tool.signed_by(node.public_point(other),description)

    # Refused, and nothing written: no mark, two marks, a build from a tree with changes, a build that names no
    # commit, another product's mark, a board out of range, and what is not an image.
    for bad,why in ((b'\xe9no mark here','0 board marks'),(image()+image(b'0.4.1-0A1B2C3'),'2 board marks'),(image(b'0.4.0-0A1B2C3+'),'changes not committed'),
                    (image(b'UNKNOWN'),'names no version'),(image(b'0.4.0'),'names no version'),(image(b'0.4.0-0A1B2C'),'names no version'),
                    (b'\xe9'+b'LOOKOUT-NODE-IMAGE build=21 board=1\x00','0 board marks'),(image(board=0),'names no board'),(image(b'70000.1.1-0A1B2C3'),'out of range'),
                    (b'\x00'+image()[1:],'not an image')):
        source.write_bytes(bad)
        code,said,err=run(*common,'describe',source,'--out',temp/'none')
        assert code==1 and said=='' and why in err and not (temp/'none').exists(),(why,err)
    source.write_bytes(image())

    # A node's description is not a board's, whichever key signed it: by its words, and by what was signed.
    nodeImage=b'\xe9'+bytes(200)+b'LOOKOUT-NODE-IMAGE build=21 board=1\x00'
    _,_,nodeText=node.sign(nodeImage,key)                                                   # The board's own key, used as the nodes' is.
    assert node.verify(nodeText,nodeImage,key)
    (temp/'node.upd').write_text(nodeText);(temp/'node.bin').write_bytes(nodeImage)
    refused(header,temp/'node.upd',temp/'node.bin','a line the board does not take')
    # The same signature moved into a board's description of the same bytes: the letters it was made over are SNU1.
    nodeRaw=node.parse(nodeText)[4]
    crossed=temp/'crossed.upd';crossed.write_text(description.replace(raw.hex(),nodeRaw.hex()))
    refused(header,crossed,out/'lookout_board_1.bin','not signed by this key')
    # And a signature made over a board's fields laid out as a node's (SNU1, board, a build, the size, the SHA-256).
    with tempfile.TemporaryDirectory(dir=temp) as work:
        message=Path(work)/'m';message.write_bytes(node.signed_bytes(1,4,len(image()),hashlib.sha256(image()).digest()))
        asNode=node.der_to_raw(node.openssl('dgst','-sha256','-sign',str(key),str(message)))
    asNodeUpd=temp/'as_node.upd';asNodeUpd.write_text(description.replace(raw.hex(),asNode.hex()))
    refused(header,asNodeUpd,out/'lookout_board_1.bin','not signed by this key')

    # ---- The board's own rules (src/manager_ota.h), built with each header in turn.
    cxx=os.environ.get('CXX','c++')
    def device(name,folder):
        program=temp/name
        subprocess.run([cxx,'-std=c++17','-O1','-Wall','-Wextra','-I',str(folder),'-I',str(root/'src'),str(root/'tests'/'board_image_device.cpp'),'-o',str(program)],check=True)
        return program
    def why(program,upd,bin_,slot=6225920):
        work=temp/'work';work.mkdir(exist_ok=True)
        said=subprocess.run([str(program),str(upd),str(bin_),str(slot),str(work)],check=True,capture_output=True,text=True).stdout
        found=re.fullmatch(r'why=(\d+) key=([01])\n',said);assert found,said
        return int(found.group(1)),int(found.group(2))
    # The header named first is the one the program is built with: src/ holds the placeholder, and comes after.
    mine,theirs=device('device-mine',header.parent),device('device-theirs',otherHeader.parent)
    NONE,NO_IMAGE,BAD_FILE,WRONG_BOARD,NO_SLOT,TOO_LARGE,NO_KEY,NOT_SIGNED,NOT_THE_SAME=0,2,3,4,5,6,7,8,9
    upd,bin_=out/'lookout_board_1.upd',out/'lookout_board_1.bin'
    assert why(mine,upd,bin_)==(NONE,1)                                                     # The matching key: taken.
    assert why(theirs,upd,bin_)==(NOT_SIGNED,1)                                             # Any other key: not.
    assert why(mine,upd,temp/'changed.bin')==(NOT_THE_SAME,1)                               # A changed byte of the image.
    assert why(mine,upd,temp/'longer.bin')==(NOT_THE_SAME,1)                                # A byte more.
    assert why(mine,upd,temp/'missing.bin')==(BAD_FILE,1)                                   # No image beside it.
    assert why(mine,temp/'missing.upd',bin_)==(NO_IMAGE,1)
    for old,new,want in (('version=0.4.0','version=0.5.0',NOT_SIGNED),('commit=0A1B2C3','commit=0A1B2C4',NOT_SIGNED),('size=%d'%len(image()),'size=%d'%(len(image())+1),NOT_SIGNED),
                         ('sha256='+digest.hex(),'sha256='+hashlib.sha256(b'other').hexdigest(),NOT_SIGNED),(raw.hex(),bytes(turned).hex(),NOT_SIGNED),
                         ('board=1','board=2',WRONG_BOARD),('size=','unknown=1\nsize=',BAD_FILE)):
        assert why(mine,altered(old,new),bin_)==(want,1),(old,new)                          # A changed byte of the description.
    assert why(mine,temp/'node.upd',temp/'node.bin')==(BAD_FILE,1)                          # A node's description, signed by this very key.
    assert why(mine,crossed,bin_)==(NOT_SIGNED,1)                                           # A node's signature under a board's words.
    assert why(mine,asNodeUpd,bin_)==(NOT_SIGNED,1)                                         # SNU1 over the same board, size and SHA-256.
    assert why(mine,upd,bin_,slot=0)==(NO_SLOT,1) and why(mine,upd,bin_,slot=len(image())-1)==(TOO_LARGE,1)
    assert why(mine,upd,bin_,slot=len(image()))==(NONE,1)
    # A second image under the same key, and the first key's description of it under the other key's program.
    source.write_bytes(image(b'0.5.0-1234ABC',extra=b'more'))
    assert run(*common,'describe',source,'--out',temp/'next')[0]==0
    assert why(mine,temp/'next'/'lookout_board_1.upd',temp/'next'/'lookout_board_1.bin')==(NONE,1)
    assert why(mine,temp/'next'/'lookout_board_1.upd',bin_)==(NOT_THE_SAME,1)               # One build's description beside another's image.
    assert run('--key',other,'--header',otherHeader,'describe',source,'--out',temp/'theirs-out')[0]==0
    assert why(theirs,temp/'theirs-out'/'lookout_board_1.upd',temp/'theirs-out'/'lookout_board_1.bin')==(NONE,1)
    assert why(mine,temp/'theirs-out'/'lookout_board_1.upd',temp/'theirs-out'/'lookout_board_1.bin')==(NOT_SIGNED,1)
    # The placeholder, as tracked: no key, and everything refused before the signature is looked at.
    if placeholder:
        blank=device('device-placeholder',root/'src')
        assert why(blank,upd,bin_)==(NO_KEY,0) and why(blank,temp/'theirs-out'/'lookout_board_1.upd',temp/'theirs-out'/'lookout_board_1.bin')==(NO_KEY,0)
    key.unlink();other.unlink()                                                             # Thrown away with the folder; gone first.
print('board image: all desk tests passed'+('' if placeholder else ' (the tracked header holds a key: the placeholder was not tried)'))
