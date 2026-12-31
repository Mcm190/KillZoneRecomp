#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Prepares the game image and starts gow3-probe (Windows and Linux; run.sh wraps it on Linux).

Environment variables (GOW3_GAME_DIR, GOW3_DATA_DIR, GOW3_PATCHES, GOW3_MODS_*,
GOW3_USER_DIR, ...). Extra arguments go to gow3-probe.
The in-game "Apply and restart" runs this script again through GOW3_RESTART_COMMAND;
`--after PID` waits for the previous game process to end first (its GPU device and memory).
"""
from contextlib import nullcontext
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import time

WINDOWS = sys.platform == 'win32'
EXE_SUFFIX = '.exe' if WINDOWS else ''
if WINDOWS:
    import ctypes

PORT = Path(__file__).resolve().parent


# The copy OWL's patches and file lists were made with: the US release 01.81 (CUSA00190).
US_TITLE_ID = 'CUSA00190'
US_EBOOT_SHA256 = '434e9ac17a2b31fd2e62e7b1f8e2df03b56ee49ca95c5685b0b74431290b2e9f'


def game_copy(game, env):
    """Which copy of the game this is: GOW3_GAME_TITLE_ID (param.sfo) and GOW3_GAME_EBOOT_SHA256 for the
    runtime, which names the copy in its messages about game files that are missing or cannot be read
    (runtime_game_version_note); the line for game.log."""
    import hashlib
    try:
        from patches import game_title_id
        title = game_title_id(game) or ''
    except (ImportError, OSError, ValueError):
        title = ''
    digest = hashlib.sha256()
    try:
        with open(Path(game) / 'eboot.bin', 'rb') as f:
            for block in iter(lambda: f.read(1 << 20), b''):
                digest.update(block)
        sha = digest.hexdigest()
    except OSError:
        sha = ''
    env['GOW3_GAME_TITLE_ID'], env['GOW3_GAME_EBOOT_SHA256'] = title, sha
    if (title or US_TITLE_ID) == US_TITLE_ID and (sha or US_EBOOT_SHA256) == US_EBOOT_SHA256:
        return f'Game copy: {title or "title unknown"}, eboot.bin {sha[:8] or "unreadable"} (the US 01.81 one OWL is made for)'
    return (f'Game copy: {title or "title unknown"}, eboot.bin {sha[:8] or "unreadable"}. This build is for the US 01.81 '
            f'version ({US_TITLE_ID}, eboot.bin {US_EBOOT_SHA256[:8]}); the EU version CUSA00002 is not confirmed.')


def game_file_lines(game):
    """Plain facts about the game's files for game.log (scripts/game_facts.py: sizes, hashes, which build the
    eboot.bin is, dlcldr.prx and its export NIDs): a report carries them, never the files."""
    try:
        import game_facts
        return game_facts.lines(game_facts.collect(game), full=True)
    except Exception as error:  # noqa: BLE001  (a log line must never stop the start)
        return [f'could not be read ({type(error).__name__})']


def fail(message):
    print(message, file=sys.stderr)
    sys.exit(1)


def wait_for(pid):
    if not WINDOWS:
        deadline = time.monotonic() + 30
        while time.monotonic() < deadline:
            try:
                os.kill(pid, 0)
            except ProcessLookupError:
                return
            except PermissionError:
                pass
            time.sleep(0.1)
        return
    kernel32 = ctypes.windll.kernel32
    SYNCHRONIZE = 0x00100000
    handle = kernel32.OpenProcess(SYNCHRONIZE, False, pid)
    if handle:
        kernel32.WaitForSingleObject(handle, 30000)
        kernel32.CloseHandle(handle)


def no_console():
    """Started without a console (the launcher): console programs must not open their own."""
    if not WINDOWS:
        return 0
    return 0 if ctypes.windll.kernel32.GetConsoleWindow() else subprocess.CREATE_NO_WINDOW


def name_gpu_user_dir(env, data, windows=WINDOWS):
    """Linux: the graphics library picks its folder when the game program loads, before main(), and takes
    shadPS4's own folder in the home folder (~/.local/share/shadPS4) when GOW3_GPU_USER_DIR names none that
    exists. So the folder is named, and made, before the first start of the game program (the CPU check).
    Windows keeps its folder beside the program. Returns the folder, None on Windows."""
    if windows:
        return None
    user_dir = Path(env.get('GOW3_USER_DIR', Path(data) / 'user')).resolve()  # as main() names it for the game
    user_dir.mkdir(parents=True, exist_ok=True)
    env.setdefault('GOW3_GPU_USER_DIR', str(user_dir))
    return user_dir


def parse_cpu_features(output):
    """Instruction sets `gow3-probe --cpu-features` reports missing ([] when complete)."""
    for line in output.splitlines():
        if line.startswith('CPU: missing '):
            return [name.strip() for name in line[len('CPU: missing '):].split(',') if name.strip()]
    return []


def isa_rewrite_wanted(missing, env):
    """GOW3_ISA_REWRITE=1 forces the ISA rewrite table, 0 disables it; otherwise the CPU decides."""
    policy = env.get('GOW3_ISA_REWRITE')
    if policy in ('0', '1'):
        return policy == '1'
    return bool(missing)


def apply_scene_fallback(env, user_dir, budget='auto'):
    """GOW3_UPSCALER_FALLBACK=1 (the launcher sets it; off when unset): when the last start could not create
    any upscaler for the scene size asked (the card was full: gpu upscaler_fallback.h wrote
    <user>/scene_fallback.json), a start with the same scene size and video memory budget draws the smaller
    size the note names (scripts/scene_fallback.py). Changes env in place; returns the line to print, or ''."""
    import scene_fallback
    if env.get('GOW3_UPSCALER_FALLBACK') != '1':
        return ''
    note = scene_fallback.read(user_dir)
    asked = env.get('GOW3_RENDER_RES', '')
    if not scene_fallback.applies(note, asked, budget):
        return ''
    scene = note['scene']
    if env.get('GOW3_OUTPUT_RES') == asked:  # Full resolution: the output was the scene, it drops with it
        env['GOW3_OUTPUT_RES'] = scene
    env['GOW3_RENDER_RES'] = scene
    return (f"Graphics: last time no upscaler could start at a {asked} scene because the card's video memory "
            f"was full, so this start draws {scene} instead (the launcher's Check my setup has a button to try "
            f"{asked} again; the note is {Path(user_dir) / scene_fallback.NAME})")


def run_script(name, *args, capture=False, check=True):
    # Inside the packaged launcher executable (PyInstaller) the executable runs scripts itself.
    script = ['--script'] if getattr(sys, 'frozen', False) else []
    command = [sys.executable, *script, str(PORT / 'scripts' / name), *map(str, args)]
    env = {**os.environ, 'PYTHONIOENCODING': 'utf-8'}
    if capture:
        result = subprocess.run(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, text=True,
                                encoding='utf-8', env=env, creationflags=no_console())
        if not check:
            return result.returncode, result.stdout
        if result.returncode:
            sys.exit(result.returncode)
        return result.stdout
    # stdin given: the output handles are passed explicitly (a windowed launcher child would
    # get none otherwise).
    result = subprocess.run(command, stdin=subprocess.DEVNULL, env=env, creationflags=no_console())
    if result.returncode:
        sys.exit(result.returncode)
    return None


def launch_prefix(env):
    """Linux integrations chosen in the launcher: MangoHud is its Vulkan layer (an environment
    variable), GameMode a command that starts the game."""
    if WINDOWS:
        return []
    if env.get('GOW3_MANGOHUD') == '1':
        env.setdefault('MANGOHUD', '1')
    if env.get('GOW3_GAMEMODE') == '1':
        if gamemode := shutil.which('gamemoderun'):
            return [gamemode]
        print('GameMode: gamemoderun not found, starting without it', flush=True)
    return []


def scene_memory_patch(render_res):
    try:
        w, h = map(int, render_res.split('x'))
    except ValueError:
        return None
    extra = w * h / (1920 * 1080) - 1
    if extra <= 0:
        return None
    pool = next((mb for mb in (256, 512, 768, 1024, 1280) if extra * 430 <= mb), 1280)
    return f'Scene memory - {pool} MB'


def find_executable(name):
    """bin/ (packaged), else out/ (built with build.sh)."""
    for candidate in (PORT / 'bin' / name, PORT / 'out' / name):
        if candidate.is_file():
            return candidate
    return None


def main():
    args = sys.argv[1:]
    if len(args) >= 2 and args[0] == '--after':
        wait_for(int(args[1]))
        args = args[2:]
    # As run.sh: relative paths (GOW3_GAME_DIR, GOW3_DATA_DIR, fsr4_shaders/) are from the port.
    os.chdir(PORT)
    env = os.environ
    if env.get('KZSF_OWL_VERSION'):
        print(f"OWL {env['KZSF_OWL_VERSION']}", flush=True)   # first line of game.log: which release this is
    if env.get('KZSF_SETTINGS_LINE'):
        print(env['KZSF_SETTINGS_LINE'], flush=True)   # upscaler, frame generation, AA, HDR (kzsf_launcher)
    if env.get('KZSF_PACK_RAM_LINE'):
        print(env['KZSF_PACK_RAM_LINE'], flush=True)   # the Best pack with little RAM (kzsf_packram)
    data = Path(env.get('GOW3_DATA_DIR', PORT))
    out = data / 'out'
    out.mkdir(parents=True, exist_ok=True)
    env.setdefault('GOW3_CONFIG', str(data / 'gow3.ini'))
    # Frame and upscaler dumps (GOW3_FRAME_DUMP_TRIGGER, GOW3_DUMP_TRIGGER) go beside the logs.
    env.setdefault('GOW3_DUMP_DIR', str(out / 'dump'))
    # Values this script derived on the previous start ("Apply and restart" inherits them) are
    # derived again from the new options.
    for key in env.pop('GOW3_DERIVED', '').split(','):
        env.pop(key, None)
    derived = []
    sys.path.insert(0, str(PORT / 'scripts'))
    import graphics_options
    try:
        import discord_presence
    except Exception:
        discord_presence = None
    graphics, reverted = graphics_options.prepare(env['GOW3_CONFIG'], out / 'graphics_state.json')
    if reverted:
        print('Graphics: the last restart never reached the game; previous options restored', flush=True)
    # Port-side output resolution (GOW3_OUTPUT_RES=WxH): host scene targets and the UI at the
    # output size while the game itself stays at 1080p, so no resolution patch is applied.
    # The saved output_res never decides it (the in-game menu could have stored another one).
    env.setdefault('GOW3_OUTPUT_RES', '1920x1080')
    # Killzone's UI vertex shader (HUD, menus, movies): where the output-size UI composition starts.
    env.setdefault('GOW3_UI_TRIGGER_VS', '6a09714a')
    # Killzone's TMAA copy back into the scene: skipped while FSR / DLSS jitter the scene.
    env.setdefault('GOW3_GAME_TAA_PS', '9dfb876c')
    # Upscaler quality modes (GOW3_RENDER_RES=WxH below 1080p, the launcher): the loader renders
    # the 3D scene at that size (src/scene_res_hook.h) while the display and UI stay 1080p, and
    # FSR / DLSS reach the output. No resolution patch: it shrank the UI and movies too.
    budget = graphics.get('vram_budget', 'auto')  # what the GPU side sees as GOW3_VRAM_BUDGET_MB
    fallback_line = apply_scene_fallback(env, Path(env.get('GOW3_USER_DIR', data / 'user')),
                                         budget if budget != 'auto' else env.get('GOW3_VRAM_BUDGET_MB', 'auto'))
    if fallback_line:
        print(fallback_line, flush=True)
    render_res = env.get('GOW3_RENDER_RES', '')
    if render_res and render_res != '1920x1080':
        graphics = dict(graphics, render_resolution='native')
        print(f"Graphics: scene at {render_res}, output {env['GOW3_OUTPUT_RES']} by the upscaler", flush=True)
    elif env['GOW3_OUTPUT_RES'] != '1920x1080':
        env.pop('GOW3_RENDER_RES', None)
        graphics = dict(graphics, render_resolution='native')
        print(f"Graphics: output {env['GOW3_OUTPUT_RES']} by the port (game at 1080p)", flush=True)
    else:
        env.pop('GOW3_RENDER_RES', None)
    env.update(graphics_options.environment(graphics))
    if graphics.get('vram_budget', 'auto') != 'auto':
        print(f"Graphics: video memory budget {graphics['vram_budget']} MB passed as GOW3_VRAM_BUDGET_MB "
              '(on a graphics card the game keeps its video memory use under it: GPU copy buffers and texture '
              'cache; integrated graphics such as the Steam Deck share system memory and it is not a limit there; '
              'the "GPU: GOW3_VRAM_BUDGET_MB" line below shows what it applied)', flush=True)
    # Sun shadow quality (scripts/shadow_options.py): lowered with little video memory; the game reads
    # GOW3_SHADOW_QUALITY before settings.ini, so a lowered level is passed that way.
    import shadow_options
    shadows, shadows_applied, shadows_reason = shadow_options.from_environment(
        env, graphics_options.read_ini(env['GOW3_CONFIG']))
    if shadows_applied != shadows:
        env['GOW3_SHADOW_QUALITY'] = shadows_applied
        derived.append('GOW3_SHADOW_QUALITY')
        print(f'Graphics: shadow quality {shadows} lowered to {shadows_applied} ({shadows_reason})', flush=True)
    if not env.get('GOW3_FSR411_DIR') and not (PORT / 'fsr4_411').is_dir() and (data / 'fsr4_411').is_dir():
        env['GOW3_FSR411_DIR'] = str(data / 'fsr4_411')

    # The Killzone Shadow Fall package names the game executable after the game.
    probe = (Path(env['GOW3_PROBE']) if env.get('GOW3_PROBE') else
             find_executable('KillzoneShadowFall' + EXE_SUFFIX) or find_executable('gow3-probe' + EXE_SUFFIX))
    if not probe or not probe.is_file():
        fail(f'gow3-probe{EXE_SUFFIX} not found: build it with build.sh or use a packaged build.')
    # Development builds run from the MSYS2 tree: its CLANG64 DLLs (SDL3, FFmpeg, ...).
    if WINDOWS and not (probe.parent / 'SDL3.dll').is_file():
        clang64 = Path(env.get('MSYS2_ROOT', r'C:\msys64')) / 'clang64' / 'bin'
        if clang64.is_dir():
            env['PATH'] = f'{clang64}{os.pathsep}{env.get("PATH", "")}'
    name_gpu_user_dir(env, data)
    # Instruction sets this CPU lacks (MOVBE, BMI1, LZCNT): the ISA rewrite covers them; exit 20
    # is a set nothing covers.
    features = subprocess.run([str(probe), '--cpu-features'], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                              text=True, creationflags=no_console())
    if features.returncode == 20:
        print(features.stdout, end='', flush=True)
        sys.exit(20)
    missing = parse_cpu_features(features.stdout)

    game = Path(env.get('GOW3_GAME_DIR', PORT.parent / 'CUSA00190'))
    if not (game / 'eboot.bin').is_file():
        fail(f'No eboot.bin in {game} (set GOW3_GAME_DIR).')
    update_view = None
    if env.get('GOW3_PATCH_DIR'):
        import game_update
        try:
            update_view = game_update.create_checked_view(game, env['GOW3_PATCH_DIR'], out)
        except (ValueError, OSError) as error:
            fail(str(error))
        game = update_view
        print(f'Game and update combined from {env["GOW3_PATCH_DIR"]}', flush=True)
    # A dump whose files of the chosen language are damaged (some CUSA00002 copies): a whole language stands in
    # for exactly those files, in the view (scripts/language_files.py).
    import language_files
    language = next((name for name in language_files.languages(game / 'localcachepink')
                     if str(language_files.IDS[name]) == env.get('GOW3_LANGUAGE', '1')), '')
    try:
        if language and language_files.damaged(game / 'localcachepink', language):
            if update_view is None:
                import game_update
                game = update_view = language_files.linked_view(game, out)
            donor, bad = language_files.stand_in(game, language)
            print(f'Language files: {len(bad)} {language} files of this dump hold other data (names and sizes are right); '
                  + (f'the {donor} ones are used in their place, so speech and subtitles of the campaign are {donor}. '
                     'A complete dump plays them in the chosen language.' if donor else
                     'no language of this dump is whole, so the campaign cannot load.'), flush=True)
    except (OSError, ValueError) as error:
        print(f'Language files: not checked ({error})', flush=True)
    print(game_copy(game, env), flush=True)
    for line in game_file_lines(game):
        print(f'Game files: {line}', flush=True)
    original_game = game.resolve()
    game = Path(run_script('mods.py', game, '--out', out,
                           '--mods-dir', env.get('GOW3_MODS_DIR', data / 'mods'),
                           '--config', env.get('GOW3_MODS_CONFIG', data / 'mods.json'),
                           '--enabled', env.get('GOW3_MODS_ENABLED', '1'), capture=True).strip())
    mod_view = game if game.resolve() != original_game else None
    try:
        run_script('prepare.py', game, '--out', out)
        # Modules in the game root are ones the game loads itself (Killzone: all_programs.prx).
        dynamic = sorted(p.name for p in game.glob('*.prx'))
        run_script('link_modules.py', game, '--out', out, *(['--dynamic', *dynamic] if dynamic else []))
        # A failed rewrite prints its reason and the game starts without the table.
        isa_args = []
        if isa_rewrite_wanted(missing, env):
            code, output = run_script('isa_rewrite.py', out / 'boot-linked.bin', '--out', out,
                                      capture=True, check=False)
            print(output, end='', flush=True)
            if code == 0:
                isa_args = ['--isa-rewrite', str(out / 'isa-rewrite.bin')]
        run_script('content_profile.py', game, '--out', out, '--sku', env.get('GOW3_CONTENT_SKU', 'full'))

        import patches
        from patches import game_profile_for, patch_requirements, patch_status, selected_patches
        profile = game_profile_for(game)
        # The window shows the game's icon (BMP: the format SDL loads without extra libraries).
        icon_file = game / 'sce_sys' / 'icon0.png'
        if not WINDOWS:
            killzone = (PORT / 'patches' / 'Killzone_Shadow_Fall.xml').is_file()
            env.setdefault('SDL_APP_ID', 'killzone-shadowfall' if killzone else 'gow3')
            for name in ('kzsf.png', 'gow3.png'):
                if (PORT / 'launcher' / name).is_file():
                    icon_file = PORT / 'launcher' / name
                    break
        try:
            from PIL import Image
            with Image.open(icon_file) as icon:
                icon.convert('RGBA').resize((64, 64), Image.LANCZOS).save(out / 'window_icon.bmp')
            env.setdefault('GOW3_WINDOW_ICON', str(out / 'window_icon.bmp'))
        except (ImportError, OSError):
            pass
        # The temporal upscalers and motion vectors are not calibrated for this game yet: they stay
        # off unless the launcher's experimental switch is on (then gow3.ini decides); linear
        # image readbacks fix its corrupted textures.
        if env.get('GOW3_EXPERIMENTAL_UPSCALER') != '1':
            # Above 1080p the port's output path needs the upscaler's machinery (scene proxies, UI
            # composition) enabled, with the temporal upscaler itself off.
            env.setdefault('GOW3_UPSCALER', 'none' if env['GOW3_OUTPUT_RES'] == '1920x1080' else 'off')
        env.setdefault('GOW3_READBACK_LINEAR', '1')
        if profile:
            names = selected_patches(profile[1], profile[2], env.get('GOW3_PATCHES', ''), env.get('GOW3_PATCHES_ONLY') == '1')
            # Render resolution 720p: the game's own 720p patch (the other classic sizes are retired).
            names = graphics_options.patch_names(names, graphics)
            # A 3D scene above 1080p (ultrawide, GOW3_RENDER_RES): the smallest "Scene memory" patch
            # for its pixels (~430 MiB of video pool per extra 1080p, tools/make_kzsf_res_patches.py).
            # Bigger shadow maps take theirs from the same arena (scripts/shadow_options.py).
            if (memory := shadow_options.memory_patch(scene_memory_patch(env.get('GOW3_RENDER_RES', '')),
                                                      shadows_applied, env.get('GOW3_SHADOW_POOL') != '0')):
                names.append(memory)
            names = graphics_options.restrict_to_available(names, patches.available_patches(profile[1], profile[2]))
            env['GOW3_PATCHES'] = ';'.join(names)
            env['GOW3_PATCHES_ONLY'] = '1'
            # The port stretches the story videos for the 720p patch (gpu rasterizer MovieNeedsStretch).
            env['GOW3_GAME_720P'] = '1' if f'{graphics_options.RESOLUTION_PREFIX} - 720p' in names else '0'
            derived.append('GOW3_GAME_720P')
        (out / 'patch_status.json').unlink(missing_ok=True)
        run_script('patches.py', '--out', out, '--extra', env.get('GOW3_PATCHES', ''), '--game-dir', game,
                   '--patches-dir', env.get('GOW3_PATCHES_DIR', data / 'patches'),
                   '--patches-config', env.get('GOW3_PATCHES_CONFIG', data / 'patches.json'))
        if profile:
            # Only the patches found in this eboot.bin count: the notes' memory and VBlank needs
            # follow the same list.
            applied = (patch_status(out) or {}).get('applied', [])
            dmem, vblank = patch_requirements(profile[1], applied, profile[2])
            for key, value in (('GOW3_DMEM_MB', dmem), ('GOW3_VBLANK_HZ', vblank)):
                if value and key not in env:
                    env[key] = str(value)
                    derived.append(key)
        if 'GOW3_VBLANK_HZ' not in env:
            env['GOW3_VBLANK_HZ'] = '60'
            derived.append('GOW3_VBLANK_HZ')
        env['GOW3_DERIVED'] = ','.join(derived)
        # The guest memory pool is committed in full at start: a large GOW3_DMEM_MB
        # can need more than 16 GB of RAM, and the game then closes when the page file cannot grow.
        import guest_memory
        if warning := guest_memory.memory_warning(env.get('GOW3_DMEM_MB'), guest_memory.physical_memory_mb(),
                                                  env.get('GOW3_STREAM_MEMORY', 'cached')):
            print(warning, flush=True)
        # Also what Windows still allows to commit (RAM + page file): issue #5, the 1450 with the default pool.
        if (status := guest_memory.memory_status()) and (warning := guest_memory.commit_warning(
                env.get('GOW3_DMEM_MB'), status['commit_free'], guest_memory.system_drive_free_mb(),
                env.get('GOW3_STREAM_MEMORY', 'cached'))):
            print(warning, flush=True)

        # The in-game restart starts this script again once this process is gone.
        # GPU caches (shaders, pipelines) beside the saves; read before main(), so set here.
        user_dir = Path(env.get('GOW3_USER_DIR', data / 'user')).resolve()
        user_dir.mkdir(parents=True, exist_ok=True)
        env.setdefault('GOW3_GPU_USER_DIR', str(user_dir))
        from save_backup import backup
        try:
            if made := backup(Path(env['GOW3_SAVE_DIR']) if env.get('GOW3_SAVE_DIR') else user_dir):
                print(f'Saves backed up to {made}', flush=True)
        except OSError as error:
            print(f'Save backup failed, starting anyway: {error}', flush=True)
        this = ['--run'] if getattr(sys, 'frozen', False) else [str(Path(__file__).resolve())]
        # Windows: the probe starts the new launch and ends, so it waits for this process. Linux:
        # the probe replaces itself with the new launch while this process still waits for it.
        after = ['--after', str(os.getpid())] if WINDOWS else []
        restart = [sys.executable, *this, *after, *args]
        env['GOW3_RESTART_COMMAND'] = subprocess.list2cmdline(restart) if WINDOWS else shlex.join(restart)
        command = [*launch_prefix(env), str(probe), str(out / 'boot-linked.bin'), '--content-profile', str(out / 'content.bin'),
                   '--patches', str(out / 'patches.bin'), '--app0', str(game),
                   '--user', str(user_dir),
                   '--timeout', env.get('GOW3_TIMEOUT', '0'), *isa_args, *args]
        # The DLC folders (launcher setting, KZSF_DLC_DIRS): the game lists, mounts and unlocks
        # those add-ons (dlc_scan.py).
        addons = []
        if env.get('KZSF_DLC_DIRS'):
            from dlc_scan import prepare_game
            try:
                addons, dlc_options = prepare_game(env['KZSF_DLC_DIRS'], game, out)
                command += dlc_options
            except (ValueError, OSError) as error:
                print(f'DLC folders not used: {error}', flush=True)
        # Their map data, and in private multiplayer (beta) the free map packs beside the game,
        # join the game's cache. Adapted from the KZSF private multiplayer prototype.
        dlc = nullcontext([])
        folders = [addon.path for addon in addons if addon.data]
        if folders or env.get('KZSF_PRIVATE_HTTP'):
            from dlc_cache import cache_mounts
            dlc = cache_mounts(game, data / 'out', folders)
        process = None
        try:
            with dlc as dlc_args:
                # No stdin: an inherited pipe (shells such as Git Bash) cost the game its console output.
                process = subprocess.Popen([*command, *dlc_args], stdin=subprocess.DEVNULL, creationflags=no_console())
                presence = None
                try:
                    try:
                        presence = discord_presence.Presence(pid=process.pid) if discord_presence else None
                    except (OSError, RuntimeError):
                        print('Discord presence unavailable; the game will continue', flush=True)
                    return process.wait()
                finally:
                    if presence:
                        presence.close()
        except (ValueError, OSError) as error:
            if process:
                raise
            print(f'DLC maps not added: {error}', flush=True)
            process = subprocess.Popen(command, stdin=subprocess.DEVNULL, creationflags=no_console())
            return process.wait()
    finally:
        if mod_view:
            shutil.rmtree(mod_view, ignore_errors=True)
        if update_view:
            game_update.remove_view(update_view)


if __name__ == '__main__':
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)
