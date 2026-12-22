"""沿用交付工程的 STEP 与求解参数，只将时间步长减半。"""
from run_cases import CASE, WORK, read, write, sha
from pathlib import Path
import argparse
import subprocess
import shutil
import sys


def refine(prefix, run):
    dest = WORK / 'variants' / run
    dest.mkdir(parents=True, exist_ok=False)
    files = []
    for number in range(1, 7 if prefix == 'H' else 5):
        source, = CASE.rglob(f'{prefix}{number:02d}_*.motion.json')
        model = read(source)
        step = source.parent / model['geometryExchange']['stepFile']
        assert step.parent == source.parent and sha(step) == model['geometryExchange']['sha256'].lower()
        if not (dest / step.name).exists():
            shutil.copy2(step, dest / step.name)
        assert sha(dest / step.name) == sha(step)
        model['motionData']['scenarios'][0]['stepSize'] /= 2
        write(dest / source.name, model)
        files.append(dest / source.name)
    return files


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('prefix', choices=('H', 'T'))
    parser.add_argument('run')
    args = parser.parse_args()
    runner = Path(__file__).with_name('run_cases.py')
    files = refine(args.prefix, args.run)
    subprocess.run([sys.executable, '-X', 'utf8', '-u', '-B', runner, args.run, *files,
                    '--instance', 'bench'], check=True)
