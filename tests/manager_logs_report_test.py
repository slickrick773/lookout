"""tools/ride_report.py over the card the 4.3" board's desk test leaves (tests/manager_logs_test.cpp, run first):
its tables against what that test's made-up nodes said, from build/manager-logs/expected.txt. Made-up names,
locally administered addresses."""
from pathlib import Path
import importlib.util
import io
import re
import sys
sys.dont_write_bytecode=True

root=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('ride_report',root/'tools/ride_report.py')
ride=importlib.util.module_from_spec(spec)
spec.loader.exec_module(ride)

made=root/'build/manager-logs'
want={}
for line in (made/'expected.txt').read_text().splitlines():
    key,value=line.rsplit('=',1);want[key]=int(value)
out=io.StringIO()
ride.report(made/'card',out=out)
text=out.getvalue();lines=text.splitlines()
def has(part):
    assert part in text,(part,text)

# The board's own files were the ones read, and its drive the one reported.
for name in ('lookout_coverage_000.csv','lookout_nodes_000.csv','lookout_channels_000.csv','skateboard_matches_000.csv'):
    has(name)
has('== Drive %03d:'%want['drive'])
has('rows BLE %d, WIFI %d'%(want['ble_rows'],want['wifi_rows']))
# The drive found its stretch of recording in the coverage file, by length alone.
matched=re.search(r"Matched to ([0-9.]+) minutes of recording in the coverage file, (\d+) s from the drive's length\.",text)
assert matched and abs(float(matched.group(1))*60000-want['stretch_ms'])<6000 and int(matched.group(2))<=5,text
assert "NOT THIS DRIVE'S" not in text
has('Recording: %d passes. Nodes live: %d in %d.'%(want['passes'],want['live_nodes'],want['passes']))
has('Card: errors 0, restarts 0, rows dropped 0. Node rows refused for room: 0.')
has('Networks to the phone: lines %d, new to it %d,'%(want['feed_given'],want['feed_new']))
has('Bluetooth to the phone: handed over %d '%want['bt_given'])
has('low mark by the end 80000; external low mark 2900000')
has('signal middle -61 dBm')
has('Told to the owner (warn or alert): %d addresses'%want['matches_told'])
has('marked only: %d.'%want['matches_marked'])

# Each node's line: Node, Build, Delivered, Not delivered, Retries, Per 100, Queue drops, No room, Scan over, Restarts.
nodes=sorted({key.split('.')[1] for key in want if key.startswith('node.')})
assert len(nodes)==4
for node in nodes:
    row=[line.split() for line in lines if line.split()[:1]==[node]]
    assert len(row)==1,(node,text)
    cells=row[0];get=lambda what:want['node.%s.%s'%(node,what)]
    assert cells[1]=='25' and [int(cells[i]) for i in (2,3,4,6,7,8,9)]==[get('delivered'),get('gave_up'),get('retries'),get('dropped'),0,get('scan_over'),get('restarts')],(cells,node)
assert sum(want['node.%s.restarts'%node] for node in nodes)==1

# And the visits by the tool's own groups of channels.
groups=sorted(key[len('visits.'):] for key in want if key.startswith('visits.'))
assert len(groups)>=3
table=lines[next(i for i,line in enumerate(lines) if line.split()[:2]==['Channels','Visits']):]
for group in groups:
    row=[line for line in table if line.strip().startswith(group+' ')]
    assert len(row)==1,(group,text)
    cells=row[0].strip()[len(group):].split()
    assert int(cells[0])==want['visits.'+group] and int(cells[-2])==want['returned.'+group],(group,cells)
print('manager logs report: pass')
