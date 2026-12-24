#!/usr/bin/env python3
"""Small, shell-free build/flash frontend for bare-metal ESP32 firmware."""
import argparse
import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
from targets import TARGETS, DEFAULT_TARGET, TARGET_DIRECTORY, linker_script,memory_target
from runtime_features import resolve_features
from runtime_manifest import build_identity, compile_extra_flags, discover_dependencies, input_hashes, write_manifest

ROOT = Path(__file__).resolve().parent.parent
RUNTIME = ROOT / "esp32fun"


def _compiler_path(found):
    path = Path(found).absolute()
    if os.name == "nt" and path.suffix.lower() == ".exe":
        return path.with_suffix(".exe")
    return path


def find_compiler(explicit=None, chip=DEFAULT_TARGET, cxx=False):
    name = TARGETS[chip]["compiler"].replace("gcc", "g++") if cxx else TARGETS[chip]["compiler"]
    requested = explicit or os.environ.get("ESP32FUN_CC")
    if requested:
        resolved = shutil.which(requested)
        if resolved:
            return _compiler_path(resolved)
        raise RuntimeError(f"Compiler not found: {requested}")
    # Keep the target-specific driver name even when it is a symlink.
    arch = TARGETS[chip]["architecture"]
    version = json.loads((ROOT / "tools" / "toolchains.json").read_text())[arch]["version"]
    package = "xtensa-esp-elf" if arch == "xtensa" else "riscv32-esp-elf"
    idf = Path(os.environ.get("IDF_TOOLS_PATH", Path.home() / ".espressif"))
    roots = (ROOT / ".tools" / f"{arch}-{version}", idf / "tools" / package / version)
    executable = name + (".exe" if os.name == "nt" else "")
    for root in roots:
        found = shutil.which(str(root / package / "bin" / executable))
        if found:
            return _compiler_path(found)

    found = shutil.which(executable)
    if found:
        try:
            banner = subprocess.run([found, "--version"], capture_output=True, timeout=5)
        except (OSError, subprocess.TimeoutExpired):
            pass  # A broken PATH entry should not prevent setup from installing GCC.
        else:
            if banner.returncode == 0 and f"(crosstool-NG {version})".encode() in banner.stdout:
                return _compiler_path(found)
    raise RuntimeError(f"Install {name} with python tools/setup.py --chip {chip}, "
                       "or set ESP32FUN_CC to the compiler path.")


def find_python():
    local = ROOT / ".venv" / ("Scripts/python.exe" if os.name == "nt" else "bin/python")
    if local.is_file():
        return str(local)
    if importlib.util.find_spec("esptool") is not None:
        return sys.executable
    raise RuntimeError("esptool is missing. Run python tools/setup.py first.")


def run(command, **kwargs):
    command = [str(item) for item in command]
    print(subprocess.list2cmdline(command), flush=True)
    subprocess.run(command, check=True, **kwargs)


def sibling_tool(compiler, name):
    return compiler.with_name(compiler.name.replace("gcc", name))


