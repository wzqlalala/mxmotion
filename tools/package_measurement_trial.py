"""生成试用包并读回核验内容。排除本机许可、日志、历史工程和用户偏好。"""
from pathlib import Path
import argparse,hashlib,zipfile,json
BASE=Path(__file__).resolve().parents[1]
DLL=("MxExt_Motion.dll","extensions/MxExt_Vehicle.dll","motionengine.dll","MotionEngine_modal.dll")
DOCS=["MxSim_Motion_操作手册.pdf","MxSim_Motion_设计手册.pdf"]
def sha(p):
    with p.open("rb") as stream:
        return hashlib.file_digest(stream,"sha256").hexdigest()
def files(dist):
    guide = BASE / "tools" / "启动与许可说明.txt"
    yield guide.name, guide
    for rel in ("Config/launcher.config","MotionLauncher.exe","启动MxMotion.bat"):
        yield rel, dist/rel
    for path in sorted((dist/"bin").rglob("*")):
        rel=path.relative_to(dist).as_posix()
        # 仅分发运行组件。标准库测试夹具内带有示例密钥和证书。
        if rel.casefold().startswith(("bin/python/lib/test/","bin/python/lib/idlelib/idle_test/")):
            continue
        if (not path.is_file() or path.suffix.lower() in (".lic",".pyc",".pdb",".log",".tmp",".dmp") or
            "__pycache__" in rel or rel.startswith(("bin/MeshResult/","bin/LogFiles/")) or
            rel in ["bin/"+x for x in DLL] or rel=="bin/MxExt_Vehicle.dll" or
            rel in ["bin/Help/"+x for x in DOCS] or
            rel.lower() in ("bin/mxlibi/rttr_core_d.dll","bin/mxlibi/msvcp140.dll")):continue
        yield rel,path

def release(out,bin_source,dist=BASE/"dist"):
    doc=BASE/"docs"
    out.parent.mkdir(exist_ok=True,parents=True)
    tmp=out.with_suffix(".pending.zip")
    with zipfile.ZipFile(tmp,"w",compression=zipfile.ZIP_DEFLATED,compresslevel=3) as z:
        for rel,path in files(dist):
            z.write(path,rel)
        for rel in DLL:
            z.write(bin_source/rel,"bin/"+rel)
        z.write(dist/"bin/msvcp140.dll","bin/mxlibi/msvcp140.dll")
        for rel in DOCS:
            z.write(doc/rel,"docs/"+rel)
            z.write(doc/rel,"bin/Help/"+rel)
        for path in sorted((doc/"examples").rglob("*")):
            if not path.is_file() or "__pycache__" in path.parts or path.suffix.lower() in (".pyc",".lic",".mxmres",".log",".tmp",".md"):continue
            z.write(path,path.relative_to(BASE).as_posix())
    with zipfile.ZipFile(tmp) as z:
        assert z.testzip() is None
        names=z.namelist()
        assert len(names)==len(set(n.lower() for n in names))
        folder="docs/examples/measurement/"
        catalog=json.loads(z.read(folder+"练习目录.json").decode("utf-8-sig"))
        assert len(catalog)>=29 and len({row["model"].lower() for row in catalog})==len(catalog)
        guide=z.read("启动与许可说明.txt").decode("utf-8-sig")
        assert f"含 {len(catalog)} 个练习" in guide,"启动说明与练习目录数量不符"
        for index,row in enumerate(catalog,1):
            assert int(row["title"].split()[0])==index and row.get("manual"),row["model"]
            for file in [row["model"],*row.get("files",[])]:
                assert folder+file in names,file
                assert file==Path(file).name and ":" not in file and file not in (".",".."),file
                assert hashlib.sha256(z.read(folder+file)).hexdigest()==sha(doc/"examples/measurement"/file)
        assert all(hashlib.sha256(z.read("docs/"+f)).hexdigest()==sha(doc/f) for f in DOCS)
        for title in DOCS:
            assert z.read("docs/"+title)==z.read("bin/Help/"+title)
        assert "启动与许可说明.txt" in names and "bin/mxlibi/rttr_core_d.dll" not in names
        for sample in (doc/"examples").glob("*.zip"):
            with zipfile.ZipFile(sample) as inner:
                if sample.name=="json-templates.zip":
                    src=sample.parent/"json_templates"
                    expected={q.name for q in src.iterdir() if q.is_file() and q.suffix in (".json",".step",".md",".py")}
                    assert len(inner.namelist())==len(expected) and set(inner.namelist())==expected
                    for leaf in expected:
                        assert inner.read(leaf)==(src/leaf).read_bytes(),leaf
                for entry in inner.namelist():
                    assert "__pycache__" not in entry and not entry.lower().endswith((".pyc",".pyo",".lic")),entry
            assert "docs/examples/"+sample.name in names,sample.name
        for rel in ("tbb12.dll","tbb_k32.dll","opengl32.dll","opengl32sw.dll","vcruntime140.dll","vcomp140.dll"):
            assert "bin/"+rel in {name.casefold() for name in names},rel
        for prefix in ("bin/","bin/mxlibi/"):
            crt=[n for n in names if Path(n).parent==Path(prefix) and (Path(n).name.startswith("api-ms-win-") or Path(n).name=="ucrtbase.dll")]
            assert len(crt)==41,(prefix,len(crt))
        assert not any(n.casefold().startswith("docs/") and n.casefold().endswith(".md") for n in names)
        assert not any(n.endswith(".pem") and not n.endswith("/certifi/cacert.pem") for n in names)
        assert not any(n.casefold().endswith((".lic",".mxmres",".pfx",".key")) or n.startswith(("LogFiles/","Setting/","WorkingDir/")) for n in names)
        for rel in DLL:
            assert hashlib.sha256(z.read("bin/"+rel)).hexdigest()==sha(bin_source/rel)
    tmp.replace(out)
    print(len(names),"files",sha(out),out)

if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("destination",type=Path)
    parser.add_argument("--runtime-root",type=Path,default=BASE/"dist",help="含启动器、Config 和 bin 的运行根目录")
    parser.add_argument("--bin",type=Path,help="提供单独构建的工作台和车辆动态库")
    opts=parser.parse_args()
    release(opts.destination,opts.bin or (opts.runtime_root/"bin"),opts.runtime_root)
