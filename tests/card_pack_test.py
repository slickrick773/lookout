"""The card pack tool on made-up images, a key made for the test, and folders under build/ for cards."""
from pathlib import Path
import contextlib
import hashlib
import importlib.util
import io
import json
import shutil
import sys
import zipfile
sys.dont_write_bytecode=True

root=Path(__file__).resolve().parents[1]
def load(name):
    spec=importlib.util.spec_from_file_location(name,root/'tools'/(name+'.py'))
    module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module);return module
tool=load('card_pack');signer=load('node_image');packer=load('node_pack')

def image(build,board,extra=b''):
    return b'\xe9'+bytes(range(200))*40+b'LOOKOUT-NODE-IMAGE build=%d board=%d\x00'%(build,board)+b'made-up image'+extra

def run(*args):
    out,err=io.StringIO(),io.StringIO()
    with contextlib.redirect_stdout(out),contextlib.redirect_stderr(err):
        code=tool.main([str(a) for a in args])
    return code,out.getvalue(),err.getvalue()

def sha(path): return hashlib.sha256(Path(path).read_bytes()).hexdigest()

work=root/'build'/'card-pack-test'
shutil.rmtree(work,ignore_errors=True);work.mkdir(parents=True)
try:
    key,header,other,otherHeader=work/'keys'/'test.pem',work/'key.h',work/'keys'/'other.pem',work/'other.h'
    for k,h in ((key,header),(other,otherHeader)):
        with contextlib.redirect_stdout(io.StringIO()): assert signer.main(['--key',str(k),'key','--header',str(h)])==0
    manuf=work/'manuf';manuf.write_text('# made up\n02:00:00\tFirst\tExample First\n02:00:01:A0/28\tSecond\tExample Second\n02:00:02:AB:C0/36\tThird\tExample Third\n')
    for build in (11,12):
        for board in (1,2,3): (work/('b%d-%d.bin'%(build,board))).write_bytes(image(build,board))
    out=work/'out'
    def make(build,*more,name='lookout-9.9.9-card',signed=key,carried=header):
        return run('--image',work/('b%d-1.bin'%build),'--image',work/('b%d-2.bin'%build),'--image',work/('b%d-3.bin'%build),'--manuf',manuf,'--release',name,'--out',out,'--key',signed,'--key-header',carried,*more)

    # ---- The pack: a folder and a zip of the same files, and a list that says what each is.
    code,said,err=make(12)
    assert code==0,err
    pack=out/'lookout-9.9.9-card'
    names=['lookout_card.json','lookout_node_1.bin','lookout_node_1.upd','lookout_node_2.bin','lookout_node_2.upd','lookout_node_3.bin','lookout_node_3.upd','vendors.bin','vendors_notice.txt']
    assert sorted(p.name for p in pack.iterdir())==names
    manifest=json.loads((pack/'lookout_card.json').read_text())
    assert manifest['lookout_card_pack']==1 and manifest['name']=='lookout-9.9.9-card' and manifest['version']==(root/'VERSION.txt').read_text().strip()
    assert len(manifest['made'])==10 and manifest['source']
    listed={f['name']:f for f in manifest['files']}
    assert sorted(listed)==names[1:]                                    # Every file but the list itself.
    for name,f in listed.items(): assert f['bytes']==(pack/name).stat().st_size and f['sha256']==sha(pack/name),name
    one=listed['lookout_node_1.bin'];two=listed['lookout_node_2.upd'];vendors=listed['vendors.bin']
    assert (one['what'],one['board'],one['board_name'],one['build'])==('node image',1,'XIAO ESP32-C5',12)
    assert (two['what'],two['board'],two['board_name'],two['build'])==('node image description, signed',2,'T-Dongle C5',12)
    assert vendors['what']=="makers' names" and vendors['prefixes']==3 and vendors['date']==manifest['made'] and 'manuf' in vendors['from']
    assert (pack/'lookout_node_1.bin').read_bytes()==image(12,1)
    # With the names, a notice of where they come from: what the list says of them, the way to make them again,
    # and no word on terms that the exporting program did not say itself, since it was not run for this pack.
    notice=(pack/'vendors_notice.txt').read_text(encoding='ascii')
    assert listed['vendors_notice.txt']['what'].startswith('where the makers') and 'prefixes' not in listed['vendors_notice.txt']
    assert '3 prefixes' in notice and 'Made from: '+vendors['from'] in notice and 'Date:      %s (%s)'%(vendors['date'],vendors['date_is']) in notice
    assert 'IEEE Registration Authority' in notice and 'tshark -G manuf > manuf.tsv' in notice and 'was not run when this pack was made' in notice
    assert 'exporter_says' not in vendors and 'Licensed under' not in notice and all(len(line)<=110 for line in notice.splitlines())
    assert tool.UNSETTLED not in notice and 'for the owner to settle' not in said          # Nothing in it waits for the owner, and making a pack says nothing of one.
    assert tool.REGISTRY in notice and tool.TERMS_LOOKED in notice and 'as Wireshark, Nmap and Debian do' in notice
    # When the program is run for the pack, its own line on its licence is quoted, word for word.
    quoted=tool.notice_text({**vendors,'exporter_says':'Licensed under the terms of a made-up licence.'})
    assert 'as the export has it' in notice and 'not recorded here' in tool.notice_text({**vendors,'from':tool.GIVEN})   # A names file given ready made says so.
    assert '\n  "Licensed under the terms of a made-up licence."\n' in quoted and 'was not run' not in quoted and all(len(line)<=110 for line in quoted.splitlines())
    assert signer.verify((pack/'lookout_node_2.upd').read_text(),image(12,2),key)
    assert 'build 12' in said and '3 prefixes' in said and str(work) not in said        # What it prints names no folder.
    with zipfile.ZipFile(out/'lookout-9.9.9-card.zip') as archive:
        assert sorted(archive.namelist())==['lookout-9.9.9-card/'+n for n in names]
        for n in names: assert archive.read('lookout-9.9.9-card/'+n)==(pack/n).read_bytes()

    # ---- The same images for a handheld's own flash: one file beside the pack, of the very files just signed.
    flash=out/'lookout-9.9.9-nodes.bin';nodes=flash.read_bytes()
    assert manifest['flash']=={'name':'lookout-9.9.9-nodes.bin','bytes':len(nodes),'sha256':sha(flash),
                               'images':[{'board':1,'build':12,'bytes':len(image(12,1))},{'board':2,'build':12,'bytes':len(image(12,2))}]}
    assert (pack/'lookout_node_3.bin').read_bytes()==image(12,3)             # The S31's goes on the card; the handheld's flash has room for the C5s' two alone.
    assert 'flash: lookout-9.9.9-nodes.bin images=2 bytes=%d sha256=%s'%(len(nodes),sha(flash)) in said
    assert not (pack/flash.name).exists()                                # No part of the card's files, nor of the zip (above).
    carried=packer.images_of(nodes,packer.public_point(header))
    assert [(b,n) for b,n,_ in carried]==[(1,12),(2,12)]
    for board,_,data in carried: assert data==(pack/('lookout_node_%d.bin'%board)).read_bytes()
    for board in (1,2): assert (pack/('lookout_node_%d.upd'%board)).read_bytes() in nodes[:4096]      # The signature the card carries, to the byte.
    # The node pack tool, given the card pack's folder, makes that file again: the same bytes.
    again=work/'again.bin'
    with contextlib.redirect_stdout(io.StringIO()): assert packer.main(['--key-header',str(header),'pack',str(pack),'--out',str(again)])==0
    assert again.read_bytes()==nodes

    # ---- What is refused, and nothing left half made.
    code,_,err=make(12,signed=other);assert code==1 and 'does not carry' in err          # Signed by a key no node built from this source holds.
    code,_,err=run('--image',work/'b12-1.bin','--manuf',manuf,'--release','lookout-9.9.9-card','--out',out,'--key',key,'--key-header',header)
    assert code==1 and "board 2" in err,(code,err)                                                   # A release carries every node board.
    code,_,err=run('--image',work/'b12-1.bin','--image',work/'b12-1.bin','--manuf',manuf,'--out',out,'--key',key,'--key-header',header,'--partial')
    assert code==1 and 'two images' in err
    plain=work/'plain.bin';plain.write_bytes(b'no mark in this one')
    code,_,err=run('--image',plain,'--no-names','--partial','--out',out,'--key',key,'--key-header',header);assert code==1 and 'marks' in err
    bad=work/'bad.manuf';bad.write_text('02:00:00\tOne\n02:00:00\tAnother\n')
    code,_,err=make(12,'--manuf',bad);assert code==1 and 'names' in err
    stranger=out/'not-ours';stranger.mkdir();(stranger/'keep.txt').write_text('mine')
    code,_,err=make(12,name='not-ours');assert code==1 and (stranger/'keep.txt').read_text()=='mine'   # A folder that is not a pack is not emptied.
    code,_,err=run('--pack',pack,'--build');assert code==1
    assert not [p.name for p in out.iterdir() if p.name.startswith('.making-')]                 # No refused run left half a pack behind.
    code,_,err=run('--out',out);assert code==1 and 'nothing asked' in err
    assert flash.read_bytes()==nodes                                     # No refused run touched the file made with the pack.
    assert make(12)[0]==0                                                # And made again over itself.
    manifest=json.loads((pack/'lookout_card.json').read_text());listed={f['name']:f for f in manifest['files']}
    # Signed again, the signatures are others: so the file is another, and the list says which one goes with this pack.
    assert manifest['flash']['sha256']==sha(flash) and flash.read_bytes()!=nodes and len(flash.read_bytes())==len(nodes)
    # One board alone makes a file of one image; the S31's makes none.
    code,said,err=run('--image',work/'b12-2.bin','--no-names','--partial','--release','one-card','--out',out,'--key',key,'--key-header',header)
    assert code==0 and 'flash: one-nodes.bin images=1' in said,(said,err)
    assert [(b,n) for b,n,_ in packer.images_of((out/'one-nodes.bin').read_bytes(),packer.public_point(header))]==[(2,12)]
    code,said,err=run('--image',work/'b12-3.bin','--no-names','--partial','--release','one-card','--out',out,'--key',key,'--key-header',header)
    assert code==0 and 'no file for the handheld' in said and not (out/'one-nodes.bin').exists(),(said,err)
    assert 'flash' not in json.loads((out/'one-card'/'lookout_card.json').read_text())

    # ---- A card: nothing on it, then filled, then holding the pack.
    card=work/'card';card.mkdir()
    code,said,_=run('--pack',pack,'--check',card)
    assert code==1 and said.count('missing')==9 and 'same=0 of=8' in said and not list(card.iterdir())     # A check writes nothing.
    # An older pack is on it, with what macOS leaves, a file of the owner's, and an image the pack does not carry.
    assert make(11,name='lookout-9.9.8-card')[0]==0
    code,said,_=run('--pack',out/'lookout-9.9.8-card','--to',card)
    assert code==0 and 'new=9 replaced=0 same=0' in said and 'compared=9 equal=9' in said and 'Eject it yourself' in said
    for stray in ('._lookout_node_1.bin','._vendors.bin','.DS_Store','._lookout_card.json'): (card/stray).write_bytes(b'\0\5\26\7')
    (card/'._mine.txt').write_bytes(b'kept');(card/'mine.txt').write_text('the owner\'s');(card/'lookout_node_4.upd').write_text('lookout_node_update=1\n')
    (card/'Logs').mkdir();(card/'Logs'/'._lookout_node_1.bin').write_bytes(b'kept')
    code,said,_=run('--pack',pack,'--check',card)
    assert code==1 and 'card: build 11; pack: node image, XIAO ESP32-C5, build 12' in said and 'filled from another pack' in said
    assert said.count('differs')==7 and 'vendors.bin          same' in said and 'vendors_notice.txt   same' in said and 'lookout_node_4.upd   not in the pack' in said
    before={p.name:sha(p) for p in card.iterdir() if p.is_file()}
    code,said,_=run('--pack',pack,'--to',card,'--check',card)
    assert code==0,said
    assert 'lookout_node_1.bin   replaced    build 12, was build 11' in said and 'lookout_node_2.upd   replaced    build 12, was build 11' in said
    assert 'vendors.bin          same' in said and 'lookout_card.json    replaced    lookout-9.9.9-card, was another pack' in said
    assert 'new=0 replaced=7 same=2 dot_files_removed=4 compared=9 equal=9' in said and 'same=8 of=8' in said
    assert 'lookout_node_4.upd   left alone' in said and 'not ejected' in said
    for name in names: assert sha(card/name)==sha(pack/name),name
    # Only the dot files beside the pack's own files went: the owner's files, and anything in a folder, are as they were.
    assert sorted(p.name for p in card.iterdir())==sorted(names+['._mine.txt','mine.txt','lookout_node_4.upd','Logs'])
    assert (card/'mine.txt').read_text()=="the owner's" and (card/'Logs'/'._lookout_node_1.bin').exists() and not list(card.glob('*.part'))
    assert sha(card/'vendors.bin')==before['vendors.bin']

    # The same from the zip, and with no pack named, by the list the card carries.
    code,said,_=run('--pack',out/'lookout-9.9.9-card.zip','--check',card);assert code==0 and 'same=8 of=8' in said
    code,said,_=run('--out',work/'nowhere','--check',card);assert code==0 and 'by the list on the card itself' in said and 'same=8 of=8' in said
    code,_,err=run('--out',work/'nowhere','--to',card);assert code==1 and 'no pack' in err      # Nothing is copied from a card to itself.

    # A byte changed on the card is found, and what the file now says of itself is told.
    changed=bytearray((card/'lookout_node_2.bin').read_bytes());changed[10]^=1;(card/'lookout_node_2.bin').write_bytes(changed)
    code,said,_=run('--pack',pack,'--check',card);assert code==1 and 'lookout_node_2.bin   differs     card: build 12; pack:' in said and 'same=7 of=8' in said
    (card/'vendors.bin').write_bytes(b'LOV1\1\0\0\0short');code,said,_=run('--pack',pack,'--check',card);assert 'card: not a names file' in said
    (card/'vendors_notice.txt').write_text('another notice');code,said,_=run('--pack',pack,'--check',card);assert 'vendors_notice.txt   differs     card: a notice of 14 bytes' in said
    # A pack with no names has no notice either.
    code,said,_=run('--image',work/'b12-1.bin','--image',work/'b12-2.bin','--image',work/'b12-3.bin','--no-names','--release','lookout-9.9.9-bare','--out',out,'--key',key,'--key-header',header)
    assert code==0 and sorted(p.name for p in (out/'lookout-9.9.9-bare').iterdir())==names[:7] and 'settle' not in said
    code,_,err=run('--pack',pack,'--check',work/'no-such-card');assert code==1 and 'is the card in' in err

    # A copy the card did not keep whole is said, and the run fails.
    whole=tool.copy_file
    def torn(source,target):
        whole(source,target)
        if target.name=='lookout_node_1.upd': target.write_bytes(target.read_bytes()[:-9])
    second=work/'card2';second.mkdir();tool.copy_file=torn
    code,said,_=run('--pack',pack,'--to',second);tool.copy_file=whole
    assert code==1 and 'lookout_node_1.upd   NOT THE SAME on the card after the copy' in said and 'compared=9 equal=8' in said

    # A pack that is not whole is not copied from: a byte changed, a file gone, a list that names a path.
    broken=work/'broken';shutil.copytree(pack,broken)
    data=bytearray((broken/'vendors.bin').read_bytes());data[-1]^=1;(broken/'vendors.bin').write_bytes(data)
    third=work/'card3';third.mkdir()
    code,_,err=run('--pack',broken,'--to',third);assert code==1 and 'not whole' in err and not list(third.iterdir())
    (broken/'vendors.bin').unlink();code,_,err=run('--pack',broken,'--to',third);assert code==1 and 'missing' in err and not list(third.iterdir())
    shutil.copy(pack/'vendors.bin',broken/'vendors.bin')
    lying=json.loads((broken/'lookout_card.json').read_text());lying['files'][0]['name']='../outside.bin';(broken/'lookout_card.json').write_text(json.dumps(lying))
    code,_,err=run('--pack',broken,'--to',third);assert code==1 and 'does not read' in err and not list(third.iterdir())

    # What a file says of itself.
    assert tool.names_prefixes((pack/'vendors.bin').read_bytes())==3 and tool.names_prefixes(b'LOV1\0\0\0\0') is None and tool.names_prefixes(b'LOV2'+b'\1\0\0\0'+b'\0'*46) is None
    assert tool.holds('lookout_node_1.upd',b'board=1\n')=='not a description' and tool.holds('lookout_node_1.bin',b'nothing')=='not a node image'
    assert tool.signed_by((pack/'lookout_node_1.upd').read_text(),tool.header_point(header)) and not tool.signed_by((pack/'lookout_node_1.upd').read_text(),tool.header_point(otherHeader))
    print('card pack: a pack made, listed, zipped, copied, compared and checked; the file for a handheld\'s flash of the same signing; what is not whole or not signed refused')
finally:
    shutil.rmtree(work,ignore_errors=True)