def build(args, project):
    if any(d.partition('=')[0]=='FUN_BUILD_ID' for d in args.define):
        raise ValueError('FUN_BUILD_ID is reserved for the prepared image identity')
    requested = list(getattr(args, 'feature', []))
    entry = {}
    metadata = json.loads((ROOT / 'examples/projects.json').read_text(encoding='utf-8'))
    if project.is_relative_to(ROOT):
        entry = metadata.get(project.relative_to(ROOT).as_posix(), {})
        requested += entry.get('features', [])
        requested += entry.get('features_by_chip', {}).get(args.chip, [])
    sdr = getattr(args, 'sdr', False) or entry.get('sdr', False)
    defines = list(args.define)
    if sdr and not any(d.partition('=')[0] == 'FUN_SDR_RESERVED' for d in defines):
        defines.append('FUN_SDR_RESERVED=1')
    config = resolve_features(args.chip, requested, defines)
    lto = getattr(args, 'lto', False) or entry.get('lto', False)
    if lto:
        config['lto'] = True
    sources = sorted(p for p in project.iterdir() if p.suffix in {".c", ".s", ".S", ".cpp", ".cc"})
    if not sources:
        raise RuntimeError(f"No C or assembly sources in {project}")
    memory_profile=getattr(args,'memory_profile',None) or entry.get('memory_profile_by_chip', {}).get(args.chip, entry.get('memory_profile','direct'))
    target = memory_target(args.chip, getattr(args, 'ram_image', False), memory_profile, sdr=sdr)
    compiler = find_compiler(args.cc, args.chip)
    python = find_python()
    out = output_directory(project, args.chip)
    out.mkdir(exist_ok=True, parents=True)
    # A failed rebuild must never leave a previous image/manifest looking current.
    for name in ('manifest.json', 'firmware.bin', 'firmware.elf'):
        (out / name).unlink(missing_ok=True)
    (out / "target.ld").write_text(linker_script(args.chip, ram_boot=getattr(args, 'ram_image', False), memory_profile=memory_profile, sdr=sdr), encoding="utf-8")
    arch_flags = (["-mlongcalls", "-mtext-section-literals"] if target["architecture"] == "xtensa"
                  else ["-march=rv32imc_zicsr_zifencei", "-mabi=ilp32", "-msmall-data-limit=0"])
    flags = [*arch_flags, "-Os", "-g3",
             "-ffreestanding", "-fno-builtin", "-fno-common", "-fno-pie",
             "-fno-stack-protector", "-ffunction-sections", "-fdata-sections",
             "-fno-unwind-tables", "-fno-asynchronous-unwind-tables",
             "-Wall", "-Wextra", "-Werror",
             "-include", str(TARGET_DIRECTORY / (args.chip + ".h")),
             "-I", str(RUNTIME), "-I", str(project)]
    flags += ["-D" + define for define in config['defines']]
    if lto:
        flags += ['-flto']
    objects, commands, depfiles = [], [], []
    startup = "startup_xtensa.S" if target["architecture"] == "xtensa" else "startup_riscv.S"
    all_sources = [RUNTIME / startup, RUNTIME / "esp32fun.c"] + [RUNTIME / name for name in config['sources']] + sources
    discovered = discover_dependencies(compiler, flags, all_sources, project)
    expected_inputs = input_hashes(args.chip, project, all_sources, discovered)
    identity = build_identity(args.chip, config, expected_inputs, out / 'target.ld',
                              args.flash_size, getattr(args, 'ram_image', False), compiler, memory_profile, sdr=sdr)
    flags += ['-DFUN_BUILD_ID="'+identity+'"']
    for index, source in enumerate(all_sources):
        obj = out / f"{index}_{source.name}.o"
        dep = out / f"{index}_{source.name}.d"
        dep.unlink(missing_ok=True)
        cxx = source.suffix in {".cpp", ".cc"}
        extra = compile_extra_flags(source)
        dep_flags = ["-MMD", "-MF", str(dep), "-MT", "dep"] if source.suffix in {".c", ".S", ".cpp", ".cc"} else []
        cc = sibling_tool(compiler, "g++") if cxx else compiler
        command = [str(cc), *flags, *extra, *dep_flags, "-c", str(source), "-o", str(obj)]
        run(command)
        objects.append(obj)
        if dep_flags:
            depfiles.append(dep)
        commands.append({"directory": str(project), "file": str(source),
                         "arguments": command})
    (out / "compile_commands.json").write_text(json.dumps(commands, indent=2) + "\n")
    elf = out / "firmware.elf"
    run([compiler, *flags, "-nostdlib", "-nostartfiles", "-static",
         *(['-Wl,--no-relax-gp'] if lto and target['architecture']=='riscv' else []),
         "-Wl,--gc-sections,--build-id=none", "-Wl,-Map," + str(out / "firmware.map"),
         "-T", out / "target.ld", *objects, "-lgcc", "-o", elf])
    revision_flags = (['--min-rev-full', str(target['minimum_chip_revision'])]
                      if 'minimum_chip_revision' in target else [])
    run([python, "-m", "esptool", "--chip", args.chip, "elf2image", *revision_flags,
         "--flash_mode", "dio", "--flash_freq", target["flash_frequency"], "--flash_size", args.flash_size,
         "-o", out / "firmware.bin", elf])
    run([sibling_tool(compiler, "size"), elf])
    write_manifest(out, args.chip, compiler, project, config, all_sources,
                   config['defines'], expected_inputs, identity,
                   getattr(args, 'ram_image', False), memory_profile, depfiles=depfiles, sdr=sdr)
    if memory_profile=='boot-app':print(f"Application signing input: {out/'firmware.bin'} (not a direct-ROM flash image)")
    else:print(f"ROM boot image: {out / 'firmware.bin'} (flash at {target['flash_offset']:#x})")


