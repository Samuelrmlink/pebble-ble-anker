# Pebble waf build script for SOLIX C1000 BLE Central watchapp.
#
# When built with stock Pebble SDK (which lacks ble_central_* and app_crypto_*
# in its libpebble.a), this builds a drop-in libpebble.a from
# src/c/sdk_compat/wristla_pebble_shim.S + wristla_entry.c containing all
# jump-table entries through OrlovSA/PebbleOS wristla/ble-central rev 123.

import os.path

top = '.'
out = 'build'


def options(ctx):
    ctx.load('pebble_sdk')


def configure(ctx):
    ctx.load('pebble_sdk')


def build(ctx):
    ctx.load('pebble_sdk')

    binaries = []
    cached_env = ctx.env
    for platform in ctx.env.TARGET_PLATFORMS:
        ctx.env = ctx.all_envs[platform]
        ctx.set_group(ctx.env.PLATFORM_NAME)

        # Build wristla-extended libpebble.a into build/<platform>/wristla_lib/
        # and place it first in stlibpath so ble_central_* and app_crypto_*
        # resolve through the single firmware pbl_table_addr.
        wristla_dir = ctx.path.get_bld().make_node(
            os.path.join(ctx.env.BUILD_DIR, 'wristla_lib'))
        shim_o = wristla_dir.make_node('pebble.o')
        entry_o = wristla_dir.make_node('entry.o')
        libpebble_a = wristla_dir.make_node('libpebble.a')

        ctx(rule='${CC} -mcpu=cortex-m3 -mthumb -fPIC -c ${SRC} -o ${TGT}',
            source=ctx.path.find_node('src/c/sdk_compat/wristla_pebble_shim.S'),
            target=shim_o,
            name='wristla_shim_' + platform)
        ctx(rule='${CC} -mcpu=cortex-m3 -mthumb -std=c11 -Os -fPIE '
                 '-ffunction-sections -fdata-sections -c ${SRC} -o ${TGT}',
            source=ctx.path.find_node('src/c/sdk_compat/wristla_entry.c'),
            target=entry_o,
            name='wristla_entry_' + platform)
        ctx(rule='rm -f ${TGT} && ${AR} rcs ${TGT} ${SRC}',
            source=[shim_o, entry_o],
            target=libpebble_a,
            name='wristla_lib_' + platform)

        ctx.env.append_value('INCLUDES', [
            ctx.path.find_node('src/c').abspath(),
            ctx.path.find_node('src/c/crypto').abspath(),
            ctx.path.find_node('src/c/sdk_compat').abspath(),
        ])

        app_sources = [
            n for n in ctx.path.ant_glob('src/c/**/*.c')
            if 'sdk_compat' not in n.path_from(ctx.path)
        ]

        app_elf = '{}/pebble-app.elf'.format(ctx.env.BUILD_DIR)
        ctx.pbl_build(source=app_sources,
                      target=app_elf,
                      bin_type='app',
                      stlibpath=[wristla_dir.abspath()],
                      after=['wristla_lib_' + platform])
        binaries.append({'platform': platform, 'app_elf': app_elf})

    ctx.env = cached_env

    ctx.set_group('bundle')
    ctx.pbl_bundle(binaries=binaries,
                   js=ctx.path.ant_glob(['src/pkjs/**/*.js',
                                         'src/pkjs/**/*.json']),
                   js_entry_file='src/pkjs/index.js')
