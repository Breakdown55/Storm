"""Run from any directory after building Storm."""
from pathlib import Path
import subprocess
import re

ROOT = Path(__file__).resolve().parents[1]
EXE = ROOT / 'Storm.exe'

def run(*args, commands=''):
    return subprocess.run([EXE, *args], cwd=ROOT, input=commands, text=True,
                          capture_output=True, timeout=120, check=True).stdout

def main():
    counts = [9, 81, 658, 4265, 27117, 167140, 1049442]
    result = run('perft', str(len(counts)))
    assert [int(s.split()[1]) for s in result.splitlines() if re.match(r'^\d+ ',s)] == counts
    commands = '''hub
set-param name=threads value=1
set-param name=bb-size value=0
set-param name=tt-size value=18
init
new-game
pos start
state
level depth=6
go analyze
quit
'''
    reply = run('hub', commands=commands)
    assert 'id name=Storm version=1.0 ' in reply, reply
    assert 'ready' in reply and 'error' not in reply.lower(), reply
    legal = re.search(r'legal="([^"]+)"', reply).group(1).split()
    assert len(legal) == 9 and re.search(r'done move=(\S+)', reply).group(1) in legal
    print('Start position counts, Hub identity, evaluation and legal move passed.')

if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('Enable assertions')
    main()
