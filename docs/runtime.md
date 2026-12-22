# Runtime services

A normal build still starts at `main` with a fixed stack. To schedule periodic
work, add `--feature scheduler`. The build includes the event queue it depends
on. Select `freertos` instead when tasks need separate stacks.

```sh
python tools/esp32fun.py build --chip esp32c3 --project examples/blink --feature scheduler
```

This checks the build. Blink keeps its usual loop until you change the code.
Use the same options for `flash` or `ram`. With Make, set
`FEATURES = scheduler time` before including `esp32fun.mk`. Explicitly disabling
a required dependency, for example with `-D FUN_USE_EVENTS=0`, fails the build.

## A periodic callback

This complete application uses a logical clock so it needs no timer interrupt.
It runs one callback after every 1,000 one-millisecond delays. Loop overhead
accumulates. Use a monotonic hardware clock when elapsed time matters.

```c
#include "esp32fun.h"
#include "fun_scheduler.h"

static uint64_t ticks;
static uint64_t now(void *arg) { (void)arg; return ticks; }
static void report(void *arg) { (void)arg; fun_puts("tick"); }

int main(void)
{
    fun_scheduler scheduler;
    fun_task tasks[1];
    if (fun_scheduler_init(&scheduler, tasks, 1, now, NULL)) return 1;
    if (fun_scheduler_submit(&scheduler, 0, report, NULL, 1000000, 1000000)) return 1;
    for (;;) {
        size_t called;
        Delay_Us(1000);
        ticks += 1000;
        if (fun_scheduler_dispatch(&scheduler, 1, &called)) return 1;
    }
}
```

The scheduler never allocates memory. Keep task slots alive for its lifetime.
Run dispatch from one context and keep callbacks short. Post events from an ISR
instead of modifying the task list during dispatch.

## Choosing services

Repeat `--feature` for each service. The builder selects the chip port and
adds the required sources. The headers below live in [esp32fun](../esp32fun/).

| Selection | API and ownership |
|---|---|
| `interrupts` | `fun_interrupts.h` routes sources to CPU lines. Initialize with interrupts masked and bind handlers before unmasking. |
| `time` | `fun_time.h` supplies microseconds and alarms. Reserve its timer group and a CPU interrupt. Supply the actual crystal frequency. |
| `events`, `scheduler` | `fun_events.h` queues work in caller storage. `fun_scheduler.h` runs bounded batches with absolute deadlines in microseconds. |
| `freertos` | `fun_freertos.h` uses the bundled FreeRTOS kernel, static tasks, a tick timer and a yield interrupt. Create tasks before `fun_rtos_start()`. Put project overrides in `fun_freertos_config.h`. |
| `multicore` | `fun_multicore.h` starts a worker on ESP32, S3 or P4. The worker has a separate stack. The FreeRTOS port is single-core. |
| `watchdog`, `watchdog_boot` | `fun_watchdog.h` and `fun_crash.h` provide supervision and retained crash records. For early startup define `fun_watchdog_boot_policy` in the application. |
| `flash` | `fun_flash.h`, `fun_flash_layouts.h` and `fun_flash_native.h` separate partition policy from the device controller. |
| `settings`, `littlefs` | `fun_settings.h` journals key/value records. `fun_littlefs.h` mounts a filesystem with static buffers. Each needs its own partition. |
| `boot_image`, `boot_metadata`, `boot_manager` | Verify a signed image, track two metadata copies and manage application slots. |
| `boot_update`, `boot_selector` | Stage and verify an inactive slot. The selector adds flash access, a trusted serial console and early watchdog supervision. |

The header-only drivers use separate hardware resources. `fun_async.h` and
the `fun_async_*` adapters expose bounded operations that can be polled from
a main loop. `fun_sleep_coord.h` coordinates resource release. The C3 sleep
backend in `fun_sleep.h` requires initialized `time` for light sleep. Deep
sleep restarts the application. `fun_memory.h` manages caller-supplied memory
and `fun_psram.h` includes an S3 port. Verify the board has the right memory
device before enabling it.

For storage on removable media, bind `fun_block.h` to `fun_sd_spi.h` or the
P4 SDMMC driver. Define `FUN_FAT_IMPLEMENTATION` in exactly one translation
unit before including `fun_fat.h`. Sync and unmount before removing a card.
A card switched to SPI mode may require a power cycle before native SDMMC use.

## Flash and signed updates

Check the physical flash size and [partition layouts](../esp32fun/targets/flash-layouts.json)
before enabling writes. Flash access requires exclusive controller ownership
and internal SRAM for code, data and callbacks while the device is busy.
Keep the other core parked. Treat a failed mount as a recovery decision.
Formatting erases the contents.

The default `direct` profile produces a ROM image. Larger applications can
select `--memory-profile runtime` on chips with shared SRAM or `rtos` on
supported Xtensa profiles. Check the linker map and `manifest.json` alongside
the image. `--lto` can reduce code size. The linker enforces the selected
code, data and stack bounds.

For signed updates, install the optional Python package `cryptography` in
your build environment. Keep the signing seed outside the repository.

1. Generate a key with `python tools/boot_image.py keygen --output ../device.boot-key`.
   Embed the public key in the selector's key list. Keep the seed off the device.
2. Build the selector with `--feature boot_selector --memory-profile boot-selector`.
   Define the early watchdog policy and pass the flash capacity, clock and
   permitted versions to `fun_boot_selector_run`. Use
   `python tools/boot_image.py selector --project PATH --chip CHIP` to obtain
   the handoff addresses for this exact selector.
3. Build the application with `--feature watchdog_boot --memory-profile boot-app`
   and the matching handoff bindings. The application image is a signing input.
   Never flash it directly at the ROM boot offset.
4. Use `python tools/update.py package --help` for the signing parameters.
   Verify the resulting image with `tools/update.py verify` before uploading.
   Upload defaults to a dry run. Use `--run` only with the intended target.
5. Confirm the trial image after its health checks pass, then release the
   inherited watchdog. A failed trial can return to the last confirmed image.

`fun_ota.h` frames the update data. The application provides transport and
access control. The selector's serial commands assume physical trust.
Application signatures do not authenticate the serial console or establish
a hardware root of trust for the selector itself.
