"""Run from any directory after building Storm."""
import argparse
from pathlib import Path
import subprocess
import re

ROOT = Path(__file__).resolve().parents[1]
EXE = ROOT / 'Storm.exe'

def run(*args, commands=''):
    return subprocess.run([EXE, *args], cwd=ROOT, input=commands, text=True,
                          capture_output=True, timeout=120, check=True).stdout


def check_move_effects():
    # Each case gives the starting FEN, Hub moves, final FEN and king-only clock.
    cases = [
        # A capture can end on its starting square.
        ('W:W28:B12,13,22,23', '28x28x12x13x22x23', 'B:W28:B', 0),
        ('W:WK28:B12,13,22,23', '28x28x12x13x22x23', 'B:WK28:B', 0),
        # Passing through the last rank leaves a man uncrowned.
        ('W:W13:B7,8', '13x11x7x8', 'B:W11:B', 0),
        ('W:W13:B8', '13x2x8', 'B:WK2:B', 0),
        ('B:W43:B38', '38x49x43', 'W:W:BK49', 0),
        # Flying kings can land several squares past the last victim.
        ('W:WK26:B12,13,21,22', '26x35x12x13x21', 'B:WK35:B22', 0),
        ('W:WK46:B5', '46-37', 'B:WK37:B5', 1),
        ('W:WK46:B5', '46-37 5-10', 'W:WK37:B10', 0),
    ]
    commands = [
        'hub',
        'set-param name=book value=false',
        'set-param name=threads value=1',
        'set-param name=bb-size value=0',
        'set-param name=tt-size value=18',
        'init',
    ]
    for start, moves, _, _ in cases:
        commands.extend([f'pos fen={start} moves="{moves}"', 'state'])
    commands.extend(['quit', ''])
    reply = run('hub', commands='\n'.join(commands))
    assert 'error' not in reply.lower(), reply
    states = [line for line in reply.splitlines() if line.startswith('state ')]
    assert len(states) == len(cases), reply
    for case, state in zip(cases, states):
        _, _, expected, quiet = case
        fields = state.split()
        assert f'fen={expected}' in fields, (case, state)
        assert f'quiet={quiet}' in fields, (case, state)


def check_capture_branches():
    # From 23 the jump to 34 stops after two captures. Both routes
    # through 14 capture three, so the shorter branch must be absent.
    cases = [
        ('W:W32:B9,19,20,28,29', '32x3x9x19x28 32x25x19x20x28', '32x23x14x3 32x23x14x25'),
        ('B:W22,23,31,32,42:B19', '19x26x23x31x32 19x48x23x32x42', '19x28x37x26 19x28x37x48'),
    ]
    commands = [f'pos fen={fen}\nstate' for fen, _, _ in cases]
    reply = run('hub', commands='\n'.join(commands + ['quit', '']))
    states = [line for line in reply.splitlines() if line.startswith('state ')]
    assert len(states) == len(cases) and 'error' not in reply.lower(), reply
    for (_, moves, paths), state in zip(cases, states):
        assert f'legal="{moves}"' in state, state
        assert f'paths="{paths}"' in state, state


def check_cached_capture_replies():
    # Each forced Black jump leaves White two ways to capture different
    # pieces between the same squares. Only one gives the winning reply.
    cases = [
        ('B:W9,K27:B3,21,29,32,34', '3x14x9', '27x26x14x21x32x34'),
        ('B:WK2,11:BK8,16,27,28,44', '16x7x11', '2x2x7x8x27x44'),
    ]
    commands = [
        'hub',
        'set-param name=threads value=1',
        'set-param name=book value=false',
        'set-param name=bb-size value=0',
        'set-param name=tt-size value=18',
        'init',
    ]
    for fen, _, _ in cases:
        commands.append('new-game')
        # Repeat the position without clearing the transposition table.
        for depth in (6, 1):
            commands.extend([f'pos fen={fen}', f'level depth={depth}', 'go analyze'])
    commands.extend(['state', 'quit', ''])
    reply = run('hub', commands='\n'.join(commands))
    assert 'error' not in reply.lower(), reply
    results = reply.split('done move=')
    assert len(results) == 2 * len(cases) + 1, reply
    for i, (fen, first, expected) in enumerate(cases):
        for result in results[2 * i:2 * i + 2]:
            info = [line for line in result.splitlines() if line.startswith('info ')][-1]
            line = re.search(r'pv="([^"]+)"', info).group(1).split()
            assert line[:2] == [first, expected], (fen, info)


