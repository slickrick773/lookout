#!/usr/bin/env python3
"""Pack an image's object files, so that its owner can link it again with a changed Arduino core.

The Arduino core is LGPL 2.1 and is linked into the firmware. Section 6 of that licence asks that whoever gets
the firmware can put a changed core in it. The compiled objects of each image go beside each
release, with the command that links them, so that can be done without building the rest.

    tools/relink_pack.py lookout OUT.zip        after `pio run -e lookout` from a clean commit
    tools/relink_pack.py node OUT.zip           the radio node for the XIAO; node_tdongle for the T-Dongle

It links once more from the finished pack, in an empty folder, and stops unless the image is the same but for
its own fingerprints. Debugging information is taken out of the objects. A home folder's path anywhere in the pack stops it too.
"""
import os, pathlib, re, shlex, shutil, subprocess, sys, tempfile, time, zipfile

HOME = os.path.expanduser('~')
PIO = os.path.join(HOME, '.venvs/pio313/bin/pio')
PACKAGES = os.path.join(HOME, '.platformio/packages')
TOOLS = os.path.join(PACKAGES, 'toolchain-riscv32-esp/bin/riscv32-esp-elf-')
README = """Linking {name} again with a changed Arduino core
{line}

These are the compiled parts of the image {name} of build {build}. The Arduino core for ESP32 in it is free
software under the LGPL 2.1 (its text is in licenses/), and you may change it and link the image again.

You need PlatformIO's packages for {platform}:
the toolchain (riscv32-esp-elf-g++), framework-arduinoespressif32 and framework-arduinoespressif32-libs.

1. Change the core or its libraries under arduino-source/ (github.com/espressif/arduino-esp32, 3.3.12).
2. PACKAGES=/path/to/.platformio/packages sh rebuild.sh
   compiles them again for this board, with the commands the image was built with, into arduino/.
3. PACKAGES=/path/to/.platformio/packages sh link.sh
   makes firmware.elf, and firmware.bin when esptool is installed.
4. Write firmware.bin to the board's first program slot, at 0x10000, and clear the start-up choice at 0xe000
   so the board starts that slot. With esptool and the board in download mode (hold BOOT, tap RST):
     esptool --chip esp32c5 --port PORT write_flash 0x10000 firmware.bin
     esptool --chip esp32c5 --port PORT erase_region 0xe000 0x2000
   The flasher page writes only the image it came with; a rebuilt one goes on this way.

Step 2 compiles every object under arduino/ again: the core, and each of its libraries in the image, those
linked as single objects as well as those in archives. Run without a change, steps 2 and 3 make the image this
pack came with, byte for byte but for the time and day the core says it was compiled at, the fingerprint of
its own ELF file and the checksum at its end. That was tried before this pack was closed.

own/ holds the objects of the program itself and of the other libraries, arduino/ those of the Arduino core.
arduino-source/ holds the source those were built from; its README.txt says what, if anything, was changed.
arduino-source/variants/ holds the board's pins as the core was compiled with them, and arduino-source/build/
the exact versions of the packages (VERSIONS.txt), the board as PlatformIO is told of it, and any header the build
puts in front of every file. The compile commands themselves are rebuild.sh.
You may take the program apart to find faults in such a change, as the LGPL asks.
"""


