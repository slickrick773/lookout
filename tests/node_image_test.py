"""The node image tool on a made-up image and a key made for the test and thrown away."""
from pathlib import Path
import contextlib
import hashlib
import importlib.util
import io
import stat
import sys
import tempfile
sys.dont_write_bytecode=True

root=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('node_image',root/'tools/node_image.py')
tool=importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)

def image(build=11,board=1,extra=b''):
    return b'\xe9'+bytes(range(200))*40+b'LOOKOUT-NODE-IMAGE build=%d board=%d\x00'%(build,board)+b'made-up image'+extra

def run(*args):
    out,err=io.StringIO(),io.StringIO()
    with contextlib.redirect_stdout(out),contextlib.redirect_stderr(err):
        code=tool.main([str(a) for a in args])
    return code,out.getvalue(),err.getvalue()

with tempfile.TemporaryDirectory(prefix='lookout-node-image-test-') as temp:
    temp=Path(temp);key=temp/'keys'/'test.pem';header=temp/'node_update_key.h';card=temp/'card'

    # The key: made once, for its owner alone, and never replaced; the header holds its public half.
    code,out,_=run('--key',key,'key','--header',header)
    assert code==0 and out=='key: made=1 header_written=1\n',out
    assert stat.S_IMODE(key.stat().st_mode)==0o600
    first=key.read_bytes();point=tool.public_point(key)
    assert len(point)==65 and point[0]==4
    listed=bytes(int(b,16) for b in __import__('re').findall(r'0x[0-9a-f]{2}',header.read_text()))
    assert listed==point and 'PRIVATE' not in header.read_text()
    code,out,_=run('--key',key,'key','--header',header)
    assert code==0 and out=='key: made=0 header_written=0\n' and key.read_bytes()==first
    try: tool.make_key(key);assert False
    except tool.Refused: pass

    # An image signed: two files for the card, named for the board the image says it is for.
    source=temp/'firmware.bin';source.write_bytes(image(11,2))
    code,out,_=run('--key',key,'sign',source,'--out',card)
    assert code==0 and out=='signed: board=2 build=11 bytes=%d files=2\n'%len(image(11,2)),out
    assert sorted(p.name for p in card.iterdir())==['lookout_node_2.bin','lookout_node_2.upd']
    assert (card/'lookout_node_2.bin').read_bytes()==image(11,2)
    description=(card/'lookout_node_2.upd').read_text()
    board,build,size,digest,raw=tool.parse(description)
    assert (board,build,size)==(2,11,len(image(11,2))) and digest==hashlib.sha256(image(11,2)).digest() and len(raw)==64
    assert description.splitlines()[0]=='lookout_node_update=1'

    # What is signed is the four letters, the board, the build, the size low byte first, and the SHA-256.
    assert tool.signed_bytes(2,11,0x00168540,b'\xaa'*32)==b'SNU1\x02\x0b\x00\x40\x85\x16\x00'+b'\xaa'*32

    # It verifies; and not with a byte of the image changed, another build, board or size named,
    # a bit of the signature turned, or another key.
    assert tool.verify(description,image(11,2),key)
    assert not tool.verify(description,image(11,2,b'!'),key)
    changed=bytearray(image(11,2));changed[10]^=1
    assert not tool.verify(description,bytes(changed),key)
    for old,new in (('build=11','build=12'),('board=2','board=1')):
        assert not tool.verify(description.replace(old,new),image(11,2),key)
    turned=bytearray(raw);turned[40]^=1
    assert not tool.verify(description.replace(raw.hex(),bytes(turned).hex()),image(11,2),key)
    other=temp/'other.pem';tool.make_key(other)
    assert not tool.verify(description,image(11,2),other)

    # The signature's two forms, there and back, for numbers that begin with a high bit or with noughts.
    for r,s in ((1,2),(2**255+5,2**200),(2**256-1,2**248-1)):
        both=r.to_bytes(32,'big')+s.to_bytes(32,'big')
        assert tool.der_to_raw(tool.raw_to_der(both))==both
    for bad in (b'',b'\x30\x02\x02\x00',b'\x31'+tool.raw_to_der(b'\x01'*64)[1:],tool.raw_to_der(b'\x01'*64)+b'\x00'):
        try: tool.der_to_raw(bad);assert False
        except tool.Refused: pass

    # Refused: an image with no mark, with two, or naming no build; and signing with no key.
    for bad in (b'no mark here',image()+image(),image(0,1),image(11,0)):
        source.write_bytes(bad)
        code,out,err=run('--key',key,'sign',source,'--out',temp/'none')
        assert code==1 and not out and err.startswith('refused: '),(code,out,err)
    assert not (temp/'none').exists()
    source.write_bytes(image())
    code,out,err=run('--key',temp/'absent.pem','sign',source,'--out',temp/'none')
    assert code==1 and 'no key' in err and not (temp/'absent.pem').exists()

print('node image: a key made once, an image signed and verified, changes and another key refused')