def check_pattern_scores():
    # Hub's state command compares the packed evaluator with the scalar one.
    # Try every ten-bit lookup index in each row pair, including 1023.
    commands = [
        'hub',
        'set-param name=threads value=1',
        'set-param name=bb-size value=0',
        'set-param name=tt-size value=18',
        'init',
    ]
    for pair in range(5):
        color = 'b' if pair < 2 else 'w'
        for mask in range(1024):
            board = ['e'] * 50
            board[10 if pair == 0 else 0] = 'b'
            board[39 if pair == 4 else 49] = 'w'
            for bit in range(10):
                if mask & (1 << bit):
                    board[10 * pair + bit] = color
            commands.extend(['pos pos=W' + ''.join(board), 'state'])
    commands.extend(['quit', ''])
    reply = run('hub', commands='\n'.join(commands))
    assert 'error' not in reply.lower(), [s for s in reply.splitlines() if 'error' in s.lower()][:2]
    assert reply.count(' classic=') == 5 * 1024


def check_interrupted_search():
    # At depth 10 the score of 40-34 exceeds the window after 48-42
    # has already been scored. Stop just as the wider search begins.
    commands = '''hub
set-param name=threads value=1
set-param name=book value=false
set-param name=bb-size value=0
set-param name=tt-size value=19
init
new-game
pos pos=WWbbeebeeebbebbeebeeebewebbeweeeeeeweeewweewweeewew
level nodes=124404
go analyze
state
quit
'''
    reply = run('hub', commands=commands)
    assert 'error' not in reply.lower(), reply
    info = [line for line in reply.splitlines() if line.startswith('info ')][-1]
    assert 'nodes=124404 ' in info and 'bound=lower' in info, reply
    assert 'pv="40-34' in info and 'done move=40-34' in reply, reply


def check_forced_guard_trade():
    # 9-14 20x9 4x13 gives up Black's last back-row guard. White can
    # later offer 34-30 to draw 24 away and clear the route for 25-20.
    # Several defenses work. Only rule out the risky exchange here.
    cases = [
        ('Beeebebebbeeeeeebebbwebeeebeeeweeeeeeeeweweweewwwwe', '9-14'),
        ('Webbbbeebebebeeeeeeeebeeeweeewebwweweeeeeewweweweee', '42-37'),
    ]
    for board, trade in cases:
        commands = f'''hub
set-param name=threads value=1
set-param name=book value=false
set-param name=bb-size value=0
set-param name=tt-size value=20
init
new-game
pos pos={board}
state
level nodes=1600000
go analyze
state
quit
'''
        reply = run('hub', commands=commands)
        assert 'error' not in reply.lower(), reply
        legal = re.search(r'legal="([^"]+)"', reply).group(1).split()
        chosen = re.search(r'done move=(\S+)', reply).group(1)
        assert trade in legal and chosen in legal and chosen != trade, reply
        assert 'nodes=1600000 ' in reply, reply


def check_king_traps():
    # A depth-one search reaches each promotion through forced captures.
    # A quiet sacrifice then forces the new king onto a losing square.
    # Replay the refutation as well as checking that Storm avoids the bait.
    cases = [
        ('W:W26,31,32,33,35,36,38,39,47,48:B3,6,7,8,11,16,17,18,20,24',
         '26-21 17x28x21x31x32 33x2x8x18x28 20-25 2x30x24 25x32x30x38x39'),
        ('B:W25,26,27,28,33,35,37,39,43:B3,6,12,13,15,16,18,19,24',
         '15-20 25x23x19x20 18x49x23x33x43 28-22 49x21x27 26x30x12x13x21x24'),
        ('B:W23,26,29,30,31,37,38,39,41,42,43,44,45,46,48,49:B1,3,4,6,7,8,9,11,12,13,14,15,16,17,22',
         '12-18 23x21x17x18 16x47x21x31x41 38-33 47x38x42 43x32x38'),
        ('B:W23,28,31,32,40,43,44,48:B2,8,9,11,14,16,17,24',
         '14-19 23x21x8x9x17x19 16x49x21x32x43 40-35 49x40x44 35x44x40'),
    ]
    commands = [
        'hub', 'set-param name=threads value=1', 'set-param name=book value=false',
        'set-param name=bb-size value=0', 'set-param name=tt-size value=18', 'init',
    ]
    for fen, line in cases:
        offer = ' '.join(line.split()[:4])
        commands.extend([
            'new-game', f'pos fen={fen}', 'state', 'level depth=1', 'go think',
            f'pos fen={fen} moves="{offer}"', 'state',
            f'pos fen={fen} moves="{line}"', 'state',
        ])
    commands.extend(['quit', ''])
    reply = run('hub', commands='\n'.join(commands))
    assert 'error' not in reply.lower(), reply
    states = re.findall(r'^state pos=(\w+).*? legal=("[^"]*"|\S+)', reply, re.MULTILINE)
    choices = re.findall(r'^done move=(\S+)', reply, re.MULTILINE)
    assert len(states) == 3 * len(cases) and len(choices) == len(cases), reply
    for i, (fen, line) in enumerate(cases):
        (start, legal), (offered, jumps), (after, _) = states[3*i:3*i+3]
        bait = line.split()[0]
        moves = legal.strip('"').split()
        assert start[0] == fen[0] and bait in moves
        assert fen[0] in offered[1:] and fen[0] not in after[1:]
        assert jumps.strip('"').split() == [line.split()[4]], (fen, jumps)
        assert choices[i] in moves and choices[i] != bait, (fen, choices[i])


