"""Run the window's own test: tests/window/actions.json carried out by the window, unshown.

Usage: python -I run_window_test.py

The window opens a copy of scenarios/blank.json in local/window, does what the
actions list says (every way a tool is aimed, the camera, time, saving), writes
its pictures there and saves what it did as a scenario. That scenario is then
rendered by the command line: it must lay every entry on the skin. The pictures
come from the graphics card, so they are looked at and not compared.
"""
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
EXE = ROOT / 'build-fast' / 'Release' / 'gore_maker.exe'


def main():
    work = ROOT / 'local' / 'window'
    work.mkdir(parents=True, exist_ok=True)
    text = (ROOT / 'scenarios' / 'blank.json').read_text(encoding='ascii')
    blank = json.loads('\n'.join(line for line in text.split('\n') if not line.strip().startswith('//')))
    # The copy lies one folder deeper under local/ than scenarios/ lies under the root.
    blank['actor'] = '../cooked/' + Path(blank['actor']).name
    blank['flesh'] = {key: '../data/' + value.split('/local/data/')[1] for key, value in blank['flesh'].items()}
    (work / 'blank.json').write_text(json.dumps(blank, indent=1), encoding='ascii')
    recorded = work / 'window_recorded.json'
    recorded.unlink(missing_ok=True)
    acted = subprocess.run([str(EXE), 'open', str(work / 'blank.json'), '--do', str(ROOT / 'tests' / 'window' / 'actions.json'), '--out', str(work)],
                           capture_output=True, text=True)
    print(''.join(line + '\n' for line in acted.stdout.split('\n') if line and not line.startswith('[')), end='')
    if acted.returncode != 0 or not recorded.exists():
        print(acted.stderr)
        raise SystemExit(f'the window failed (exit {acted.returncode})')
    replayed = subprocess.run([str(EXE), 'render', str(recorded), '--out', str(work / 'replayed'), '--software'], capture_output=True, text=True)
    print(replayed.stdout.strip().split('\n')[-1])
    if replayed.returncode != 0:
        print(replayed.stderr)
        raise SystemExit(f'the recorded scenario did not replay (exit {replayed.returncode})')
    print(f'window test passed; pictures in {work}')


if __name__ == '__main__':
    sys.exit(main())
