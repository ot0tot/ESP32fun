"""Optional runtime configuration; no compiler, device or network access."""
from pathlib import Path
from targets import TARGETS

ROOT = Path(__file__).resolve().parent.parent
FEATURES = {
    'interrupts': ('FUN_USE_INTERRUPTS', (), ('fun_interrupts.c', 'interrupt_riscv.S')),
    'time': ('FUN_USE_TIME', ('interrupts',), ('fun_time.c',)),
    'events': ('FUN_USE_EVENTS', (), ('fun_events.c',)),
    'scheduler': ('FUN_USE_SCHEDULER', ('events',), ('fun_scheduler.c',)),
    'flash': ('FUN_USE_FLASH', (), ('fun_flash.c','fun_flash_native.c','fun_flash_layouts.c')),
    'settings': ('FUN_USE_SETTINGS', ('flash',), ('fun_settings.c',)),
    'littlefs': ('FUN_USE_LITTLEFS', ('flash',), ('fun_littlefs.c','fun_littlefs_strings.c',
        'third_party/littlefs/lfs.c','third_party/littlefs/lfs_util.c')),
    'boot_image': ('FUN_USE_BOOT_IMAGE', (), ('fun_boot_image.c',
        'third_party/monocypher/monocypher.c','third_party/monocypher/monocypher-ed25519.c')),
    'boot_metadata': ('FUN_USE_BOOT_METADATA', (), ('fun_boot_metadata.c',)),
    'boot_manager': ('FUN_USE_BOOT_MANAGER', ('boot_image', 'boot_metadata'), ('fun_boot_manager.c',)),
    'boot_update': ('FUN_USE_BOOT_UPDATE', ('boot_manager',), ('fun_boot_update.c','fun_boot_handoff.c','fun_flash_layouts.c','fun_ota.c')),
    'boot_selector': ('FUN_USE_BOOT_SELECTOR', ('boot_update', 'flash', 'watchdog_boot'), ('fun_boot_selector.c','fun_boot_sram.c')),
    'freertos': ('FUN_USE_FREERTOS', ('interrupts', 'time', 'events'), ('fun_freertos.c',)),
    'watchdog': ('FUN_USE_WATCHDOG', (), ('fun_watchdog.c','fun_watchdog_native.c','fun_crash.c')),
    'watchdog_boot': ('FUN_USE_WATCHDOG_BOOT', ('watchdog',), ('fun_watchdog_boot.c',)),
    'multicore': ('FUN_USE_MULTICORE', ('interrupts', 'events', 'watchdog'), ('fun_multicore.c',)),
}

TARGET_SOURCES = {
    ('freertos','esp32'): ('fun_freertos.c','freertos_xtensa.S'),
    ('freertos','esp32s2'): ('fun_freertos.c','freertos_xtensa.S'),
    ('freertos','esp32s3'): ('fun_freertos.c','freertos_xtensa.S'),
    ('interrupts','esp32s3'): ('fun_interrupts_xtensa.c','interrupt_xtensa_s3.S'),
    ('interrupts','esp32'): ('fun_interrupts_xtensa.c','interrupt_xtensa_legacy.S'),
    ('interrupts','esp32s2'): ('fun_interrupts_xtensa.c','interrupt_xtensa_legacy.S'),
    ('interrupts','esp32c5'): ('fun_interrupts_clic.c','interrupt_clic.S'),
    ('interrupts','esp32p4'): ('fun_interrupts_clic.c','interrupt_clic.S'),
}


def feature_sources(name,chip):
    return TARGET_SOURCES.get((name,chip),FEATURES[name][2])


def resolve_features(chip, requested=(), defines=()):
    """Resolve dependencies, reject conflicts and unavailable targets.

    Explicit -D FUN_USE_*=0 prohibits dependency auto-enabling. No disabled
    feature is compiled or enabled merely because a registry entry exists.
    """
    if chip not in TARGETS:
        raise ValueError('Unknown runtime target: ' + chip)
    wanted, disabled, supplied = set(requested), set(), {}
    macros = {value[0]: name for name, value in FEATURES.items()}
    ordinary = []
    for definition in defines:
        macro, separator, value = definition.partition('=')
        if macro not in macros:
            if macro.startswith('FUN_USE_'):
                raise ValueError('Unknown runtime switch: ' + macro)
            ordinary.append(definition)
            continue
        value = value if separator else '1'
        if value not in ('0', '1'):
            raise ValueError(macro + ' must be 0 or 1')
        if macro in supplied and supplied[macro] != value:
            raise ValueError('Conflicting definitions: ' + macro)
        supplied[macro] = value
        (wanted if value == '1' else disabled).add(macros[macro])
    unknown = wanted - FEATURES.keys()
    if unknown:
        raise ValueError('Unknown runtime feature: ' + ', '.join(sorted(unknown)))
    pending = list(wanted)
    while pending:
        for dependency in FEATURES[pending.pop()][1]:
            if dependency not in wanted:
                wanted.add(dependency)
                pending.append(dependency)
    if wanted & disabled:
        raise ValueError('Required runtime feature explicitly disabled: ' +
                         ', '.join(sorted(wanted & disabled)))
    if {'scheduler', 'freertos'} <= wanted:
        raise ValueError('scheduler and freertos are mutually exclusive execution modes')
    if wanted:
        for name in sorted(wanted):
            if name == 'multicore' and chip not in ('esp32', 'esp32s3', 'esp32p4'):
                raise ValueError(f'No second application core on {chip}')
            for source in feature_sources(name,chip):
                if not (ROOT / 'esp32fun' / source).is_file():
                    raise ValueError('Missing runtime source: ' + source)
    switches = [FEATURES[name][0] + '=' + ('1' if name in wanted else '0')
                for name in FEATURES if name in wanted or name in disabled]
    sources = sorted({source for name in wanted for source in feature_sources(name,chip)})
    private = []
    if 'littlefs' in wanted:
        if any(value.partition('=')[0].startswith('LFS_') for value in ordinary):
            raise ValueError('LFS_* configuration is reserved for the pinned LittleFS adapter')
        private = ['LFS_DEFINES=fun_littlefs_config.h']
    return dict(enabled=sorted(wanted), defines=ordinary + switches + private, sources=sources)