def check_studies():
    # Reversing the board and swapping colors should reverse each move.
    def reverse(board):
        turn = 'B' if board[0] == 'W' else 'W'
        return turn + board[:0:-1].translate(str.maketrans('wb', 'bw'))

    studies = {}
    for name, size in [('centre-studies', 6), ('position-studies', 16)]:
        lines = (ROOT / 'data' / name).read_text().splitlines()
        assert len(lines) == size
        for row in lines:
            board, move, depth, nodes = row.split()
            assert board not in studies and 0 < int(depth) <= 90 and int(nodes) == 260000000
            studies[board] = (move, 'defence40')

    # Defend before the promotion race. The other line starts with
    # 17-22 27-21 22-28 21-17 12x21 26x17 and gives White a runner.
    race = 'Beeebeeebbeebebwebbbeeeebwwweeweeeeweebeweeewweewew'
    assert studies[race][0] == '8-13'

    # After 21-26 38-33 14-19, Black can answer 33x31 with 26x37.
    exchange = 'Bbeeeeeeeebeeebebeeebbeeeeebbeeebeewwewwweewewwewee'
    # With 13 men left, 41-36 meets 27-31 with 36x27. The tempting
    # 49-43 lets Black advance on the same wing without being captured.
    blockade = 'Wbebbeebeeeeeeewweeeeeeeeeebwbeeeeeeeeeweweeeeeeeww'
    # After 34-30 8-13 30-25, Black can sacrifice on 29, 32 and 21
    # to land on 42. Playing 38-32 first occupies the second square.
    defense = 'Weeeeeeebeeeeebbebbeebbbweeebeeeeewewwwwweeweeeeewe'
    # After 17-21 18-12, Black can play 24-29 23x34 before 21-26.
    # Advancing to 26 immediately lets White slip through with 23-18.
    attack = 'Beebbeeeeeebeeeeebweeeewbeebeeeeeeewbewweeeeeeeweew'
    # After 46-41, Black can play 14-19 to attack the man on 24.
    # Play 31-27 first and keep the option of 46-41 for the next turn.
    wing = 'Webbbebebbeebbbbbbeebeeewbeewwewwwweeewwweeeewwewwe'
    # After 34-29 20-25, support the man on 29 and keep 32-28 available.
    support = 'Wbbbbbbbbbbbbbbbbbbbeeeeebeeewewwwewwwwwwwwwwwwwwww'
    expected_studies = {
        exchange: ('21-26', 36),
        reverse(exchange): ('30-25', 36),
        blockade: ('41-36', 34),
        reverse(blockade): ('10-15', 36),
        defense: ('38-32', 43),
        reverse(defense): ('13-19', 42),
        attack: ('17-21', 40),
        reverse(attack): ('34-30', 40),
        wing: ('31-27', 29),
        reverse(wing): ('20-24', 29),
        support: ('40-34', 29),
        reverse(support): ('11-17', 29),
    }
    for row in (ROOT / 'data' / 'studies35').read_text().splitlines():
        board, move, depth, nodes = row.split()
        if board in expected_studies:
            expected_move, min_depth = expected_studies[board]
            assert board not in studies and move == expected_move
            assert int(depth) >= min_depth
            assert int(nodes) == 1_000_000_000
            studies[board] = (move, 'studies35')
    assert expected_studies.keys() <= studies.keys()

    commands = [
        'hub',
        'set-param name=book value=true',
        'set-param name=threads value=1',
        'set-param name=bb-size value=0',
        'set-param name=tt-size value=18',
        'init',
    ]
    for board, (move, source) in studies.items():
        separator = 'x' if 'x' in move else '-'
        squares = [51 - int(s) for s in move.split(separator)]
        # Hub capture notation lists the captured squares in ascending order.
        expected = squares[:2] + sorted(squares[2:])
        assert studies[reverse(board)] == (separator.join(map(str, expected)), source)
        commands.extend([
            'new-game', f'pos pos={board}', 'level move-time=0.1', 'go think',
            f'pos pos={board}', 'level nodes=8192', 'go analyze',
        ])
    # A pending quit would interrupt the last interactive search.
    commands.extend(['state', 'quit', ''])
    reply = run('hub', commands='\n'.join(commands))
    assert 'error' not in reply.lower(), reply
    results = reply.split('done move=')
    assert len(results) == 2 * len(studies) + 1, reply
    for i, (move, source) in enumerate(studies.values()):
        assert f'source={source}' in results[2 * i], reply
        analysis = results[2 * i + 1]
        assert analysis.split()[0] == move, (move, analysis)
        assert 'source=search' in analysis and 'nodes=8192 ' in analysis, analysis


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