def rebuild_script(pack, project, built, names, compiles, archives, framework, changed):
    """rebuild.sh and what it needs: the core and its libraries compiled again from arduino-source/.

    Every library under arduino/ is one the build put together from objects it compiled. For each, the compile
    commands the build used are written out with the pack's own paths: the source and headers from
    arduino-source/, the board's pins from arduino-source/variants/, everything else from PlatformIO's packages.
    """
    source = pack / 'arduino-source'
    (source / 'build').mkdir(exist_ok=True)
    project, built = project.resolve(), built.resolve()
    # What the first build called a folder, in the names the compiler writes into objects. PlatformIO's packages
    # it names in full, and the build's path mapping then made the home folder /b. The project's own folders
    # (a library this project changed, the board's pins) it names from the project folder, and no mapping touched those.
    mapped = lambda path: os.path.relpath(path, project) if project in pathlib.Path(path).parents else str(path).replace(HOME, '/b')
    moved = {}                                                    # A folder of the build -> the same folder in the pack.

    def inside(path):
        """Where a source or header folder of the core is in the pack, copying the board's files in on the way."""
        path = pathlib.Path(path)
        for base, kind in ((framework / 'cores', 'cores'), (framework / 'variants', 'variants'), (project / 'variants', 'variants'),
                           (framework / 'libraries', 'libraries'), (project / 'lib', 'libraries')):
            if base in path.parents or base == path:
                rest = path.relative_to(base)
                if not rest.parts:
                    return None
                top = source / kind / rest.parts[0]
                if kind == 'variants' and not top.exists():
                    shutil.copytree(base / rest.parts[0], top, ignore=shutil.ignore_patterns('.DS_Store'))
                if kind == 'libraries' and not top.exists():
                    return None                                  # A library that is not in this image: from the packages.
                moved[base / rest.parts[0]] = pathlib.Path('arduino-source') / kind / rest.parts[0]
                return (pathlib.Path('arduino-source') / kind / rest).as_posix()
        return None

    def word(text):
        """An argument for the script: PlatformIO's packages by the variable, the rest quoted."""
        return '"$PACKAGES"'.join(shlex.quote(part) if part else '' for part in text.split(PACKAGES))

    script = ['#!/bin/sh', '# Compiles the Arduino core and its libraries again from arduino-source/, in place of those under arduino/.',
              '# PACKAGES is the folder of PlatformIO\'s packages. See README.txt. Then: sh link.sh', 'set -e',
              ': "${PACKAGES:?set PACKAGES to the folder of PlatformIO packages}"', 'T="$PACKAGES/toolchain-riscv32-esp/bin"']
    count = 0

    def compile_line(obj, out):
        """The pack's own command for one object of the build, written to `out`, and where its source is."""
        words = compiles.get(obj)
        if not words:
            sys.exit('relink pack: the build did not show how %s was compiled' % obj.name)
        origin = (project / words[-1]).resolve()
        here = inside(origin)
        if not here:
            sys.exit('relink pack: %s is in the core\'s libraries but its source is not in the pack' % origin.name)
        line, i, flags = ['"$T/%s"' % words[0], '-o', shlex.quote(out)], 3, words[3:-1]
        i = 0
        while i < len(flags):
            flag = flags[i]
            if flag == '-MMD' or flag.startswith('-ffile-prefix-map='):
                pass
            elif flag == '-include':
                kept = source / 'build' / pathlib.Path(flags[i + 1]).name
                shutil.copyfile((project / flags[i + 1]).resolve(), kept)
                line += ['-include', shlex.quote(kept.relative_to(pack).as_posix())]
                i += 1
            elif flag.startswith('-I'):
                folder = (project / flag[2:]).resolve()
                there = inside(folder)
                if there:
                    line.append('-I' + shlex.quote(there))
                elif PACKAGES in str(folder):
                    line.append('-I' + word(str(folder)))
                # Any other folder is the program's own: nothing in the core includes from it.
            elif HOME in flag and PACKAGES not in flag:
                sys.exit('relink pack: a compile flag names a folder outside the packages: %s' % flag.replace(HOME, '~'))
            else:
                line.append(word(flag))
            i += 1
        return out, line, here

    def emit(made):
        script.append('mkdir -p ' + ' '.join(sorted({shlex.quote(str(pathlib.Path(o).parent)) for o, _, _ in made})))
        for out, line, here in made:
            # Names of files that the compiler writes into the program (in its own messages) are made what the
            # first build made them, so the image comes out the same. The later of two mappings is the one used.
            maps = ['-ffile-prefix-map="$PACKAGES"=/b/.platformio/packages']
            maps += ['-ffile-prefix-map=%s=%s' % (shlex.quote(str(new)), shlex.quote(mapped(old))) for old, new in sorted(moved.items())]
            script.append(' '.join(line + maps + [shlex.quote(here)]))

    for archive, objects in archives:
        target = names.get(archive)
        if not target or not target.startswith('arduino/'):
            continue
        made = [compile_line(obj, (pathlib.Path('rebuilt') / obj.relative_to(built)).as_posix()) for obj in objects]
        count += len(made)
        emit(made)
        script.append('rm -f %s' % shlex.quote(target))
        script.append('"$T/riscv32-esp-elf-gcc-ar" rc %s %s' % (shlex.quote(target), ' '.join(shlex.quote(o) for o, _, _ in made)))
        script.append('"$T/riscv32-esp-elf-gcc-ranlib" %s' % shlex.quote(target))
    if not count:
        sys.exit('relink pack: the build showed no compile of the core; it was not built from nothing')
    # The core's libraries that the build links object by object, not through an archive: compiled again too,
    # each over the object the pack came with. Left out, the pack's own proof was of the core alone and these
    # went into the second link as they came.
    single = sorted((target, obj) for obj, target in names.items() if target.startswith('arduino/') and target.endswith('.o'))
    if single:
        emit([compile_line(obj, target) for target, obj in single])
    left = sorted(t for t in names.values() if t.startswith('arduino/') and t.endswith('.a') and t not in {names.get(a) for a, _ in archives})
    if left:
        sys.exit('relink pack: under arduino/ and not compiled again by rebuild.sh: %s' % ', '.join(left))
    script.append('echo "the core and its libraries are built again: %d files in archives, %d single objects"' % (count, len(single)))
    (pack / 'rebuild.sh').write_text('\n'.join(script) + '\n')
    for board in sorted((project / 'boards').glob('*.json')) if (project / 'boards').is_dir() else []:
        shutil.copyfile(board, source / 'build' / board.name)       # The board as PlatformIO is told of it.
    return count, len(single)


