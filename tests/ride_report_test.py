"""The ride report on a made-up card: made-up names, locally administered addresses."""
from pathlib import Path
import importlib.util
import os,io
import sys
import tempfile
sys.dont_write_bytecode=True

root=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('ride_report',root/'tools/ride_report.py')
ride=importlib.util.module_from_spec(spec)
spec.loader.exec_module(ride)

HEAD='WigleWifi-1.6,appRelease=test\nMAC,SSID,AuthMode,FirstSeen,Channel,Frequency,RSSI,CurrentLatitude,CurrentLongitude,AltitudeMeters,AccuracyMeters,RCOIs,MfgrId,Type\n'
def row(last,name,when,channel,signal,kind='WIFI'):
    return '02:00:00:00:00:%02x,%s,[ESS],2030-01-01 %s,%d,0,%d,0,0,0,0,,,%s\n'%(last,name,when,channel,signal,kind)

with tempfile.TemporaryDirectory(prefix='lookout-ride-report-test-') as temp:
    card=Path(temp)/'card';home=card/'Lookout'
    for folder in ('Drives/Drive 001','Drives/Drive 002','Drives/Drive 003','Logs/Coverage','Logs/Nodes','Logs/Channels'):
        (home/folder).mkdir(parents=True)
    # Drive 001 is before the phone's log began. Drive 002: four networks in 100 s, one of
    # them heard twice and stronger on another channel. Drive 003: two in 200 s, one again.
    (home/'Drives/Drive 001/Sightings.csv').write_text(HEAD+row(0x90,'OLDNET','08:00:00',6,-60)+row(0x91,'OLDNET2','08:01:00',6,-60))
    (home/'Drives/Drive 002/Sightings.csv').write_text(HEAD
        +row(1,'TESTNET-A','10:00:00',1,-70)+row(2,'TESTNET-B','10:00:10',6,-70)+row(3,'TESTNET-C','10:00:20',36,-70)
        +row(4,'TESTNET-D','10:00:30',100,-80)+row(4,'TESTNET-D','10:01:40',36,-60)
        +row(0x50,'TESTTAG','10:00:40',0,-50,'BLE')+row(0x50,'TESTTAG','10:00:50',0,-48,'BLE')+row(0x52,'TESTTAG-C','10:00:45',0,-50,'BLE')+'not,a,whole,row\n')
    (home/'Drives/Drive 003/Sightings.csv').write_text(HEAD+row(1,'TESTNET-A','11:00:00',11,-50)+row(5,'TESTNET-E','11:03:20',149,-70))
    phone=Path(temp)/'phone.csv'
    # The phone's Bluetooth rows have no channel. One address is Lookout's too, one the phone's alone.
    def tag(last,when):return '02:00:00:00:00:%02x,TESTTAG,,2030-01-01 %s,,,-60,0,0,0,0,,76,BLE\n'%(last,when)
    phone.write_text(HEAD+row(2,'TESTNET-B','10:00:05',6,-75)+row(6,'TESTNET-F','10:00:15',11,-75)+tag(0x50,'10:00:41')+tag(0x51,'10:00:42')
        +row(5,'TESTNET-E','11:01:00',149,-75)+row(7,'TESTNET-G','12:00:00',1,-75))
    # Uptime, not the time of day: a 200 s stretch, a gap, then a 100 s one. The drives are
    # matched to them by length, so the order here is the other way round on purpose.
    cover='uptime_ms,live_nodes,recording,rec_errors_total,rec_restarts_total,rec_dropped_rows_total,node_no_room_total,feed_over_total,phone_connected,gps_fix,bt_feed_given_total,bt_feed_over_total,bt_feed_stale_total,bt_feed_conn_total,bt_feed_long_total,bt_feed_waiting,feed_given_total,feed_new_total,feed_stale_total,feed_over_new_total,feed_replaced_total\n'
    cover+=''.join('%d,2,1,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0\n'%ms for ms in (1000,101000,201000))
    cover+='300000,2,0,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0\n'
    # The Bluetooth feed in the 100 s stretch: totals that began before it, and the most waiting in the middle.
    cover+=''.join('%d,%s,1,%d,0,0,0,%d,0,1,%s,%s\n'%(ms,live,errors,over,bt,net) for ms,live,errors,over,bt,net in (
        (400000,2,0,10,'100,2,1,60,5,3','1000,600,5,1,2'),(450000,1,0,30,'160,2,4,90,9,40','1800,900,5,1,9'),(500000,2,3,50,'250,9,4,150,11,7','3000,1500,9,4,20')))
    (home/'Logs/Coverage/lookout_coverage_001.csv').write_text('uptime_ms,recording\n1,0\n')
    (home/'Logs/Coverage/lookout_coverage_002.csv').write_text(cover)
    nodes='uptime_ms,node,build,delivered_total,gave_up_total,retries_total,dropped_total,rows_no_room_total,restarts_seen,scan_over_total\n'
    # In the 100 s stretch node AAAAAA restarts: its totals fall and are counted from nought.
    nodes+='400000,AAAAAA,8,100,1,10,0,0,0,5\n450000,AAAAAA,8,150,1,20,0,0,0,9\n500000,AAAAAA,8,30,0,5,0,0,1,2\n'
    nodes+='400000,BBBBBB,7,10,0,0,0,0,0,\n500000,BBBBBB,7,60,2,5,0,0,0,\n'
    nodes+='1000,AAAAAA,8,0,0,0,0,0,0,0\n201000,AAAAAA,8,40,0,4,0,0,0,0\n'
    (home/'Logs/Nodes/lookout_nodes_001.csv').write_text(nodes)
    chans='uptime_ms,node,channel,scan_attempts_total,aps_returned_total\n'
    chans+='400000,AAAAAA,1,0,0\n500000,AAAAAA,1,10,40\n400000,AAAAAA,3,0,0\n500000,AAAAAA,3,30,15\n400000,BBBBBB,36,5,5\n500000,BBBBBB,36,65,125\n'
    (home/'Logs/Channels/lookout_channels_001.csv').write_text(chans)

    out=io.StringIO();ride.report(card,phone=phone,out=out);text=out.getvalue()
    for secret in ('TESTNET','TESTTAG','OLDNET','02:00:00'):assert secret not in text,secret      # Counts only.
    assert 'Drive 001' not in text and 'Drive 002' in text and 'Drive 003' in text               # Only the drives the phone's log covers.
    two,three,together=text.split('== Drive 002')[1].split('== Drive 003')[0],text.split('== Drive 003')[1].split('== All')[0],text.split('== All 2 drives together')[1]
    def figures(part,label):
        for line in part.splitlines():
            if line.strip().startswith(label):return line.strip()[len(label):].split()
        raise AssertionError(label)
    assert 'bad rows 1' in two and 'BLE 3, WIFI 5' in two and 'BLE 2, WIFI 2' in two
    assert 'Bluetooth addresses: Lookout 2, phone 2. In both 1, only Lookout 1, only the phone 1.' in two and 'held 50 % of Lookout' in two
    assert 'handed over 150 (connectable 90, names over 12 characters 6), turned away for room 7, dropped unheard 3, most waiting 40.' in two
    # The networks' feed: what found the waiting batch full, and of that the new ones lost and the ones that took a repeat's place.
    assert "Networks to the phone: lines 2000, new to it 900, dropped untaken after a minute 4, found the waiting batch full 40 (new ones turned away 3, took a repeat's place 18)." in two
    assert figures(two,'All')==['4','2']
    assert figures(two,'5 GHz 100-144')==['0','0'] and figures(two,'5 GHz 36-48')==['2','0']     # Counted where it was strongest, once.
    assert figures(two,'2.4 GHz channel 11')==['0','1']
    assert 'In both 1, only Lookout 3, only the phone 1, either 5.' in two and '+100 %' in two
    assert 'Matched to 1.7 minutes' in two and '0 s from' in two and 'NOT THIS' not in two
    assert 'Nodes live: 1 in 1, 2 in 2.' in two and 'errors 3' in two
    assert figures(two,'AAAAAA')==['8','80','0','15','19','0','0','6','1']                        # 50 and then 30 after the restart.
    assert figures(two,'BBBBBB')==['7','50','2','5','10','0','0','-','0']                         # A build 7 node does not say.
    assert figures(two,'all')[:3]==['130','2','20']
    assert figures(two.split('Channels')[1],'2.4 GHz channel 1')==['10','10.0','%','40','4.00']
    assert figures(two.split('Channels')[1],'2.4 GHz other')==['30','30.0','%','15','0.50']
    assert figures(two.split('Channels')[1],'5 GHz 36-48')==['60','60.0','%','120','2.00']
    assert figures(three,'All')==['2','1'] and 'Matched to 3.3 minutes' in three and 'errors 0' in three
    assert 'Bluetooth addresses: Lookout 0, phone 0.' in three and 'held' not in three and 'handed over 0 ' in three
    # The phone's whole log: TESTNET-E is in it for both drives, at Drive 003's time only.
    assert "whatever the time: 1 of Lookout's 4 networks, 1 of its 2 Bluetooth addresses." in two
    assert "whatever the time: 1 of Lookout's 2 networks, 0 of its 0 Bluetooth addresses." in three
    assert 'Bluetooth addresses: Lookout 2, phone 2. In both 1,' in together
    assert figures(three,'AAAAAA')==['8','40','0','4','10','0','0','0','0']
    assert figures(together,'2.4 GHz channel 1')==['0','0'] and figures(together,'2.4 GHz channel 11')==['1','1']   # Strongest over both drives.
    assert figures(together,'All')==['5','3'] and 'In both 2, only Lookout 3, only the phone 1, either 6.' in together
    assert 'Phone rows outside every drive\'s time: 1 ' in text
    # After DELETE OLD LOGS the numbers begin again below the file that was open then: the date says which is newest, and the report says so.
    stale=home/'Logs/Channels/lookout_channels_047.csv';stale.write_text(chans.replace(',10,40',',999,40'));os.utime(stale,(1,1))
    out=io.StringIO();ride.report(card,wanted=[2],phone=phone,out=out);text2=out.getvalue()
    assert 'channels file: lookout_channels_001.csv' in text2 and 'taken by its date; lookout_channels_047.csv has a higher number' in text2,text2
    out=io.StringIO();ride.report(card,wanted=[2],channels=stale,out=out);assert 'channels file: lookout_channels_047.csv' in out.getvalue() and 'taken by its date' not in out.getvalue()
    os.utime(stale,(2**31,2**31));out=io.StringIO();ride.report(card,wanted=[2],out=out);assert 'channels file: lookout_channels_047.csv' in out.getvalue() and 'taken by its date' not in out.getvalue()
    stale.unlink()
    # Named drives, no phone; each channel on its own; and a drive that is not there.
    out=io.StringIO();ride.report(home,wanted=[2],each=True,out=out);alone=out.getvalue()
    assert 'Phone' not in alone.split('Matched')[0] and figures(alone.split('Channel ')[1],'36')==['60','60.0','%','120','2.00']
    out=io.StringIO();ride.report(card,out=out);assert 'Drive 003' in out.getvalue() and 'Drive 002' not in out.getvalue()   # The last one.
    try:ride.report(card,wanted=[9],out=io.StringIO());raise AssertionError('a missing drive passed')
    except ValueError:pass
    # A coverage file whose recording is not this drive's length is called out.
    wrong=Path(temp)/'wrong.csv';wrong.write_text('uptime_ms,recording\n0,1\n900000,1\n')
    out=io.StringIO();ride.report(card,wanted=[2],coverage=wrong,out=out);assert 'NOT THIS DRIVE' in out.getvalue()
    assert 'Bluetooth addresses: Lookout 2.' in out.getvalue() and 'Bluetooth to the phone' not in out.getvalue()   # No phone's log; a coverage file from before the feed's columns.
    # Memory and the phone's link, in a coverage file that has them; the older ones above say nothing of either.
    assert 'Memory:' not in text and 'Phone link:' not in text
    link=Path(temp)/'link.csv';link.write_text('uptime_ms,recording,internal_free,internal_low,psram_low,phone_dbm,phone_held_total,phone_retries_total\n'
        '0,1,22300,14380,2300000,0,10,2\n50000,1,17200,11596,2300000,-88,700,90\n100000,1,22000,11596,2250000,-61,1310,262\n')
    out=io.StringIO();ride.report(card,wanted=[2],coverage=link,out=out)
    assert 'Memory: internal least free at a pass 17200 bytes, low mark by the end 11596; external low mark 2250000.' in out.getvalue()
    assert 'Phone link: signal middle -61 dBm, weakest -88, known at 2 of 3 passes; passes held for memory 1300, lines sent again 260.' in out.getvalue()
    # What another tool raised, one address a line: heard and told, heard and never logged, not
    # heard at all, and one whose strongest row in the match logs is the one that counts.
    (home/'Logs/Alerts').mkdir()
    head='ms,radio,list,tier,address,name,channel_or_maker,dbm,lat,lon\n'
    (home/'Logs/Alerts/skateboard_matches_001.csv').write_text(head+'5,BLE,TESTLIST,WARN,02:00:00:00:00:50,TESTTAG,76,-50,,\n5,WIFI,TESTLIST,ALERT,02:00:00:00:00:02,TESTNET-B,6,-70,,\n')
    (home/'Logs/Alerts/skateboard_matches_002.csv').write_text(head+'9,WIFI,TESTLIST,CORROBORATE,02:00:00:00:00:02,TESTNET-B,6,-70,,\n')
    raised=Path(temp)/'raised.txt'
    raised.write_text('a note, no address\n02:00:00:00:00:50 glasses\n02-00-00-00-00-52\n02:00:00:00:00:60\n  02:00:00:00:00:02\n')
    out=io.StringIO();ride.report(card,wanted=[2],phone=phone,flagged=raised,out=out);text=out.getvalue();part=text.split('== Raised by another tool: 4 addresses')[1]
    for secret in ('TESTNET','TESTTAG','TESTLIST','02:00:00','02-00','glasses'):assert secret not in text,secret
    assert figures(part,'2 ')==['Bluetooth','warn','yes'] and figures(part,'3 ')==['Bluetooth','-','no']
    assert figures(part,'4 ')==['not','heard','-','no'] and figures(part,'5 ')==['Wi-Fi','alert','yes']
    assert 'Heard 3 of 4; in a match log 2, of them told to the owner (warn or alert) 2.' in part
    assert 'Heard and not logged: 1 (the list did not match them).' in part
    # Matches in the drive's stretch, by the list's labels: rows, addresses, and how many told a
    # minute. A row before the stretch is not counted; an address warned and later marked is told.
    assert 'Matches: none in this stretch.' in text and 'matches file: skateboard_matches_002.csv' in text
    rows=[(100,'WIFI','TESTCAM','ALERT',0x70),(400000,'WIFI','TESTCAM','ALERT',0x70),(410000,'WIFI','TESTCAM','ALERT',0x70),(420000,'WIFI','TESTCAM','ALERT',0x71),
          (430000,'BLE','TESTTOY','WARN',0x72),(440000,'BLE','TESTTOY','CORROBORATE',0x72),(450000,'BLE','TESTTOY','CORROBORATE',0x73),(460000,'BLE','TESTMARK','CORROBORATE',0x74)]
    (home/'Logs/Alerts/skateboard_matches_003.csv').write_text(head+''.join('%d,%s,%s,%s,02:00:00:00:00:%02X,TESTNAME,6,-70,,\n'%row for row in rows))
    out=io.StringIO();ride.report(card,wanted=[2],out=out);text=out.getvalue();part=text.split("Matches, by the list's own labels:")[1].split('Nodes live')[0]
    for secret in ('TESTNAME','02:00:00'):assert secret not in text,secret
    lines=[line.split() for line in part.splitlines() if line.strip()]
    assert lines[1]==['TESTCAM','WIFI','alert','3','2'] and lines[2]==['TESTTOY','BLE','warn','1','1']
    assert lines[3:5]==[['TESTTOY','BLE','corroborate','2','2'],['TESTMARK','BLE','corroborate','1','1']]
    assert 'Told to the owner (warn or alert): 3 addresses, 1.8 a minute; marked only: 2.' in part
    out=io.StringIO();ride.report(card,wanted=[2],matches=home/'Logs/Alerts/skateboard_matches_001.csv',out=out);assert 'Matches: none in this stretch.' in out.getvalue()
    # Names heard both open and locked: how many, how many by one maker, how many open from two addresses within ten minutes.
    def net(address,name,when,auth):return '%s,%s,%s,2030-01-02 %s,6,0,-60,0,0,0,0,,,WIFI\n'%(address,name,auth,when)
    lock,free='[WPA2-PSK-CCMP][ESS]','[ESS]';a,b='02:00:5e:00:00:%02x','06:00:5e:00:00:%02x'
    names=HEAD+net(a%1,'TESTPAIR','10:00:00',free)+net(b%1,'TESTPAIR','10:20:00',lock)                                   # Two makers', heard apart.
    names+=net(a%2,'TESTMAKER','10:00:00',free)+net(a%3,'TESTMAKER','10:00:01',lock)+net(b%2,'TESTMAKER','10:00:02',lock)   # One of its locked ones is the open one's maker's.
    names+=net(a%4,'TESTTOWN','10:00:00',free)+net(a%5,'TESTTOWN','10:09:59',free)+net(b%4,'TESTTOWN','10:00:01','[WEP][ESS]')              # Two open within ten minutes.
    names+=net(a%6,'TESTLATE','10:00:00',free)+net(a%7,'TESTLATE','10:10:00',free)+net(b%6,'TESTLATE','10:00:01','[WPA3-SAE][ESS]')        # Ten minutes apart: not shared.
    names+=net(a%8,'TESTBOTH','10:00:00',free)+net(a%9,'TESTBOTH','10:01:00',free)+net(a%10,'TESTBOTH','10:00:01',lock)                   # One maker's, and shared: counted in each.
    names+=net(a%11,'TESTSELF','10:00:00',free)+net(a%11,'TESTSELF','10:01:00',lock)                                     # One address both ways is not two networks.
    names+=net(a%12,'','10:00:00',free)+net(b%12,'','10:00:01',lock)+net(a%13,'TESTOPEN','10:00:00',free)+net(b%14,'TESTLOCK','10:00:00',lock)
    # A damaged address, open or locked, is no network of a name, and does not stop the report.
    for spoiled in ('02:00:5e:0','zz:00:5e:00:00:20','','02:00:5e:00:00:20:21'):names+=net(spoiled,'TESTSPOILED','10:00:00',free)+net(b%15,'TESTSPOILED','10:00:01',lock)+net(a%16,'TESTTORN','10:00:00',free)+net(spoiled,'TESTTORN','10:00:01',lock)
    assert ride.same_maker('02:00:5e','00:00:5e') and not ride.same_maker('02:00:5e','06:00:5e') and not ride.same_maker('02:00:5e','02:01:5e')   # Prefixes alone.
    (home/'Drives/Drive 004').mkdir();(home/'Drives/Drive 004/Sightings.csv').write_text(names)
    out=io.StringIO();ride.report(card,wanted=[4],out=out);text=out.getvalue()
    assert 'Network names heard both open and locked: 5; of them by the same maker 2, open from two addresses within ten minutes 2.' in text
    for secret in ('TEST','00:5e'):assert secret not in text,secret
    # Drives together: a name open in one and locked in another is heard both ways.
    (home/'Drives/Drive 005').mkdir();(home/'Drives/Drive 005/Sightings.csv').write_text(HEAD+net(b%13,'TESTOPEN','11:00:00',lock))
    out=io.StringIO();ride.report(card,wanted=[4,5],out=out);text=out.getvalue().split('== All 2 drives together')
    assert 'both open and locked: 0;' in text[0] and 'both open and locked: 6; of them by the same maker 2,' in text[1]
print('ride report: counts only; drives chosen by the phone\'s time, matched to recordings by length; restarts counted from nought')