def check_interrupted_wins():
    # Search with six-piece tables. Eight-piece tables independently
    # identify the only winning move for each position. Stop one node
    # after the winning move exceeded the current aspiration window.
    cases = [
        ('B:W13,26,35,44:B10,33,43,45', 170560, '33-39'),
        ('B:W27,30,37,39:B8,14,17,38', 72183, '14-19'),
        ('B:W23,26,42,45:B24,27,36,40', 628, '36-41'),
        ('W:W7,18,20,28:B9,10,17,39', 3896, '7-2'),
    ]
    commands = [
        'hub', 'set-param name=threads value=1', 'set-param name=book value=false',
        'set-param name=tt-size value=18', 'set-param name=bb-size value=6', 'init',
    ]
    for fen, nodes, _ in cases:
        commands.extend(['new-game', f'pos fen={fen}', f'level nodes={nodes}', 'go analyze'])
    commands.extend(['state', 'quit', ''])
    reply = run('hub', commands='\n'.join(commands))
    assert 'error' not in reply.lower(), reply
    results = reply.split('done move=')
    assert len(results) == len(cases) + 1, reply
    for i, (fen, nodes, move) in enumerate(cases):
        info = [s for s in results[i].splitlines() if s.startswith('info ')][-1]
        assert results[i + 1].split()[0] == move, (fen, info)
        assert f'nodes={nodes}' in info.split() and 'bound=lower' in info, (fen, info)
        assert float(re.search(r'\bscore=([\d.-]+)', info).group(1)) > 80, (fen, info)
    print(f'{len(cases)} interrupted wins passed with six-piece tables.')


