#!/usr/bin/env python3
"""The handheld's update of itself, read from its source: what a desk cannot run but a slip would break."""
import re
from pathlib import Path
root = Path(__file__).resolve().parents[1]
src = root / 'firmware/ws_c5_35/src'
main = (src / 'main.cpp').read_text()
own = (src / 'self_update_run.h').read_text()

# The program decides when a new image is kept, not the framework at its first breath.
assert 'extern "C" bool verifyRollbackLater() {return true;}' in own
# The start that does only this is one with no scan, no Bluetooth and no node link; its mark is cleared as it is read.
assert re.search(r'boardOnly=selfupdate::takeBootFlag\(\);[^\n]*\n\s*if\(boardOnly\)uploadOnly=true;', main)
assert re.search(r'takeBootFlag\(\) \{[^}]*bootMark=0;', own)
assert 'if(chargeOnly)uploadOnly=updateOnly=boardOnly=false;' in main
assert 'if(!updateOnly && !boardOnly)uploads::step();' in main and 'if(!boardOnly)nodeupdate::step();' in main
# Every restart asked for on the screen keeps an image on trial first.
for name, mark in (('upload_run.h', 'UPLOAD,restart='), ('node_update_run.h', 'NODEUPDATE,restart='), ('charge_mode.h', 'CHARGE,restart=1')):
    text = (src / name).read_text()
    at = text.index(mark)
    assert 'selfupdate::leaving();' in text[at - 120:text.index('ESP.restart();', at)], name
# Not while a recording is on, and nothing starts a look but a tap or the cable's word.
assert 'if(recording)line("recording");' in own
# The trial begins at the very time it is next stepped with.
assert 'trial.begin(now,pending,' in own and 'start(now);movedAt=now;' in own
# The version every image is stamped with, and the update's description says.
import re
assert re.fullmatch(r'\d+\.\d+\.\d+\n?', (root / 'VERSION.txt').read_text()), 'VERSION.txt holds no version'
# One mark in the image, this board's.
assert own.count('"LOOKOUT-BOARD-IMAGE board=2 build="') == 2 and 'sizeof "LOOKOUT-BOARD-IMAGE' in own
# No way past the signature, in any build.
assert '#if' not in own.replace('#ifndef','') and 'return good;' in own
# What it writes first and starts from last: the read back lies between.
body = own[own.index('static void apply('):own.index('static void worker(')]
order = [body.index(x) for x in ('esp_ota_write(', 'esp_ota_end(', 'esp_partition_read(', 'update.verified(', 'esp_ota_set_boot_partition(place)')]
assert order == sorted(order)
print('self-update wiring: all desk tests passed')
