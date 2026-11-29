"""Stage the pinned release with Krypton's filter update and list defaults."""

import configparser
import hashlib
import io
import json
from pathlib import Path, PurePosixPath
import re
import shutil
import tempfile
import urllib.request
import zipfile

from krypton import layout

# Public key from the signed Chromium CRX distributed with the official release.
# This is the release identity, distinct from both the fork and the Web Store.
PUBLIC_KEY = 'MIIBIjANBgkqhkiG9w0BAQEFAAOCAQ8AMIIBCgKCAQEAsgdkJHEX8xHAytYy3Rihqn5FoU/cbPKhoorkCCsgF8HR2y2OSWGM1Ojrmnr0ebgM9WA1pl1hr1CmOH7DjgQVKRhzBjK7/Zb6RVJNPVGEQvV9CdCUwOTKsu1qQGRbjm9Z/DkYxgu6B2sLo0ZpQ/IBsmBvs+FGR4CqrWra8GZPwn7n3FibeoxcArWiAx85N2Oyiaef2Geytoog4hS+I5Fs3ymKkEeTYM3tzeC0U5nZ010LCnlQe0cQ3UDOro8VzLosuhaxAsrPFErIOfIUfvV3sNhQJrySqgii9Xv6RWT8TI3pHL1yjevKKTxNb2VbPlTOi5MyzPowWV8hHJEOkwq2dQIDAQAB'


# The upstream archive is verified before this one exact, reviewable edit.
_FILTER_UPDATE_START = """    const launchTimer = vAPI.defer.create(fetchDelay => {
        next = 0;
        io.updateStart({ fetchDelay, auto: true });
    });

    µb.scheduleAssetUpdater = async function(details = {}) {"""
_FILTER_UPDATE_GUARD = """    let scheduleRevision = 0;
    const deferredKey = 'kryptonAssetUpdateDeferredSince';
    const hour = 60 * 60 * 1000;
    const launchTimer = vAPI.defer.create(async fetchDelay => {
        const revision = scheduleRevision;
        next = 0;
        const platform = await new Promise(resolve => {
            chrome.runtime.getPlatformInfo(info => {
                resolve(chrome.runtime.lastError ? undefined : info);
            });
        });
        if ( revision !== scheduleRevision || µb.userSettings.autoUpdate === false ) { return; }
        try {
            const { [deferredKey]: stored } = await vAPI.storage.get(deferredKey);
            if ( revision !== scheduleRevision || µb.userSettings.autoUpdate === false ) { return; }
            if ( platform?.deferBackgroundAssetUpdates === true ) {
                const now = Date.now();
                const since = Number.isFinite(stored) && stored > 0 && stored <= now
                    ? stored
                    : now;
                if ( now - since < 24 * hour ) {
                    if ( since !== stored ) {
                        await vAPI.storage.set({ [deferredKey]: since });
                    }
                    if ( revision === scheduleRevision && µb.userSettings.autoUpdate !== false ) {
                        void µb.scheduleAssetUpdater({ updateDelay: hour });
                    }
                    return;
                }
            }
            if ( stored !== undefined ) {
                await vAPI.storage.remove(deferredKey);
            }
        } catch {
        }
        if ( revision === scheduleRevision && µb.userSettings.autoUpdate !== false ) {
            io.updateStart({ fetchDelay, auto: true });
        }
    });

    µb.scheduleAssetUpdater = async function(details = {}) {
        scheduleRevision += 1;"""

_DEFAULT_FILTER_LISTS = (
    'adguard-spyware-url',
    'block-lan',
    'curben-phishing',
    'ublock-cookies-easylist',
    'fanboy-cookiemonster',
)

_LOAD_SELECTED_LISTS = """\
µb.loadSelectedFilterLists = async function() {
    const bin = await vAPI.storage.get('selectedFilterLists');
    if ( bin instanceof Object && Array.isArray(bin.selectedFilterLists) ) {
        this.selectedFilterLists = bin.selectedFilterLists;
        return;
    }

    // https://github.com/gorhill/uBlock/issues/747
    //   Select default filter lists if first-time launch.
    const lists = await io.metadata();
    this.saveSelectedFilterLists(this.autoSelectRegionalFilterLists(lists));
};

µb.saveSelectedFilterLists = function(newKeys, append = false) {"""

_LOAD_SELECTED_LISTS_WITH_DEFAULTS = """\
const kryptonDefaultListsRevision = 1;

µb.loadSelectedFilterLists = async function() {
    const bin = await vAPI.storage.get([
        'selectedFilterLists', 'kryptonDefaultListsRevision',
    ]);
    if ( bin instanceof Object && Array.isArray(bin.selectedFilterLists) ) {
        this.selectedFilterLists = bin.selectedFilterLists;
        if ( bin.kryptonDefaultListsRevision >= kryptonDefaultListsRevision ) {
            return;
        }
        const added = [
KRYPTON_LIST_KEYS
        ].filter(key => this.selectedFilterLists.includes(key) === false);
        if ( added.length !== 0 ) {
            this.selfieManager.destroy();
        }
        await this.saveSelectedFilterLists(
            this.selectedFilterLists.concat(added), false, kryptonDefaultListsRevision
        );
        return;
    }

    // https://github.com/gorhill/uBlock/issues/747
    //   Select default filter lists if first-time launch.
    const lists = await io.metadata();
    await this.saveSelectedFilterLists(
        this.autoSelectRegionalFilterLists(lists), false, kryptonDefaultListsRevision
    );
};

µb.saveSelectedFilterLists = function(newKeys, append = false, defaultsRevision) {"""


