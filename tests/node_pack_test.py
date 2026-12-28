"""The node pack tool on made-up images and a key made for the test and thrown away, read back by the
firmware's own reader (build/node-pack-test), and the handheld's partition table's part for it."""
from pathlib import Path
import contextlib
import importlib.util
import io
import subprocess
import sys
import tempfile
sys.dont_write_bytecode=True

root=Path(__file__).resolve().parents[1]
def load(name):
    spec=importlib.util.spec_from_file_location(name,root/'tools'/(name+'.py'))
    module=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module
tool=load('node_pack');signer=load('node_image')

def image(build,board,length=9000):
    body=b'\xe9'+bytes(range(200))*(length//200)
    return body+b'LOOKOUT-NODE-IMAGE build=%d board=%d\x00'%(build,board)+b'made-up image'

def run(module,*args):
    out,err=io.StringIO(),io.StringIO()
    with contextlib.redirect_stdout(out),contextlib.redirect_stderr(err):
        code=module.main([str(a) for a in args])
    return code,out.getvalue(),err.getvalue()

# The part of the flash the pack goes in: after everything else, and inside the first 16 MB.
at,room=tool.room_in_table()
rows=[[f.strip() for f in line.split('#')[0].split(',')] for line in tool.TABLE.read_text().splitlines()]
rows=[r for r in rows if len(r)>=5 and r[0]]
ends=[int(r[3],0)+int(r[4],0) for r in rows if r[0]!=tool.PART]
assert at==max(ends) and at%0x10000==0 and at+room==16<<20,(hex(at),hex(room))
assert [r[1] for r in rows if r[0]==tool.PART]==['0x40'] and 'readonly' in [r for r in rows if r[0]==tool.PART][0]
# Everything before it is where it was: saved settings, the start-up choice and both programs do not move.
assert [(r[0],int(r[3],0),int(r[4],0)) for r in rows if r[0]!=tool.PART]==[('nvs',0x9000,0x5000),('otadata',0xE000,0x2000),('app0',0x10000,0x600000),('app1',0x610000,0x600000),('coredump',0xC10000,0x10000)]

with tempfile.TemporaryDirectory(prefix='lookout-node-pack-test-') as temp:
    temp=Path(temp);key=temp/'keys'/'test.pem';header=temp/'node_update_key.h';signed=temp/'signed';out=temp/'nodes.bin'
    assert run(signer,'--key',key,'key','--header',header)[0]==0
    point=tool.public_point(header)
    assert point==signer.public_point(key)
    made={1:image(21,1,9000),2:image(22,2,13000)}
    for board,data in made.items():
        source=temp/('firmware%d.bin'%board);source.write_bytes(data)
        assert run(signer,'--key',key,'sign',source,'--out',signed)[0]==0

    # Packed: both images, in the order of their boards, and counts only on the way.
    code,said,_=run(tool,'--key-header',header,'pack',signed,'--out',out,'--room',room)
    data=out.read_bytes()
    assert code==0,said
    lines=said.splitlines()
    assert lines[0]=='image: board=1 build=21 bytes=%d'%len(made[1]) and lines[1]=='image: board=2 build=22 bytes=%d'%len(made[2])
    assert lines[2].startswith('packed: images=2 bytes=%d room=%d left=%d sha256='%(len(data),room,room-len(data)))
    assert data[:8]==b'LKNODES1' and len(data)==4096+12288+len(made[2])                 # The first image's sector is filled out, the last one's is not.

    # The firmware's reader finds each image and each description where the tool put it, byte for byte.
    listed=subprocess.run([root/'build'/'node-pack-test',out],capture_output=True,text=True)
    assert listed.returncode==0,listed
    for line,board in zip(listed.stdout.splitlines(),(1,2)):
        f=dict(part.split('=') for part in line.split())
        assert int(f['board'])==board and int(f['build'])==20+board
        assert data[int(f['image_at']):int(f['image_at'])+int(f['image_bytes'])]==made[board]
        assert data[int(f['text_at']):int(f['text_at'])+int(f['text_bytes'])]==(signed/('lookout_node_%d.upd'%board)).read_bytes()
    assert len(listed.stdout.splitlines())==2

    # The same signed files make the same pack; `list` reads it and checks every image again.
    again=temp/'again.bin'
    assert run(tool,'--key-header',header,'pack',signed,'--out',again,'--room',room)[0]==0 and again.read_bytes()==data
    code,said,_=run(tool,'--key-header',header,'list',out)
    assert code==0 and said.splitlines()[:2]==lines[:2] and said.splitlines()[2].startswith('pack: bytes=%d sha256='%len(data))

    # Refused, and nothing written: too large for the part; a byte of an image changed; an image without
    # its description's mark; two images for one board; a description with no image; an empty folder.
    def refused(*args):
        target=temp/'refused.bin'
        code,_,err=run(tool,'--key-header',header,*args,'--out',target)
        assert code==1 and err.startswith('refused: ') and not target.exists(),(code,err)
        return err
    assert 'room for' in refused('pack',signed,'--room',len(data)-1)
    assert run(tool,'--key-header',header,'pack',signed,'--out',temp/'exact.bin','--room',len(data))[0]==0
    pairs=tool.pairs_in(signed)
    turned=bytearray(pairs[0][1]);turned[100]^=1
    for bad in ([(pairs[0][0],bytes(turned)),pairs[1]],[pairs[0],pairs[0]],[(pairs[0][0].replace(b'build=21',b'build=23'),pairs[0][1])],[]):
        try: tool.pack(bad,point,room);assert False
        except tool.Refused: pass
    lonely=temp/'lonely';lonely.mkdir();(lonely/'lookout_node_1.upd').write_bytes(pairs[0][0])
    assert 'no image beside it' in refused('pack',lonely,'--room',room)
    empty=temp/'empty';empty.mkdir()
    assert 'no signed image' in refused('pack',empty,'--room',room)

    # Signed by another key than the one the firmware carries: refused, though the files agree with each other.
    other=temp/'other.pem';other_header=temp/'other.h'
    assert run(signer,'--key',other,'key','--header',other_header)[0]==0
    code,_,err=run(tool,'--key-header',other_header,'pack',signed,'--out',temp/'refused.bin','--room',room)
    assert code==1 and 'not signed by the key' in err and not (temp/'refused.bin').exists()
    assert run(tool,'--key-header',other_header,'list',out)[0]==1

    # A pack with a byte changed anywhere, or cut short, does not list; nor does the firmware's reader take a cut one.
    for at_byte in (3,20,200,4092,5000,len(data)-1):
        changed=bytearray(data);changed[at_byte]^=1;(temp/'changed.bin').write_bytes(changed)
        assert run(tool,'--key-header',header,'list',temp/'changed.bin')[0]==1,at_byte
    (temp/'cut.bin').write_bytes(data[:-1])
    assert run(tool,'--key-header',header,'list',temp/'cut.bin')[0]==1
    assert subprocess.run([root/'build'/'node-pack-test',temp/'cut.bin'],capture_output=True).returncode==1

    # The private key is not read to pack: with it gone, the pack is made the same.
    key.unlink()
    assert run(tool,'--key-header',header,'pack',signed,'--out',again,'--room',room)[0]==0 and again.read_bytes()==data

print('node pack tool: two signed images packed and read back by the firmware\'s reader, the same pack twice, bad images and another key refused, no private key read')
