"""Committed, SDK-independent ESP32 target metadata and linker generation."""
import json
from pathlib import Path

TARGET_DIRECTORY = Path(__file__).resolve().parent.parent / "esp32fun" / "targets"
TARGETS = json.loads((TARGET_DIRECTORY / "profiles.json").read_text(encoding="utf-8"))
DEFAULT_TARGET = "esp32c3"


def memory_target(chip, ram_boot=False, memory_profile='direct', sdr=False):
    if sdr and memory_profile != 'direct':
        raise ValueError('SDR memory reservation requires the direct memory profile')
    if memory_profile == 'rtos':
        if chip not in ('esp32', 'esp32s2', 'esp32s3'):
            raise ValueError('The rtos stack profile requires Xtensa')
        t = memory_target(chip, ram_boot, 'direct')
        extra = {'esp32': 0x2000, 'esp32s2': 0x1800, 'esp32s3': 0x1000}[chip]
        if chip != 'esp32':
            # Shared SRAM: move the existing code/data boundary down 4 KiB.
            t['iram_length'] -= extra
        # Classic SRAM2 is independent of instruction SRAM. This explicit
        # profile adds 3ffee000..3ffeffff, above the pinned ROM workspace.
        t['dram'] -= extra
        t['dram_length'] += extra
        return t
    if memory_profile=='runtime':
        if chip=='esp32':
            raise ValueError('The runtime repartition requires shared instruction/data SRAM')
        # Combined services need more code than the small direct-ROM window.
        # Repartition 2 KiB of its existing data reservation as executable
        # SRAM; retain the same upper bound and the full original stack.
        t=memory_target(chip,ram_boot,'direct')
        extra=0x800
        physical_end=t['iram']+t['iram_length']-t['alias']
        overlap=max(0,physical_end+extra-t['dram'])
        if overlap>extra or t['dram_length']<=overlap:
            raise ValueError('Runtime SRAM reservations cannot be repartitioned')
        t['iram_length']+=extra
        t['dram']+=overlap
        t['dram_length']-=overlap
        return t
    t = dict(TARGETS[chip])
    if memory_profile not in ('direct','boot-selector','boot-app'):
        raise ValueError('Unknown memory profile: '+memory_profile)
    if memory_profile!='direct':
        if ram_boot:
            raise ValueError('Protected boot profiles cannot use ROM-download layouts')
        if memory_profile=='boot-app':
            rows=json.loads((TARGET_DIRECTORY/'boot-memory.json').read_text(encoding='utf-8'))['targets']
            t.update(next(r['application'] for r in rows if r['chip']==chip))
        return t
    if sdr and chip == 'esp32':
        # The ADC owns 3ffe8000..3fff7fff, including the usual stack.
        t['dram'] = 0x3ffc0000
        t['stack'] = t['dram'] + t['dram_length']
    if ram_boot and chip == 'esp32s3':
        # Keep RAM-loaded code below the S3 ROM download workspace.
        # Use low SRAM1 and retain the original data and stack windows.
        t['iram'], t['iram_length'] = 0x40378000, 0x10000
    elif sdr and chip == 'esp32s3':
        # Use bank 1 for code. Bank 0 belongs to RX and bank 2 to TX.
        t['iram'] = 0x3fcc0000 + t['alias']
    return t


def linker_script(chip, ram_boot=False, memory_profile='direct', sdr=False):
    t = memory_target(chip, ram_boot, memory_profile, sdr=sdr)
    checks = ""
    if t["alias"] or t["architecture"] == "riscv":
        checks = f'ASSERT(ORIGIN(iram) + LENGTH(iram) - {t["alias"]:#x} <= ORIGIN(dram), "SRAM aliases overlap");'
    rom = "\n".join(f"PROVIDE({symbol} = {address:#x});" for symbol, address in t["rom_symbols"].items())
    # Pinned Xtensa GCC emits .ctors, RISC-V GCC emits .init_array. Neither
    # toolchain has crtbegin/crtend linked here, so both contain plain pointers.
    constructors = ('.ctors' if t['architecture'] == 'xtensa' else '.init_array')
    return f'''/* Generated from committed profiles.json; no SDK required. */
ENTRY(_start)
MEMORY {{
  iram (rx) : ORIGIN = {t['iram']:#x}, LENGTH = {t['iram_length']:#x}
  dram (rw) : ORIGIN = {t['dram']:#x}, LENGTH = {t['dram_length']:#x}
  stack (rw) : ORIGIN = {t['stack']:#x}, LENGTH = {t['stack_length']:#x}
}}
SECTIONS {{
  .text : ALIGN(4) {{
    __fun_text_start = .;
    KEEP(*(.literal.start .text.start))
    *(.literal .literal.* .text .text.*)
    . = ALIGN(4); . += 16;
    __fun_text_end = .;
  }} > iram
  .data : ALIGN(4) {{
    __fun_data_start = .;
    __global_pointer$ = . + 0x800;
    *(.sdata .sdata.* .data .data.* .srodata .srodata.* .rodata .rodata.*)
    . = ALIGN(4);
    __init_array_start = .;
    KEEP(*(SORT_BY_INIT_PRIORITY({constructors}.*))) KEEP(*({constructors}))
    __init_array_end = .;
    . = ALIGN(4);
  }} > dram
  .bss (NOLOAD) : ALIGN(4) {{
    __bss_start = .;
    *(.sbss .sbss.* .bss .bss.* COMMON)
    . = ALIGN(4); __bss_end = .;
  }} > dram
  .noinit (NOLOAD) : ALIGN(4) {{
    __noinit_start = .;
    KEEP(*(.noinit .noinit.*))
    . = ALIGN(4); __noinit_end = .;
  }} > dram
  __stack_bottom = ORIGIN(stack);
  __stack_top = ORIGIN(stack) + LENGTH(stack);
  /DISCARD/ : {{ *(.eh_frame .eh_frame.* .comment .note.GNU-stack) }}
}}
{checks}
ASSERT(__bss_end <= __stack_bottom, "Static data overlaps stack");
ASSERT(__noinit_end <= __stack_bottom, "Retained SRAM overlaps stack");
{rom}
'''
