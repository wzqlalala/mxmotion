"""归档可复算输入与端侧数值节选，逐文件校验。输出不含宿主二进制、缓存与授权。"""
from run_cases import *
import zipfile,html,re
def as_html(md):
    rows=['<!doctype html><html lang="zh-CN"><meta charset="utf-8"><title>钢丝绳工程复核</title><style>body{font:16px/1.75 "Microsoft YaHei",sans-serif;margin:3em auto;max-width:1100px;color:#1e3347;padding:0 2em}h2{margin-top:2em;color:#10556d}table{border-collapse:collapse;width:100%}th{background:#e5ecf0}td,th{text-align:left;padding:8px;border-bottom:1px solid #cbd5de}a{color:#125d86}tr{break-inside:avoid}</style>']
    table=False
    for v in md.splitlines():
        line=html.escape(v)
        line=re.sub(r'\*\*(.+?)\*\*',r'<strong>\1</strong>',line)
        line=re.sub(r'\[([^]]+)\]\((https?://[^)]+)\)',r'<a href="\2">\1</a>',line)
        if v.startswith('|'):
            if v.startswith('|-'):continue
            tag='td' if table else 'th'
            if not table:rows.append('<table>');table=True
            rows.append('<tr>'+''.join(f'<{tag}>{x}</{tag}>' for x in line[1:-1].split('|'))+'</tr>')
        else:
            if table:rows.append('</table>');table=False
            if v:rows.append('<h1>'+line[2:]+'</h1>'if v.startswith('# ')else '<h2>'+line[3:]+'</h2>'if v.startswith('## ')else '<p>'+line+'</p>')
    return '\n'.join(rows+['</html>'])
def pack():
    idx=CASE/'05_复算记录'
    report=read(idx/'复核数据.json')
    md=(CASE/'README.md').read_text(encoding='utf-8')
    entry=CASE/'打开与核对.html'
    entry.write_text(as_html(md),encoding='utf-8')
    listing=[entry,CASE/'README.md',idx/'复核数据.json']
    ledger={}
    docs=sorted(CASE.rglob('*.motion.json'))
    assert len(docs)==12
    for f in docs:
        d=read(f)
        k=f.name[:3];x=report[k]
        g=d['geometryExchange'];s=f.parent/g['stepFile']
        assert s.parent==f.parent and sha(f)==x['input'] and sha(s)==x['stepSha256']==g['sha256'].lower()
        ids=[i for g0 in g['bindings'] for i in g0['partIds']]
        assert len(set(ids))==len(ids) and set(ids)=={u['partId'] for u in g['parts']},k
        listing.extend([f,s])
        run=dict(V01='finalV3',V02='finalV2').get(k,'final01')
        for e in ('main','next'):
            p=idx/e/(k+'.csv')
            with p.open(encoding='utf-8')as file:assert sum(1 for line in file)==x[e]['frames']+1
            listing.append(p)
            meta=read(WORK/'runs'/run/e/'manifest.json')
            assert meta['rc']==0
            ledger.setdefault(run,{})[e]=dict(started=meta['started'],binaries=meta['binaries'],elapsedSeconds=meta['elapsed'],exitCode=0)
    write(idx/'运行版本.json',ledger);listing.append(idx/'运行版本.json')
    out=BASE/'dist/吊挂与伸缩臂钢丝绳验证_20261222.zip'
    out.parent.mkdir(parents=True,exist_ok=True)
    with zipfile.ZipFile(out,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=6) as z:
        for f in sorted(set(listing)):z.write(f,f.relative_to(CASE).as_posix())
    with zipfile.ZipFile(out) as z:
        for name in z.namelist():
            assert hashlib.sha256(z.read(name)).hexdigest()==sha(CASE/name)
        print('核验文件数',len(z.namelist()),'压缩包',out.stat().st_size)
    other=ROOT/'mxmotion-next/dist'/out.name
    other.parent.mkdir(exist_ok=True,parents=True)
    shutil.copy2(out,other)
    assert sha(out)==sha(other)
    print('SHA256',sha(out))
if __name__=='__main__':pack()
