#!/usr/bin/env python3
# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""Find a target's newest saved progress on GitHub, and drop superseded ones.

Progress outlives its run, so a build started days later continues from it.
Parts that other machines compiled carry the name of the progress they started
from, and only that progress may take them in.
Needs the gh command with GH_TOKEN, in a workflow of the same repository.
"""

import argparse
import json
import os
import subprocess
import sys

from targets import parse, progress_prefix, set_outputs

_KEEP = 2


def _api(*arguments):
    return subprocess.run(['gh', 'api', *arguments], check=True, capture_output=True,
                          text=True, encoding='utf-8').stdout


def _saved(prefix, run=None):
    """Unexpired progress of this repository's own runs, newest first."""
    repository = os.environ['GITHUB_REPOSITORY']
    scope = f'/runs/{run}' if run else ''
    pages = json.loads(_api('--paginate', '--slurp',
                            f'repos/{repository}/actions{scope}/artifacts?per_page=100'))
    found = []
    for page in pages:
        for item in page['artifacts']:
            origin = item['workflow_run']
            if item['name'].startswith(prefix) and not item['expired'] and \
                    origin['head_repository_id'] == origin['repository_id']:
                found.append(item)
    return sorted(found, key=lambda item: item['created_at'], reverse=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command', choices=('find', 'prune'))
    parser.add_argument('--target', type=parse, required=True)
    parser.add_argument('--fresh', action='store_true',
                        help="ignore every other run's progress")
    args = parser.parse_args()
    if args.command == 'find':
        run = os.environ['GITHUB_RUN_ID'] if args.fresh else None
        saved = _saved(progress_prefix(args.target), run)
        if saved:
            name = saved[0]['name']
            set_outputs(name=name, run=saved[0]['workflow_run']['id'],
                        parts=f'part-{name.removeprefix("progress-")}-')
            print(f'Continuing from {saved[0]["size_in_bytes"] / 1e9:.2f} GB saved at '
                  f'{saved[0]["created_at"]}')
        else:
            set_outputs(name='', run='', parts=f'part-{args.target}-')
            print('No saved progress; starting from the beginning')
        return
    # Older Chromium versions go too: nothing can continue from them.
    for item in _saved(f'progress-{args.target}-')[_KEEP:]:
        _api('--method', 'DELETE',
             f'repos/{os.environ["GITHUB_REPOSITORY"]}/actions/artifacts/{item["id"]}')
        print('Removed superseded', item['name'])


if __name__ == '__main__':
    sys.exit(main())
