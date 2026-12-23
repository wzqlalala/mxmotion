#include "MotionMigration_p.h"
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QStorageInfo>
#include <QTemporaryDir>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace MxMotionExt::Migration {
namespace {

#ifdef Q_OS_WIN
class Handle {
public:
    explicit Handle(HANDLE h): value(h) {}
    Handle(const Handle&)=delete;
    Handle& operator=(const Handle&)=delete;
    ~Handle() { if (value && value!=INVALID_HANDLE_VALUE) CloseHandle(value); }
    const HANDLE value;
};

// 仅启动所选源程序，工作目录和参数固定。原件路径与对象名均不传给命令解释器。
// 取消只回收这次启动的批处理子树，不涉及交互运行中的实例。
QString runExporter(const QString& program, const QString& dir,
                    const std::function<bool()>& canceled,bool cable=false)
{
    const auto native=QDir::toNativeSeparators(program);
    static const QRegularExpression unsafe("[\"%&|<>^!\\r\\n]");
    if (native.contains(unsafe)) return QStringLiteral("源程序路径包含特殊字符，请选择标准安装目录");
    wchar_t system[MAX_PATH+1]={};
    if (!GetSystemDirectoryW(system,MAX_PATH)) return QStringLiteral("无法定位系统目录");
    const QString cmd=QString::fromWCharArray(system)+"\\cmd.exe";
    const QString script=cable?"convert.cmd":"convert.py";
    QString args="\""+cmd+"\" /d /s /c \"\""+native+"\" aview ru-s b "+script+" > conversion.log 2>&1\"";
    auto command=args.toStdWString();
    const auto work=QDir::toNativeSeparators(dir).toStdWString();
    const auto exe=cmd.toStdWString();
    Handle job(CreateJobObjectW(nullptr,nullptr));
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job.value || !SetInformationJobObject(job.value,JobObjectExtendedLimitInformation,&limits,sizeof(limits)))
        return QStringLiteral("无法隔离批处理，请改选已导出的文本文件");
    PROCESS_INFORMATION info{};
    STARTUPINFOW start{};
    start.cb=sizeof(start);
    if (!CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,
                        CREATE_NO_WINDOW|CREATE_SUSPENDED,nullptr,work.c_str(),&start,&info))
        return QStringLiteral("无法启动本机转换程序，请检查安装位置");
    Handle process(info.hProcess), thread(info.hThread);
    if (!AssignProcessToJobObject(job.value,process.value) || ResumeThread(thread.value)==DWORD(-1)) {
        TerminateProcess(process.value,1);
        WaitForSingleObject(process.value,5000);
        return QStringLiteral("无法安全启动独立转换作业");
    }
    QElapsedTimer elapsed;elapsed.start();
    for (;;) {
        const DWORD state=WaitForSingleObject(process.value,100);
        if (state==WAIT_OBJECT_0) break;
        const bool stop=canceled && canceled();
        if (stop || state!=WAIT_TIMEOUT || elapsed.elapsed()>180000) {
            TerminateJobObject(job.value,1);
            WaitForSingleObject(process.value,5000);
            return stop?QStringLiteral("已取消辅助转换"):QStringLiteral("转换超时或源程序未正常响应");
        }
    }
    DWORD code=1;
    if (!GetExitCodeProcess(process.value,&code) || code!=0)
        return QStringLiteral("源程序返回失败，请核对安装、许可和数据库版本");
    return {};
}
#endif

// 只执行随插件提供的固定脚本。源库中的对象名经过白名单检查，不能成为指令。
// 不支持的名称逐项保留在清单，不能以其他模型代替。
const char exportScript[]=R"PY(import Adams, json, re, os
Adams.read_binary_file("source.bin")
models = []
for index, name in enumerate(Adams.Models.keys()):
    item = {"name": name}
    if re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", name):
        target = "model" + str(index)
        for suffix, command in (("cmd","file command write entity_name="), ("adm","file adams_data_set write model_name=")):
            output = target + "." + suffix
            try:
                Adams.execute_cmd(command + "." + name + ' file_name="' + output + '"')
                if os.path.isfile(output) and os.path.getsize(output):
                    item[suffix] = True
            except Exception:
                pass
    models.append(item)