def configure_filter_update_policy(source):
    """Apply the bundled filter policy only to the pinned scheduler."""
    content = source.read_bytes()
    old = _FILTER_UPDATE_START.encode()
    new = _FILTER_UPDATE_GUARD.encode()
    if content.count(old) != 1:
        raise ValueError('The pinned filter update entry point changed')
    source.write_bytes(content.replace(old, new))


def configure_default_filter_lists(assets, source):
    """Enable only the chosen stock lists and preserve later user choices."""
    content = assets.read_bytes()
    expected = json.loads(content)
    for key in _DEFAULT_FILTER_LISTS:
        entry = expected.get(key)
        if not entry or entry.get('content') != 'filters' or entry.get('off') is not True:
            raise ValueError(f'The pinned list is missing or no longer off: {key}')
        del entry['off']
        # The published registry uses one tab for top-level entries and two
        # for their fields. Remove just the verified list's default-off field.
        pattern = (rb'(?m)^(\t"' + re.escape(key.encode()) +
                   rb'": \{\r?\n(?:\t\t[^\r\n]*\r?\n)*?)\t\t"off": true,\r?\n')
        content, count = re.subn(pattern, rb'\1', content)
        if count != 1:
            raise ValueError(f'The pinned asset entry layout changed: {key}')
    if json.loads(content) != expected:
        raise ValueError('The staged default lists changed unrelated asset metadata')

    storage = source.read_bytes()
    list_keys = '\n'.join(f'            {json.dumps(key)},'
                          for key in _DEFAULT_FILTER_LISTS)
    patched_load = _LOAD_SELECTED_LISTS_WITH_DEFAULTS.replace(
        'KRYPTON_LIST_KEYS', list_keys)
    for before, after in (
        (_LOAD_SELECTED_LISTS, patched_load),
        ('    return vAPI.storage.set({ selectedFilterLists: newKeys });',
         """    const selection = { selectedFilterLists: newKeys };
    // Persist the one-time revision together with the selected lists.
    if ( defaultsRevision !== undefined ) {
        selection.kryptonDefaultListsRevision = defaultsRevision;
    }
    return vAPI.storage.set(selection);"""),
    ):
        old = before.encode()
        if storage.count(old) != 1:
            raise ValueError('The pinned filter list selection entry point changed')
        storage = storage.replace(old, after.encode())
    assets.write_bytes(content)
    source.write_bytes(storage)


def stage(source_tree, download_cache):
    """Replace the entire runtime payload; preserve only native build metadata."""
    config = configparser.ConfigParser()
    config.read(layout.KRYPTON_DEPS, encoding='utf-8')
    release = config['ublock_origin_official']
    archive = Path(download_cache) / release['download_filename']
    if not archive.exists():
        archive.parent.mkdir(parents=True, exist_ok=True)
        request = urllib.request.Request(release['url'], headers={'User-Agent': 'Krypton-build'})
        with urllib.request.urlopen(request, timeout=300) as response:
            payload = response.read()
    else:
        payload = archive.read_bytes()
    if hashlib.sha256(payload).hexdigest() != release['sha256']:
        raise ValueError(f'{archive.name} does not match the pinned official release SHA-256')
    if not archive.exists():
        archive.write_bytes(payload)

    third_party = Path(source_tree).resolve() / 'third_party'
    third_party.mkdir(parents=True, exist_ok=True)
    target = third_party / 'ublock'
    # Never follow a generated-tree symlink outside the source tree on replacement.
    if third_party.resolve() != third_party or target.resolve() != target:
        raise ValueError('uBlock staging paths must stay inside the source tree')

    with tempfile.TemporaryDirectory(prefix='.official-ublock-', dir=third_party) as directory:
        staged = Path(directory)
        prefix = release['strip_leading_dirs'] + '/'
        with zipfile.ZipFile(io.BytesIO(payload)) as bundle:
            for member in bundle.infolist():
                if member.is_dir():
                    continue
                if not member.filename.startswith(prefix):
                    raise ValueError(f'Unexpected official release path: {member.filename}')
                relative = PurePosixPath(member.filename[len(prefix):])
                if relative.is_absolute() or '..' in relative.parts or '\\' in str(relative) or ':' in str(relative):
                    raise ValueError(f'Unsafe official release path: {member.filename}')
                destination = staged / relative
                destination.parent.mkdir(parents=True, exist_ok=True)
                destination.write_bytes(bundle.read(member))

        configure_filter_update_policy(staged / 'js' / 'storage.js')
        configure_default_filter_lists(staged / 'assets' / 'assets.json',
                                       staged / 'js' / 'storage.js')
        manifest_path = staged / 'manifest.json'
        manifest = json.loads(manifest_path.read_text(encoding='utf-8'))
        if manifest['version'] != release['version']:
            raise ValueError('Official uBlock manifest version does not match deps.ini')
        manifest['key'] = PUBLIC_KEY
        manifest_path.write_text(json.dumps(manifest, indent=2, ensure_ascii=True) + '\n', encoding='utf-8')
        for name in ('BUILD.gn', 'generate_file_list.py', 'README.chromium'):
            shutil.copy2(layout.KRYPTON_CHROMIUM_SRC / 'third_party/ublock' / name, staged / name)

        if target.exists():
            shutil.rmtree(target)
        staged.rename(target)

    # The upstream unpacker stages this second archive too. It is only an input,
    # and must not leave a duplicate extension tree in the prepared sources.
    unpacked = third_party / 'ublock_official'
    if unpacked.exists():
        if unpacked.resolve() != unpacked:
            raise ValueError('Official uBlock unpack path must stay inside the source tree')
        shutil.rmtree(unpacked)
    print(f'Staged official uBlock Origin {release["version"]} (release signing identity).')
