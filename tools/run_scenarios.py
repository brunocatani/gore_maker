"""Render every scenario on the software rasteriser and compare with its approved images.

Usage: python -I run_scenarios.py [name ...] [--approve]

Each scenarios/<name>.json renders into local/out/<name>/ and is compared with
tests/reference/<name>/. A changed image leaves <image>_changed.png beside it
with the differing pixels marked. --approve makes the images just rendered the
reference: use it after looking at them, when the change is the one intended.
Exit code 1 when a scenario failed.
"""
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
EXE = ROOT / 'build-fast' / 'Release' / 'gore_maker.exe'
REASONS = {0: 'same', 2: 'paint missed the skin', 3: 'images changed'}


def main():
    arguments = [a for a in sys.argv[1:] if a != '--approve']
    approve = '--approve' in sys.argv[1:]
    if not EXE.is_file():
        raise SystemExit(f'{EXE} is not built')
    scenarios = sorted((ROOT / 'scenarios').glob('*.json'))
    if arguments:
        scenarios = [s for s in scenarios if s.stem in arguments]
    failed = 0
    for scenario in scenarios:
        out = ROOT / 'local' / 'out' / scenario.stem
        reference = ROOT / 'tests' / 'reference' / scenario.stem
        if out.is_dir():
            shutil.rmtree(out)
        command = [str(EXE), 'render', str(scenario), '--out', str(out), '--software']
        if not approve:
            command += ['--reference', str(reference)]
        result = subprocess.run(command, capture_output=True, text=True)
        if approve and result.returncode == 0:
            if reference.is_dir():
                shutil.rmtree(reference)
            reference.mkdir(parents=True)
            for image in sorted(out.glob('*.png')):
                shutil.copy2(image, reference / image.name)
            print(f'{scenario.stem}: approved {len(list(reference.glob("*.png")))} images')
            continue
        print(f'{scenario.stem}: {REASONS.get(result.returncode, "failed")}')
        if result.returncode:
            failed += 1
            print('  ' + (result.stdout + result.stderr).strip().replace('\n', '\n  '))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