with open("complete.json", "w") as stream:
    json.dump(models, stream)
)PY";
} // namespace

QStringList availableSourcePrograms()
{
    QStringList programs;
#ifdef Q_OS_WIN
    for (const auto& drive:QDir::drives()) {
        if (GetDriveTypeW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(drive.absoluteFilePath()).utf16()))!=DRIVE_FIXED)
            continue;
        QDir root(drive.absoluteFilePath()+"Program Files/MSC.Software/Adams");
        for (const auto& sub:root.entryList(QDir::Dirs|QDir::NoDotAndDotDot|QDir::NoSymLinks,QDir::Name|QDir::Reversed)) {
            if (!QRegularExpression("^20[0-9]{2}(_[0-9]+)*$").match(sub).hasMatch()) continue;
            QDir bin(root.filePath(sub+"/bin"));
            const auto file=bin.filePath("adams"+sub+".bat");
            if (QFileInfo(file).isFile() && !QFileInfo(file).isSymLink()) programs << file;
        }
    }
#endif
    return programs;
}

DatabaseExport exportDatabase(const QString& source, const QString& program,
                              const std::function<bool()>& canceled)
{
    DatabaseExport out;
#ifndef Q_OS_WIN
    out.error=QStringLiteral("请先在源环境导出可移植的建模命令或求解文件");
#else
    if (!availableSourcePrograms().contains(program,Qt::CaseInsensitive)) {
        out.error=QStringLiteral("未找到可用的本地安装版本");
        return out;
    }
    if (!source.endsWith(".bin",Qt::CaseInsensitive) || !QFileInfo(source).isFile()) {
        out.error=QStringLiteral("请先选择原始建模数据库");
        return out;
    }
    out.workspace=std::make_shared<QTemporaryDir>(QDir::tempPath()+"/MxModel-XXXXXX");
    if (!out.workspace->isValid()) {
        out.error=QStringLiteral("无法创建独立工作目录");
        return out;
    }
    const QDir folder(out.workspace->path());
    const auto copy=folder.filePath("source.bin");
    if (!fingerprint(source,out.source,out.error)) return out;
    if (canceled && canceled()) {out.error=QStringLiteral("已取消");return out;}
    if (!QFile::copy(source,copy)) {
        out.error=QStringLiteral("无法复制数据库，请检查临时目录的可用空间");
        return out;
    }
    InputFile check;
    if (!fingerprint(copy,check,out.error) || check.digest!=out.source.digest) {
        out.error=QStringLiteral("读取时源件已变更，请重试");
        return out;
    }
    QFile script(folder.filePath("convert.py"));
    if (!script.open(QIODevice::WriteOnly|QIODevice::NewOnly) ||
        script.write(exportScript)!=qint64(sizeof(exportScript)-1) || !script.flush()) {
        out.error=QStringLiteral("创建本地转换作业失败");
        return out;
    }
    script.close();
    out.error=runExporter(program,folder.path(),canceled);
    if (!out.error.isEmpty()) return out;
    QFile manifest(folder.filePath("complete.json"));
    if (!manifest.open(QIODevice::ReadOnly) || manifest.size()>maxBytes) {
        out.error=QStringLiteral("未生成模型清单，请检查库版本、许可和源程序的脚本组件");
        return out;
    }
    const auto rows=QJsonDocument::fromJson(manifest.readAll()).array();
    for (int i=0;i<rows.size();++i) {
        const auto row=rows[i].toObject();
        const QString base=folder.filePath("model"+QString::number(i));
        out.models << row["name"].toString();
        out.commands << (row["cmd"].toBool()?base+".cmd":QString{});
        out.datasets << (row["adm"].toBool()?base+".adm":QString{});
    }
    if (out.models.isEmpty())
        out.error=QStringLiteral("库中没有可识别的模型，请核对数据库和源程序版本");
#endif
    return out;
}


