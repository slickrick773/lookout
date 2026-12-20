import serial, time, select, re, json, statistics
from contextlib import ExitStack
from collections import defaultdict
import argparse
parser = argparse.ArgumentParser(description='Compare ordinary and fixed staggered fleet assignments')
for role in ('A', 'C', 'D', 'E', 'F'):
    parser.add_argument('--' + role, required=True, metavar='PORT')
parser.add_argument('--output', required=True, help='New aggregate JSON-lines output file')
args = parser.parse_args()
roles = {role: getattr(args, role) for role in ('A', 'C', 'D', 'E', 'F')}
if len(set(roles.values())) != 5:
    parser.error('Each role requires its own port')
if not __debug__:
    parser.error('Run with Python assertions enabled for capture validation')
nodes = ('A', 'C', 'D')
channels = set(range(2, 14)) | {36, 40, 44, 48, 52, 56, 60, 64, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144, 149, 153, 157, 161, 165}

def fields(line):
    return {k: int(v) for k, v in re.findall('(\\w+)=(-?\\d+)', line)}
with ExitStack() as stack:
    ports = {role: stack.enter_context(serial.Serial(port, 115200, timeout=0, exclusive=True)) for role, port in roles.items()}
    role_by_port = {v: k for k, v in ports.items()}
    buffers = {k: b'' for k in ports}
    logs = stack.enter_context(open(args.output, 'x', encoding='utf-8'))
    print(logs.name, flush=True)

    def lines(seconds):
        limit = time.monotonic() + seconds
        while time.monotonic() < limit:
            for port in select.select(list(role_by_port), [], [], 0.03)[0]:
                now = time.monotonic()
                role = role_by_port[port]
                buffers[role] += port.read(16000)
                while b'\n' in buffers[role]:
                    raw, buffers[role] = buffers[role].split(b'\n', 1)
                    yield (now, role, raw.decode(errors='replace').strip())

    def control(expected_role, cmd, prefix):
        ports[expected_role].write((cmd + '\n').encode())
        for timestamp, role, line in lines(9):
            if role == expected_role and line.startswith(prefix):
                return
        raise RuntimeError('no acknowledgement ' + expected_role + ' ' + cmd)
    try:
        control('C', 'MODE,0', 'MODE,0')
        for trial, mode in enumerate('ABBA', 1):
            selector_channel = 6 if mode == 'A' else 165
            control('E', '6' if mode == 'A' else 't', 'WIFI_BENCH,started=1,channel=' + str(selector_channel) + ',')
            for _ in lines(23):
                pass
            ports['E'].write(b'0')
            seen = defaultdict(set)
            ready = set()
            for timestamp, role, line in lines(16):
                if role in nodes and line.startswith('VISIT,'):
                    _, seq, started_ms, ch, ok = line.split(',')
                    assert int(ok) == 1
                    seen[role].add(int(ch))
                if role in 'EF' and line.startswith('PULSE,') and (fields(line).get('ready') == 1):
                    ready.add(role)
            owner = [sum((k in seen[role] for role in nodes)) for k in [6, 9]]
            assert set.union(*(seen[role] for role in nodes)) == channels and owner == ([1, 1] if mode == 'A' else [3, 3]) and all((len(x) in range(12, 16) for x in seen.values())) and (len(ready) == 2), (seen, owner, ready)
            run = int(time.time())
            print('armed', trial, mode, flush=True)
            for role in nodes:
                control(role, 'START,' + str(run), 'NR1,1,' + str(run) + ',2,')
            visits = defaultdict(list)
            pulse = {}
            start = {}
            end = {}
            mask = {}

            def record(timestamp, role, line):
                if role in nodes and line.startswith('VISIT,'):
                    _, seq, started_ms, ch, ok = line.split(',')
                    assert int(ok) == 1
                    visits[role].append((int(seq), int(started_ms) / 1000, int(ch), timestamp))
            for timestamp, role, line in lines(7):
                record(timestamp, role, line)
            for role in 'EF':
                ports[role].write(b'l')
            for timestamp, role, line in lines(135):
                record(timestamp, role, line)
                if role in 'EF':
                    v = fields(line)
                    if v.get('error') or v.get('start_failed'):
                        raise RuntimeError('TX error')
                    if v.get('started') and v.get('channel') == {'E': 6, 'F': 9}[role]:
                        start[role] = timestamp
                    if role in start and line.startswith('PULSE,'):
                        pulse[role] = v['offered']
                    if role in start and v.get('live') == 0 and (v.get('elapsed_ms', 0) >= 120000):
                        end[role] = timestamp
                    if len(end) == 2:
                        break
            assert len(start) == len(end) == 2 and all((pulse.get(role) == 2 ** 20 - 1 for role in 'EF'))
            for timestamp, role, line in lines(7):
                record(timestamp, role, line)
            for role in nodes:
                ports[role].write(('FREEZE,' + str(run) + '\n').encode())
            for timestamp, role, line in lines(8):
                if role in nodes and line.startswith('NR1,1,' + str(run) + ',3,'):
                    mask[role] = list(map(int, line.split(',')[4:6]))
                if len(mask) == 3:
                    break
            assert len(mask) == 3
            merged = defaultdict(list)
            offsets = {}
            losses = {}
            for role in nodes:
                stream = visits[role]
                losses[role] = sum((following[0] - previous[0] - 1 for previous, following in zip(stream, stream[1:])))
                assert losses[role] == 0, (role, losses)
                # Align each node clock using adjacent visits. The median discounts report breaks.
                deltas = [previous[3] - following[1] for previous, following in zip(stream, stream[1:])]
                offset = statistics.median(deltas)
                offsets[role] = [offset, statistics.median((abs(x - offset) for x in deltas))]
                for _, stamp, ch, _ in stream:
                    merged[ch].append(stamp + offset)
            gaps = {}
            for ch, starts in merged.items():
                starts.sort()
                window_start = min(start.values())
                window_end = max(start.values()) + 120
                assert starts[0] <= window_start and starts[-1] >= window_end, (ch, window_start - starts[0], starts[-1] - window_end)
                gaps[ch] = round(max((following - previous for previous, following in zip(starts, starts[1:]) if following >= window_start and previous <= window_end)), 3)
            assert set(gaps) == channels
            catches = [(mask['A'][i] | mask['C'][i] | mask['D'][i]).bit_count() for i in range(2)]
            row = dict(trial=trial, mode=mode, catches=catches, masks=mask, gaps=gaps, offsets=offsets, accepted=[20, 20], losses=losses, assignments={role: sorted(x) for role, x in seen.items()})
            print(json.dumps(row), file=logs, flush=True)
            print('finished', trial, mode, catches, gaps[6], gaps[9], max((v for k, v in gaps.items() if k not in (6, 9))), flush=True)
    finally:
        for role in 'EF':
            ports[role].write(b'0')
        ports['E'].write(b'6')
        for _ in lines(15):
            pass
        ports['E'].write(b'0')
