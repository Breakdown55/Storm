"""Run from any directory after building Storm."""
from pathlib import Path
import subprocess
import re

ROOT = Path(__file__).resolve().parents[1]
EXE = ROOT / 'Storm.exe'

def run(*args, commands=''):
    return subprocess.run([EXE, *args], cwd=ROOT, input=commands, text=True,
                          capture_output=True, timeout=120, check=True).stdout


def check_node_limits(legal):
    # Cover small searches, exact batch boundaries and a partial final batch.
    budgets = (1, 511, 512, 513, 2048, 8193, 65536, 560000)
    for threads in (1, 4, 16):
        commands = [
            'hub',
            f'set-param name=threads value={threads}',
            'set-param name=bb-size value=0',
            'set-param name=tt-size value=18',
            'init',
        ]
        for limit in budgets:
            commands.extend(['new-game', 'pos start', f'level nodes={limit}', 'go analyze'])
        commands.extend(['state', 'quit', ''])
        reply = run('hub', commands='\n'.join(commands))
        assert 'error' not in reply.lower(), reply
        searches = reply.split('done move=')
        assert len(searches) == len(budgets) + 1, reply
        for i, limit in enumerate(budgets):
            counts = re.findall(r'\bnodes=(\d+)', searches[i])
            assert counts and int(counts[-1]) == limit, (threads, limit, counts)
            assert searches[i + 1].split()[0] in legal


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
    check_node_limits(legal)
    print('Start position counts, Hub identity, evaluation, legal moves and node limits passed.')

if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('Enable assertions')
    main()
