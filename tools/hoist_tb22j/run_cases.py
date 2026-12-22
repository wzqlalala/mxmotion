"""使用实际发布程序、独立工作副本和私有 Windows 桌面复算指定工程。"""
from pathlib import Path
import json,sys,os,shutil,time,hashlib,argparse,subprocess
BASE=Path(__file__).resolve().parents[2]
ROOT=BASE.parent
WORK=Path(os.environ.get('HOIST_WORK',ROOT/'research/吊挂与TB22J_20261222'))
# 生成脚本仍保留项目工作区为默认输出，专项重算可读取明确提供的提取副本。
INPUT_BASE=Path(os.environ.get('MX_CASES_STAGE') or BASE).resolve()
REF=INPUT_BASE/'车辆算例/TB22J高空作业车爬坡与电液刚柔耦合'
CASE=BASE/'车辆算例/吊挂与伸缩臂钢丝绳传动'
def read(p):return json.loads(p.read_text(encoding='utf-8-sig'))
def write(p,data):
    p.parent.mkdir(exist_ok=True,parents=True)
    p.write_text(json.dumps(data,ensure_ascii=False,indent=2,allow_nan=False)+'\n',encoding='utf-8')
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def stage(end,run,models,limit,mode='normal',instance=''):
    assert end in ('main','next')
    host=BASE if end=='main' else ROOT/'mxmotion-next'
    binroot=WORK/('runtime_'+end+instance)
    out=WORK/'runs'/run/end
    if out.exists(): raise FileExistsError(out)
    out.mkdir(parents=True)
    if not binroot.exists():
        # 只做本机运行副本，不分发许可或其他应用文件。
        shutil.copytree(host/'dist',binroot,ignore=shutil.ignore_patterns('*.zip','LogFiles','WorkingDir','案例库','*.dmp'))
        for k in ('WorkingDir','LogFiles'):(binroot/k).mkdir(exist_ok=True)
    # 已安装的本地库可独立提供 Windows 隔离桌面，无需依赖另一端的工程目录。
    sys.path.insert(0,str(BASE/'tools'))
    from motioncases import library
    shared=library(None)/'tools'
    if (shared/'desktop.py').is_file():
        sys.path.insert(0,str(shared))
        from desktop import private_process
    else:
        sys.path.insert(0,str(ROOT/'mxmotion-next/tools'))
        from trial_capture import private_process
    to=binroot/'docs/examples/measurement' if end=='main' else out/'legacy/docs/examples/json_templates'
    to.mkdir(exist_ok=True,parents=True)
    if end=='main':
        cat=to/'练习目录.json'
        ref=binroot/'原始试用索引.json'
        if not ref.exists(): shutil.copy2(cat,ref)
        catalog=read(ref)
    manifest={}
    ids=[]
    for i,model in enumerate(models):
        path=model.resolve()
        doc=read(path)
        st=doc['geometryExchange']['stepFile']
        slug=f'H{i+1:02d}'
        fname=slug+'.motion.json'
        assert Path(st).name==st and (path.parent/st).is_file(),st
        shutil.copy2(path,to/fname)
        assets={}
        for row in doc['motionData'].get('importedMnfBodies',[]):
            mn=row['mnfFile']
            assert Path(mn).name==mn
            shutil.copy2(path.parent/mn,to/mn)
            assets[mn]=sha(to/mn)
        if not (to/st).is_file() or sha(path.parent/st)!=sha(to/st):
            if (to/st).exists() and any(e['step']==st for e in manifest.values()):raise ValueError(st)
            shutil.copy2(path.parent/st,to/st)
        if end=='main':
            slug=f'{len(catalog)+1:02d}'
            catalog.append(dict(title=slug+'  '+path.name.split('.')[0],page='线缆',feature='传力',manual='专项',group='钢丝绳',model=fname,files=[st],steps='导入后求解',expected='检查传力与行程'))
        ids.append(slug)
        manifest[slug]=dict(file=str(path),assets=assets,sha256=sha(to/fname),step=st,stepSha256=sha(to/st),parts=len(doc['geometryExchange']['parts']))
    binaries={p.name:sha(p) for p in (binroot/'bin').glob('*') if p.name.lower() in ['mxmotion.exe','motionengine.dll','mxext_motion.dll','mxext_motionnext.dll','motionengine_modal.dll']}
    exe=binroot/'MotionLauncher.exe'
    binaries[exe.name]=sha(exe)
    os.environ['PATH']=str(Path(os.environ['SystemRoot'])/'System32')+';'+os.environ['SystemRoot']
    for k in ('QT_PLUGIN_PATH','QML2_IMPORT_PATH','PYTHONHOME','PYTHONPATH'): os.environ.pop(k,None)
    for k in list(os.environ):
        if k.startswith(('MX_TRIAL','MX_LEGACY','MX_INPUT_CHECK','MX_AIRCRAFT_SYSTEMS_TEST')):os.environ.pop(k)
    if end=='main':
        write(cat,catalog)
        os.environ.update(MX_TRIAL_CASES=','.join(ids))
        args=[exe,'--motion-self-test',out,'--measurement-trial','--trial-panels']
        log=out/'trial.txt'
    else:
        os.environ.update(MX_LEGACY_EXAMPLES_ROOT=str(out/'legacy'),MX_LEGACY_FILTER='|'.join(x+'.motion.json' for x in ids),MX_LEGACY_ARCHIVES='1')
        args=[exe,'--legacy-examples-smoke',out]
        log=out/'legacy_examples_smoke_report.txt'
    meta=dict(end=end,binaries=binaries,models=manifest,command=[str(x) for x in args],started=time.strftime('%F %T'))
    write(out/'manifest.json',meta)
    print(end,meta['started'],out,ids,flush=True)
    t0=time.monotonic()
    rc=private_process(args,binroot,limit)
    meta.update(rc=rc,elapsed=time.monotonic()-t0)
    write(out/'manifest.json',meta)
    print(end,'exit',rc,'elapsed',round(meta['elapsed'],2),flush=True)
    if log.is_file():print(log.read_text(encoding='utf-8-sig',errors='replace')[-1600:],flush=True)
    print(end,[(p.name,p.stat().st_size) for p in out.glob('*.mxmres')])
    return int(bool(rc) or len(list(out.glob('*.mxmres')))!=len(models))
if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('name');p.add_argument('models',nargs='+');p.add_argument('--limit',type=int,default=3600)
    p.add_argument('--end',choices=('main','next','both'),default='both');p.add_argument('--instance',default='')
    opt=p.parse_args()
    if opt.end=='both':
        jobs=[subprocess.Popen([sys.executable,'-X','utf8','-u','-B',__file__,*sys.argv[1:],'--end',e]) for e in ['main','next']]
        sys.exit(max(a.wait() for a in jobs))
    inputs=INPUT_BASE/CASE.relative_to(BASE)
    models=[]
    for f in opt.models:
        if f!='original' and Path(f).is_file():
            models.append(Path(f))
            continue
        matches=list(REF.glob('*.motion.json') if f=='original' else inputs.rglob(f+'*.motion.json'))
        if len(matches)!=1:
            p.error(f'工况 {f} 匹配到 {len(matches)} 项，请检查提取目录或明确指定工程文件')
        models.append(matches[0])
    sys.exit(stage(opt.end,opt.name,models,opt.limit,instance=opt.instance))
