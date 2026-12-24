"""Build evidence and section accounting for optional runtime services."""
import hashlib
import json
import re
import subprocess
from pathlib import Path
from check_images import validate_image
from targets import TARGETS,memory_target

ROOT = Path(__file__).resolve().parent.parent


def sha256(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def source_sha256(path):
    """Git enforces LF for sources; editor/platform CRLF is not a code change."""
    return hashlib.sha256(Path(path).read_bytes().replace(b'\r\n', b'\n')).hexdigest()


def section_sizes(compiler, elf):
    tool = Path(compiler).with_name(Path(compiler).name.replace('gcc', 'size'))
    output = subprocess.check_output([str(tool), '-A', '-d', str(elf)], text=True)
    sizes = {}
    for line in output.splitlines():
        row = line.split()
        if len(row) >= 3 and row[0] in ('.text', '.data', '.bss'):
            sizes[row[0]] = int(row[1])
    if '.text' not in sizes:
        raise ValueError('ELF has no executable section size')
    return {name: sizes.get(name, 0) for name in ('.text', '.data', '.bss')}


def noinit_size(compiler, elf):
    tool=Path(compiler).with_name(Path(compiler).name.replace('gcc','size'))
    for line in subprocess.check_output([str(tool),'-A','-d',str(elf)],text=True).splitlines():
        row=line.split()
        if len(row)>=3 and row[0]=='.noinit':return int(row[1])
    return 0


def parse_depfile(text, base=None):
    """Parse a GNU Make depfile produced by gcc -MM / -MMD -MF."""
    joined = re.sub(r'\\\r?\n', ' ', text)
    results, seen = [], set()
    for line in joined.splitlines():
        line = line.strip()
        if not line or line.startswith('#'):
            continue
        sep = re.search(r':(?:\s|$)', line)
        rhs = line[sep.end():] if sep else line
        tokens, current, i = [], [], 0
        while i < len(rhs):
            ch = rhs[i]
            if ch == '\\' and i + 1 < len(rhs) and rhs[i + 1] in (' ', '\t', '#', ':'):
                current.append(rhs[i + 1])
                i += 2
            elif ch == '$' and i + 1 < len(rhs) and rhs[i + 1] == '$':
                current.append('$')
                i += 2
            elif ch in (' ', '\t'):
                if current:
                    tokens.append(''.join(current))
                    current = []
                i += 1
            else:
                current.append(ch)
                i += 1
        if current:
            tokens.append(''.join(current))
        for token in tokens:
            path = Path(token)
            if not path.is_absolute() and base is not None:
                path = Path(base) / path
            resolved = path.resolve()
            if resolved not in seen:
                seen.add(resolved)
                results.append(resolved)
    return results


def compile_extra_flags(source):
    suffix = Path(source).suffix
    if suffix in {'.cpp', '.cc'}:
        return ['-std=c++11', '-fno-exceptions', '-fno-rtti', '-fno-threadsafe-statics', '-fno-use-cxa-atexit']
    if suffix == '.c':
        return ['-std=c11']
    return []


def _sibling_cxx(compiler):
    compiler = Path(compiler)
    return compiler.with_name(compiler.name.replace('gcc', 'g++'))


def discover_dependencies(compiler, flags, sources, project, root=ROOT):
    """Discover exact included files for sources via the compiler preprocessor (-MM)."""
    root_resolved = Path(root).resolve()
    project_resolved = Path(project).resolve()
    discovered, seen = [], set()
    for source in sources:
        source_path = Path(source).resolve()
        if source_path not in seen:
            seen.add(source_path)
            discovered.append(source_path)
        if source_path.suffix not in {'.c', '.S', '.cpp', '.cc'}:
            continue
        cxx = source_path.suffix in {'.cpp', '.cc'}
        cc = _sibling_cxx(compiler) if cxx else Path(compiler)
        extra = compile_extra_flags(source_path)
        cmd = [str(cc), *flags, *extra, '-DFUN_BUILD_ID="pending"', '-MM', '-MT', 'dep', str(source_path)]
        proc = subprocess.run(cmd, capture_output=True, text=True)
        if proc.returncode:
            raise RuntimeError(f'Dependency scan failed for {source_path}:\n{proc.stderr}')
        for dep in parse_depfile(proc.stdout):
            if (dep.is_relative_to(root_resolved) or dep.is_relative_to(project_resolved)) and dep not in seen:
                seen.add(dep)
                discovered.append(dep)
    return discovered


def collect_depfiles(depfiles, project, root=ROOT):
    """Collect exact included files written by -MMD -MF during compilation."""
    root_resolved = Path(root).resolve()
    project_resolved = Path(project).resolve()
    discovered, seen = [], set()
    for depfile in depfiles:
        dep_path = Path(depfile)
        if not dep_path.is_file():
            continue
        for dep in parse_depfile(dep_path.read_text(encoding='utf-8')):
            if (dep.is_relative_to(root_resolved) or dep.is_relative_to(project_resolved)) and dep not in seen:
                seen.add(dep)
                discovered.append(dep)
    return discovered


def input_hashes(chip, project, sources, dependencies=None, root=ROOT):
    root = Path(root).resolve()
    project = Path(project).resolve()
    inputs = {}
    if dependencies is None:
        header_deps = [*sorted(project.rglob('*.h')), *sorted((root / 'esp32fun').rglob('*.h'))]
    else:
        header_deps = list(dependencies)
    all_deps = [*sources, *header_deps,
                root / 'esp32fun/targets' / (chip + '.h'),
                root / 'esp32fun/targets/profiles.json',
                root / 'esp32fun/targets/boot-memory.json',
                root / 'tools/esp32fun.py', root / 'tools/targets.py',
                root / 'tools/runtime_features.py', root / 'tools/toolchains.json', Path(__file__).resolve()]
    for path in all_deps:
        path = Path(path).resolve()
        if path.is_relative_to(root):
            name = path.relative_to(root).as_posix()
        elif path.is_relative_to(project):
            name = 'project/' + path.relative_to(project).as_posix()
        else:
            raise ValueError('Source outside project/runtime roots: ' + str(path))
        inputs[name] = source_sha256(path)
    return inputs


def build_identity(chip, config, inputs, linker, flash_size, ram_boot, compiler, memory_profile='direct', sdr=False):
    version = subprocess.check_output([str(compiler), '--version'], text=True).splitlines()[0]
    record = dict(chip=chip, features=config['enabled'], defines=config['defines'],
                  sources=inputs, linker_sha256=sha256(linker), flash_size=flash_size,
                  ram_boot=ram_boot, compiler_version=version, memory_profile=memory_profile)
    if config.get('lto'):
        record['lto'] = True
    if sdr:
        record['sdr'] = True
    return 'runtime-' + hashlib.sha256(json.dumps(record, sort_keys=True).encode()).hexdigest()[:20]


def write_manifest(out, chip, compiler, project, config, sources, defines, expected_inputs, identity,
                   ram_boot=False, memory_profile='direct', depfiles=None, sdr=False):
    out = Path(out)
    actual_deps = collect_depfiles(depfiles, project) if depfiles is not None else None
    if input_hashes(chip, project, sources, actual_deps) != expected_inputs:
        for name in ('manifest.json', 'firmware.bin', 'firmware.elf'):
            (out / name).unlink(missing_ok=True)
        raise ValueError('Build inputs changed during compilation; rebuild required')
    map_text = (out / 'firmware.map').read_text(encoding='utf-8')
    if re.search(r'\blib(?:phy|pp|net80211|btdm_app|ble_app|btbb|coexist)\.a\b', map_text, re.I):
        raise ValueError('Vendor radio archive linked into standalone runtime image')
    image = validate_image(out / 'firmware.bin', chip, memory_profile, ram_boot, sdr=sdr)
    target = memory_target(chip, ram_boot, memory_profile, sdr=sdr)
    record = dict(schema_version=1, chip=chip, architecture=target['architecture'], build_id=identity,
                  link_time_optimization=bool(config.get('lto')),
                  features=config['enabled'], defines=list(defines),
                  boot='rom-ram' if ram_boot else 'rom-flash',
                  memory_profile=memory_profile,
                  radio_archives_linked=False, hardware_validated=False,
                  boot_time_us=None, image=image,
                  compiler_version=subprocess.check_output([str(compiler), '--version'], text=True).splitlines()[0],
                  sections=section_sizes(compiler, out / 'firmware.elf'),
                  reserved_stack_bytes=target['stack_length'],
                  reserved_noinit_bytes=noinit_size(compiler,out/'firmware.elf'),
                  source_hash_format='sha256-lf', source_sha256=expected_inputs,
                  artifacts_sha256={name: sha256(out / name) for name in
                      ('firmware.bin', 'firmware.elf', 'firmware.map', 'target.ld', 'compile_commands.json')})
    if sdr:
        record['sdr'] = True
    (out / 'manifest.json').write_text(json.dumps(record, indent=2) + '\n', encoding='utf-8')
    return record
