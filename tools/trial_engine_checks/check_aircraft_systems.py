"""复核航空系统交付算例、几何绑定和六轮落震台的时程。仅用 Python 标准库。"""
import argparse
import csv
import hashlib
import json
import math
import re
from pathlib import Path


def check(ok, why):
    if not ok:
        raise ValueError(why)


def read(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))


def rows(path):
    with path.open(encoding='utf-8-sig', newline='') as f:
        return list(csv.reader(f))


def check_assembly(path):
    data = read(path)
    g = data['geometryExchange']
    step = path.parent / g['stepFile']
    check(step.resolve().parent == path.parent.resolve() and step.suffix.lower() == '.step', path)
    check(hashlib.sha256(step.read_bytes()).hexdigest() == g['sha256'], f'{step.name} 摘要')
    motion = data['motionData']
    bodies = {b['id']: b for b in motion['bodies']}
    check(len(bodies) == len(motion['bodies']) == 10 and len(motion['joints']) == 9, path)
    check(set(bodies) == {b['bodyId'] for b in g['bindings']}, '运动体绑定')
    parts = sorted(i for b in g['bindings'] for i in b['partIds'])
    check(len(parts) == len(set(parts)) == 65 and parts == sorted(p['partId'] for p in g['parts']), '零件绑定')
    for pair in motion['joints']:
        check(pair['actionBodyId'] in bodies and pair['baseBodyId'] in bodies, pair['id'])
    return data


def check_rig(folder, recomputed):
    data = check_assembly(folder / '落震台.motion.json')
    md = data['motionData']
    bodies = {b['id']: b for b in md['bodies']}
    contacts = sorted(md['contacts'], key=lambda item: item['id'])
    check(len(contacts) == len({c['actionBodyId'] for c in contacts}) == 6, '机轮数')
    check(len(data['aircraftStruts']) == 1 and not md.get('drives'), '落震台支柱和驱动')
    for c in contacts:
        check(c['baseBodyId'] == 1 and c['stiffness'] == 1600 and not c['frictionEnabled'], '接地条件')
        check(c['analyticContact']['actionShape']['radius'] == 460, '轮胎半径')
    check(all(bodies[i]['initialVelocity']['z'] == -1500 for i in range(2, 11)), '下沉速度')
    check([bodies[i]['mass'] for i in range(2, 11)] == [5600, 95, 180] + [85] * 6, '质量')
    s, = md['scenarios']
    check((s['stepSize'], s['endTime'], s['gravity']['z']) == (0.0005, 0.4, -9806.65), '时轴或重力')
    head, *series = rows(folder / '六轮落震时程.csv')
    names = [bodies[c['actionBodyId']]['name'] for c in contacts]
    check([key.split(' ')[0] for key in head[8:14]] == names, '机轮列与接触的对应')
    check(len(series) == 801 and len(head) == 15, '帧数或列数')
    numeric = [list(map(float, row)) for row in series]
    for i, row in enumerate(numeric):
        check(len(row) == len(head) and all(map(math.isfinite, row)), f'采样行 {i}')
        check(abs(row[0] - i * s['stepSize']) < 1e-10, '时轴')
        check(abs(row[2] - sum(row[4:8])) < 1e-6, '支柱轴力和分量')
        check(min(row[8:14]) >= 0 and abs(sum(row[8:14]) - row[14]) < 1e-6, '各轮区间峰值之和')
    check(numeric[0][3] == 3 and numeric[0][14] == 0, '初充气压或初始接地')
    for index, ref, time in [(1, 291.54218, .3375), (2, 98475.17632, .1675), (3, 7.31686, .257)]:
        peak = max(numeric, key=lambda v: v[index])
        check(abs(peak[index] - ref) < .0001 and abs(peak[0] - time) < 1e-8, head[index])
    if recomputed is not None:
        first, second = (recomputed / name for name in ['loads.csv', 'reopened.csv'])
        check(first.read_bytes() == second.read_bytes(), '台架副本搬移复算')
        actual = rows(first)[1:]
        check(len(series) == len(actual), '复算帧数')
        for i, (x, y) in enumerate(zip(numeric, actual)):
            check(len(y) == 14 and all(math.isclose(x[k], float(v), rel_tol=2e-6, abs_tol=1e-4)
                                       for k, v in enumerate(y)), f'复算差异，帧 {i}')
    print('六轮落震台 65 个实体，6 路轮载，801 帧，分力与时间轴通过')


def check_folder(path, rig):
    files = sorted(path.glob('*.airsystem.json'))
    check(len(files) == 15, '十五个航空试验')
    count = 0
    for i, file in enumerate(files, 1):
        plan = read(file)
        check(file.name.startswith(f'{i:02} ') and plan['format'] == 'MxMotion.AircraftSystem' and
              plan['version'] == 1, file.name)
        names = [port['name'] for port in plan['ports']]
        check(len(names) == len(set(names)) and {gear['socket'] for gear in plan['gears']} == set(names),
              file.name + ' 安装口')
        for mode in plan['modes']:
            check(set(mode['shape']) == set(names) and mode['frequency_Hz'] > 0, file.name + ' 振型')
        count += math.prod(len(axis['valuesSI']) for axis in plan['variations'])
        if i == 4:
            check(plan['test'] == 'taxi' and [len(x['wheels']) for x in plan['gears']] == [2, 6, 6],
                  '滑行越障轮组')
            v = plan['valuesSI']
            check((v['roadHeight_m'], v['roadPeriod_m'], v['roadStart_m'], v['roadLane']) ==
                  (.035, 3, 4, 1), '滑行越障道面')
    gears = [read(p) for p in path.glob('*.airgear.json')]
    check(len(gears) == 12 and all(x['format'] == 'MxMotion.Gear' for x in gears), '模板')
    check({(x['gear']['style'], len(x['gear']['wheels'])) for x in gears} ==
          {(style, n) for style in range(3) for n in (1, 2, 4, 6)}, '模板组合')
    check(len(list(path.glob('*.csv'))) == 4, '表格数量')
    for source in path.glob('*.csv'):
        matrix = rows(source)
        check(len(matrix) > 1 and all(len(line) == len(matrix[0]) for line in matrix), source)
    for p in path.rglob('*'):
        if p.suffix in ('.txt', '.csv', '.json'):
            check(not re.search(r'[A-Za-z]:[/\\]|file://|A380|JF20', p.read_text('utf-8-sig'), re.I), p.name)
    print(f'通过 {len(files)} 个系统方案，共 {count} 组输入，12 个起落架模板和 4 个表格')
    check_assembly(next(path.glob('16 *.motion.json')))
    check_rig(path / '17 六轮落震台', rig)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('systems', type=Path, help='解压目录下的 docs/examples/aircraft/systems')
    parser.add_argument('--rig', type=Path, help='从原装配生成台架并复算的输出目录')
    args = parser.parse_args()
    check_folder(args.systems, args.rig)
