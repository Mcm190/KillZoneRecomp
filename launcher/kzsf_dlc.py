"""The "DLC folders" setting of both launcher windows: the chosen folders and the add-ons in them
(scripts/dlc_scan.py, which reads them and nothing else). The game gets the folders in
KZSF_DLC_DIRS; the setting is a plain list of folder paths ('dlc_dirs' in launcher.json). Add-ons that lie in
the game folder itself need no setting: they are found there."""
from collections import Counter
import os
from pathlib import Path

TEXTS = {
    'es': {
        'dlc_folders': 'Carpetas de DLC',
        'dlc_folders_help': 'Las carpetas con tus DLC extraídos (cada uno con su sce_sys/param.sfo). Se leen desde '
                            'donde están: no se copia ni se cambia nada, tampoco en la carpeta del juego. Los DLC que '
                            'están dentro de la carpeta del juego se encuentran sin esta opción.',
        'dlc_add': 'Agregar carpeta',
        'dlc_remove': 'Quitar',
        'dlc_found': '{n} DLC: {maps} packs de mapas, {coop} co-op, {unlock} desbloqueos',
        'dlc_none': 'No se encontró ningún DLC de este juego en esas carpetas.',
        'dlc_kind_map': 'Mapas',
        'dlc_kind_coop': 'Co-op',
        'dlc_kind_unlock': 'Desbloqueo',
        'dlc_bad_path': 'La ruta de esa carpeta tiene un ";": renómbrala.',
    },
    'en': {
        'dlc_folders': 'DLC folders',
        'dlc_folders_help': 'The folders with your extracted add-ons (each with its sce_sys/param.sfo). They are '
                            'read where they are: nothing is copied or changed, in the game folder either. '
                            'Add-ons inside the game folder are found without this setting.',
        'dlc_add': 'Add folder',
        'dlc_remove': 'Remove',
        'dlc_found': '{n} add-ons: {maps} map packs, {coop} co-op, {unlock} unlocks',
        'dlc_none': 'No add-on of this game found in those folders.',
        'dlc_kind_map': 'Maps',
        'dlc_kind_coop': 'Co-op',
        'dlc_kind_unlock': 'Unlock',
        'dlc_bad_path': 'That folder path has a ";" in it: rename it.',
    },
}


def folders(settings):
    value = settings.get('dlc_dirs')
    return [str(folder) for folder in value if str(folder).strip()] if isinstance(value, list) else []


def used(settings):
    """The folders the game gets: the chosen ones, then the game's (and the update's) when add-ons lie in it."""
    import dlc_scan
    result = folders(settings)
    for key in ('game_dir', 'update_dir'):
        folder = str(settings.get(key) or '').strip()
        if folder and folder not in result and os.pathsep not in folder and dlc_scan.holds_addons(folder):
            result.append(folder)
    return result


def add_folder(settings, folder):
    """False when the path cannot be passed to the game (it holds the list separator)."""
    folder = str(Path(folder))
    if os.pathsep in folder:
        return False
    if folder not in folders(settings):
        settings['dlc_dirs'] = folders(settings) + [folder]
    return True


def remove_folder(settings, folder):
    settings['dlc_dirs'] = [other for other in folders(settings) if other != folder]


def environment(settings, env):
    """The game's environment: the folders, when there is any."""
    if all_folders := used(settings):
        env['KZSF_DLC_DIRS'] = os.pathsep.join(all_folders)


def view(core, settings):
    """What both windows show: the folders, a summary, [kind, name] of each add-on and what was left out."""
    result = {'folders': folders(settings), 'summary': '', 'addons': [], 'problems': []}
    scanned = used(settings)
    if not scanned:
        return result
    import dlc_scan
    game = settings.get('game_dir')
    sfo = core.read_sfo(Path(game) / 'sce_sys' / 'param.sfo') if game else None
    addons, result['problems'] = dlc_scan.scan(scanned, sfo)
    kinds = Counter(addon.kind for addon in addons)
    result['summary'] = (core.tr('dlc_found', n=len(addons), maps=kinds['map'], coop=kinds['coop'],
                                 unlock=kinds['unlock']) if addons else core.tr('dlc_none'))
    result['addons'] = [[core.tr(f'dlc_kind_{addon.kind}'), addon.title] for addon in addons]
    return result