// 仅在用户选择本机程序且明确同意后调用。重新检查原件，禁止把来源脚本作为输入执行。
bool supportsDiscreteExpansion(const QString& program)
{
    if (program.isEmpty()) return false;
    auto home=QFileInfo(program).absoluteDir();
    return home.cdUp() && home.dirName()=="2024_1";
}

Preview expandDiscreteCable(const QString& source,const QByteArray& expected,const QString& program,
                            const std::function<bool()>& canceled)
{
    Preview blocked;
    blocked.origin=QFileInfo(source).fileName();
    const auto fail=[&](const QString& reason) {
        blocked.errors<<reason;
        return blocked;
    };
#ifndef Q_OS_WIN
    return fail("请由本机源程序导出展开后的求解模型");
#else
    if (!source.endsWith(".cmd",Qt::CaseInsensitive) || QFileInfo(source).isSymLink() || expected.size()!=32)
        return fail("请选择已完成检查的命令文件");
    if (!availableSourcePrograms().contains(program,Qt::CaseInsensitive) || !supportsDiscreteExpansion(program))
        return fail("目前仅核对本机 2024.1 版展开功能。其他版本请直接导入求解模型");
    blocked=inspect(source);
    if (blocked.inputs.size()!=1 || blocked.inputs.first().digest!=expected)
        return fail("原件已更改，请重新检查再展开");
    if (canceled && canceled()) return fail("已取消");
    QByteArray recipe;
    QJsonObject data;
    auto error=planCableExpansion(blocked,recipe,data);
    if (!error.isEmpty()) return fail(error);
    auto workspace=std::make_shared<QTemporaryDir>(QDir::tempPath()+"/MxRope-XXXXXX");
    if (!workspace->isValid()) return fail("无法创建独立工作目录");
    const QDir folder(workspace->path());
    QFile batch(folder.filePath("convert.cmd"));
    if (!batch.open(QIODevice::WriteOnly|QIODevice::NewOnly) || batch.write(recipe)!=recipe.size() || !batch.flush())
        return fail("无法准备展开参数");
    batch.close();
    if (!blocked.unchanged(error)) return fail(error);
    error=runExporter(program,folder.path(),canceled,true);
    if (!error.isEmpty()) return fail(error);
    if (canceled && canceled()) return fail("已取消");
    const auto file=folder.filePath("expanded.adm");
    QFileInfo info(file);
    if (!info.isFile() || info.isSymLink() || info.size()<=0 || info.size()>maxBytes)
        return fail("未取得完整的展开模型，请检查绳路、轮槽尺寸及专业模块许可");
    QFile log(folder.filePath("aview.log"));
    if (!log.open(QIODevice::ReadOnly) || log.size()>maxBytes)
        return fail("无法核对展开过程，请导出求解模型");
    static const QRegularExpression failure(R"((?im)^\s*!?\s*(?:error|fatal|severe)\s*[:\-])");
    if (failure.match(QString::fromLocal8Bit(log.readAll())).hasMatch())
        return fail("展开时源程序报告错误，请核对标记、轮槽与网格设置");
    Options opts;
    opts.assisted=true;
    opts.databaseSource=source;
    opts.databaseDigest=expected;
    auto home=QFileInfo(program).absoluteDir();home.cdUp();
    opts.sourceVersion=home.dirName().replace('_','.');
    auto expanded=inspect(file,opts);
    if (!expanded.canImport()) {
        expanded.expansionWorkspace=workspace;
        return expanded;
    }
    error=verifyCableExpansion(blocked,expanded,data);
    if (!error.isEmpty()) return fail(error);
    if (!expanded.unchanged(error) || (canceled && canceled())) return fail(error.isEmpty()?"已取消":error);
    expanded.expansionWorkspace=workspace;
    return expanded;
#endif
}

} // namespace MxMotionExt::Migration