def check_conversions(pieces):
    check_interrupted_wins()
    # Use local WLD data only when explicitly requested. In both promotion
    # cases the opponent's side of the new table is missing. A labelled
    # king move must not hide the unique winning man move.
    cases = [
        ('B:WK16,25,34:B14,15,K20,41', '', {'41-46'}),
        ('W:W7,34,35,K50:BK2,15,25', '', {'7-1'}),
        # A second occurrence is legal. Five proven alternatives keep the
        # win without allowing the same king manoeuvre to repeat.
        ('W:WK18,22,K44,45:BK8,24,35', '44-39 8-3 39-44 3-8',
         {'18-1', '18-7', '18-23', '18-34', '18-40'}),
        # 50-11 would be a third occurrence. The win via 7-1 requires
        # looking past a missing table entry.
        ('B:W7,K11,34,35:BK2,15,25', '2-13 11-50 13-2 50-11 2-13 11-50 13-2',
         {'7-1'}),
    ]
    if pieces == 8:
        cases.append(('W:WK4,K6,7,K26,47:BK15,K34,36', '', {'7-1', '7-2'}))
        # Black loses in the history-free table. All the missing replies
        # give up a king immediately. Allow any of the nine quiet defenses.
        cases.append(('B:WK16,K22,K26,K34,47:BK5,K19,36', '',
                      {'5-10', '5-14', '19-2', '19-10', '19-14', '19-24',
                       '19-35', '19-41', '19-46'}))

    commands = [
        'hub', 'set-param name=threads value=1', 'set-param name=book value=false',
        'set-param name=tt-size value=18', 'set-param name=egdb-cache value=64',
        f'set-param name=bb-size value={pieces}', 'init',
    ]
    # Two routes to the identical position. First a loss, then a draw.
    cycle = '34-12 37-5 12-34'
    quiet = (
        '43-49 18-22 49-32 8-3 32-19 22-11 19-10 11-22 10-4 22-28 '
        '4-27 12-7 27-36 28-44 36-41 26-21 41-36 3-8 36-4 7-23 '
        '4-15 23-37 15-20 37-19 20-47 8-3 47-42 21-17 42-29 17-39 '
        '29-38 3-26 38-49 44-50 49-16 19-10 16-38 39-17 38-16 50-39 '
        '16-7 26-37 7-1 10-5 1-18 37-42 18-27 5-19 27-36'
    )
    # FEN, history, required move (if unique), final score.
    claims = [
        ('B:WK37:BK9,K25,K34,K38', cycle, None, -90),
        ('B:WK37:BK9,K25,K34,K38', f'{cycle} 5-37 {cycle}', '5-37', 0),
        ('B:W6,15,K19:BK1,K4,K48,K50', '1-12 19-32 12-29 32-5 29-1 5-19 1-18 19-35 18-1',
         '35-19', 0),
        # Black has a win and must avoid the immediate draw by 9-4.
        ('W:WK40:BK4,K15,K21,K31', '40-44 4-9 44-40 9-4 40-44 4-9 44-40', None, 90),
        # Four kings win against one, but every legal move here reaches
        # the 25-move limit. No position in this history occurs twice.
        ('B:WK8,K12,K18,K26:BK43', quiet, None, 0),
        # Last ply of the short material clock. In the second position
        # capturing the last opposing piece still wins immediately.
        ('B:WK11,K24,K30:BK10', '10-14 24-15 14-32 11-50 32-41 15-4 41-23 30-13 23-14',
         None, 0),
        ('B:WK4,K12,K24:BK10', '10-41 24-13 41-5 12-8 5-28 8-12 28-6 13-36 6-22',
         None, 99.99),
    ]
    for fen, moves, _ in cases:
        commands.extend(['new-game', f'pos fen={fen} moves="{moves}"',
                         'level nodes=100000', 'go think'])
    for fen, moves, _, _ in claims:
        commands.extend(['new-game', f'pos fen={fen} moves="{moves}"',
                         'level nodes=10000', 'go think'])
    commands.extend(['state', 'quit', ''])
    reply = run('hub', commands='\n'.join(commands))
    assert 'error' not in reply.lower(), reply
    results = re.findall(r'^done move=(\S+)', reply, re.MULTILINE)
    assert len(results) == len(cases) + len(claims), reply
    for (fen, _, expected), actual in zip(cases, results):
        assert actual in expected, (fen, actual, expected)
    searches = reply.split('done move=')[:-1]
    for i, (fen, _, move, score) in enumerate(claims, start=len(cases)):
        info = [s for s in searches[i].splitlines() if s.startswith('info ')][-1]
        assert f'score={score:.2f}' in info.split(), (fen, info)
        if move is not None:
            assert results[i] == move, (fen, results[i], info)
        if score == 0:
            assert 'source=rule' in info, (fen, info)
        if score == 90:
            assert results[i] != '9-4', (fen, info)
    print(f'{len(results)} endgame checks passed with {pieces}-piece tables.')


def main():
    counts = [9, 81, 658, 4265, 27117, 167140, 1049442]
    result = run('perft', str(len(counts)))
    assert [int(s.split()[1]) for s in result.splitlines() if re.match(r'^\d+ ',s)] == counts
    commands = '''hub
set-param name=threads value=1
set-param name=bb-size value=0
set-param name=tt-size value=18
init
set-param name=move-overhead value=0
hub
set-param name=move-overhead value=12
hub
new-game
pos start
state
level depth=6
go analyze
quit
'''
    reply = run('hub', commands=commands)
    assert 'id name=Storm version=1.0 ' in reply, reply
    overhead = re.findall(r'^param name=move-overhead value=(\d+) type=int min=0 max=1000$',
                          reply, re.MULTILINE)
    assert overhead == ['12', '0', '12'], reply
    assert 'ready' in reply and 'error' not in reply.lower(), reply
    legal = re.search(r'legal="([^"]+)"', reply).group(1).split()
    assert len(legal) == 9 and re.search(r'done move=(\S+)', reply).group(1) in legal
    check_move_effects()
    check_capture_branches()
    check_cached_capture_replies()
    check_pattern_scores()
    check_interrupted_search()
    check_forced_guard_trade()
    check_king_traps()
    check_studies()
    check_node_limits(legal)
    print('Position counts, Hub identity, evaluation, moves, studies and node limits passed.')

if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('Enable assertions')
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--endgames', type=int, choices=(7, 8),
                        help='Run optional conversion tests with installed tables.')
    parser.add_argument('--engine', type=Path, default=EXE)
    args = parser.parse_args()
    EXE = args.engine.resolve()
    if args.endgames:
        check_conversions(args.endgames)
    else:
        main()