def main(env, out):
    root = pathlib.Path(__file__).resolve().parents[1]
    project = root / ('firmware/xiao_c5_node' if env.startswith('node') else 'firmware/ws_c5_35')
    git = lambda *a: subprocess.check_output(['git', '-C', str(root), *a], text=True).strip()
    if git('status', '--porcelain', '--untracked-files=no'):
        sys.exit('relink pack: the tree has changes that are not committed')
    built = project / '.pio/build' / env
    # Built from nothing, so that the build shows every command: how each part of the core is compiled, how the
    # libraries are put together, how the image is linked. The same path mapping as a release build has.
    quiet = {**os.environ, 'PLATFORMIO_BUILD_FLAGS': '-ffile-prefix-map=%s=/b' % HOME}
    subprocess.run([PIO, 'run', '-e', env, '-t', 'clean'], cwd=project, text=True, capture_output=True, env=quiet)
    first_from = time.time()
    log = subprocess.run([PIO, 'run', '-e', env, '-v'], cwd=project, text=True, capture_output=True, env=quiet)
    first_to = time.time()
    if log.returncode:
        sys.exit('relink pack: the build failed\n' + log.stdout[-2000:])
    lines = log.stdout.splitlines()
    command = shlex.split(next(l for l in lines if l.startswith('riscv32-esp-elf-g++ -o') and 'firmware.elf' in l))
    image = shlex.split(next(l for l in lines if 'elf2image' in l))
    compiles, archives = {}, []
    for l in lines:
        if l.startswith(('riscv32-esp-elf-g++ -o ', 'riscv32-esp-elf-gcc -o ')) and ' -c ' in l:
            words = shlex.split(l)
            compiles[(project / words[2]).resolve()] = words
        elif l.startswith('riscv32-esp-elf-gcc-ar rc '):
            words = shlex.split(l)
            archives.append(((project / words[2]).resolve(), [(project / w).resolve() for w in words[3:]]))
    platform = re.search(r'^platform = (\S+)', (project / 'platformio.ini').read_text(), re.M).group(1)

    with tempfile.TemporaryDirectory() as held:
        pack = pathlib.Path(held) / 'pack'
        pack.mkdir()
        names, linked, libraries = {}, [], set()

        def place(source):
            """Copy a file of the build into the pack and give the name it has there."""
            source = (project / source).resolve()
            if source in names:
                return names[source]
            inside = source.relative_to(built.resolve()) if built.resolve() in source.parents else pathlib.Path('linked', source.name)
            first = inside.parts[0]
            library = inside.parts[1] if re.fullmatch(r'lib[0-9a-f]{3}', first) and len(inside.parts) > 1 else first
            core = library in ('FrameworkArduino', 'libFrameworkArduino.a') or os.path.isdir(os.path.join(PACKAGES, 'framework-arduinoespressif32/libraries', library))
            if core:
                libraries.add(library)
            target = pathlib.Path('arduino' if core else 'own') / inside
            while (pack / target).exists():
                target = target.with_name('_' + target.name)
            (pack / target).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, pack / target)
            if source.suffix in ('.o', '.a'):
                subprocess.run([TOOLS + 'strip', '--strip-debug', '--enable-deterministic-archives', str(pack / target)], check=True)
            names[source] = target.as_posix()
            return names[source]

        def shared(text):
            """A path in PlatformIO's packages, by the variable link.sh takes."""
            return text.replace(PACKAGES, '$PACKAGES')

        words = command[3:]                          # After the compiler, -o and the image's name.
        i = 0
        while i < len(words):
            word = words[i]
            if word.startswith('-Wl,-Map') or word.startswith('-Wl,--cref'):
                pass
            elif word == '-T' and (project / words[i + 1]).is_file():
                linked += ['-T', place(words[i + 1])]
                i += 1
            elif word.startswith('-L'):
                folder = word[2:] or words[i + 1]
                i += not word[2:]
                where = (project / folder).resolve()
                if PACKAGES in str(where):
                    linked.append('-L' + shared(str(where)))
                else:
                    for item in sorted(where.glob('*')) if where.is_dir() else []:
                        if item.suffix in ('.ld', '.a') and where != built.resolve():
                            place(item)
                            folder_in = pathlib.Path(names[item.resolve()]).parent.as_posix()
                            if '-L' + folder_in not in linked:
                                linked.append('-L' + folder_in)
            elif not word.startswith('-') and (project / word).is_file():
                where = (project / word).resolve()
                linked.append(shared(str(where)) if PACKAGES in str(where) else place(word))
            else:
                linked.append(shared(word))
            i += 1
        (pack / 'link.args').write_text('\n'.join('"%s"' % w.replace('"', '\\"') for w in linked) + '\n')
        flags = image[image.index('elf2image') + 1:image.index('-o')]
        (pack / 'link.sh').write_text(
            '#!/bin/sh\n# PACKAGES is the folder of PlatformIO\'s packages. See README.txt.\nset -e\n'
            ': "${PACKAGES:?set PACKAGES to the folder of PlatformIO packages}"\n'
            'sed "s#[$]PACKAGES#$PACKAGES#g" link.args > link.now\n'
            '"$PACKAGES/toolchain-riscv32-esp/bin/riscv32-esp-elf-g++" -o firmware.elf @link.now\n'
            'if command -v "${ESPTOOL:=esptool}" >/dev/null; then "$ESPTOOL" --chip esp32c5 elf2image %s -o firmware.bin firmware.elf; fi\n'
            % ' '.join(flags))
        name = {'lookout': 'Lookout', 'node': 'Lookout node, XIAO ESP32-C5', 'node_tdongle': 'Lookout node, T-Dongle C5'}.get(env, env)
        title = 'Linking %s again with a changed Arduino core' % name
        (pack / 'README.txt').write_text(README.format(name=name, line='=' * len(title), build=git('rev-parse', '--short=7', 'HEAD').upper(), platform=platform))
        # The source of what is under arduino/, as it was built: the licence asks that it can be had from where the
        # image is had. The core whole, and each of its libraries in the image; one this project changed comes
        # from the project's own copy, with the script that changed it.
        framework = pathlib.Path(PACKAGES) / 'framework-arduinoespressif32'
        source = pack / 'arduino-source'
        skip = shutil.ignore_patterns('examples', '.DS_Store', '*.o', '*.a')
        shutil.copytree(framework / 'cores', source / 'cores', ignore=skip)
        shutil.copyfile(framework / 'package.json', source / 'package.json')
        changed = []
        for library in sorted(libraries - {'FrameworkArduino', 'libFrameworkArduino.a'}):
            ours = project / 'lib' / library
            if ours.is_dir():
                changed.append(library)
            shutil.copytree(ours if ours.is_dir() else framework / 'libraries' / library, source / 'libraries' / library, ignore=skip)
        if changed:
            (source / 'changes').mkdir()
            for script in sorted(project.glob('patch_*.py')):
                shutil.copyfile(script, source / 'changes' / script.name)
        (source / 'README.txt').write_text(
            'The source of the Arduino core for ESP32, %s, and of its libraries in this image, as they were built.\n'
            'It is the package framework-arduinoespressif32 that PlatformIO installs for %s,\n'
            'which is github.com/espressif/arduino-esp32 at that version; examples are left out.\n\n%s'
            % (re.search(r'"version":\s*"([^"]+)"', (framework / 'package.json').read_text()).group(1), platform,
               'Changed for this program: %s. The changed files say so at their top, and changes/ holds the\nscript that makes each change from the published file.\n' % ', '.join(changed)
               if changed else 'Nothing in it was changed for this program.\n'))
        in_archives, single = rebuild_script(pack, project, built, names, compiles, archives, framework, changed)
        versions = []
        for package in ('framework-arduinoespressif32', 'framework-arduinoespressif32-libs', 'toolchain-riscv32-esp'):
            said = (pathlib.Path(PACKAGES) / package / 'package.json').read_text()
            versions.append('%s %s' % (package, re.search(r'"version":\s*"([^"]+)"', said).group(1)))
        (source / 'build' / 'VERSIONS.txt').write_text('What this image was built with:\n\nplatform %s\n%s\n' % (platform, '\n'.join(versions)))
        shutil.copytree(root / 'licenses', pack / 'licenses')
        shutil.copyfile(root / 'CREDITS.md', pack / 'CREDITS.md')

        user = os.path.basename(HOME).encode()
        for path in pack.rglob('*'):
            if path.is_file() and (HOME.encode() in path.read_bytes() or b'/Users/' + user in path.read_bytes()):
                sys.exit('relink pack: a home folder path in %s' % path.relative_to(pack))
        sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
        try:
            import crew_scan                             # No crew name or code as text in anything published.
        except ImportError:
            crew_scan = None                             # The scan is not in the public copy.
        for path in (pack.rglob('*') if crew_scan else ()):
            if path.is_file() and crew_scan.found(path.read_bytes(), path.name):
                sys.exit('relink pack: a crew name or code in %s: %s' % (path.relative_to(pack), ', '.join(crew_scan.found(path.read_bytes(), path.name))))
        tried = pathlib.Path(held) / 'tried'
        shutil.copytree(pack, tried)
        esptool = os.path.join(HOME, '.platformio/penv/bin/esptool')
        done = subprocess.run(['sh', 'link.sh'], cwd=tried, env={**os.environ, 'PACKAGES': PACKAGES, 'ESPTOOL': esptool}, text=True, capture_output=True)
        if done.returncode:
            sys.exit('relink pack: it does not link\n' + (done.stderr or done.stdout)[-3000:])
        new, old = (tried / 'firmware.bin').read_bytes(), (built / 'firmware.bin').read_bytes()
        # The image holds a fingerprint of its ELF file, which had debugging information here and has none there, and
        # ends in a checksum and a hash of the whole. Those 65 bytes may differ, and no others.
        stamps = set(range(0xB0, 0xD0)) | set(range(len(old) - 33, len(old)))
        differ = [i for i, (a, b) in enumerate(zip(new, old)) if a != b and i not in stamps]
        if differ or len(new) != len(old):
            sys.exit('relink pack: the image linked from it differs in %d of %d bytes, the first at 0x%x' % (len(differ), len(old), differ[0] if differ else len(new)))
        # And once more with the core compiled again from the pack's own source, by the pack's own script: what
        # the licence is for. The image must come out the same, so the source, the board's files and the compile
        # commands in the pack are the ones the image was made with.
        # Each object rebuild.sh is to make is taken away first: one it did not make is then missed by the link.
        def sizes(target):
            """The sizes of an object's or an archive's parts, as the toolchain's own `size` gives them."""
            said = subprocess.run([TOOLS + 'size', '-t', str(tried / target)], text=True, capture_output=True).stdout.splitlines()
            return ' '.join(said[-1].split()[:3]) if said else ''

        again_made = [t for t in names.values() if t.startswith('arduino/') and t.endswith(('.o', '.a'))]
        came_with = {t: sizes(t) for t in again_made}
        for target in again_made:
            (tried / target).unlink()
        second_from = time.time()
        again = subprocess.run(['sh', 'rebuild.sh'], cwd=tried, env={**os.environ, 'PACKAGES': PACKAGES}, text=True, capture_output=True)
        second_to = time.time()
        if again.returncode:
            sys.exit('relink pack: the core does not build again from the pack\n' + (again.stderr or again.stdout)[-3000:])
        (tried / 'firmware.bin').unlink()
        done = subprocess.run(['sh', 'link.sh'], cwd=tried, env={**os.environ, 'PACKAGES': PACKAGES, 'ESPTOOL': esptool}, text=True, capture_output=True)
        if done.returncode:
            sys.exit('relink pack: the core built again does not link\n' + (done.stderr or done.stdout)[-3000:])
        new = (tried / 'firmware.bin').read_bytes()
        # The core writes the time and day it was compiled into its start-up report (__TIME__, __DATE__). Compiled
        # again it is another time. Those characters may differ and no others, and only where all of this holds:
        # the first image has there a time or a day that its own build, timed above, would have written; the
        # second has a time or a day in the same form; and that one is from while rebuild.sh ran. Any other
        # text that only looks like a clock is held to the byte like the rest of the image.
        months = 'Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec'.split()

        def written_between(text, since, until):
            if b':' in text:
                hour, minute, second = (int(part) for part in text.split(b':'))
                if hour > 23 or minute > 59 or second > 59:
                    return False
                start = time.localtime(since - 2)
                return (hour * 3600 + minute * 60 + second - (start.tm_hour * 3600 + start.tm_min * 60 + start.tm_sec)) % 86400 <= until - since + 4
            return text.decode() in {'%s %2d %d' % (months[t.tm_mon - 1], t.tm_mday, t.tm_year) for t in (time.localtime(since), time.localtime(until))}

        clock, clocks = set(), 0
        forms = (rb'\d\d:\d\d:\d\d', rb'(?:Jan|Feb|Mar|Apr|May|Jun|Jul|Aug|Sep|Oct|Nov|Dec) [ \d]\d \d{4}')
        for form in forms:
            for found in re.finditer(form + rb'\x00', old):
                was, now = old[found.start():found.end() - 1], new[found.start():found.end() - 1]
                if was != now and new[found.end() - 1:found.end()] == b'\x00' and re.fullmatch(form, now) \
                        and written_between(was, first_from, first_to) and written_between(now, second_from, second_to):
                    clock |= set(range(found.start(), found.end() - 1))
                    clocks += 1
        differ = [i for i, (a, b) in enumerate(zip(new, old)) if a != b and i not in stamps and i not in clock]
        if differ or len(new) != len(old):
            at = differ[0] if differ else min(len(new), len(old))
            other = ['%s (text data bss %s, was %s)' % (t, sizes(t), came_with[t]) for t in sorted(again_made) if sizes(t) != came_with[t]]
            sys.exit('relink pack: with the core built again the image differs in %d of %d bytes, the first at 0x%x\n  was %r\n  now %r\n  compiled to another size: %s'
                     % (len(differ), len(old), at, old[max(0, at - 48):at + 24], new[max(0, at - 48):at + 24], '; '.join(other[:12]) or 'none'))
        with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
            for path in sorted(pack.rglob('*')):
                if path.is_file():
                    info = zipfile.ZipInfo(path.relative_to(pack).as_posix(), (2026, 1, 1, 0, 0, 0))
                    info.compress_type = zipfile.ZIP_DEFLATED
                    info.external_attr = 0o644 << 16
                    z.writestr(info, path.read_bytes())
    print('relink pack: %s, %d files, %.1f MB, links to the same program, as packed and with the core and its libraries built again from their source (%d objects in archives, %d single; %d compile times or days differ and nothing else)'
          % (out, len(zipfile.ZipFile(out).namelist()), os.path.getsize(out) / 1e6, in_archives, single, clocks))


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], os.path.abspath(sys.argv[2]))