def output_directory(project, chip):
    return project / "build" if chip == DEFAULT_TARGET else project / "build" / chip


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=["build", "flash", "ram", "monitor", "clean", "size", "doctor", "targets"])
    parser.add_argument("--chip", choices=sorted(TARGETS), default=DEFAULT_TARGET)
    parser.add_argument("--project", type=Path,
                        default=Path.cwd() if any((Path.cwd() / name).is_file()
                                                 for name in ("main.c", "main.cpp", "main.cc", "main.S"))
                        else ROOT / "examples" / "blink")
    parser.add_argument("--cc", help="path to the selected ESP GCC compiler")
    parser.add_argument("-D", "--define", action="append", default=[], help="C macro, e.g. LED_PIN=4")
    parser.add_argument('--feature', action='append', default=[], help='Optional runtime service; repeatable, e.g. --feature scheduler')
    parser.add_argument('--sdr', action='store_true', help='Reserve modem banks for raw SDR (automatic for SDR examples)')
    parser.add_argument('--ram-image', action='store_true', help='Reserve ROM-download workspace (S3); automatic for the ram command')
    parser.add_argument('--lto', action='store_true', help='Enable link-time optimization (also selectable by project metadata)')
    parser.add_argument('--memory-profile',choices=['direct','runtime','rtos','boot-selector','boot-app'],default=None,
                        help='Direct ROM image or explicitly separated protected boot SRAM layout')
    parser.add_argument("--port", default=os.environ.get("ESPPORT"), help="e.g. COM5 or /dev/ttyUSB0")
    parser.add_argument("--baud", type=int, default=460800, help="flash baud rate")
    parser.add_argument("--flash-size", choices=["1MB", "2MB", "4MB", "8MB", "16MB"], default="4MB")
    args = parser.parse_args(argv)
    args.ram_image |= args.command == 'ram'
    if args.memory_profile=='boot-app' and args.command in ('flash','ram'):
        parser.error('boot-app is a signing input; direct ROM flash/RAM installation is forbidden')
    if args.command == "targets":
        for name, t in TARGETS.items():
            print(f"{name:10} {t['architecture']:7} offset={t['flash_offset']:#x} hardware=unverified")
        return
    project = args.project.resolve()
    if args.command == "doctor":
        compiler = find_compiler(args.cc, args.chip)
        run([compiler, "--version"])
        run([find_python(), "-m", "esptool", "version"])
        print(f"Target: {args.chip}; firmware uses no ESP-IDF or RTOS.")
        return
    if not project.is_dir():
        parser.error(f"Project directory does not exist: {project}")
    metadata = json.loads((ROOT / "examples/projects.json").read_text(encoding="utf-8"))
    try:
        name = project.relative_to(ROOT).as_posix()
    except ValueError:
        name = None
    args.memory_profile = args.memory_profile or metadata.get(name,{}).get('memory_profile_by_chip', {}).get(args.chip, metadata.get(name,{}).get('memory_profile','direct'))
    args.sdr = args.sdr or metadata.get(name, {}).get("sdr", False)
    if args.memory_profile=='boot-app' and args.command in ('flash','ram'):
        parser.error('boot-app is a signing input; direct ROM flash/RAM installation is forbidden')
    if name in metadata and args.chip not in metadata[name]["chips"]:
        parser.error(f"{name} does not support {args.chip}; declared chips: " + ", ".join(metadata[name]["chips"]))
    if args.command in {"flash", "ram", "monitor"} and not args.port:
        parser.error("Specify --port or set ESPPORT.")
    if args.baud <= 0:
        parser.error("--baud must be positive")
    out = output_directory(project, args.chip)
    if args.command == "clean":
        # Refuse links/junctions; only remove this project's build directory.
        if out.exists():
            if out.is_symlink() or out.resolve() != out.absolute() or not out.resolve().is_relative_to(project):
                raise RuntimeError(f"Refusing to clean redirected build directory: {out}")
            if args.chip == DEFAULT_TARGET:
                # C3 artifacts live at build's top level for compatibility;
                # other targets have independent subdirectories inside it.
                for artifact in out.iterdir():
                    if artifact.is_file() and not artifact.is_symlink():
                        artifact.unlink()
                if not any(out.iterdir()):
                    out.rmdir()
            else:
                shutil.rmtree(out)
        return
    if args.command == "monitor":
        # Request deasserted DTR/RTS; some serial adapters can still glitch on open.
        run([find_python(), "-m", "serial.tools.miniterm", "--dtr", "0", "--rts", "0",
             args.port, "115200"])
        return
    if args.command == "size":
        elf = out / "firmware.elf"
        if not elf.is_file():
            raise RuntimeError("No firmware.elf. Build the project first.")
        run([sibling_tool(find_compiler(args.cc, args.chip), "size"), elf])
        return
    build(args, project)
    if args.command == "flash":
        run([find_python(), "-m", "esptool", "--chip", args.chip, "--port", args.port,
             "--baud", args.baud, "write_flash", hex(TARGETS[args.chip]["flash_offset"]), out / "firmware.bin"])
    elif args.command == "ram":
        run([find_python(), "-m", "esptool", "--chip", args.chip, "--port", args.port,
             "--no-stub", "load_ram", out / "firmware.bin"])


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, ValueError, OSError, subprocess.CalledProcessError) as error:
        print(f"esp32fun: {error}", file=sys.stderr)
        sys.exit(1)
    except KeyboardInterrupt:
        sys.exit(130)
