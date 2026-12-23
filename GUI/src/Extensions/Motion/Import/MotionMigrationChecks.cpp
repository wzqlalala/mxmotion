#include "MotionMigration.h"
#include "MotionDependencies.h"
#include "Engine/NativeMeasuredExpression.h"
#include "MotionOutputSchedule.h"
#include "MotionReference.h"
#include "MotionReferenceDialog.h"
#include <QComboBox>
#include <QCryptographicHash>
#include "MotionViewportImage.h"
#include "mxr/view/CCSMPreRender.h"
#include "mxr/view/CCSMRendWidget.h"
#include <QOpenGLWidget>
#include <QEventLoop>
#include "MotionImportDialog.h"
#include "MotionPanelHub.h"
#include "MotionTrial.h"
#include "MotionJsonBridge.h"
#include "BaseMotionPrepare.h"
#include "NativeMotionGeometry.h"
#include "NativePulleyPath.h"
#include "NativeMnfSelection.h"
#include "mViewportModel.h"
#include "mMeshData.h"
#include "mGeoManager.h"
#include "mGeoPartManager.h"
#include "mViewportModelManager.h"

#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QPushButton>
#include <QSaveFile>
#include <QTableView>
#include <QTableWidget>
#include <QTimer>
#include <cmath>

namespace MxMotionExt::Migration {
namespace {
using namespace MotionOcc;
using namespace MxMotionExt;

ModelData::mModelData* current()
{
    auto* v=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    return v?v->getModelData():nullptr;
}

QString option(const QString& name)
{
    const auto args=QCoreApplication::arguments();
    const auto index=args.indexOf(name);
    return index>=0?args.value(index+1):QString();
}

bool write(const QString& path,const QByteArray& bytes)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes)==bytes.size() && file.commit();
}

Vector3d value3(const QJsonValue& value,double scale=1)
{
    const auto data=value.toObject();
    return {data["x"].toDouble()*scale,data["y"].toDouble()*scale,data["z"].toDouble()*scale};
}

// 直接按文档的独立质量属性构造求解输入。工作台读入路径在界面测试另行核对。
NativeMotionInput bench(const NativeMotionDocument& doc,double duration,double step)
{
    NativeMotionInput input;
    input.document=doc;
    input.geometry=std::make_shared<NativeMotionGeometry>();
    for (auto row:doc.collection("bodies")) {
        const auto b=row.toObject();
        PreparedBody body;
        body.body.id=b["id"].toInt();
        body.body.fixed=b["isFixed"].toBool();
        body.body.name=b["name"].toString();
        body.properties.massKg=body.body.massKg=b["mass"].toDouble();
        body.properties.centerMm=value3(b["centerOfMass"]);
        const auto tensor=b["inertia"].toArray();
        for (int i=0;i<6;++i) body.properties.inertiaKgM2[i]=tensor.at(i).toDouble()*1.e-6;
        input.bodies.push_back(body);
    }
    auto scenario=doc.collection("scenarios").first().toObject();
    input.scenario.id=scenario["id"].toInt();
    input.scenario.duration=duration;
    input.scenario.step=step;
    input.scenario.gravityMS2=value3(scenario["gravity"],.001);
    scenario["endTime"]=duration;
    scenario["stepSize"]=step;
    auto data=doc.root["motionData"].toObject();
    data["scenarios"]=QJsonArray{scenario};
    input.document.root["motionData"]=data;
    return input;
}

QJsonObject solve(const NativeMotionInput& input,RigidResult* output=nullptr)
{
    RigidResult result;
    QString error;
    const auto status=solveNativeMotion(input,result,error);
    bool ok=status==SolveStatus::Completed && result.complete() && !result.frames.empty();
    QJsonArray last,channels;
    for (const auto& frame:result.frames) for (const auto& body:frame.bodies) {
        for (int i=0;i<3;++i) if (!std::isfinite(body.positionMm[i])) ok=false;
    }
    if (!result.frames.empty()) for (const auto& b:result.frames.back().bodies)
        last.append(QJsonArray{b.bodyId,b.positionMm[0],b.positionMm[1],b.positionMm[2]});
    for (const auto& c:result.channels) {
        for (const double x:c.values) if (!std::isfinite(x)) ok=false;
        QJsonArray start,center,end;
        const size_t n=c.components;
        if (n>0 && c.values.size()>=n && c.values.size()%n==0) {
            for (size_t i=0;i<n;++i) {
                start.append(c.values[i]);
                center.append(c.values[(c.values.size()/n/2)*n+i]);
                end.append(c.values[c.values.size()-n+i]);
            }
        }
        channels.append(QJsonObject{{"start",start},{"center",center},{"end",end},{"type",c.sourceType},{"id",c.sourceId},{"name",c.variable},
            {"components",c.components},{"unit",c.unit},{"count",static_cast<int>(c.values.size())}});
    }
    const QJsonObject summary{{"ok",ok},{"error",error},{"last",last},{"frames",static_cast<int>(result.frames.size())},
            {"channels",channels},{"diagnostics",QJsonArray::fromStringList(result.diagnostics)}};
    if (output) *output=std::move(result);
    return summary;
}

class Checks {
public:
    QDir output;
    QString fixtures;
    QJsonArray checks,files,differences;
    QJsonObject batchStatus;
    void difference(const QString& model,const QString& name,double rms,double tolerance,const QString& report)
    {
        differences.append(QJsonObject{{"model",model},{"name",name},{"relativeRms",rms},
            {"threshold",tolerance},{"report",report}});
        QFile outputLog(output.filePath("progress.txt"));
        if (outputLog.open(QIODevice::WriteOnly|QIODevice::Append))
            outputLog.write((QStringLiteral("DIFF  %1  %2  %3%  目标低于 %4%\n")
                .arg(model,name).arg(100*rms).arg(100*tolerance)).toUtf8());
    }
    void absoluteDifference(const QString& model,const QString& name,double deviation,double tolerance,
                            const QString& unit,const QString& report)
    {
        differences.append(QJsonObject{{"model",model},{"name",name},{"maxDeviation",deviation},
            {"threshold",tolerance},{"unit",unit},{"report",report}});
        QFile outputLog(output.filePath("progress.txt"));
        if (outputLog.open(QIODevice::WriteOnly|QIODevice::Append))
            outputLog.write((QStringLiteral("DIFF  %1  %2  %3 %4  目标低于 %5 %4\n")
                .arg(model,name).arg(deviation).arg(unit).arg(tolerance)).toUtf8());
    }
    bool ok=true;
    void verify(const QString& name,bool passed,const QString& note={})
    {
        checks.append(QJsonObject{{"name",name},{"ok",passed},{"note",note}});
        if (!passed) ok=false;
        QFile file(output.filePath("progress.txt"));
        if (file.open(QIODevice::WriteOnly|QIODevice::Append))
            file.write(((passed?QStringLiteral("PASS  "):QStringLiteral("FAIL  "))+name+"  "+note+"\n").toUtf8());
    }
    // 只有在明确选择模型和参考结果后才重算。仅解析文本，保持原始输出时刻与分段边界。
    void replay(const QString& path)
    {
        const auto ref=option("--migration-reference");
        const auto log=option("--migration-releases");
        const auto allowed=[](const QString& value,const QStringList& ext) {
            const QFileInfo file(value);
            return file.isFile() && !file.isSymLink() && ext.contains(file.suffix().toLower());
        };
        verify("文本模型与参考文件",allowed(path,{"acf","cmd","adm"}) && allowed(ref,{"req","csv"}) &&
               (log.isEmpty() || allowed(log,{"msg"})));
        if (!ok) return;
        Options opts;
        opts.resourceRoot=QFileInfo(path).absolutePath();
        const auto preview=inspect(path,opts);
        files.append(preview.report());
        verify("来源完整性",preview.canImport(),preview.errors.join("、"));
        if (!ok) return;
        const auto& model=preview.document;
        const auto source=model.root.value("modelMigration").toObject();
        const auto scenario=model.entity("scenarios",0);
        const double end=scenario.value("endTime").toDouble();
        const double dt=scenario.value("stepSize").toDouble();
        verify("使用来源工况",source.value("hasSourceScenario").toBool() && model.collection("scenarios").size()==1 &&
               scenario.value("analysisType")=="Dynamic" && end>0 && dt>0 && !source.value("sourceRequests").toArray().isEmpty(),
               "需有动力学时程和输出请求，不能使用临时工况");
        if (!ok) return;
        QString error;
        const auto saved=output.filePath("replay.motion.json");
        NativeMotionDocument restored;
        const bool roundtrip=writeNativeMotionDocument(saved,model,error,true) && readNativeMotionDocument(saved,restored,error)
                            && restored.root==model.root;
        verify("原生文档复读",roundtrip,error);
        if (!ok) return;
        auto settings=scenario;
        const auto limit=option("--migration-max-step");
        if (!limit.isEmpty()) {
            bool valid=false;
            const double h=limit.toDouble(&valid);
            const auto key=model.collection("importedMnfBodies").isEmpty()?"maxInternalStep":"mnfMaxInternalStep";
            verify("仅允许收紧内部步长",valid && std::isfinite(h) && h>1.e-12 && h<=dt &&
                   h<=scenario.value(key).toDouble(dt) && end/h<=1.e8,limit);
            if (!ok) return;
            settings[key]=h;
            auto data=restored.root["motionData"].toObject();
            data["scenarios"]=QJsonArray{settings};
            restored.root["motionData"]=data;
        }
        const bool same=preview.unchanged(error);
        verify("求解前复核输入",same,error);
        if (!ok) return;
        batchStatus={{"sourceScenario",scenario},{"effectiveScenario",settings}};
        RigidResult actual;
        const auto result=solve(bench(restored,end,dt),&actual);
        batchStatus["calculation"]=result;
        verify("完整动力学时程",result.value("ok").toBool() && actual.frames.size()>=2 &&
               std::abs(actual.frames.back().seconds-end)<std::max(1.e-12,end*1.e-12),
               result.value("error").toString());
        if (!ok) return;
        const auto raw=compareResults(restored,actual,ref);
        const auto keep=[&](const Comparison& data,const QString& prefix) {
            const bool stored=write(output.filePath(prefix+".json"),QJsonDocument(data.report()).toJson());
            verify(prefix+" 结果逐列核查",stored && data.complete && data.errors.isEmpty() && data.compared()>0 &&
                   data.seconds.size()>=2 && data.hasReference,data.errors.join("、"));
            if (!ok) return;
            const bool exported=data.saveCsv(output.filePath(prefix+".csv"),error);
            verify(prefix+" 时程导出",exported,error);
        };
        keep(raw,"comparison");
        if (ok && !log.isEmpty()) {
            const auto balanced=compareResults(restored,actual,ref,log);
            keep(balanced,"balanced");
            verify("原始支反力与按日志重分配的结果并存",balanced.compared()==raw.compared() &&
                   std::any_of(balanced.signalsList.begin(),balanced.signalsList.end(),
                               [](const Signal& s){return !s.original.isEmpty();}));
        }
        const bool stable=preview.unchanged(error);
        verify("求解后复核输入",stable,error);
    }
    void batch(const QString& location,bool readOnly)
    {
        const auto all=candidateInputs(location);
        verify("存在输入",!all.isEmpty());
        if (readOnly) {
            const auto result=packageModels(all,location,output.path(),false);
            batchStatus=result.summary;
            batchStatus["directory"]=QFileInfo(result.directory).fileName();
            verify("只读批量预检生成独立报告",result.error.isEmpty() &&
                   batchStatus["processed"].toInt()==all.size() && batchStatus["failed"].toInt(-1)==0,result.error);
            for (const auto& row:result.summary["entries"].toArray()) {
                const auto e=row.toObject();
                const auto entry=e["directory"].toString();
                QFile file(QDir(result.directory).filePath(entry+"/report.json"));
                if (entry.isEmpty() || !file.open(QIODevice::ReadOnly)) {verify("逐文件检查报告",false);continue;}
                auto item=QJsonDocument::fromJson(file.readAll()).object();
                item["source"]=e["source"];
                files.append(item);
            }
            return;
        }
        for (const QString& path:all) {
            const QString key=QDir(location).relativeFilePath(path);
            try {
                Options options;
                options.resourceRoot=location;
                const auto preview=inspect(path,options);
                auto item=preview.report();
                item["source"]=key;
                if (!readOnly) {
                    verify(key+" 预检",preview.canImport(),preview.errors.join("、"));
                    if (preview.canImport()) {
                        QString error;
                        NativeMotionDocument reread;
                        const auto bytes=QJsonDocument(preview.document.root).toJson(QJsonDocument::Compact);
                        const bool loaded=parseNativeMotionDocument(bytes,reread,error);
                        verify(key+" 重开",loaded && reread.root==preview.document.root,error);
                        if (loaded) {
                            const auto result=solve(bench(reread,.01,.001));
                            item["trial"]=result;
                            verify(key+" 复算",result["ok"].toBool() && result["frames"].toInt()==11,result["error"].toString());
                        }
                    }
                }
                files.append(item);
            } catch (...) {
                files.append(QJsonObject{{"source",key},{"importable",false},{"errors",QJsonArray{"解析异常"}}});
                verify(key+" 隔离处理",false);
            }
        }
    }
    static double rodY(const QJsonObject& result)
    {
        for (const auto& e:result.value("last").toArray()) {
            const auto state=e.toArray();
            if (state.at(0).toInt()==1) return state.at(2).toDouble();
        }
        return 1.e50;
    }
    QDir batchSource() const {return QDir(output.filePath("同名与缺件"));}
    void reviewChecks()
    {
        const QDir src(output.filePath("待补齐"));
        const QDir originals(fixtures);
        const auto source=src.filePath("rod.acf"),model=src.filePath("rod.adm");
        const auto saved=output.filePath("缺少配套文件.mxreview");
        const auto prior=output.filePath("上次检查.mxreview");
        QString error;
        const bool created=QDir().mkpath(src.path()) && QFile::copy(originals.filePath("rod.acf"),source);
        const auto missing=inspect(source);
        verify("配套模型缺失只允许保存独立草稿",created && missing.canSaveReview() &&
            !missing.canImport() && !missing.saveReview(output.filePath("误作工程.motion.json"),error) &&
            !missing.saveReview(source,error) && missing.saveReview(saved,error),error);
        if (!QFileInfo::exists(saved)) return;
        const auto opened=inspect(saved);
        const auto report=opened.report();
        verify("草稿不保留可用路径、提交权限或求解数据",opened.reviewOnly && !opened.canImport() &&
            !opened.canSaveReview() && !opened.unchanged(error) && opened.document.root.isEmpty() &&
            opened.inputs.size()==1 && opened.inputs.front().path.isEmpty() &&
            opened.inputs.front().digest==missing.inputs.front().digest &&
            opened.records.size()==missing.records.size() && opened.problemCount(true)==missing.problemCount(true) &&
            report["reviewOnly"].toBool() && !report["importable"].toBool(true) &&
            !report["review"].toObject()["canCommit"].toBool(true) && report["targets"].toObject().isEmpty());
        NativeMotionDocument bad;
        const auto renamed=output.filePath("草稿改名.motion.json");
        verify("修改后缀无法把缺件工程交给求解器",QFile::copy(saved,renamed) &&
               !readNativeMotionDocument(renamed,bad,error) && bad.root.isEmpty());
        QFile raw(saved);
        if (!raw.open(QIODevice::ReadOnly)) {verify("检查只读草稿",false);return;}
        auto bytes=raw.readAll();raw.close();
        auto root=QJsonDocument::fromJson(bytes).object();
        const auto changed=output.filePath("草稿损坏.mxreview");
        auto reject=[&](const QByteArray& invalid) {
            if (!write(changed,invalid)) return false;
            const auto restored=inspect(changed);
            return restored.reviewOnly && !restored.canImport() && !restored.errors.isEmpty() &&
                restored.records.isEmpty() && restored.inputs.isEmpty() && restored.document.root.isEmpty();
        };
        root["version"]=2;
        bool blocked=reject(bytes.left(bytes.size()/2)) && reject(QJsonDocument(root).toJson());
        root["version"]=1;
        auto data=root["review"].toObject();
        data["origin"]="rod2.acf";root["review"]=data;
        blocked&=reject(QJsonDocument(root).toJson());
        data["origin"]="../rod.acf";root["review"]=data;
        root["sha256"]=QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(data).toJson(QJsonDocument::Compact),
                                                                    QCryptographicHash::Sha256).toHex());
        verify("截断、未知版本、校验不符和目录引用均拒绝",blocked && reject(QJsonDocument(root).toJson()));
        const bool copied=QFile::copy(originals.filePath("rod.adm"),model);
        const auto restored=inspect(source);
        const auto old=inspect(saved);
        verify("补齐文件后草稿仍只读，显式关联原件通过后才可导入",copied && !old.canImport() &&
            old.problemCount(true)==opened.problemCount(true) && restored.canImport() &&
            !restored.canSaveReview() && restored.inputs.front().digest==old.inputs.front().digest &&
            restored.inputs.size()==2 && !restored.saveReview(saved,error));
        if (!restored.canImport()) return;
        const auto altered=src.filePath("rod2.acf");
        const auto edited=QByteArray("rod.adm\nrod_run\nSIMULATE/DYNAMIC, END=0.02, DTOUT=0.0001\nSTOP\n");
        verify("再次指定不同原件时保留历史摘要",write(altered,edited) && inspect(altered).canImport() &&
               inspect(altered).inputs.value(0).digest!=opened.inputs.value(0).digest);
        const auto unsupported=src.filePath("未支持.adm");
        QFile input(model);
        const auto hidden=QByteArray("not-for-report-82913");
        if (!input.open(QIODevice::ReadOnly)) {verify("构建未完成模型",false);return;}
        auto def=input.readAll();
        def.replace("END","UNKNOWN/900, PASSWORD="+hidden+"\nEND");
        if (!write(unsupported,def)) {verify("写入未完成模型",false);return;}
        const auto problem=inspect(unsupported);
        const bool ok=problem.saveReview(prior,error);
        const auto reopened=inspect(prior);
        const ImpactGraph before(problem),after(reopened);
        bool graph=ok && before.linkCount()>0 && before.linkCount()==after.linkCount() &&
                   problem.records.size()==reopened.records.size();
        if (graph) for (int i=0;i<problem.records.size();++i) graph&=before.direct(i)==after.direct(i);
        QFile check(prior);
        const bool readable=check.open(QIODevice::ReadOnly);
        const auto clean=readable?check.readAll():QByteArray();
        verify("只读副本保留受影响对象，去除原始命令与本机路径",graph && !clean.isEmpty() &&
               !clean.contains(hidden) && !clean.contains("motionData") && !clean.contains(src.absolutePath().toUtf8()),
               error+problem.errors.join("、"));
        auto legacy=restored.document;
        legacy.root.remove("modelMigration");legacy.root.remove("geometryExchange");
        legacy.root["formatVersion"]=1;
        const auto name=output.filePath("旧版.motion.json");
        NativeMotionDocument back;
        const auto expected=solve(bench(restored.document,.01,.0001));
        const bool loaded=writeNativeMotionDocument(name,legacy,error) && readNativeMotionDocument(name,back,error);
        const auto rerun=loaded?solve(bench(back,.01,.0001)):QJsonObject();
        verify("无迁移记录的旧版工程保存、重开和求解保持原始结果",loaded &&
            back.root==legacy.root && !back.root.contains("modelMigration") && expected["ok"].toBool() &&
            rerun["ok"].toBool() && expected["last"]==rerun["last"] && expected["channels"]==rerun["channels"],error);
        for (const auto& fixture:QStringList{"rod.acf","oblique.adm","obliqueField.adm","loadMotion.adm",
                                          "feedScrew.acf","ports.acf","filter.acf","stages.acf","state.acf","spline.acf"}) {
            const auto sample=inspect(originals.filePath(fixture));
            const int version=fixture=="rod.acf"?1:fixture.endsWith(".adm")?2:3;
            auto doc=sample.document;
            bool checked=sample.canImport() && doc.root.value("formatVersion").toInt()==version &&
                         validateNativeMotionDocument(doc,error);
            if (version>1) {
                doc.root["formatVersion"]=version-1;
                checked&=!validateNativeMotionDocument(doc,error) && error.contains("版本");
            }
            doc.root["formatVersion"]=999;
            checked&=!validateNativeMotionDocument(doc,error);
            verify(fixture+" 核对运动数据最低版本和向前兼容",checked,
                   QString::number(sample.document.root.value("formatVersion").toInt())+sample.errors.join("、"));
        }
    }
    void reviewUi(QWidget* parent)
    {
        auto* initial=current();
        const auto draft=output.filePath("缺少配套文件.mxreview");
        const auto pending=output.filePath("待补齐/未支持.adm");
        const auto destination=output.filePath("保存为草稿.mxreview");
        if (!QFileInfo::exists(draft) || !QFileInfo::exists(pending)) {verify("准备草稿窗口",false);return;}
        const auto prior=QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs,true);
        for (int mode=0;mode<3;++mode) {
            QTimer timer;
            QElapsedTimer watch;
            watch.start();
            bool selected=false,clicked=false,checked=false;
            QString note;
            int state=0;
            const auto target=mode==0?destination:output.filePath(mode==1?"待补齐/rod.acf":"待补齐/rod2.acf");
            QObject::connect(&timer,&QTimer::timeout,&timer,[&] {
                auto* window=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!window) return;
                if (watch.elapsed()>20000) {window->reject();return;}
                if (window->objectName()!="mxExternalModel") return;
                auto* apply=window->findChild<QPushButton*>("mxMigrationAccept");
                auto* review=window->findChild<QPushButton*>("mxMigrationReview");
                auto* report=window->findChild<QPushButton*>("mxMigrationReport");
                auto* save=window->findChild<QPushButton*>("mxMigrationSaveReview");
                auto* label=window->findChild<QLabel*>("mxMigrationSummary");
                auto* table=window->findChild<QTableView*>("mxMigrationTable");
                if (!apply || !report || !report->isEnabled() || !save || !review || !label || !table) return;
                if (state==0) {
                    if (apply->isEnabled() || save->isVisible()!=(mode==0) ||
                        (mode>0 && !label->text().contains("只读草稿"))) {window->reject();return;}
                    if (mode==1) verify("只读草稿常规布局",window->grab().save(output.filePath("review-normal.png")));
                    ++state;
                    window->resize(680,465);
                    return;
                }
                if (state==1) {
                    ++state;
                    auto* button=mode==0?save:review;
                    verify("草稿操作在窄窗口可达",table->height()>=72 && window->width()<=700 && window->height()<=490 &&
                        window->rect().contains(button->mapTo(window,button->rect().center())) &&
                        window->grab().save(output.filePath(mode==0?"review-save.png":"review-narrow.png")));
                    QTimer::singleShot(110,&timer,[&] {
                        auto* modal=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                        auto* picker=qobject_cast<QFileDialog*>(modal);
                        if (!picker) {if (modal) modal->reject();return;}
                        picker->setDirectory(QFileInfo(target).absolutePath());
                        picker->selectFile(QFileInfo(target).fileName());
                        if (auto* name=picker->findChild<QLineEdit*>("fileNameEdit")) name->setText(QFileInfo(target).absoluteFilePath());
                        if (QFileInfo(picker->selectedFiles().value(0))!=QFileInfo(target)) {picker->reject();return;}
                        selected=QMetaObject::invokeMethod(picker,"accept",Qt::DirectConnection);
                        if (picker->isVisible()) picker->reject();
                    });
                    clicked=click(button);
                    if (!clicked || !selected) {window->reject();return;}
                    return;
                }
                note=label->text();
                if (mode==0) {
                    checked=!apply->isEnabled() && label->text().contains("已保存只读草稿") &&
                        inspect(destination).reviewOnly && !inspect(destination).inputs.isEmpty();
                } else {
                    checked=apply->isEnabled() && !save->isVisible() &&
                        label->text().contains(mode==1?"原件一致":"原件已变化") &&
                        window->grab().save(output.filePath(mode==1?"review-resolved.png":"review-different.png"));
                }
                window->reject();
            });
            timer.start(50);
            const bool applied=importExternalModel(parent,mode==0?pending:draft);
            timer.stop();
            verify(mode==0?"窗口保存受限草稿":mode==1?"重新关联相同原件且补件生效":"不同原件给出差异提示",
                   selected && clicked && checked && !applied && current()==initial,
                   QStringLiteral("选择 %1，点击 %2，%3").arg(selected).arg(clicked).arg(note));
        }
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs,prior);
    }
    void batchChecks()
    {
        const auto src=batchSource();
        auto copy=[&](const QString& name,const QString& target) {
            return QFile::copy(QDir(fixtures).filePath(name),src.filePath(target));
        };
        const bool created=QDir().mkpath(src.filePath("分支")) && copy("rod.adm","rod.adm") &&
            copy("rod.adm","分支/rod.adm") && copy("rod.acf","分支/rod.acf") && copy("linkage.cmd","四连杆.cmd") &&
            copy("pulley.cmd","待确认拉索.cmd") && write(src.filePath("未转换.bin"),"test-data") &&
            write(src.filePath("=误选命令.cmd"),"@echo off\r\nexit /b 0\r\n");
        const auto paths=candidateInputs(src.path());
        verify("批量清点命令、数据库、重复模型和关联工况",created && paths.size()==7);
        if (!created || paths.size()!=7) return;
        Options opts;
        opts.resourceRoot=src.path();
        const auto analysis=src.filePath("分支/rod.acf");
        const auto ambiguous=inspect(analysis,opts);
        opts.analysis=src.filePath("分支/rod.adm");
        const auto explicitModel=inspect(analysis,opts);
        verify("关联文件歧义不选择，明确指定后可导入",!ambiguous.canImport() && explicitModel.canImport() &&
               explicitModel.inputs.size()==2 && explicitModel.inputs.back().path==opts.analysis);
        const auto run=packageModels(paths,src.path(),output.path(),true);
        const auto data=run.summary;
        verify("批量不执行或代确认，仅生成三个可用工程",run.error.isEmpty() && data["status"]=="部分完成" &&
               data["ready"].toInt()==3 && data["blocked"].toInt()==4 && data["failed"].toInt()==0 &&
               data["processed"].toInt()==7 && !data["calculated"].toBool(true),run.error);
        bool packages=true;
        int drafts=0;
        QSet<QString> names;
        const QDir base(run.directory);
        for (const auto& value:data["entries"].toArray()) {
            const auto entry=value.toObject();
            const auto folder=entry["directory"].toString();
            names.insert(folder);
            const QDir dest(base.filePath(folder));
            const auto filename=entry["project"].toString();
            const auto review=entry["draft"].toString();
            if (!review.isEmpty()) {
                const auto saved=inspect(dest.filePath(review));
                ++drafts;
                packages&=saved.reviewOnly && !saved.inputs.isEmpty() && !saved.canImport() &&
                          filename.isEmpty() && !entry["ready"].toBool(true);
            }
            QFile report(dest.filePath("report.json"));
            if (!report.open(QIODevice::ReadOnly)) {packages=false;continue;}
            const auto stored=QJsonDocument::fromJson(report.readAll()).object();
            Options options;
            options.resourceRoot=src.path();
            const auto direct=inspect(src.filePath(entry["source"].toString()),options);
            packages&=QFileInfo::exists(dest.filePath("report.csv")) && stored==direct.report() &&
                entry["ready"].toBool()==direct.canImport();
            if (direct.canImport()) {
                QString error;
                NativeMotionDocument document;
                packages&=!filename.isEmpty() && readNativeMotionDocument(dest.filePath(filename),document,error) &&
                    document.root==direct.document.root;
            } else packages&=filename.isEmpty() && dest.entryList({"*.motion.json"},QDir::Files).isEmpty();
        }
        verify("仅对已读入且阻断的三份模型保留草稿",drafts==3);
        QFile sheet(base.filePath("summary.csv"));
        verify("同名文件隔离，表格安全，逐项报告与单件完全一致",packages && names.size()==7 &&
               sheet.open(QIODevice::ReadOnly) && sheet.readAll().contains("\"'=误选"));
        bool cancel=false;
        const auto partial=packageModels(paths,src.path(),output.path(),false,[&]{return cancel;},{},[&](int n){cancel=n==1;});
        verify("取消后保留已完成记录，不覆盖上次结果",partial.summary["canceled"].toBool() &&
               partial.summary["processed"].toInt()==1 && partial.directory!=run.directory &&
               QFileInfo::exists(base.filePath("summary.json")));
        const auto denied=packageModels({QDir(fixtures).filePath("rod.adm")},src.path(),output.path(),true);
        verify("批处理不能越过所选来源范围",denied.summary["ready"].toInt()==0 &&
               denied.summary["blocked"].toInt()==1 && denied.summary["status"]=="全部未完成");
        const auto lost=packageModels(paths,src.path(),src.filePath("不存在"),true);
        verify("无效的输出位置无部分写入",!lost.error.isEmpty() && lost.directory.isEmpty() &&
               !QFileInfo::exists(src.filePath("不存在")));
    }

    void reportChecks()
    {
        const QString path=QDir(fixtures).filePath("rod.adm");
        auto preview=inspect(path);
        const auto report=preview.report();
        const auto review=report["review"].toObject();
        bool markers=false,bodies=false;
        for (const auto& v:report["records"].toArray()) {
            const auto row=v.toObject();
            const bool referenced=!row["referencedBy"].toArray().isEmpty();
            if (row["type"]=="MARKER" && row["key"]=="2") markers=referenced;
            if (row["type"]=="PART" && row["key"]=="2") bodies=referenced;
        }
        verify("报告分离转换、求解与复核结论",report["version"].toInt()==3 && review["canCommit"].toBool() &&
               !review["reviewed"].toBool(true) && !review["sourceCompared"].toBool(true) &&
               !review["independentRunVerified"].toBool(true) && !report["calculated"].toBool(true) &&
               report["build"].toObject()["moduleSha256"].toString().size()==64 &&
               report["files"].toArray().at(0).toObject()["sha256"].toString().size()==64);
        verify("报告可从零件与标记点追踪引用并核对目标质量",markers && bodies &&
               report["targets"].toObject()["bodies/1"].toObject()["mass"].toDouble()==2);
        const auto verifyChain=[&](const Preview& model,const QString& from,const QString& key,const QStringList& kinds) {
            const ImpactGraph graph(model.records);
            for (int i=0;i<model.records.size();++i) {
                const auto& r=model.records[i];
                if (r.type!=from || r.key!=key) continue;
                const auto all=graph.closure(i);
                if (all.contains(i)) return false;
                QSet<int> unique;
                auto missing=kinds;
                for (const auto n:all) {
                    unique.insert(n);
                    missing.removeAll(model.records[n].type);
                }
                return unique.size()==all.size() && missing.isEmpty();
            }
            return false;
        };
        verify("零件经标记点追到运动副及外形，质心回路只计算一次",
            verifyChain(preview,"PART","2",{"MARKER","JOINT","GRAPHICS"}));
        verify("滑轮轮槽通过轮体追到整条绳路",
            verifyChain(inspect(QDir(fixtures).filePath("hoistTwo.cmd")),"CAB_PROFILE","groove",{"CAB_PULLEY","CAB_ROUTE"}));
        auto fanout=preview;
        for (int k=0;k<85;++k) {
            Entry measure;
            measure.line=100+k;measure.endLine=measure.line;
            measure.type="REQUEST";measure.key=QString::number(k+1);
            measure.fields["F2"]="JOINT(1,0,2,0)";
            fanout.records.append(measure);
        }
        auto suppressed=fanout.records.back();suppressed.suppressed=true;
        fanout.records.append(suppressed);
        bool allRequests=false;
        const auto large=fanout.report();
        for (const auto& value:large["records"].toArray()) {
            const auto row=value.toObject();
            if (row["type"]=="JOINT" && row["key"]=="1") allRequests=row["directRows"].toArray().size()==85 &&
                row["referencedBy"].toArray().size()==85 && row["affectedRows"].toArray().size()==85 &&
                row["expanded"].toBool();
        }
        verify("全部直接引用和间接请求可追溯，已停用记录不生效",
            allRequests && verifyChain(fanout,"PART","2",{"REQUEST"}));
        int budget=1;
        bool complete=true;
        const ImpactGraph bounded(fanout.records);
        const auto index=fanout.records.size()-86;
        int sourceIndex=-1;
        for (int k=0;k<index;++k) if (fanout.records[k].type=="JOINT") sourceIndex=k;
        const auto limited=bounded.closure(sourceIndex,budget,complete);
        verify("大量重复引用限制展开开销，逐项查询仍保留原始关系",
            !complete && limited.size()==1 && bounded.closure(sourceIndex).size()==85);
        auto duplicate=fanout;
        if (sourceIndex>=0) duplicate.records.append(fanout.records[sourceIndex]);
        verify("同类型同名定义不能任意指向一个对象",!verifyChain(duplicate,"PART","2",{"REQUEST"}));
        QFile original(path);
        const auto bad=output.filePath("待补字段.adm");
        if (!original.open(QIODevice::ReadOnly) || !write(bad,original.readAll().replace("MASS=2,",
            "MASS=2, SPECIAL_NEW=1, PASSWORD=private77, OTHER=C:/secretFolder/test.draw,"))) {
            verify("写入报告反例",false);
            return;
        }
        auto rejected=inspect(bad);
        Entry fake;
        fake.key="=2+2";
        fake.type="INCOMPLETE";
        fake.level=Level::Blocked;
        rejected.records.append(fake);
        const auto result=rejected.report();
        bool found=false;
        for (const auto& v:result["records"].toArray()) {
            const auto row=v.toObject();
            found|=row["unmapped"].toArray().contains("SPECIAL_NEW") && !row["next"].toString().isEmpty() &&
                    !row["impact"].toString().isEmpty();
        }
        verify("报告给出未转换字段、影响及处理建议",found && !rejected.canImport() &&
               result["review"].toObject()["unmappedFields"].toInt()>=3);
        QString error;
        QFile csv(output.filePath("待补字段.csv"));
        const bool saved=rejected.saveReport(csv.fileName(),error) && csv.open(QIODevice::ReadOnly);
        const auto bytes=saved?csv.readAll():QByteArray();
        const auto json=QJsonDocument(result).toJson();
        verify("报告隐去绝对路径、密码字段，表格防止执行公式",bytes.startsWith("\xef\xbb\xbf") &&
               bytes.contains("\"'=2+2\"") && !bytes.contains("private77") && !bytes.contains("secretFolder") &&
               !json.contains("private77") && !json.contains("secretFolder") && rejected.saveReport(output.filePath("待补字段.json"),error),error);
    }

    void startChecks()
    {
        const QDir dir(fixtures);
        QString error;
        for (const auto& file:QStringList{"initial.acf","initial.cmd","initialExport.cmd","initialExport.adm"}) {
            const auto p=inspect(dir.filePath(file));
            const auto& doc=p.document;
            QStringList notes=p.errors;
            for (const auto& e:p.records) if (e.level==Level::Blocked) notes<<e.notes;
            verify(file+" 读取角度、行程和反向安装",p.canImport() && doc.collection("joints").size()==2 &&
                doc.collection("drives").isEmpty() && doc.collection("bodies").size()==3,notes.join("、"));
            if (!p.canImport()) continue;
            const auto profile=doc.root["modelMigration"].toObject()["shapes"].toArray();
            if (file!="initial.acf") {
                const auto a=profile.at(0).toObject(),b=profile.at(1).toObject();
                verify(file+" 正反扇区与几何方向",a["kind"]=="CYLINDER_SECTOR" && b["kind"]=="CYLINDER_SECTOR" &&
                    std::abs(a["sweepRad"].toDouble()-11.*std::acos(-1.)/6.)<1.e-10 &&
                    std::abs(b["sweepRad"].toDouble()+std::acos(-1.)/6.)<1.e-10 &&
                    std::abs(a["rotation"].toObject()["z"].toDouble()-std::sin(std::acos(-1.)/12))<1.e-10);
            }
            const auto path=output.filePath(file+".motion.json");
            NativeMotionDocument roundtrip;
            const bool saved=writeNativeMotionDocument(path,doc,error) && readNativeMotionDocument(path,roundtrip,error);
            verify(file+" 初始标架、惯量和初速重开",saved && roundtrip.root==doc.root,error);
            if (!saved) continue;
            RigidResult result;
            const auto test=solve(bench(roundtrip,.1,.0005),&result);
            double peak=0.;
            int count=0;
            for (const auto& c:result.channels) {
                if (c.sourceType!="bodies" || c.variable!="Position" || (c.sourceId!=1 && c.sourceId!=2) ||
                    c.values.size()!=603) continue;
                ++count;
                for (int k=0;k<=200;++k) {
                    const double t=k*.0005,angle=std::acos(-1.)/6+1.2*t;
                    const double dx=c.values[3*k]-(c.sourceId==1?10.*std::cos(angle):40.);
                    const double dy=c.values[3*k+1]-(c.sourceId==1?10.*std::sin(angle):0.);
                    const double dz=c.values[3*k+2]-(c.sourceId==1?0.:11.+32.*t);
                    peak=std::max(peak,std::sqrt(dx*dx+dy*dy+dz*dz));
                }
            }
            verify(file+" 无驱动自由转动与滑行 201 帧",test["ok"].toBool() && count==2 && peak<.00002,
                test["error"].toString()+QStringLiteral("最大位置差 %1 mm").arg(peak,0,'g',9));
            if (file=="initial.acf") {
                const auto compared=compareResults(roundtrip,result,dir.filePath("initial.req"));
                double largest=0.;
                for (const auto& signal:compared.signalsList) largest=std::max(largest,signal.maxDeviation);
                verify("运动副初始条件独立原件对照",compared.errors.isEmpty() && compared.compared()==18 && largest<.001 &&
                       compared.saveCsv(output.filePath("initial-reference.csv"),error),
                       compared.errors.join("、")+error+QString::number(largest,'g',9));
            }
        }
        QFile input(dir.filePath("initial.cmd"));
        if (!input.open(QIODevice::ReadOnly)) {verify("读取初始条件反例",false);return;}
        const auto source=input.readAll();
        auto probe=[&](QByteArray bytes,QString name) {
            const auto path=output.filePath(name+".cmd");
            return write(path,bytes) && !inspect(path).canImport();
        };
        auto conflict=source;
        conflict+="constraint create joint fixed joint_name=.initial.extra i_marker_name=.initial.pointer.center j_marker_name=.initial.ground.pin\n";
        verify("闭环两端、无效初速度和过大扇区不提交",probe(conflict,"无法确定移动端") &&
            probe(QByteArray(source).replace("velocity_ic=32","velocity_ic=32bad"),"初速度无效") &&
            probe(QByteArray(source).replace("angle_extent=-30","angle_extent=-480"),"张角越界"));
    }

    void loadNetworkChecks()
    {
        const QDir dir(fixtures);
        const auto p=inspect(dir.filePath("forceTransfer.acf"));
        const auto& doc=p.document;
        QStringList errors=p.errors;
        for (const auto& x:p.records) if (x.level==Level::Blocked) errors<<x.notes;
        verify("先声明使用方，再引用两点力和六分量载荷，不重复施加",p.canImport() &&
            doc.collection("markerLoads").size()==3 && doc.collection("scalarForces").isEmpty() &&
            doc.root.value("formatVersion")==3,errors.join("、"));
        if (!p.canImport()) return;
        QString error;
        NativeMotionDocument readback;
        const auto saved=output.filePath("载荷传递.motion.json");
        const bool ok=writeNativeMotionDocument(saved,doc,error) && readNativeMotionDocument(saved,readback,error);
        verify("作用端和被引用对象保存重开",ok && readback.root==doc.root,error);
        if (!ok) return;
        RigidResult actual;
        const auto run=solve(bench(readback,.01,.0001),&actual);
        auto compared=compareResults(readback,actual,dir.filePath("forceTransfer.req"));
        double peak=0.,unbalance=0.;
        int measured=0;
        double inputX=0,outputX=0,outputY=0,outputZ=0,inputM=0,outputM=0;
        for (const auto& signal:compared.signalsList) peak=std::max(peak,signal.maxDeviation);
        for (const auto& c:actual.channels) {
            if (c.sourceType!="markerLoads" || c.values.size()!=303) continue;
            if (c.variable=="ForceI" && c.sourceId==1) {inputX=c.values[0];measured++;}
            if (c.variable=="ForceI" && c.sourceId==0) {
                outputX=c.values[0];outputY=c.values[1];outputZ=c.values[2];measured++;
            }
            if (c.variable=="TorqueI" && c.sourceId==1) {inputM=c.values[2];measured++;}
            if (c.variable=="TorqueI" && c.sourceId==0) {outputM=c.values[1];measured++;}
            if (c.variable=="ForceI" || c.variable=="TorqueI")
                for (const auto& other:actual.channels) if (other.sourceType==c.sourceType && other.sourceId==c.sourceId &&
                    other.variable==(c.variable=="ForceI"?"ForceJ":"TorqueJ") && other.values.size()==303)
                    for (int k=0;k<303;++k) unbalance=std::max(unbalance,std::abs(other.values[k]+c.values[k]));
        }
        verify("同体分量及跨体力反馈的方向、基端和递推力矩",measured==4 && unbalance<1.e-10 &&
            std::abs(inputX-4.5*std::sqrt(.75)-1.)<1.e-9 && std::abs(outputX+.5*inputX)<1.e-10 &&
            std::abs(outputY-4.)<1.e-10 && std::abs(outputZ-1.25)<1.e-10 &&
            std::abs(inputM-2.5*(2.25-std::sqrt(3.)))<1.e-9 && std::abs(outputM-.5*inputM)<1.e-10);
        verify("独立双体工况受力、速度和位置逐帧对照",run["ok"].toBool() && compared.compared()==21 &&
            compared.seconds.size()==101 && compared.errors.isEmpty() && peak<.0001 &&
            compared.saveCsv(output.filePath("load-network.csv"),error),compared.errors.join("、")+error+QString::number(peak));
        QFile raw(dir.filePath("forceTransfer.adm"));
        if (!raw.open(QIODevice::ReadOnly)) {verify("载荷关系反例",false);return;}
        const auto bytes=raw.readAll();
        const auto reject=[&](const QString& name,const QByteArray& body,const QString& reason) {
            const auto path=output.filePath(name+".adm");
            if (!write(path,body)) return false;
            const auto test=inspect(path);
            auto notes=test.errors;
            for (const auto& x:test.records) notes<<x.notes;
            return !test.canImport() && notes.join("、").contains(reason);
        };
        verify("缺少来源、自反馈及跨载荷闭环均给出阻断原因",
            reject("未知载荷",QByteArray(bytes).replace("0.5*GFORCE(1,1,2,1)","GFORCE(99,1,2,1)"),"未找到") &&
            reject("本分量回馈",QByteArray(bytes).replace("0.5*GFORCE(1,1,2,1)","GFORCE(2,0,2,1)"),"循环") &&
            reject("两端回馈",QByteArray(bytes).replace("4+DX(2,1,1)*0.05","GFORCE(2,0,2,1)"),"循环"));
    }

    void stopChecks()
    {
        using Expression=NativeMeasuredExpression;
        const QDir dir(fixtures);
        const auto p=inspect(dir.filePath("gapload.acf"));
        const auto& doc=p.document;
        const auto components=doc.entity("markerLoads",0)["components"].toArray();
        QStringList messages=p.errors;
        for (const auto& e:p.records) if (e.level==Level::Blocked) messages<<e.notes;
        verify("三个接触与反馈分量分别使用三、二、四个测量值",p.canImport() && doc.root.value("formatVersion")==3 &&
            components.at(0).toObject()["inputs"].toArray().size()==3 &&
            components.at(1).toObject()["inputs"].toArray().size()==2 &&
            components.at(2).toObject()["inputs"].toArray().size()==4,messages.join("、"));
        if (!p.canImport()) return;
        const auto run=bench(doc,.16,.0005);
        RigidResult result;
        const auto simulated=solve(run,&result);
        auto compared=compareResults(doc,result,dir.filePath("gapload.req"));
        write(output.filePath("gap-source.json"),QJsonDocument(compared.report()).toJson());
        QString error;
        double peak=0.,source=0.;
        int forces=0;
        for (const auto& signal:compared.signalsList) {
            if (signal.request>2 || signal.slot<2 || signal.slot>4 || signal.values.size()!=321) continue;
            ++forces;
            source=std::max(source,signal.maxDeviation);
            for (int k=0;k<321;++k) {
                const double t=k*.0005,q=std::sin(40.*t),z=10.+1.2*q*q*q,v=144.*q*q*std::cos(40.*t);
                const auto smooth=[](double x) {
                    const double b=std::min(1.,std::max(0.,x));return b*b*(3.-2.*b);
                };
                const auto impact=[&](double depth,double speed,double stiffness,double exponent,double c,double width) {
                    return depth<=0.?0.:std::max(0.,stiffness*std::pow(depth,exponent)-c*speed*smooth(depth/width));
                };
                const double x=(.5+.5*smooth((std::sqrt(z*z+25.)-9.5)/1.5))*impact(9.8-z,v,20.,1.2,.15,.4);
                const double y=impact(9.5-z,v,10.,1.1,.4,.2)-impact(z-10.5,-v,10.,1.1,.4,.2);
                const double expected=(signal.request==1?1.:-1.)*(signal.slot==2?x:signal.slot==3?y:z+2.-.01*v);
                peak=std::max(peak,std::abs(expected-signal.values[k]));
            }
        }
        verify("双向穿越间隙，接触分量与运动原始输出对齐",simulated["ok"].toBool() && compared.compared()==21 &&
            compared.errors.isEmpty() && compared.seconds.size()==321 && compared.saveCsv(output.filePath("gap-compare.csv"),error),
            compared.errors.join("、")+error+QStringLiteral(" 核对 %1 列").arg(compared.compared()));
        verify("接触启停、渐入深度、卸载截断及反作用端独立复算",forces==6 && peak<.00015 && source<.0002,
            QStringLiteral("两端 %1 列，独立最大差 %2 N，原始请求最大差 %3 N").arg(forces).arg(peak).arg(source));
        Expression::Values sample{};
        double sum=0.;
        QStringList terms;
        for (int i=0;i<Expression::limit;++i) {
            sample[i]=i+.25;
            terms<<Expression::symbol(i);
            sum+=sample[i];
        }
        bool pass=true;
        try {
            pass=Expression(terms.join("+"),16).evaluate(0.,sample)==sum &&
                Expression("if(x-0.25:sqrt(-x),step5(t,0,2,1,8),1/(x-0.25))",1).evaluate(.5,sample)==5. &&
                Expression("-2^2+2^-2+2^3^2",0).evaluate(0.,sample)==508.25;
        } catch (...) {pass=false;}
        verify("16 个测量、幂与负号的顺序、条件分支按需取值",pass);
        verify("常量越界在预检阻断，未选分支不求值",
               !Expression::valid("x/(4-2*2)",1) && !Expression::valid("x+log(-1)",1) &&
               !Expression::valid("1/0",0) && !Expression::valid("mod(t,0)",0) &&
               !Expression::valid("impact(x,v,0,2-4,2,3,.1)",2) && !Expression::valid("step(t,1+1,0,2,2)",0) &&
               Expression::valid("if(-1:x,sqrt(-1),1/0)",1) && Expression::valid("if(x:1/0,3,4)",1) &&
               Expression::valid("step(0,0,x,1,1/0)",1) && !Expression::valid("if(0:1,1/0,x)",1));
        verify("非法参数、遗漏输入、越界、过深表达式一律阻断",
               !Expression::valid("impact(x,v,0,-1,2,3,.1)",2) && !Expression::valid("bistop(x,v,1,0,1,2,3,.1)",2) &&
               !Expression::valid("impact(x,v,0,10,1,1,0)",2) && !Expression::valid("impact(x,1)",1) &&
               !Expression::valid("x+v+a",2) && !Expression::valid("n",17) && !Expression::valid("t+system(1)",0) &&
               !Expression::valid(QString(110,'(')+"1"+QString(110,')'),0));
        bool caught=false;
        try {Expression("impact(x,v,0,1,1,3,-x)",2).evaluate(0.,sample);}
        catch (const std::domain_error&) {caught=true;}
        verify("运行中限位参数越界明确报错",caught);
        auto edited=doc;
        auto data=edited.root["motionData"].toObject();
        auto load=doc.entity("markerLoads",0);
        auto list=components;
        auto z=list.at(2).toObject();
        auto inputs=z["inputs"].toArray();inputs.removeLast();z["inputs"]=inputs;
        list[2]=z;load["components"]=list;data["markerLoads"]=QJsonArray{load};
        edited.root["motionData"]=data;
        verify("删去公式依赖的第四个测量值不允许保存",!validateNativeMotionDocument(edited,error));
    }
    void loadNetworkUi(QWidget* parent)
    {
        const QDir dir(fixtures);
        if (dialog(parent,dir.filePath("initial.cmd"),true,false,"joint-start")) {
            auto* md=current();
            if (!md) {verify("初始装配创建工作区",false);return;}
            auto& rec=mxMotionRecord(md);
            NativeMotionInput input;
            QString error;
            const bool ready=prepareBaseNativeMotion(md,rec,0,input,error);
            const auto response=ready?solve(input):QJsonObject{};
            verify("扇区与连杆绑定在同一个运动体，移动副独立",ready &&
                   rec.extDoc.bodyPartBindings.size()==2 && rec.extDoc.collection("drives").isEmpty() &&
                   response["ok"].toBool(),error+response["error"].toString());
            captureModel("joint-start");
        }
        if (!dialog(parent,dir.filePath("forceTransfer.acf"),true,false,"force-network")) return;
        auto* md=current();
        if (!md) {verify("载荷传递创建工作区",false);return;}
        auto& rec=mxMotionRecord(md);
        const auto initial=rec.extDoc;
        const auto rows=initial.collection("markerLoads");
        if (rows.size()!=3) {verify("传力元件数量",false);return;}
        QTimer pulse;
        bool submitted=false;
        const auto switchEnd=[&] {
            auto* page=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!page || page->objectName()!="mxLoadArguments") {if (page) page->reject();return;}
            auto* table=page->findChild<QTableWidget*>("mxMeasuredArguments");
            auto* apply=page->findChild<QPushButton*>("mxApplyArguments");
            if (!table || !apply || table->rowCount()<1) {page->reject();return;}
            auto* type=qobject_cast<QComboBox*>(table->cellWidget(0,1));
            auto* load=qobject_cast<QComboBox*>(table->cellWidget(0,2));
            auto* end=qobject_cast<QComboBox*>(table->cellWidget(0,3));
            auto* axes=qobject_cast<QComboBox*>(table->cellWidget(0,4));
            const bool controls=type && load && end && axes && type->currentData()=="FX" && type->currentText()=="力 X (N)" &&
                load->currentData().toInt()==1 && load->currentText()==rows[1].toObject()["name"].toString() &&
                end->currentText()=="反作用端" && axes->currentData().isValid() && axes->currentData().toInt()==0;
            verify("按载荷名称、反作用端和分量坐标系显示来源",controls &&
                   page->grab().save(output.filePath("load-feedback-before.png")));
            if (controls) {
                end->setCurrentIndex(0);
                submitted=end->currentText()=="作用端" && page->grab().save(output.filePath("load-feedback-after.png")) &&
                    click(apply) && page->result()==QDialog::Accepted;
            }
            if (page->isVisible()) page->reject();
        };
        int step=0;
        QElapsedTimer watch;watch.start();
        QObject::connect(&pulse,&QTimer::timeout,&pulse,[&]{
            auto* page=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!page) return;
            if (watch.elapsed()>16000) {page->reject();return;}
            if (page->objectName()!="mxImportedElements") return;
            auto* grid=page->findChild<QTableWidget*>("mxElementGrid");
            auto* input=page->findChild<QPushButton*>("mxElementInputs");
            auto* apply=page->findChild<QPushButton*>("mxApplyElements");
            auto* status=page->findChild<QLabel*>("mxElementStatus");
            if (!grid || !input || !status || !apply) return;
            if (!step) {
                ++step;
                grid->setCurrentCell(0,1);
                QTimer::singleShot(90,&pulse,switchEnd);
                if (!click(input) || !submitted) page->reject();
            } else if (step==1) {
                ++step;
                verify("变量显示新的取力端",status->text().contains("作用端") && !status->text().contains("反作用端") &&
                       page->grab().save(output.filePath("load-feedback-edit.png")) && click(apply));
            } else {verify("取力端未能应用",false,status->text());page->reject();}
        });
        pulse.start(80);
        const bool changed=editImportedDesign(parent);
        pulse.stop();
        verify("从另一载荷的反作用端切换到作用端",changed && submitted && step==2);
        if (!changed) return;
        const auto other=inspect(dir.filePath("forceSwitch.acf"));
        const auto edited=rec.extDoc.collection("markerLoads");
        verify("换端仅改变所选分量，能撤销并恢复",other.canImport() && other.document.collection("markerLoads")==edited &&
               undoTrialEdit(md) && rec.extDoc.collection("markerLoads")==rows &&
               undoTrialEdit(md,true) && rec.extDoc.collection("markerLoads")==edited);
        QString error;
        NativeMotionInput input;
        if (!prepareBaseNativeMotion(md,rec,0,input,error)) {verify("传力求解准备",false,error);return;}
        RigidResult result;
        const auto test=solve(input,&result);
        const auto cmp=compareResults(input.document,result,dir.filePath("forceSwitch.req"));
        double peak=0.,fx=0.;
        for (const auto& signal:cmp.signalsList) {
            peak=std::max(peak,signal.maxDeviation);
            if (signal.request==2 && signal.slot==2) fx=signal.values.value(0);
        }
        verify("换端后逐帧对照、X 分量由负转正且其余分量未被翻转",test["ok"].toBool() &&
               cmp.compared()==21 && cmp.seconds.size()==101 && peak<.0001 && fx>2.4485 && fx<2.4486 &&
               cmp.saveCsv(output.filePath("load-feedback-edited.csv"),error),
               cmp.errors.join("、")+error+QStringLiteral("最大差 %1，首帧力 %2 N").arg(peak).arg(fx));
    }

    void stopUi(QWidget* parent)
    {
        const QDir dir(fixtures);
        if (!dialog(parent,dir.filePath("gapload.acf"),true,false,"gap")) return;
        auto* md=current();
        if (!md) {verify("间隙机构载荷窗口",false);return;}
        auto& record=mxMotionRecord(md);
        const auto before=record.extDoc;
        const auto original=before.entity("markerLoads",0);
        const auto existing=original["components"].toArray().at(2).toObject()["inputs"].toArray();
        if (existing.size()!=4) {verify("原始测量输入",false);return;}
        const int marker=original["markerIId"].toInt(-1);
        const auto fifth=existing.at(0).toObject();
        bool submitted=false;
        auto change=[&] {
            auto* panel=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!panel || panel->objectName()!="mxLoadArguments") {if (panel) panel->reject();return;}
            auto* bind=panel->findChild<QTableWidget*>("mxMeasuredArguments");
            auto* more=panel->findChild<QPushButton*>("mxAddLoadInput");
            auto* less=panel->findChild<QPushButton*>("mxRemoveLoadInput");
            auto* save=panel->findChild<QPushButton*>("mxApplyArguments");
            if (!bind || !more || !save || !less || bind->rowCount()!=4) {panel->reject();return;}
            verify("四个原始测量点与坐标系逐行呈现",panel->grab().save(output.filePath("gap-arguments.png")) &&
                click(more) && bind->rowCount()==5 && click(less) && bind->rowCount()==4 && click(more));
            const auto set=[&](int row,int column,const QVariant& value) {
                auto* box=qobject_cast<QComboBox*>(bind->cellWidget(row,column));
                if (!box || !box->isEnabled() || box->findData(value)<0) return false;
                box->setCurrentIndex(box->findData(value));
                return box->currentData()==value;
            };
            const bool done=set(0,2,marker) && set(4,1,"DM") &&
                set(4,2,fifth["markerIId"].toInt()) && set(4,3,fifth["markerJId"].toInt());
            panel->resize(570,350);
            bind->scrollToItem(bind->item(4,0));
            verify("窄窗口增删输入，换测量点并加入距离",done && panel->width()<=590 && bind->item(4,0)->text()=="c" &&
                panel->rect().contains(save->mapTo(panel,save->rect().center())) &&
                panel->grab().save(output.filePath("gap-arguments-narrow.png")));
            if (done) submitted=click(save) && panel->result()==QDialog::Accepted;
            if (panel->isVisible()) panel->reject();
        };
        QTimer timer;
        int step=0;
        QElapsedTimer time;time.start();
        QObject::connect(&timer,&QTimer::timeout,&timer,[&] {
            auto* panel=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!panel) return;
            if (time.elapsed()>16000) {panel->reject();return;}
            if (panel->objectName()!="mxImportedElements") return;
            auto* grid=panel->findChild<QTableWidget*>("mxElementGrid");
            auto* apply=panel->findChild<QPushButton*>("mxApplyElements");
            auto* status=panel->findChild<QLabel*>("mxElementStatus");
            if (!grid || !grid->item(2,1) || !apply || !status) return;
            if (step==0) {
                ++step;
                grid->setCurrentCell(2,1);
                grid->item(2,1)->setText("x*v+a-0.02*b+0.1*c");
                verify("公式新增未定义的测量时不提交",click(apply) && panel->isVisible() &&
                    record.extDoc.entity("markerLoads",0)==original && !status->text().isEmpty());
                QTimer::singleShot(100,&timer,change);
                if (!click(panel->findChild<QPushButton*>("mxElementInputs")) || !submitted) panel->reject();
            } else if (step==1) {
                ++step;
                panel->resize(580,460);
            } else if (step==2) {
                ++step;
                verify("反馈力分量窄窗提交",status->text().contains("5 个") &&
                       panel->grab().save(output.filePath("gap-edited.png")) && click(apply));
            } else {verify("反馈力修改后校验",false,status->text());panel->reject();}
        });
        timer.start(80);
        const bool accepted=editImportedDesign(parent);
        timer.stop();
        verify("应用五个输入的载荷函数",accepted && submitted && step==3);
        if (!accepted) return;
        const auto edit=record.extDoc.entity("markerLoads",0);
        const auto other=inspect(dir.filePath("gapedit.acf"));
        verify("修改后的函数和五个测量绑定与另建模型一致",other.canImport() &&
               edit["components"]==other.document.entity("markerLoads",0)["components"] &&
               undoTrialEdit(md) && record.extDoc.entity("markerLoads",0)==original &&
               undoTrialEdit(md,true) && record.extDoc.entity("markerLoads",0)==edit);
        NativeMotionDocument saved;
        QString error;
        const auto path=output.filePath("限位反馈.motion.json");
        const bool ok=writeNativeMotionDocument(path,record.extDoc,error) && readNativeMotionDocument(path,saved,error);
        verify("改变测量点和阻尼后保存重开",ok && saved.entity("markerLoads",0)==edit,error);
        if (!ok) return;
        RigidResult result;
        const auto run=solve(bench(saved,.16,.0005),&result);
        const auto cmp=compareResults(saved,result,dir.filePath("gapedit.req"));
        double peak=0.;
        for (const auto& signal:cmp.signalsList) peak=std::max(peak,signal.maxDeviation);
        verify("重新求解与修改后的五输入原件逐列核对",run["ok"].toBool() && cmp.errors.isEmpty() &&
            cmp.compared()==21 && cmp.seconds.size()==321 && peak<.001 &&
            cmp.saveCsv(output.filePath("gap-edited.csv"),error),cmp.errors.join("、")+error+QString::number(peak,'g',9));
    }
    void filteredForceChecks()
    {
        const QDir dir(fixtures);
        const auto p=inspect(dir.filePath("filter.acf"));
        const auto& doc=p.document;
        const auto state=doc.entity("springs",0)["axialState"].toObject();
        const auto force=doc.entity("markerLoads",0);
        QStringList reasons=p.errors;
        for (const auto& e:p.records) if (e.level==Level::Blocked) reasons<<e.notes;
        verify("同号基本约束、普通关节与反馈状态各自独立",p.canImport() && doc.collection("joints").size()==3 &&
               doc.entity("joints",0)["jointType"]=="PointLine" && doc.entity("joints",1)["jointType"]=="Direction" &&
               doc.entity("joints",2)["jointType"]=="Translational" && state["quantity"]=="Force" && state["initialN"]==3.5 &&
               state["equilibriumN"]==2 && state["ratePerS"]==25 && state["sign"]==-1 && force["actionOnly"]==true &&
               force["components"].toArray().at(2).toObject()["inputs"].toArray().size()==2,reasons.join("、"));
        if (!p.canImport()) return;
        QString error;
        NativeMotionDocument reloaded;
        const auto name=output.filePath("filter.motion.json");
        const bool saved=writeNativeMotionDocument(name,doc,error) && readNativeMotionDocument(name,reloaded,error);
        verify("状态反馈的力单位、符号与测量端重开",saved && reloaded.entity("springs",0)==doc.entity("springs",0) &&
               reloaded.entity("markerLoads",0)==force,error);
        if (!saved) return;
        const auto run=bench(reloaded,.15,.0002);
        RigidResult result;
        const auto summary=solve(run,&result);
        const auto compared=compareResults(reloaded,result,dir.filePath("filter.req"));
        write(output.filePath("filter-source.json"),QJsonDocument(compared.report()).toJson());
        double position=0,other=0,analytic=0,reference=0;
        int found=0;
        for (const auto& signal:compared.signalsList) {
            if (signal.request==1) position=std::max(position,signal.maxDeviation);
            else other=std::max(other,signal.maxDeviation);
            if (signal.request!=3 || signal.values.size()!=751) continue;
            ++found;
            for (int k=0;k<signal.values.size();++k) {
                const double y=signal.values.at(k);
                const double exponential=std::exp(-25.*result.frames.at(k).seconds);
                if (signal.slot==2) analytic=std::max(analytic,std::abs(y-2.-1.5*exponential));
                if (signal.slot==3) analytic=std::max(analytic,std::abs(y+37.5*exponential));
                if (signal.slot==7) reference=std::max(reference,std::abs(y));
                if (signal.slot==8) reference=std::max(reference,std::abs(y-20.));
            }
        }
        verify("单端力和回弹状态与源端 751 帧对照",summary["ok"].toBool() && compared.errors.isEmpty() &&
               compared.compared()==15 && found==6 && position<.00051 && other<.00006,
               QString("位移 %1 mm，其余最大差 %2 ").arg(position).arg(other)+summary["error"].toString()+compared.errors.join("、"));
        verify("力状态及变化率符合解析式，参考体无反作用力或位移",found==6 && analytic<1.e-5 && reference<1.e-10,
               QString("解析差 %1，参考端 %2").arg(analytic).arg(reference));
        verify("力状态可导出",compared.saveCsv(output.filePath("filter.csv"),error),error);
        QFile input(dir.filePath("filter.adm"));
        if (!input.open(QIODevice::ReadOnly)) {verify("读取力状态反例",false);return;}
        const auto source=input.readAll(),badName=QByteArray("DIF(1)+100");
        const auto variant=output.filePath("力反馈反例.adm");
        verify("反馈状态与端点不匹配阻止写入",source.contains(badName) &&
               write(variant,QByteArray(source).replace(badName,"DIF(9)+100")) && !inspect(variant).canImport() &&
               write(variant,QByteArray(source).replace("VR(2,1)","VR(3,1)")) && !inspect(variant).canImport());
        auto invalid=reloaded;
        auto data=invalid.root["motionData"].toObject();
        auto spring=doc.entity("springs",0);
        auto edited=state;
        edited["sign"]=0;
        spring["axialState"]=edited;
        data["springs"]=QJsonArray{spring};invalid.root["motionData"]=data;
        verify("力反馈缺少明确方向拒绝重开",!validateNativeMotionDocument(invalid,error));
    }

    void unitChecks()
    {
        const QDir dir(QDir(fixtures).filePath("units"));
        const QStringList cases{"mks","mmts","mmgs","cmkgs","cgs","fps","ips","ms","mn","kgf","kn","slug","inch","mic",
                                "smin","ucf","none","implicit"};
        for (const auto& label:cases) {
            const auto key="units"+label,acf=dir.filePath(key+".acf");
            Options options;
            if (label=="ucf" || label=="none" || label=="implicit") {
                const bool ucf=label=="ucf";
                const auto first=inspect(acf);
                options.sourceUnitChoice=ucf?"MKS":"MMKS";
                const auto wrong=inspect(acf,options);
                verify(key+" 缺单位不得自动选择，不相符的选择不生效",!first.canImport() &&
                       first.unitConsistency==(ucf?1000.:1.) && !wrong.canImport() && wrong.document.root.isEmpty());
                options.sourceUnitChoice=ucf?"MMKS":"MKS";
            }
            const auto p=inspect(acf,options);
            const auto doc=p.document;
            const auto scenario=doc.entity("scenarios",0);
            const auto meta=doc.root["modelMigration"].toObject();
            const auto shape=meta["shapes"].toArray();
            const bool mapped=p.canImport() && meta["sourceUnitChoice"].toString()==options.sourceUnitChoice &&
                    std::abs(scenario["stepSize"].toDouble()-.001)<1.e-12 && std::abs(scenario["endTime"].toDouble()-.1)<1.e-12 &&
                    std::abs(scenario["maxInternalStep"].toDouble()-.0001)<1.e-12 &&
                    std::abs(doc.entity("bodies",1)["mass"].toDouble()-2.)<1.e-10 &&
                    std::abs(doc.entity("bodies",1)["inertia"].toArray().at(0).toDouble()-400.)<1.e-7 && !shape.isEmpty();
            verify(key+" 质量、惯量及求解与采样步长",mapped,p.errors.join("、"));
            if (!mapped) continue;
            RigidResult actual;
            const auto summary=solve(bench(doc,.1,.001),&actual);
            const auto result=compareResults(doc,actual,dir.filePath(key+".req"));
            write(output.filePath(key+"-source.json"),QJsonDocument(result.report()).toJson());
            double force=0,position=0,speed=0,last=0;
            for (const auto& ch:result.signalsList) {
                auto& high=ch.request==1?force:ch.request==2?position:speed;
                high=std::max(high,ch.maxDeviation);
                if (ch.request==2 && ch.slot==4 && !ch.values.isEmpty()) last=ch.values.last();
            }
            verify(key+" 同一机构按结果表头和列量纲换算",summary["ok"].toBool() && result.errors.isEmpty() &&
                   result.seconds.size()==101 && result.compared()==15 && force<.00003 && position<.0105 &&
                   speed<.001 && std::abs(last-90.)<.0105,QString("力 %1 N，位置 %2 mm，速度 %3 mm/s ")
                   .arg(force).arg(position).arg(speed)+summary["error"].toString()+result.errors.join("、"));
            if (label=="mks" || label=="ucf") {
                const auto mismatch=compareResults(doc,actual,dir.filePath(label=="mks"?"unitsmmts.req":"unitsimplicit.req"));
                verify(key+" 参考结果单位不匹配时拒绝比较",!mismatch.hasReference &&
                       !mismatch.errors.isEmpty() && mismatch.compared()==0);
            }
        }
    }

    void unitUi(QWidget* parent)
    {
        const auto path=QDir(fixtures).filePath("units/unitsucf.acf");
        if (!dialog(parent,path,true,false,"source-units")) return;
        auto* md=current();
        if (!md) {verify("单位确认后建立工作台模型",false);return;}
        auto& rec=mxMotionRecord(md);
        QString error;
        NativeMotionDocument readback;
        const auto target=output.filePath("源单位.motion.json");
        verify("明确选择的单位保存重开",writeNativeMotionDocument(target,rec.extDoc,error) &&
               readNativeMotionDocument(target,readback,error) &&
               readback.root["modelMigration"].toObject()["sourceUnitChoice"]=="MMKS",error);
        NativeMotionInput input;
        if (!prepareBaseNativeMotion(md,rec,0,input,error)) {verify("确认单位后工作台求解",false,error);return;}
        RigidResult actual;
        const auto status=solve(input,&actual);
        const auto ref=compareResults(input.document,actual,QDir(fixtures).filePath("units/unitsucf.req"));
        verify("确认单位后工作台复算时刻和输出",status["ok"].toBool() && ref.errors.isEmpty() &&
               ref.compared()==15 && ref.seconds.size()==101,status["error"].toString()+ref.errors.join("、"));
    }

    void tableChecks()
    {
        const QDir dir(fixtures);
        QString error;
        for (const auto& key:QStringList{"spline","plateau","surface","damper"}) {
            const auto source=inspect(dir.filePath(key+".acf"));
            const auto rows=source.document.collection("splineTables");
            const bool axial=key=="damper";
            const int count=axial?1:key=="surface"?3:2;
            QStringList why=source.errors;
            for (const auto& entry:source.records) if (entry.level==Level::Blocked) why<<entry.notes;
            verify(key+" 插值表与横坐标完整",source.canImport() && rows.size()==count &&
                   source.document.collection("plantOutputs").size()==(axial?1:12) &&
                   (key!="surface" || rows.at(2).toObject()["levels"].toArray()==QJsonArray{-1,3,6}),
                   why.join("、"));
            if (!source.canImport()) continue;
            NativeMotionDocument reopened;
            const auto path=output.filePath(key+".motion.json");
            const bool saved=writeNativeMotionDocument(path,source.document,error) && readNativeMotionDocument(path,reopened,error);
            verify(key+" 插值方法、数据和引用重开",saved && reopened.collection("splineTables")==rows &&
                   reopened.collection("markerLoads")==source.document.collection("markerLoads") &&
                   reopened.collection("plantOutputs")==source.document.collection("plantOutputs"),error);
            if (!saved) continue;
            const auto in=bench(reopened,axial?.24:.12,.0005);
            RigidResult actual;
            const auto summary=solve(in,&actual);
            const auto result=compareResults(reopened,actual,dir.filePath(key+".req"));
            write(output.filePath(key+"-source.json"),QJsonDocument(result.report()).toJson());
            double maxTable=0,maxPosition=0,maxVelocity=0,maxForce=0;
            for (const auto& signal:result.signalsList) {
                auto& worst=signal.request==(axial?3:5)?maxVelocity:signal.request==(axial?2:4)?maxPosition:
                            signal.request==(axial?1:3)?maxForce:maxTable;
                worst=std::max(worst,signal.maxDeviation);
            }
            verify(key+" 插值、区间外延伸、实际受力和运动逐帧对照",
                   summary["ok"].toBool() && result.errors.isEmpty() && result.seconds.size()==(axial?481:241) &&
                   result.compared()==(axial?12:27) && maxTable<.00051 && maxPosition<.00006 &&
                   maxVelocity<.0006 && maxForce<(axial?.000006:.00006),
                   QString("%1 列，表值 %2，位置 %3 mm，速度 %4 mm/s，力 %5 N ")
                   .arg(result.compared()).arg(maxTable,0,'g',6).arg(maxPosition,0,'g',6).arg(maxVelocity,0,'g',6)
                   .arg(maxForce,0,'g',6)+summary["error"].toString()+result.errors.join("、"));
            verify(key+" 插值结果导出",result.saveCsv(output.filePath(key+".csv"),error),error);
            if (!axial) continue;
            const auto cmd=inspect(dir.filePath("damper.cmd"));
            verify("分段引号、名称引用和速度曲线",cmd.canImport() &&
                   cmd.document.entity("springs",0)["tableFunction"]==reopened.entity("springs",0)["tableFunction"] &&
                   cmd.document.entity("splineTables",0)["values"]==reopened.entity("splineTables",0)["values"] &&
                   reopened.entity("springs",0)["freeValue"]==80,cmd.errors.join("、"));
            if (!cmd.canImport()) continue;
            auto test=bench(cmd.document,.24,.0005);
            auto data=test.document.root["motionData"].toObject();
            auto scenario=data["scenarios"].toArray().first().toObject();
            scenario["maxInternalStep"]=.00002;
            data["scenarios"]=QJsonArray{scenario};test.document.root["motionData"]=data;
            RigidResult other;
            const auto state=solve(test,&other);
            const auto channel=[](const RigidResult& run,const QString& type,const QString& q)->const ResultChannel* {
                for (const auto& c:run.channels) if (c.sourceType==type && c.variable==q) return &c;
                return nullptr;
            };
            const auto* i=channel(actual,"springs","ForceI");
            const auto* j=channel(actual,"springs","ForceJ");
            const auto* v=channel(actual,"springs","Speed");
            const auto* y=channel(actual,"plantOutputs","Value");
            const auto* b=channel(other,"springs","ForceI");
            const bool complete=i && j && v && y && b && i->values.size()==1443 && j->values.size()==1443 &&
                                b->values.size()==1443 && v->values.size()==481 && y->values.size()==481;
            double delta=0,highest=0,lowest=0;
            if (complete) for (int k=0;k<481;++k) {
                const auto index=3*k+2;
                const auto force=i->values[index];
                delta=std::max({delta,std::abs(force+j->values[index]),std::abs(force-b->values[index]),
                                std::abs(force-y->values[k])});
                highest=std::max(highest,force*v->values[k]);
                lowest=std::min(lowest,force*v->values[k]);
            }
            verify("两种文件的力相同，换向时两端平衡且阻尼耗能",
                   complete && state["ok"].toBool() && delta<1.e-9 && highest<1.e-9 && lowest<-10.,
                   QString("力差 %1 N，功率范围 %2 至 %3 W ").arg(delta).arg(lowest*.001).arg(highest*.001)+state["error"].toString());
        }
        QFile file(dir.filePath("spline.adm"));
        if (!file.open(QIODevice::ReadOnly)) {verify("插值表异常样本",false);return;}
        const auto bytes=file.readAll();
        const auto path=output.filePath("插值反例.adm");
        auto reject=[&](const QString& label,const QByteArray& before,const QByteArray& after) {
            const auto invalid=QByteArray(bytes).replace(before,after);
            const auto saved=before!=after && invalid!=bytes && write(path,invalid);
            const auto p=inspect(path);
            verify(label,saved && !p.canImport() && p.document.collection("scenarios").isEmpty());
        };
        reject("重复横坐标阻止写入","X=1,2,4,5","X=1,2,2,5");
        reject("曲线不足四点阻止写入","X=1,2,4,5,7,8,10, Y=2,6,-2,1,4,-1,3","X=1,2,4, Y=2,6,-2");
        reject("引用缺失曲线阻止写入","FZ=AKISPL(100*TIME,0,1,0)","FZ=AKISPL(100*TIME,0,8,0)");
        reject("拒绝未定义的高阶导数","FZ=AKISPL(100*TIME,0,1,0)","FZ=AKISPL(100*TIME,0,1,3)");
        reject("层数或长度不符阻止写入","Y=2,6,-2,1,4,-1,3","Y=2,6,-2,1,4,-1");
    }

    void portChecks()
    {
        const QDir dir(fixtures);
        const auto p=inspect(dir.filePath("ports.acf"));
        const auto doc=p.document;
        const auto meta=doc.root["modelMigration"].toObject();
        const auto params=meta["designValues"].toArray(),ports=meta["ports"].toArray();
        const auto columns=doc.collection("plantOutputs");
        QStringList problems=p.errors;
        for (const auto& entry:p.records) if (entry.level==Level::Blocked) problems<<entry.notes;
        verify("系统输入按定义排列，区分力与力矩",p.canImport() && ports.size()==2 && params.size()==2 &&
            params.at(0).toObject()["unit"]=="N·mm" && params.at(1).toObject()["unit"]=="N" &&
            params.at(0).toObject()["value"]==600 && params.at(1).toObject()["value"]==11,problems.join("、"));
        if (!p.canImport()) return;
        const auto report=p.report();
        verify("输出端口保序，外部控制器状态独立记录",columns.size()==12 && columns.at(0).toObject()["source"]=="13" &&
            columns.at(11).toObject()["source"]=="22" && doc.entity("scenarios",0)["curveRequests"].toArray().size()==12 &&
            report["ports"].toArray().size()==2 && report["externalControllerConnected"]==false);
        const auto changed=recalculateDesign(doc,{{"@input/91",7},{"@input/92",1600}});
        const auto revised=reviseModel(doc,changed);
        const auto separate=inspect(dir.filePath("portsEdited.acf"));
        QStringList issues=changed.errors;
        for (const auto& row:changed.records) if (row.level==Level::Blocked) issues<<row.notes;
        verify("改参重建与独立导入的两路载荷一致",changed.canImport() && revised.ready() && separate.canImport() &&
            changed.document.collection("markerLoads")==separate.document.collection("markerLoads") &&
            revised.document.collection("markerLoads")==separate.document.collection("markerLoads"),
            (issues+revised.errors).join("、"));
        for (const auto& key:QStringList{"ports","portsEdited"}) {
            const bool modified=key=="portsEdited";
            const auto test=modified?revised.document:doc;
            if (test.collection("scenarios").isEmpty()) continue;
            QString error;
            NativeMotionDocument stored;
            const auto path=output.filePath(key+".motion.json");
            const bool valid=writeNativeMotionDocument(path,test,error) && readNativeMotionDocument(path,stored,error);
            verify(key+" 端口次序和变量重开",valid && stored.collection("plantOutputs")==columns,error);
            if (!valid) continue;
            RigidResult data;
            const auto summary=solve(bench(stored,.1,.0002),&data);
            const auto result=compareResults(stored,data,dir.filePath(key+".req"));
            write(output.filePath(key+"-source.json"),QJsonDocument(result.report()).toJson());
            double worst=0.,angle=0.,signSum=0.;
            for (const auto& channel:result.signalsList) {
                worst=std::max(worst,channel.relativeRms);
                if (channel.request==1 && channel.slot==4 && !channel.values.isEmpty()) angle=channel.values.last();
                if (channel.request==2 && (channel.slot==2 || channel.slot==7) && !channel.values.isEmpty())
                    signSum+=channel.values.last();
            }
            verify(key+" 两轴反馈、旋转坐标系和反力与源端 501 帧对照",summary["ok"].toBool() &&
                result.compared()==12 && result.seconds.size()==501 && result.errors.isEmpty() && worst>0 &&
                worst<1.e-5 && std::abs(angle-(modified?4.86172:1.82314))<1.e-5 && std::abs(signSum)<1.e-9,
                QString("最大相对均方根 %1%，转角 %2 rad ").arg(worst*100.,0,'g',7).arg(angle,0,'g',9)+
                summary["error"].toString()+result.errors.join("、"));
            const auto table=output.filePath(key+".csv");
            verify(key+" 端口时程导出再比对",result.saveCsv(table,error) &&
                compareResults(stored,data,table).compared()==12,error);
        }
        QFile file(dir.filePath("ports.adm"));
        if (!file.open(QIODevice::ReadOnly)) {verify("读取系统端口反例模板",false);return;}
        const auto bytes=file.readAll();
        const auto modified=[&](const QByteArray& before,const QByteArray& after){
            const auto path=output.filePath("alteredPorts.adm");
            const auto next=QByteArray(bytes).replace(before,after);
            if (next==bytes || !write(path,next)) verify("构造端口反例",false);
            return inspect(path);
        };
        for (const auto& item:QList<QPair<QByteArray,QByteArray>>{
            {"VARIABLES=92,91","VARIABLES=92,92"},{"VARIABLES=13,14","VARIABLES=991,14"},
            {"IC=11, FUNCTION=11","IC=11"},{"IC=11, FUNCTION=11","IC=11, FUNCTION=USER(1)"},
            {"VARVAL(91)-2","VARVAL(999)-2"},{"FZ=VARVAL(91)","FZ=VARVAL(92)"},
            {"FUNCTION=AZ(6,1)","FUNCTION=AZ(6,2,1)"},{"FUNCTION=DY(7)","FUNCTION=DY(8)"}})
            verify("端口缺失、单位冲突、未知程序和错误标记均拒绝",!modified(item.first,item.second).canImport(),
                   QString::fromUtf8(item.second));
        const auto cycle=modified("PINPUT/1, VARIABLES=92,91","VARIABLE/99, FUNCTION=VARVAL(91)");
        verify("无外接输入声明时常数变量仍可按本地公式使用",cycle.canImport());
        const auto loop=modified("VARIABLE/91, IC=11, FUNCTION=11",
            "VARIABLE/91, FUNCTION=VARVAL(93)\nVARIABLE/93, FUNCTION=VARVAL(91)");
        verify("输入不能用代数回路代替常量",!loop.canImport());
    }

    void tableUi(QWidget* parent)
    {
        auto* before=current();
        if (!dialog(parent,QDir(fixtures).filePath("surface.acf"),true,false,"surface")) return;
        auto* md=current();
        if (!md || md==before) {verify("曲线独立导入",false);return;}
        auto& rec=mxMotionRecord(md);
        const auto original=rec.extDoc.entity("splineTables",2);
        const auto force=rec.extDoc.entity("markerLoads",0);
        auto process=[&](bool accept) {
            QTimer pulse;
            int step=0;
            bool done=false;
            QElapsedTimer watch;
            watch.start();
            QObject::connect(&pulse,&QTimer::timeout,&pulse,[&]{
                auto* box=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!box) return;
                if (watch.elapsed()>12000) {box->reject();return;}
                if (box->objectName()!="mxImportedElements") return;
                auto* apply=box->findChild<QPushButton*>("mxApplyElements");
                auto* input=box->findChild<QPushButton*>("mxElementInputs");
                auto* main=box->findChild<QTableWidget*>("mxElementGrid");
                auto* usage=box->findChild<QComboBox*>("mxSplineConsumer");
                auto* method=box->findChild<QComboBox*>("mxSplineMethod");
                auto* grid=box->findChild<QTableView*>("mxSplineGrid");
                auto* linear=box->findChild<QCheckBox*>("mxSplineLinear");
                auto* status=box->findChild<QLabel*>("mxElementStatus");
                if (!apply || !main || !input || !usage || !method || !linear || !grid || !status) return;
                if (!step) {
                    ++step;
                    main->setCurrentCell(2,1);
                    verify("载荷分量跳转到曲线",main->item(2,1) && !(main->item(2,1)->flags()&Qt::ItemIsEditable) &&
                           input->text()=="查看曲线…" && click(input));
                    return;
                }
                if (!grid->isVisible()) return;
                auto* model=grid->model();
                const auto value=model->index(3,2);
                const auto z=model->index(0,2);
                if (step==1) {
                    ++step;
                    verify("层值与力元引用",model->columnCount()==4 && model->rowCount()==8 &&
                           usage->count()==13 && usage->currentText().contains("力 Z") && method->currentIndex()==0 &&
                           z.data().toDouble()==3 && value.data().toDouble()==-4 && !linear->isChecked());
                    grid->setCurrentIndex(value);
                    if (!accept) {
                        model->setData(value,-9.);method->setCurrentIndex(1);
                        done=true;box->reject();return;
                    }
                    const auto insert=box->findChild<QPushButton*>("mxSplineInsert");
                    const auto remove=box->findChild<QPushButton*>("mxSplineDelete");
                    verify("曲线插入和删除保持各层长度一致",insert && remove && click(insert) && model->rowCount()==9 &&
                           click(remove) && model->rowCount()==8);
                    verify("重复层值不能应用",model->setData(z,-1.) && click(apply) && box->isVisible() &&
                           status->text().contains("递增") && rec.extDoc.entity("splineTables",2)==original);
                    model->setData(z,3.);model->setData(value,-6.);
                    grid->setCurrentIndex(value);
                    grid->scrollTo(value);
                    method->setCurrentIndex(1);
                    linear->click();
                } else if (step==2) {
                    ++step;
                    const auto* view=box->findChild<QWidget*>("mxSplinePreview");
                    verify("曲线预览与当前受力分量对应",box->grab().save(output.filePath("surface-edit.png")) &&
                           view && view->property("curvePointCount").toInt()>=520 &&
                           linear->isChecked() && apply->isEnabled() && method->currentIndex()==1);
                    box->resize(525,450);
                } else if (step==3) {
                    ++step;
                    const auto* graph=box->findChild<QWidget*>("mxSplinePreview");
                    grid->scrollTo(value);
                    verify("窄窗口保留曲线、插值与应用",graph && graph->width()>=220 && grid->width()>=155 &&
                           grid->viewport()->rect().contains(grid->visualRect(value).center()) &&
                           box->rect().contains(linear->mapTo(box,linear->rect().bottomRight())) &&
                           box->rect().contains(apply->mapTo(box,apply->rect().center())) &&
                           box->grab().save(output.filePath("surface-narrow.png")));
                    done=click(apply);
                } else {
                    verify("曲线改参对话框提交",false,status->text());box->reject();
                }
            });
            pulse.start(150);
            const bool ok=editImportedDesign(parent);
            pulse.stop();
            return done && ok==accept && current()==md;
        };
        verify("取消保留原表与插值设置",process(false) && rec.extDoc.entity("splineTables",2)==original &&
               rec.extDoc.entity("markerLoads",0)==force);
        if (!process(true)) {verify("应用曲线参数",false);return;}
        const auto expected=inspect(QDir(fixtures).filePath("surfaceEdited.acf")).document;
        const auto same=[&]{
            return rec.extDoc.entity("splineTables",2)==expected.entity("splineTables",2) &&
                   rec.extDoc.entity("markerLoads",0)==expected.entity("markerLoads",0) &&
                   rec.extDoc.collection("plantOutputs")==expected.collection("plantOutputs");
        };
        verify("仅修改当前引用的插值方式，撤销和重做同步表值",same() && undoTrialEdit(md) &&
               rec.extDoc.entity("splineTables",2)==original && rec.extDoc.entity("markerLoads",0)==force &&
               undoTrialEdit(md,true) && same());
        NativeMotionInput input;
        QString error;
        if (!prepareBaseNativeMotion(md,rec,0,input,error)) {verify("读取改表后的工作台",false,error);return;}
        RigidResult result;
        const auto summary=solve(input,&result);
        const auto values=compareResults(input.document,result,QDir(fixtures).filePath("surfaceEdited.req"));
        double high=0.;
        for (const auto& c:values.signalsList) high=std::max(high,c.maxDeviation);
        verify("改表后按源端新工况复算 27 列",summary["ok"].toBool() && values.errors.isEmpty() &&
               values.compared()==27 && values.seconds.size()==241 && high<.003,
               QString::number(high,'g',8)+summary["error"].toString()+values.errors.join("、"));
        write(output.filePath("surface-edited.json"),QJsonDocument(values.report()).toJson());
    }

    void portUi(QWidget* parent)
    {
        auto* before=current();
        if (!dialog(parent,QDir(fixtures).filePath("ports.acf"),true,false,"plant")) return;
        auto* md=current();
        if (!md || md==before) {verify("端口独立导入",false);return;}
        auto& rec=mxMotionRecord(md);
        int step=0;
        bool applied=false;
        QTimer pulse;
        QElapsedTimer watch;
        watch.start();
        QObject::connect(&pulse,&QTimer::timeout,&pulse,[&]{
            auto* box=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!box) return;
            if (watch.elapsed()>15000) {box->reject();return;}
            if (box->objectName()=="mxImportedElements") {
                auto* design=box->findChild<QPushButton*>("mxElementDesign");
                if (design && design->isEnabled()) click(design);
                return;
            }
            if (box->objectName()!="mxImportedDesign") return;
            auto* apply=box->findChild<QPushButton*>("mxDesignAccept");
            auto* table=box->findChild<QTableWidget*>("mxDesignTable");
            auto* status=box->findChild<QLabel*>("mxDesignSummary");
            if (!apply || !table || !status) return;
            if (!step) {
                ++step;
                verify("力矩与力的单位按输入顺序显示",table->rowCount()==2 && table->item(0,3) &&
                    table->item(1,3) && table->item(0,3)->text()=="N·mm" && table->item(1,3)->text()=="N");
                for (auto* value:box->findChildren<QLineEdit*>("mxDesignValue")) {
                    value->setFocus();value->selectAll();
                    value->insert(value->property("parameter")=="@input/92"?"1600":"7");
                }
            } else if (step==1 && apply->isEnabled()) {
                ++step;
                verify("系统输入在导入参数表中修改",box->grab().save(output.filePath("plant-edit.png")) &&
                       apply->text()=="应用",status->text());
                box->resize(584,350);
            } else if (step==2 && apply->isEnabled()) {
                ++step;
                verify("窄窗口修改系统输入",box->grab().save(output.filePath("plant-narrow-input.png")) &&
                       box->rect().contains(apply->mapTo(box,apply->rect().center())));
                applied=click(apply);
            } else if (step==3 || watch.elapsed()>7000) {
                verify("端口改参对话框",false,status->text());box->reject();
            }
        });
        pulse.start(80);
        const bool accepted=editImportedDesign(parent);
        pulse.stop();
        verify("控制输入原地改参",accepted && applied && current()==md && step==3);
        if (!accepted || current()!=md) return;
        const auto first=[&] {
            const auto defs=rec.extDoc.root["modelMigration"].toObject()["designValues"].toArray();
            return defs.isEmpty()?-1.:defs.at(0).toObject()["value"].toDouble();
        };
        verify("撤销和重做恢复两路输入状态",first()==1600 && undoTrialEdit(md) && first()==600 &&
            undoTrialEdit(md,true) && first()==1600);
        NativeMotionInput input;
        QString error;
        if (!prepareBaseNativeMotion(md,rec,0,input,error)) {verify("双轴改参后工作台求解",false,error);return;}
        RigidResult result;
        const auto solved=solve(input,&result);
        const auto compared=compareResults(input.document,result,QDir(fixtures).filePath("portsEdited.req"));
        double worst=0.;
        for (const auto& c:compared.signalsList) worst=std::max(worst,c.relativeRms);
        verify("工作台改参后独立求解，与源端改参后全部输出对照",solved["ok"].toBool() &&
            compared.compared()==12 && compared.seconds.size()==501 && worst<1.e-5,
            QString::number(worst,'g',7)+solved["error"].toString()+compared.errors.join("、"));
    }

    void accelerationChecks()
    {
        const QDir dir(fixtures);
        const auto first=inspect(dir.filePath("acceleration.cmd"));
        const auto p=inspect(dir.filePath("acceleration.acf"));
        verify("命令与求解文件中的二阶驱动均可读",first.canImport() && p.canImport(),
               (first.errors+p.errors).join("、"));
        if (!first.canImport() || !p.canImport()) return;
        const auto& doc=p.document;
        const auto x=doc.entity("bodies",2);
        verify("保留显示名称和非零初态，不让名称参与求值",doc.entity("bodies",1)["name"]=="rocker" &&
            doc.entity("markers",3)["name"]=="probe_tip" && doc.entity("markerLoads",0)["name"]=="tip_load" &&
            x["centerOfMass"].toObject()["z"]==8 && x["initialVelocity"].toObject()["z"]==-12);
        for (int i=0;i<2;++i) {
            const auto d=doc.entity("drives",i);
            verify("同一积分初值下生成一致的可编辑位移函数",d["controlMode"]=="Position" &&
                !d["expression"].toString().isEmpty() && d["expression"]==first.document.entity("drives",i)["expression"],
                d["expression"].toString());
        }
        NativeMotionDocument restored;
        QString error;
        const auto file=output.filePath("acceleration.motion.json");
        const bool saved=writeNativeMotionDocument(file,doc,error) && readNativeMotionDocument(file,restored,error);
        verify("二阶驱动及载荷参考系保存重开",saved && restored.collection("drives")==doc.collection("drives") &&
            restored.collection("markerLoads")==doc.collection("markerLoads"),error);
        if (!saved) return;
        RigidResult result;
        const auto report=solve(bench(restored,1.,.001),&result);
        verify("二阶驱动完整复算",report["ok"].toBool() && result.frames.size()==1001,report["error"].toString());
        if (result.frames.size()!=1001) return;
        const auto comparison=compareResults(restored,result,dir.filePath("acceleration.req"));
        write(output.filePath("acceleration-source.json"),QJsonDocument(comparison.report()).toJson());
        int local=0;
        double peak=0.;
        for (const auto& c:comparison.signalsList) {
            if (c.frame=="load") ++local;
            peak=std::max(peak,c.relativeRms);
        }
        verify("旋转、平移、局部载荷和全局反力对照",comparison.compared()==12 && local==3 &&
            comparison.seconds.size()==1001 && comparison.errors.isEmpty() && comparison.differences.isEmpty() &&
            peak<.002,QString::number(peak,'g',8)+comparison.errors.join("、"));
        verify("带坐标系标签的时程导出",comparison.saveCsv(output.filePath("acceleration.csv"),error),error);
        auto data=restored.root["motionData"].toObject();
        auto loads=data["markerLoads"].toArray();
        auto item=loads.first().toObject();
        item["axisMarkerId"]=1;loads[0]=item;data["markerLoads"]=loads;restored.root["motionData"]=data;
        const auto changed=compareResults(restored,result,dir.filePath("acceleration.req"));
        verify("载荷参考系变动后禁止复用旧的局部分量",!changed.errors.isEmpty());
        QFile input(dir.filePath("acceleration.adm"));
        if (!input.open(QIODevice::ReadOnly)) {verify("读取二阶驱动错误输入",false);return;}
        const auto source=input.readAll();
        const auto bad=output.filePath("acceleration-check.adm");
        for (const auto& change:QVector<QPair<QByteArray,QByteArray>>{
            {"0.7D*TIME","1/(TIME+1)"},{"0.7D*TIME","TIME**0.5"},{"0.7D*TIME","TIME**14"},
            {"0.7D*TIME","USER(9)"},{"ICVEL=6D","ICVEL=bad"},{"ACCELERATION, IC","ACCELERATION, VELOCITY, IC"}}) {
            const auto edited=QByteArray(source).replace(change.first,change.second);
            verify("无法解析积分的函数或含糊的阶次不进入求解",source!=edited && write(bad,edited) && !inspect(bad).canImport(),
                QString::fromLatin1(change.second));
        }
        auto scaled=QByteArray(source).replace("TIME=SECOND","TIME=MILLISECOND")
            .replace("ICVEL=6D","ICVEL=.006D").replace("ICVEL=-12","ICVEL=-.012")
            .replace("0.7D*TIME","7e-10D*TIME").replace("24-18*TIME+30*TIME**2","2.4e-5-1.8e-8*TIME+3e-11*TIME**2");
        if (!write(bad,scaled)) {verify("写入毫秒输入",false);return;}
        const auto ms=inspect(bad);
        RigidResult other;
        const bool ran=ms.canImport() && solve(bench(ms.document,1.,.001),&other)["ok"].toBool();
        double maximum=0.;
        int count=0;
        if (ran) for (const auto& c:other.channels) {
            if (c.sourceType!="bodies" || c.variable!="Position" || c.sourceId!=2) continue;
            for (int n=0;n<int(c.values.size()/3);++n) {
                const double t=.001*n;
                const double expected=8.+t*(-12.+t*(12.+t*(-3.+t*2.5)));
                maximum=std::max(maximum,std::abs(c.values[3*n+2]-expected));
                ++count;
            }
        }
        verify("毫秒输入对时间、速度和二阶量分别换算",ran && count==1001 && maximum<1.e-6,
               QString::number(maximum,'g',8)+ms.errors.join("、"));
    }

    void algebraicChecks()
    {
        const QDir dir(fixtures);
        const auto imported=inspect(dir.filePath("guide.acf"));
        verify("无惯量随动件、分行力函数和常量数组",imported.canImport(),imported.errors.join("、"));
        if (!imported.canImport()) return;
        const auto& doc=imported.document;
        const auto guide=doc.entity("bodies",2);
        const auto mass=doc.entity("bodies",3);
        verify("保留真实零值和原有平动质量",guide["constraintOnlyInertia"].toBool() &&
            guide["mass"].toDouble(-1.)==0. && !guide["isFixed"].toBool() &&
            mass["constraintOnlyInertia"].toBool() && mass["mass"]==1 &&
            mass["inertia"].toArray()==QJsonArray{0,0,0,0,0,0});
        const auto meta=doc.root["modelMigration"].toObject();
        int array=-1,load=-1;
        for (int i=0;i<imported.records.size();++i) {
            if (imported.records[i].type=="ARRAY") array=i;
            if (imported.records[i].type=="VFORCE") load=i;
        }
        verify("重算后仍可追溯常量、原始下标和测量状态",array>=0 && load>=0 &&
            ImpactGraph(imported.records).direct(array).contains(load) &&
            meta["constantArrays"].toArray().size()==1 && meta["sourceEquations"].toArray().size()==2 &&
            imported.records[load].originalFields["FZ"].contains("ARYVAL(7,2)"));
        NativeMotionDocument restored;
        QString error;
        const auto path=output.filePath("guide.motion.json");
        const bool saved=writeNativeMotionDocument(path,doc,error) && readNativeMotionDocument(path,restored,error);
        verify("导向件保存并重开，保留原始状态定义及数组",saved &&
            restored.root["modelMigration"].toObject()["sourceEquations"]==meta["sourceEquations"] &&
            restored.root["modelMigration"].toObject()["constantArrays"]==meta["constantArrays"] &&
            restored.entity("bodies",2)==guide,error);
        if (!saved) return;
        RigidResult result;
        auto in=bench(restored,.01,.0001);
        const auto summary=solve(in,&result);
        write(output.filePath("guide-solve.json"),QJsonDocument(summary).toJson());
        verify("无质量传力部件联立求解到终点",summary["ok"].toBool() && result.frames.size()==101,
               summary["error"].toString());
        if (result.frames.size()==101) {
            double largest=0.;
            int checked=0;
            for (const auto& c:result.channels) {
                const bool position=c.sourceType=="bodies" && c.sourceId==1 && c.variable=="Position";
                const bool velocity=c.sourceType=="bodies" && c.sourceId==1 && c.variable=="Velocity";
                const bool reaction=c.sourceType=="joints" && (c.sourceId==1 || c.sourceId==2) &&
                    c.variable=="JointReactionForce";
                if ((!position && !velocity && !reaction) || c.components!=3 || c.values.size()!=303) continue;
                for (int n=0;n<=100;++n) {
                    const double t=n*.0001;
                    const double expected=position?5000.*t*t:velocity?10000.*t:c.sourceId==1?-10.:10.;
                    const auto actual=c.values[n*3+2];
                    largest=std::isfinite(actual)?std::max(largest,std::abs(actual-expected)):1.e200;
                }
                ++checked;
            }
            verify("20 N 经无质量传力件传给两端，位移、速度和两侧反力逐帧复核",checked==4 && largest<1.e-7,
                   QStringLiteral("最大绝对误差 %1").arg(largest,0,'g',9));
            const auto reference=compareResults(in.document,result,dir.filePath("guide.req"));
            write(output.filePath("guide-source.json"),QJsonDocument(reference.report()).toJson());
            double peak=0.;
            for (const auto& c:reference.signalsList) peak=std::max(peak,c.maxDeviation);
            verify("随动件四个结果分量与原值逐帧对照",reference.compared()==4 && reference.errors.isEmpty() &&
                reference.seconds.size()==101 && peak<1.e-6,
                QString::number(reference.compared())+" / "+QString::number(peak,'g',8)+reference.errors.join("、"));
        }
        auto motion=restored.root["motionData"].toObject();
        auto joints=motion["joints"].toArray();
        auto end=joints[2].toObject();
        end["enabled"]=false;joints[2]=end;motion["joints"]=joints;restored.root["motionData"]=motion;
        const auto loose=solve(bench(restored,.001,.0001));
        verify("编辑后失去定位时不再沿用上次约束检查",!loose["ok"].toBool() &&
            loose["error"].toString().contains("未受约束"),loose["error"].toString());
        QFile src(dir.filePath("guide.adm"));
        if (!src.open(QIODevice::ReadOnly)) {verify("读取随动件反例",false);return;}
        const auto bytes=src.readAll();
        const auto bad=output.filePath("guide-bad.adm");
        for (const auto& change:QVector<QPair<QByteArray,QByteArray>>{
            {"JOINT/3, FIXED","JOINT/3, REVOLUTE"},{"ARYVAL(7,2)","ARYVAL(7,0)"},
            {"ARYVAL(7,2)","ARYVAL(7,3)"},{"ARYVAL(7,2)","ARYVAL(8,2)"},
            {"SIZE=2","SIZE=1"},{"NUMBERS=8,16","NUMBERS=8,NaN"},
            {"IC=4, IMPLICIT","IC=5, IMPLICIT"},{"DIF1(9)","DIF1(10)"},
            {"PART/4, MASS=1, CM=4","PART/4, MASS=1, CM=4, IP=0,1,1"},
            {"ARRAY/7, IC","ARRAY/7, X"},{"ARRAY/7, IC","ARRAY/7, IC, NUMBERS=2\nARRAY/7, IC"}}) {
            const auto edit=QByteArray(bytes).replace(change.first,change.second);
            verify("漏约束、错误数组和未接入的动态状态均需修正",edit!=bytes && write(bad,edit) && !inspect(bad).canImport(),
                   QString::fromLatin1(change.second));
        }
    }

    void feedbackChecks()
    {
        const QDir dir(fixtures);
        const auto p=inspect(dir.filePath("state.acf"));
        const auto spring=p.document.entity("springs",0);
        const auto state=spring["axialState"].toObject();
        verify("反馈初值与安装长度相互独立",p.canImport() && spring["installValue"]==100 &&
               state["initialMm"]==103 && state["ratePerS"]==12 && state["equilibriumMm"]==100,p.errors.join("、"));
        if (!p.canImport()) return;
        QString error;
        NativeMotionDocument reopened;
        const auto file=output.filePath("state.motion.json");
        const bool saved=writeNativeMotionDocument(file,p.document,error) && readNativeMotionDocument(file,reopened,error);
        verify("反馈方程与结果请求保存重开",saved && reopened.entity("springs",0)==spring &&
            reopened.entity("scenarios",0)==p.document.entity("scenarios",0),error);
        if (!saved) return;
        auto in=bench(reopened,.1,.0001);
        RigidResult run;
        const auto summary=solve(in,&run);
        write(output.filePath("state-solve.json"),QJsonDocument(summary).toJson());
        verify("反馈状态随系统积分",summary["ok"].toBool() && run.frames.size()==1001 &&
            run.diagnostics.join(" ").contains("Newmark"),summary["error"].toString());
        if (run.frames.size()!=1001) return;
        const auto report=compareResults(in.document,run,dir.filePath("state.req"));
        write(output.filePath("state-source.json"),QJsonDocument(report.report()).toJson());
        double peak=0.;
        for (const auto& c:report.signalsList) peak=std::max(peak,c.maxDeviation);
        verify("反馈状态、导数和受力端与源端逐帧对照",report.compared()==12 && report.errors.isEmpty() &&
            report.seconds.size()==1001 && peak<.001,QString::number(peak,'g',8)+report.errors.join("、"));
        verify("导出反馈时程",report.saveCsv(output.filePath("state.csv"),error),error);
        QMap<QString,const ResultChannel*> channels;
        for (const auto& c:run.channels) if (c.sourceType=="springs" && c.sourceId==0) channels[c.variable]=&c;
        for (const auto& key:{"StateLength","StateRate","ForceI","ForceJ","Speed","Power","Coordinate"}) {
            const auto* c=channels.value(key);
            if (!c || c->components!=(QString(key).startsWith("Force")?3:1) ||
                c->values.size()!=run.frames.size()*c->components) {verify("缺少反馈通道",false,key);return;}
        }
        // 质量 2 kg，k=20 N/mm，c=.04 N·s/mm，λ=12 /s。独立二阶解析解及储能、耗散积分。
        const double b=std::sqrt(10000.+12.*20.-16.*16.);
        double worstX=0.,worstV=0.,worstForce=0.,worstPower=0.,energyError=0.,loss=0.,previous=0.;
        for (size_t i=0;i<run.frames.size();++i) {
            const double t=run.frames[i].seconds,u=std::exp(-16.*t),sn=std::sin(b*t),cs=std::cos(b*t);
            const double v=-30000.*u*sn/b,y=3.*u*(cs+4.*sn/b),z=100.-30000./10240.*(1.-u*(cs+16.*sn/b));
            const double x=channels["StateLength"]->values[i]-100.,speed=channels["Speed"]->values[i];
            const double f=channels["ForceI"]->values[i*3+2];
            worstX=std::max({worstX,std::abs(x-y),std::abs(channels["Coordinate"]->values[i]-z)});
            worstV=std::max({worstV,std::abs(speed-v),std::abs(channels["StateRate"]->values[i]-v+12.*y)});
            worstForce=std::max({worstForce,std::abs(f+20.*y+.04*v),std::abs(f+channels["ForceJ"]->values[i*3+2])});
            worstPower=std::max(worstPower,std::abs(channels["Power"]->values[i]-f*speed*.001));
            const double power=(.04*speed*speed+12.*20.*x*x)*.001;
            if (i) loss+=(power+previous)*.5*(t-run.frames[i-1].seconds);
            previous=power;
            energyError=std::max(energyError,std::abs(speed*speed*1.e-6+.01*x*x+loss-.09));
        }
        verify("两端力、位移、速度与独立解析解",worstX<1.e-6 && worstV<1.e-4 && worstForce<2.e-5,
            QString("位移 %1 mm，速度 %2 mm/s，力 %3 N").arg(worstX,0,'g',9).arg(worstV,0,'g',9).arg(worstForce,0,'g',9));
        verify("反馈功率与独立能量收支",energyError<2.e-7 && worstPower<1.e-10,
            QString("最大能量残差 %1 J，功率残差 %2 W").arg(energyError,0,'g',9).arg(worstPower,0,'g',9));
        auto bad=reopened;
        auto data=bad.root["motionData"].toObject(),edit=spring,s=state;
        s["ratePerS"]=-1;edit["axialState"]=s;
        data["springs"]=QJsonArray{edit};bad.root["motionData"]=data;
        verify("负回归速率被拒绝",!validateNativeMotionDocument(bad,error));
        edit=spring;edit["forceFunction"]="10*sin(t)";
        data["springs"]=QJsonArray{edit};bad.root["motionData"]=data;
        verify("独立反馈状态不能被普通力函数覆盖",!validateNativeMotionDocument(bad,error));
        QFile source(dir.filePath("state.adm"));
        if (!source.open(QIODevice::ReadOnly)) {verify("反馈源模型",false);return;}
        const auto text=source.readAll();
        for (const auto& pair:QList<QPair<QByteArray,QByteArray>>{
             {"IC=103, ",""},{"IC=103","IC=103, IMPLICIT"},{"VR(2,1)-12","VR(1,2)-12"},
             {"VR(2,1)-12","VR(2,1)+12"},{"DIF(1)-100)-.04","DIF(7)-100)-.04"},
             {"DIFF/1,","SFORCE/2, TRANSLATION, I=2, J=1, FUNCTION=-10*(DIF(1)-100)-.02*VR(2,1)\nDIFF/1,"}}) {
            const auto path=output.filePath("state-invalid.adm");
            const auto altered=QByteArray(text).replace(pair.first,pair.second);
            verify("初值缺失、隐式、反向、引用不明或重复施力均阻止写入",altered!=text && write(path,altered) &&
                   !inspect(path).canImport(),QString::fromUtf8(pair.second));
        }
        const auto two=inspect(dir.filePath("twoState.cmd"));
        verify("命令中分两次定义两个同轴反馈元件",two.canImport() && two.document.collection("springs").size()==2);
        if (!two.canImport()) return;
        RigidResult tandem;
        const auto t=solve(bench(two.document,.1,.0001),&tandem);
        bool compatible=t["ok"].toBool() && tandem.frames.size()==1001;
        for (int id:{0,1}) {
            const ResultChannel *state=nullptr,*coordinate=nullptr,*force=nullptr;
            for (const auto& c:tandem.channels) if (c.sourceType=="springs" && c.sourceId==id) {
                if (c.variable=="StateLength") state=&c;
                if (c.variable=="Coordinate") coordinate=&c;
                if (c.variable=="SignedForce") force=&c;
            }
            compatible=compatible && state && coordinate && force && state->values.size()==1001 &&
                coordinate->values.size()==1001 && force->values.size()==1001 && std::abs(force->values[0]-(id?12.:-8.))<1.e-8;
            if (compatible) for (int i=0;i<1001;++i)
                if (std::abs(state->values[i]-coordinate->values[i]-(id?-2.:1.))>1.e-8) compatible=false;
        }
        verify("双质量两路积分保持各自的初始偏置和端点",compatible,t["error"].toString());
    }

    void scheduleChecks()
    {
        const QDir dir(fixtures);
        for (const auto& key:QStringList{"stages","stagesPartial"}) {
            const auto p=inspect(dir.filePath(key+".acf"));
            const bool partial=key.endsWith("Partial");
            const auto scenario=p.document.entity("scenarios",0);
            const auto changes=scenario["outputChanges"].toArray();
            const auto step=partial?.001:.0005;
            QStringList reasons=p.errors;
            for (const auto& record:p.records) if (record.level==Level::Blocked) reasons<<record.notes;
            verify(key+" 三段全局时间，绝对终点与相对时长",p.canImport() &&
                changes.size()==2 && scenario["endTime"].toDouble()==.01 && scenario["stepSize"].toDouble()==step &&
                std::abs(changes.at(1).toObject()["time"].toDouble()-(partial?.0067:.007))<1.e-14 &&
                std::abs(scenario["maxInternalStep"].toDouble()-1.e-5)<1.e-14,reasons.join("、"));
            if (!p.canImport()) continue;
            Options selected;
            selected.analysis=dir.filePath(key+".acf");
            const auto model=inspect(dir.filePath("stages.adm"),selected);
            verify(key+" 模型与脚本选取次序一致",model.canImport() &&
                model.document.entity("scenarios",0)==scenario);
            const auto input=bench(p.document,.01,step);
            RigidResult states;
            const auto summary=solve(input,&states);
            const auto count=partial?16:35;
            const auto diagnostics=states.diagnostics.join(" ");
            verify(key+" 仅输出指定时刻且内部步长不超限",summary["ok"].toBool() &&
                int(states.frames.size())==count && diagnostics.contains("最大实际间隔 1e-05 s"),
                summary["error"].toString()+diagnostics);
            write(output.filePath(key+"-solve.json"),QJsonDocument(summary).toJson());
            const auto report=compareResults(input.document,states,dir.filePath(key+".req"));
            write(output.filePath(key+"-comparison.json"),QJsonDocument(report.report()).toJson());
            double worstVelocity=0.,worstPosition=0.;
            for (const auto& c:report.signalsList) {
                if (c.request==1) worstPosition=std::max(worstPosition,c.maxDeviation);
                if (c.request==2) worstVelocity=std::max(worstVelocity,c.maxDeviation);
            }
            verify(key+" 与源文件逐时刻对齐，分界时间不重复",report.compared()==9 && report.errors.isEmpty() &&
                int(report.seconds.size())==count && worstVelocity<.025 && worstPosition<.00025,
                QString("位置 %1 mm，速度 %2 mm/s ").arg(worstPosition,0,'g',9).arg(worstVelocity,0,'g',9)+report.errors.join("、"));
            double worst=0.;
            for (const auto& frame:states.frames) {
                const double t=frame.seconds,T=.005,u=std::min(1.,t/T);
                const double rising=2000.*T*T*(std::pow(u,4)/4.-std::pow(u,5)/10.);
                const double tail=std::max(0.,t-T);
                const double exact=rising+1000.*T*tail+1000.*tail*tail;
                for (const auto& b:frame.bodies) if (b.bodyId==1)
                    worst=std::max(worst,std::abs(b.positionMm[2]-exact));
            }
            verify(key+" 全局载荷相位和末态符合分段解析积分",worst<.00025 && !states.frames.empty(),
                QString::number(worst,'g',8)+" mm");
            QString reason;
            NativeMotionDocument saved;
            const auto path=output.filePath(key+".motion.json");
            verify(key+" 分段工况保存重开",writeNativeMotionDocument(path,p.document,reason) &&
                readNativeMotionDocument(path,saved,reason) && saved.entity("scenarios",0)==scenario,reason);
            auto edited=input.document;
            auto bad=scenario;
            bad["outputChanges"]=QJsonArray{QJsonObject{{"time",.006},{"stepSize",.0002}},QJsonObject{{"time",.005},{"stepSize",.0001}}};
            auto data=edited.root["motionData"].toObject();data["scenarios"]=QJsonArray{bad};edited.root["motionData"]=data;
            verify(key+" 乱序分段不允许按单步方案求解",!validateNativeMotionDocument(edited,reason));
        }
        const auto path=output.filePath("分段.acf");
        auto script=[&](QByteArray text) {
            Options options;
            options.analysis=dir.filePath("constantDrive.adm");
            if (!write(path,"constantDrive.adm\nresult\n"+text+"\nSTOP\n")) return Preview{};
            return inspect(path,options);
        };
        const auto hinted=script("INTEGRATOR/GSTIFF, HINIT=1.e-10,HMAX=2.5e-9");
        const auto s=hinted.document.entity("scenarios",0);
        verify("无工况的细步模型只给出短时试算",hinted.canImport() &&
               !hinted.document.root.value("modelMigration").toObject().value("hasSourceScenario").toBool(true) &&
               std::abs(s.value("endTime").toDouble()-1.e-7)<1.e-18 &&
               s.value("stepSize").toDouble()==1.e-10 && s.value("maxInternalStep").toDouble()==2.5e-9,
               hinted.errors.join("、"));
        const auto capped=script("INTEGRATOR/GSTIFF,HMAX=2.e-8");
        verify("仅有上限时缩短缺省时程",capped.canImport() &&
               std::abs(capped.document.entity("scenarios",0)["endTime"].toDouble()-2.e-5)<1.e-16);
        const auto independent=script("INTEGRATOR/GSTIFF,HINIT=1.e-10,HMAX=2.5e-9\nSIMULATE/DYNAMIC,END=.00002,DTOUT=2.e-8");
        const auto prescribed=independent.document.entity("scenarios",0);
        verify("保留原有工况，区分起始尝试、步长上限和输出间隔",independent.canImport() &&
               prescribed["stepSize"].toDouble()==2.e-8 && prescribed["maxInternalStep"].toDouble()==2.5e-9 &&
               prescribed["endTime"].toDouble()==2.e-5,independent.errors.join("、"));
        verify("起始步长无效时不得使用默认方案",!script("INTEGRATOR/GSTIFF,HINIT=-1.e-6").canImport());
        const QByteArray first="SIMULATE/KINEMATICS, END=.004, STEPS=8\n";
        const auto k=script(first+"SIMULATE/KINEMATICS, DURATION=.003, STEPS=3");
        RigidResult result;
        const auto run=k.canImport()?solve(bench(k.document,.007,.0005),&result):QJsonObject{};
        verify("运动学分段连续推进并在分界处更换输出间隔",run["ok"].toBool() && result.frames.size()==12 &&
            std::abs(result.frames[9].seconds-.005)<1.e-14 && std::abs(result.frames[11].seconds-.007)<1.e-14,
            run["error"].toString()+k.errors.join("、"));
        for (const auto& second:{"SIMULATE/KINEMATICS, END=.004, STEPS=2","SIMULATE/DYNAMICS, END=.008, STEPS=2",
             "SIMULATE/KINEMATICS, END=.01,DURATION=.002,STEPS=4","INTEGRATOR/HHT, HMAX=.0001",
             "SIMULATE/KINEMATICS, DURATION=.1, STEPS=1.5","SIMULATE/KINEMATICS, DURATION=.1, STEPS=1000000"})
            verify("拒绝工况倒退、重新初始化、步数冲突或超量",!script(first+second).canImport());
    }

    void examples()
    {
        const QDir dir(fixtures);
        const auto cmd=inspect(dir.filePath("rod.cmd"));
        const auto adm=inspect(dir.filePath("rod.adm"));
        const auto acf=inspect(dir.filePath("rod.acf"));
        verify("刚杆命令、求解模型及工况",cmd.canImport() && adm.canImport() && acf.canImport());
        if (!cmd.canImport() || !adm.canImport() || !acf.canImport()) return;
        const auto scenario=acf.document.collection("scenarios").at(0).toObject();
        verify("关联工况时长与步长",acf.inputs.size()==2 && scenario["endTime"].toDouble()==.01 &&
             scenario["stepSize"].toDouble()==.0001 && scenario["analysisType"]=="Dynamic");
        const auto link=cmd.document.entity("bodies",1);
        verify("刚杆质量、质心与惯量",link["mass"].toDouble()==2 && link["centerOfMass"].toObject()["x"].toDouble()==100 &&
            link["inertia"].toArray().at(2).toDouble()==12000 && cmd.document.collection("joints").size()==1);
        const auto x=solve(bench(cmd.document,.01,.0001));
        const auto y=solve(bench(adm.document,.01,.0001));
        const auto z=solve(bench(acf.document,.01,.0001));
        verify("三条路径末帧逐体对照",x["ok"].toBool() && y["ok"].toBool() && z["ok"].toBool() &&
            x["last"]==y["last"] && x["last"]==z["last"],QString::number(rodY(x),'g',14));
        // 对铰轴的转动惯量 I = 0.012 + 2*0.1² kg·m²。用独立四阶积分核对步长收敛。
        const auto acc=[](double q){return -2*.1*9.81*std::cos(q)/.032;};
        double q=0,v=0;
        constexpr double dt=1.e-6;
        for (int i=0;i<10000;++i) {
            const double a1=acc(q),v2=v+dt*.5*a1,a2=acc(q+.5*dt*v);
            const double v3=v+dt*.5*a2,a3=acc(q+.5*dt*v2),v4=v+dt*a3,a4=acc(q+dt*v3);
            q+=dt*(v+2*v2+2*v3+v4)/6;
            v+=dt*(a1+2*a2+2*a3+a4)/6;
        }
        const double ref=100*std::sin(q);
        const auto fine=solve(bench(adm.document,.01,.000025));
        verify("刚杆独立积分及步长缩小",fine["ok"].toBool() &&
            std::abs(rodY(fine)-ref)<.00025 && std::abs(rodY(fine)-ref)<std::abs(rodY(x)-ref)*.4,
            QStringLiteral("参考 %1 mm，0.1 ms %2 mm，0.025 ms %3 mm").arg(ref,0,'g',14)
                .arg(rodY(x),0,'g',14).arg(rodY(fine),0,'g',14));

        const auto probe=output.filePath("变更检查.adm");
        QFile source(dir.filePath("rod.adm"));
        if (!source.open(QIODevice::ReadOnly)) {verify("读取原件",false);return;}
        const auto body=source.readAll();
        QString why;
        write(probe,body);
        const auto before=inspect(probe);
        write(probe,body+"\n! changed\n");
        verify("提交前原件变更",before.canImport() && !before.unchanged(why) && !why.isEmpty(),why);
        verify("报告不可覆盖原件",!before.saveReport(probe,why));
        for (const auto& damaged:QList<QByteArray>{
            QByteArray(body).replace("I=2, J=1","I=99, J=1"),
            QByteArray(body).replace("MASS=2","MASS=-2"),
            QByteArray(body).replace("END","UNKNOWN_FORCE/9, I=2, J=1\nEND"),
            QByteArray(body).replace("PART/2","PART/1"),
            QByteArray(body).replace("END",""),
            QByteArray(body).replace("MASS=2","MASS=1e9999")}) {
            write(probe,damaged);
            const auto rejected=inspect(probe);
            verify(QStringLiteral("异常输入阻断 %1").arg(checks.size()),!rejected.canImport() &&
                rejected.problemCount(true)>0 && rejected.document.root.isEmpty() && damaged!=body);
        }
        const auto os=output.filePath("系统命令.cmd");
        write(os,"@echo off\r\nexit /b 0\r\n");
        verify("系统命令文件不能当作模型",!inspect(os).canImport());
        const auto unsupported=output.filePath("未知数据库.bin");
        write(unsupported,QByteArray("database"));
        const auto bin=inspect(unsupported);
        verify("二进制不自动执行",!bin.canImport() && !bin.assisted && bin.inputs.isEmpty());
    }
    QDir modalInput() const {return QDir(output.filePath("柔性体源文件"));}

    void modalOffsetTests(const QDir& dir)
    {
        for (const auto& file:{"offset.cmd","offset.acf"}) {
            const auto p=inspect(dir.filePath(file));
            const QString label=QString::fromLatin1(file);
            verify(label+" 读取同位置不同附着节点的偏置点",p.canImport(),p.errors.join("、"));
            if (!p.canImport()) continue;
            const int first=label.endsWith(".acf")?5:3;
            RigidResult res;
            const auto status=solve(bench(p.document,.001,.00001),&res);
            const std::size_t count=res.frames.size();
            verify(label+" 柔性连杆保留完整时程",status["ok"].toBool() && res.complete() && count==101,
                   status["error"].toString());
            if (!res.complete() || count!=101) continue;
            const auto series=[&](int marker,const QString& key)->const double* {
                for (const auto& c:res.channels)
                    if (c.sourceType=="markers" && c.sourceId==marker && c.variable==key &&
                        c.components==3 && c.values.size()==3*count) return c.values.data();
                return nullptr;
            };
            for (int j=0;j<3;++j) {
                const int point=first+j,base=j==1?first-2:first-1;
                const auto x=series(point,"Position"),r=series(base,"Position");
                const auto u=series(point,"Velocity"),v=series(base,"Velocity"),w=series(base,"AngularVelocity");
                const double length=std::sqrt(2.25+(j==1?12500.:j==2?100.:0.));
                bool ok=x && r && u && v && w &&
                    p.document.entity("markers",point)["mnfNodeId"].toInt()==(j==1?302:303);
                double drift=0,slip=0,speed=0;
                // 偏置是随节点共同转动的刚臂。仅检查初始坐标无法发现换了附着节点的错误。
                for (std::size_t i=0;ok && i<3*count;i+=3) {
                    double rr=0;
                    for (int k=0;k<3;++k) {
                        const auto a=i+(k+1)%3,b=i+(k+2)%3;
                        const double dx=x[i+k]-r[i+k];
                        const double cross=(w[a]*(x[b]-r[b])-w[b]*(x[a]-r[a]))*std::acos(-1.)/180.;
                        const double dv=u[i+k]-v[i+k]-cross;
                        ok&=std::isfinite(dx) && std::isfinite(dv);
                        rr+=dx*dx;
                        slip=std::max(slip,std::abs(dv));
                        speed=std::max(speed,std::abs(u[i+k]));
                    }
                    drift=std::max(drift,std::abs(std::sqrt(rr)-length));
                }
                verify(label+QStringLiteral(" 偏置点 %1 随指定节点转动").arg(j+1),
                       ok && drift<1.e-7 && slip<1.e-8 && (j==1?speed<1.e-8:speed>1.),
                       QStringLiteral("长度差 %1 mm，速度差 %2 mm/s，峰值 %3 mm/s").arg(drift).arg(slip).arg(speed));
            }
        }
        QFile corrupted(dir.filePath("expanded.cmd"));
        if (!corrupted.open(QIODevice::ReadOnly)) { verify("读取内部接口定位",false);return; }
        auto raw=corrupted.readAll();
        const int node=raw.indexOf("INT_NODE_303");
        const int end=node<0?-1:raw.indexOf("node_id = 303",node);
        const auto bad=dir.filePath("接口不一致.cmd");
        if (end>=0) raw.replace(end,QStringLiteral("node_id = 303").size(),"node_id = 302");
        verify("生成的接口名称和节点冲突仍须阻止",end>0 && write(bad,raw) && !inspect(bad).canImport());
    }
    void modalTests(const QString& source)
    {
        const auto dir=modalInput();
        const auto src=QDir(QDir(fixtures).filePath("modal"));
        const auto input=dir.filePath("beam.acf");
        const auto original=dir.filePath("beam.cmd");
        bool ready=QFileInfo(source).isFile() && QDir().mkpath(dir.path());
        for (const auto& file:{"beam.cmd","expanded.cmd","beam.adm","beam.mtx","beam.acf","linear.csv","beam.req","offset.cmd","offset.adm","offset.acf"})
            ready&=QFile::copy(src.filePath(file),dir.filePath(file));
        verify("准备夹持柔性连杆",ready);
        if (!ready) return;
        verify("缺失模态附件时禁止退化成刚体",!inspect(input).canImport() && !inspect(original).canImport());
        const auto mnf=dir.filePath("coupler.mnf");
        if (!QFile::copy(source,mnf)) {verify("复制测试模态文件",false);return;}
        modalOffsetTests(dir);
        const auto compact=inspect(original);
        const auto expanded=inspect(dir.filePath("expanded.cmd"));
        const auto model=inspect(dir.filePath("beam.adm"));
        auto run=inspect(input);
        const auto valid=compact.canImport() && expanded.canImport() && model.canImport() && run.canImport();
        verify("命令、文件展开、求解模型和分析方案分别建立柔性体",valid,run.errors.join("、"));
        write(output.filePath("modal-import.json"),QJsonDocument(run.report()).toJson());
        if (!valid) return;
        for (const auto* sample:{&compact,&expanded,&model,static_cast<const Preview*>(&run)}) {
            const auto part=sample->document.entity("bodies",1);
            const auto body=sample->document.entity("importedMnfBodies",0);
            verify("模态件质量、频率及固定副指向原节点",std::abs(part["mass"].toDouble()-.0605088125566)<1.e-11 &&
                body["targetBodyId"].toInt(-1)==1 && body["sourceModeIds"].toArray().size()==16 &&
                std::abs(body["sourceFrequenciesHz"].toArray().at(0).toDouble()-5151.27934057)<1.e-5 &&
                body["jointBindings"].toObject()["0"].toInt()==302 &&
                std::abs(body["modalDampingRatio"].toDouble()-.02)<1.e-12 &&
                QFileInfo::exists(sample->document.assetPath(body["mnfFile"].toString())));
        }
        auto load=[](const QString& path) {
            QFile file(path);if (!file.open(QIODevice::ReadOnly)) return QByteArray{};
            return file.readAll();
        };
        const auto originalCmd=load(original);
        const auto altered=dir.filePath("改动.cmd");
        auto variant=[&](const QByteArray& key,const QByteArray& value) {
            QByteArray cmd=originalCmd;
            cmd.replace(key,value);
            return cmd!=originalCmd && write(altered,cmd) && inspect(altered).canImport();
        };
        verify("无效振型、未知接口、多节点附着及附件越界均被识别",
            originalCmd.contains("node_id=302") && !variant("node_id=302","node_id=350") &&
            !variant("node_id=302","node_id=302,303") && !variant("modes=1,2","modes=1,1") &&
            !variant("modes=1,2","modes=1,90") && !variant("./coupler.mnf","../coupler.mnf") &&
            !variant("damping_ratio=\"0.02\"","damping_ratio=\"USER(1)\""));
        if (variant("1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16","1,3,6,10")) {
            const auto subset=inspect(altered);
            RigidResult result;
            const auto check=solve(bench(subset.document,.0001,1.e-6),&result);
            bool selected=false;
            for (const auto& ch:result.channels)
                if (ch.sourceType=="importedMnfBodies" && ch.variable=="ModalCoordinates") selected=ch.components==4;
            verify("非连续选阶传至求解器和模态坐标",check["ok"].toBool() && selected &&
                subset.document.entity("importedMnfBodies",0)["sourceModeIds"].toArray()==QJsonArray{1,3,6,10},
                check["error"].toString());
            auto row=subset.document.entity("importedMnfBodies",0);
            const auto path=subset.document.assetPath(row["mnfFile"].toString());
            QString reason;
            RigidFlexResult basis;
            const auto csv=output.filePath("modal-subset.csv");
            const bool ok=readMnfSelection(path,row,basis,reason) &&
                basis.modalBasis.sourceModeIds==std::vector<int>{1,3,6,10} &&
                exportFlexModesCsv(csv,basis,reason);
            const auto rows=load(csv).trimmed().split('\n');
            bool correct=rows.size()==1+303*4;
            for (int i=1;i<rows.size() && correct;++i) {
                const auto fields=rows[i].split(',');
                correct=fields.size()==15 && fields[1].toInt()==1+(i-1)/303 &&
                    fields[13].toInt()==basis.modalBasis.sourceModeIds[(i-1)/303];
            }
            verify("振型预览及逐节点导出沿用源阶次",ok && correct,reason);
            clearMnfAttachmentInfo(row);
            verify("更换文件后不沿用旧频率或原文件的选阶",!row.contains("sourceModalDigest") &&
                !row.contains("sourceFrequenciesHz") && !row.contains("sourceModeIds") &&
                row["targetBodyId"].toInt(-1)==1);
        } else verify("读取非连续选阶",false);
        QString error;
        const auto matrixFile=dir.filePath("beam.mtx");
        const auto data=load(matrixFile);
        auto wrong=data;
        wrong.replace("1.04758661084055E+12","2.04758661084055E+12");
        const bool rejected=wrong!=data && write(matrixFile,wrong) && !inspect(input).canImport() && !run.unchanged(error);
        verify("仅刚度矩阵改变也须重新核对",rejected && write(matrixFile,data) && run.unchanged(error));
        if (!QFileInfo::exists(matrixFile) || load(matrixFile)!=data) return;
        const auto folder=output.filePath("柔性体转交");
        const auto saved=QDir(folder).filePath("连杆.motion.json");
        NativeMotionDocument document;
        const bool copied=QDir().mkpath(folder) && writeNativeMotionDocument(saved,run.document,error,true) &&
            readNativeMotionDocument(saved,document,error);
        verify("原生工程独立保存和重开模态附件",copied && run.document.root==document.root &&
            QDir(folder).entryList(QDir::AllEntries|QDir::NoDotAndDotDot).size()==1,error);
        if (!copied) return;
        auto tampered=document.root;
        auto info=tampered["modelMigration"].toObject();
        auto assets=info["modalFiles"].toObject();
        const auto name=document.entity("importedMnfBodies",0)["mnfFile"].toString();
        auto content=assets[name].toString();
        if (content.isEmpty()) {verify("模态附件非空",false);return;}
        content[0]=content.at(0)=='A'?'B':'A';
        assets[name]=content;info["modalFiles"]=assets;tampered["modelMigration"]=info;
        NativeMotionDocument invalid;
        const auto broken=QDir(folder).filePath("损坏.motion.json");
        verify("被改动的内嵌模态文件不能重开",write(broken,QJsonDocument(tampered).toJson()) &&
            !readNativeMotionDocument(broken,invalid,error) && error.contains("校验"));
        error.clear();
        auto settings=document.entity("scenarios",0);
        verify("源端最大内部步长与输出间隔保留各自含义",
            std::abs(settings["stepSize"].toDouble()-1.e-5)<1.e-15 &&
            std::abs(settings["mnfMaxInternalStep"].toDouble()-1.e-6)<1.e-15);
        const auto overrideStep=[&](double step) {
            auto modified=document;
            auto raw=modified.root["motionData"].toObject();
            auto s=settings;s["mnfMaxInternalStep"]=step;
            raw["scenarios"]=QJsonArray{s};modified.root["motionData"]=raw;
            return bench(modified,.001,.00001);
        };
        double last=-1;
        for (int n:{1,2,4}) {
            const auto local=overrideStep(1.e-6/n);
            RigidResult result;
            const auto calc=solve(local,&result);
            const auto tag="modal-"+QString::number(n);
            const auto compared=compareResults(local.document,result,dir.filePath("linear.csv"));
            write(output.filePath(tag+".json"),QJsonDocument(compared.report()).toJson());
            bool ok=calc["ok"].toBool() && compared.compared()==15 && compared.seconds.size()==101;
            double maximum=0,position=0,velocity=0;
            for (const auto& col:compared.signalsList) {
                if (col.request==1) position=std::max(position,col.maxDeviation);
                else if (col.request==2) velocity=std::max(velocity,col.relativeRms);
                else maximum=std::max(maximum,col.relativeRms);
            }
            const auto note=QString("最大位置差 %1 mm，速度 %2%，反力和力矩 %3%").arg(position).arg(100*velocity).arg(100*maximum);
            verify(tag+" 线性方程独立参照和逐档收敛",ok && position<1.e-4 && (last<0 || maximum<last) &&
                (n<4 || (velocity<.002 && maximum<.005)),note+calc["error"].toString()+compared.errors.join("、"));
            last=maximum;
            if (n==4) verify("导出选阶与动反力对照",compared.saveCsv(output.filePath("modal-linear.csv"),error),error);
            if (n==1) {
                const auto reference=compareResults(local.document,result,dir.filePath("beam.req"));
                const auto report="modal-source.json";
                verify("保留原始参考每一个分量及误差",reference.compared()==15 &&
                       write(output.filePath(report),QJsonDocument(reference.report()).toJson()),reference.errors.join("、"));
                for (const auto& c:reference.signalsList) {
                    const double limit=c.request==3?.005:.002;
                    if (c.relativeRms>=limit) difference("beam",c.label,c.relativeRms,limit,report);
                }
            }
        }
    }

    void feedbackUi(QWidget* parent)
    {
        auto* original=current();
        if (!dialog(parent,QDir(fixtures).filePath("state.acf"),true,false,"feedback")) return;
        auto* md=current();
        if (!md || md==original) {verify("反馈状态单独建模",false);return;}
        auto& record=mxMotionRecord(md);
        auto state=[&]{return record.extDoc.entity("springs",0)["axialState"].toObject();};
        MotionPanelHub::instance()->openEditSpring(0);
        QEventLoop wait;
        QTimer::singleShot(400,&wait,&QEventLoop::quit);
        wait.exec();
        QWidget* panel=nullptr;
        for (auto* w:QApplication::allWidgets())
            if (w->objectName()=="mxAxialFeedback" && w->isVisible()) {panel=w;break;}
        if (!panel) {verify("拉压弹簧附属状态面板",false);return;}
        auto* initial=panel->findChild<QLineEdit*>("engine_initialMm");
        auto* center=panel->findChild<QLineEdit*>("engine_equilibriumMm");
        auto* rate=panel->findChild<QLineEdit*>("engine_ratePerS");
        verify("反馈面板保留方程",initial && rate && center && state()["initialMm"]==103 &&
               panel->grab().save(output.filePath("feedback-inputs.png")) && panel->height()>86,
               QString("%1 x %2").arg(panel->width()).arg(panel->height()));
        if (!initial || !center || !rate) return;
        auto edit=[](QLineEdit* e,const QString& text) {
            e->setFocus(Qt::OtherFocusReason);
            e->selectAll();
            QKeyEvent input(QEvent::KeyPress,Qt::Key_unknown,Qt::NoModifier,text);
            QKeyEvent enter(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
            QApplication::sendEvent(e,&input);
            QApplication::sendEvent(e,&enter);
            e->clearFocus();
        };
        edit(initial,"0.105 m");
        edit(rate,"-3");
        verify("状态初值换算和负速率阻断",state()["initialMm"]==105 && state()["ratePerS"]==12,
               QString::fromUtf8(QJsonDocument(state()).toJson(QJsonDocument::Compact)));
        edit(rate,"6");
        edit(center,"0.102 m");
        syncRecordToDocument(md,record);
        const auto saved=state();
        verify("单项修改未覆盖同组其他参数",saved["initialMm"]==105 && saved["equilibriumMm"]==102 &&
            saved["ratePerS"]==6 && saved["source"]=="1",QString::fromUtf8(QJsonDocument(saved).toJson(QJsonDocument::Compact)));
        QString error;
        const auto path=output.filePath("state-edited.motion.json");
        if (!writeNativeMotionDocument(path,record.extDoc,error)) {verify("保存修改后的弹簧",false,error);return;}
        const auto msg=MotionPanelHub::instance()->importMotionJsonSync(path);
        auto* target=current();
        if (!msg.isEmpty() || !target || target==md) {verify("重开反馈模型",false,msg);return;}
        auto& changed=mxMotionRecord(target);
        verify("重开模型后状态参数完整",changed.extDoc.entity("springs",0)["axialState"].toObject()==saved);
        NativeMotionInput input;
        if (!prepareBaseNativeMotion(target,changed,0,input,error)) {verify("反馈模型求解准备",false,error);return;}
        RigidResult result;
        const auto solved=solve(input,&result);
        write(output.filePath("feedback-workbench.json"),QJsonDocument(solved).toJson());
        QMap<QString,double> values;
        for (const auto& c:result.channels) if (c.sourceType=="springs" && c.sourceId==0 && !c.values.empty())
            values[c.variable]=c.values[0];
        verify("工作台重新计算后初始力与状态变化率生效",solved["ok"].toBool() && result.frames.size()==1001 &&
               std::abs(values["StateRate"]+18.)<1.e-8 && std::abs(values["SignedForce"]+100.)<1.e-8,
               QString("%1 N，%2 mm/s，%3 帧 ").arg(values["SignedForce"]).arg(values["StateRate"]).arg(result.frames.size())+
               solved["error"].toString());
    }

    void scheduleUi(QWidget* parent)
    {
        const auto model=inspect(QDir(fixtures).filePath("stages.acf"));
        if (!model.canImport()) {verify("时间表测试模型",false);return;}
        const auto config=model.document.entity("scenarios",0);
        QJsonObject patch;
        bool tested=false;
        QObject guard;
        QTimer::singleShot(180,&guard,[&]{
            auto* panel=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!panel || panel->objectName()!="mxOutputSchedule") {if (panel) panel->reject();return;}
            auto* table=panel->findChild<QTableWidget*>("mxOutputSegments");
            auto* apply=panel->findChild<QPushButton*>("mxOutputApply");
            auto* limit=panel->findChild<QLineEdit*>("mxMaximumDynamicsStep");
            auto* add=panel->findChild<QPushButton*>("mxAddInterval");
            auto* remove=panel->findChild<QPushButton*>("mxRemoveInterval");
            auto* note=panel->findChild<QLabel*>("mxOutputCheck");
            if (!table || table->rowCount()!=3 || !apply || !limit || !add || !remove || !note) {
                panel->reject();return;
            }
            verify("分段窗口显示 35 帧并区分方案字段",apply->isEnabled() && note->text().contains("35") &&
                !(table->item(0,2)->flags()&Qt::ItemIsEditable) && panel->grab().save(output.filePath("schedule.png")),note->text());
            panel->resize(533,365);
            table->setCurrentCell(1,0);
            verify("连续分段可以拆分合并",click(add) && table->rowCount()==4 && click(remove) && table->rowCount()==3);
            table->item(1,0)->setText("8 ms");
            verify("调整时间表禁止倒序",!apply->isEnabled());
            table->item(1,0)->setText("4 ms");
            table->item(1,2)->setText("0.1 mm");
            verify("时间与长度的量纲不能混用",!apply->isEnabled());
            table->item(1,2)->setText("0.1 ms");
            limit->setText("0.005 ms");
            tested=apply->isEnabled() && note->text().contains("45") && panel->width()<=548 && table->height()>=95 &&
                panel->grab().save(output.filePath("schedule-narrow.png"));
            if (!tested || !click(apply)) panel->reject();
        });
        const bool ok=editOutputSchedule(parent,config,patch);
        const auto changes=patch.value("outputChanges").toArray();
        const bool revised=ok && tested && changes.size()==2 &&
            std::abs(changes.at(0).toObject()["stepSize"].toDouble()-.0001)<1.e-14 &&
            std::abs(patch["maxInternalStep"].toDouble()-5.e-6)<1.e-15;
        verify("表格改参和步长单位换算",revised);
        if (!revised) return;
        auto draft=model.document;
        auto data=draft.root["motionData"].toObject();
        auto row=config;
        for (const auto& name:patch.keys()) row[name]=patch.value(name);
        data["scenarios"]=QJsonArray{row};draft.root["motionData"]=data;
        const auto summary=solve(bench(draft,.01,.0005));
        verify("改参后生成 45 帧并保持实际内部积分上限",summary["ok"].toBool() &&
            summary["frames"].toInt()==45 && summary["diagnostics"].toArray().size()>0,summary["error"].toString());
    }

    void modalUi(QWidget* parent)
    {
        const auto source=modalInput().filePath("beam.acf");
        if (!dialog(parent,source,true,false,"modal")) return;
        auto* md=current();
        if (!md) {verify("柔性体工作台",false);return;}
        auto& rec=mxMotionRecord(md);
        auto check=[&](ModelData::mModelData* model,MotionModelRecord& record,const QString& name){
            const auto flex=record.extDoc.entity("importedMnfBodies",0);
            const auto path=record.extDoc.assetPath(flex["mnfFile"].toString());
            verify(name+" 运动副绑定与模态附件保留",QFileInfo::exists(path) && flex["jointBindings"].toObject()["0"].toInt()==302);
            captureModel(name);
            QString error;
            NativeMotionInput input;
            const bool ready=prepareBaseNativeMotion(model,record,0,input,error);
            RigidResult actual;
            const auto result=ready?solve(input,&actual):QJsonObject{};
            verify(name+" 模态装配后完整计算",ready && result["ok"].toBool() && result["frames"].toInt()==101,
                error+result["error"].toString());
            if (ready) write(output.filePath(name+"-workbench.json"),QJsonDocument(result).toJson());
        };
        check(md,rec,"modal");
        const bool undid=undoTrialEdit(md) && rec.extDoc.collection("importedMnfBodies").isEmpty();
        const bool redid=undid && undoTrialEdit(md,true);
        verify("模态网格与接口可整体撤销重做",redid);
        if (redid) check(md,rec,"modal-redo");
        const auto path=output.filePath("柔性体转交/连杆.motion.json");
        const auto message=MotionPanelHub::instance()->importMotionJsonSync(path);
        auto* reopened=current();
        verify("工作台重开独立模态工程",message.isEmpty() && reopened && reopened!=md,message);
        if (reopened && reopened!=md) check(reopened,mxMotionRecord(reopened),"modal-open");
    }

    void winchChecks(bool benchmark)
    {
        const QDir source(fixtures);
        Options options;
        options.allowCableApproximation=true;
        const QStringList examples{"winchStart","winchEnd","winchBoth","winchCycle","winchQuintic"};
        QJsonArray comparisons;
        for (const auto& name:examples) {
            const auto input=inspect(source.filePath(name+".cmd"),options);
            const auto expanded=inspect(source.filePath(name+"Export.cmd"),options);
            bool valid=input.canImport() && expanded.canImport();
            const auto original=input.document.entity("pulleyCables",0);
            const auto packaged=expanded.document.entity("pulleyCables",0);
            for (const auto* key:{"winchPayout","endWinchPayout","winchInterpolation","endWinchInterpolation","pulleys"})
                valid&=original.value(key)==packaged.value(key);
            for (const auto& doc:{input.document,expanded.document}) {
                const auto wheel=doc.entity("bodies",2);
                const auto inertia=wheel["inertia"].toArray();
                valid&=doc.collection("pulleyCables").size()==1 &&
                    std::abs(wheel["mass"].toDouble()-.088951060208)<1.e-10 &&
                    std::abs(inertia.at(0).toDouble()-42.7740766843)<1.e-7 &&
                    std::abs(inertia.at(1).toDouble()-22.9569994409)<1.e-7 &&
                    std::abs(inertia.at(2).toDouble()-22.8755029488)<1.e-7;
            }
            verify(name+" 命令和实例的轮体质量、惯量与卷筒曲线",valid);
            if (!valid) continue;
            const bool two=!original["endWinchPayout"].toArray().isEmpty();
            const bool opposite=name=="winchCycle";
            const bool fifth=name=="winchQuintic";
            verify(name+" 各端启停规律",two==(name=="winchEnd" || name=="winchBoth" || opposite) &&
                (original["winchInterpolation"]=="QuinticRest")==fifth &&
                (original["winchPayout"].toArray().size()==3)==(name!="winchEnd"));
            if (!benchmark && !opposite) continue;
            const int sub=benchmark?40:1;
            const auto run=bench(input.document,.1,.0001/sub);
            RigidResult result;
            const auto data=solve(run,&result);
            const int frames=1000*sub+1;
            valid=data["ok"].toBool() && int(result.frames.size())==frames;
            verify(name+" 完整运行及换向",valid,data["error"].toString());
            if (!valid) continue;
            QMap<QString,const ResultChannel*> channels;
            for (const auto& c:result.channels)
                if ((c.sourceType=="bodies" && c.sourceId==1) || (c.sourceType=="pulleyCables" && c.sourceId==0))
                    channels[c.variable]=&c;
            const auto value=[&](const QString& key,int i,int axis=0) {
                const auto* c=channels.value(key,nullptr);
                if (!c || c->components<=axis || int(c->values.size())!=frames*c->components) {valid=false;return 0.;}
                const double v=c->values[i*c->components+axis];
                if (!std::isfinite(v)) valid=false;
                return v;
            };
            double maxPowerError=0.;
            for (int i=0;i<frames;++i) {
                const double a=value("SpanTension_1",i),b=value("SpanTension_2",i);
                const double rateI=two?value("CablePayoutRateI",i):value("CablePayoutRate",i);
                const double rateJ=two?value("CablePayoutRateJ",i):0.;
                const double power=value("WinchPower",i);
                maxPowerError=qMax(maxPowerError,std::abs(power+.001*(rateI*a+rateJ*b)));
                if (two) {
                    maxPowerError=qMax(maxPowerError,std::abs(value("WinchPowerI",i)+.001*rateI*a));
                    maxPowerError=qMax(maxPowerError,std::abs(value("WinchPowerJ",i)+.001*rateJ*b));
                }
                valid&=a>=-1.e-9 && b>=-1.e-9 && std::abs(rateI+rateJ-value("CablePayoutRate",i))<1.e-9;
            }
            verify(name+" 张力非负及双侧卷筒功率闭合",valid && maxPowerError<1.e-9,QString::number(maxPowerError,'g',7));
            if (opposite) {
                const int at=250*sub;
                verify("等量反向输送的净长度不变，绳速反向",std::abs(value("CablePayout",at))<1.e-10 &&
                    std::abs(value("CablePayoutRateI",at)-60.)<1.e-9 && std::abs(value("CablePayoutRateJ",at)+60.)<1.e-9 &&
                    std::abs(value("PulleySlip_1",at)-60.)<1.e-6 && std::abs(value("PulleySlip_1",3*at)+60.)<1.e-6);
            }
            if (!benchmark || !valid) continue;
            QFile sourceFile(source.filePath(name+".csv"));
            if (!sourceFile.open(QIODevice::ReadOnly) || sourceFile.readLine().trimmed()!=
                "time_s,y_mm,vy_mm_s,out_i_mm,speed_i_mm_s,out_j_mm,speed_j_mm_s,power_W,span_i_N,span_j_N") {
                verify(name+" 外部请求分量和单位",false);
                continue;
            }
            const QStringList keys{"Position","Velocity",two?"CablePayoutI":"CablePayout",
                two?"CablePayoutRateI":"CablePayoutRate","CablePayoutJ","CablePayoutRateJ","WinchPower","SpanTension_1","SpanTension_2"};
            struct Measure {
                double energy=0.,squared=0.,maxDiff=0.,total=0.,expected=0.,peak=0.,sourcePeak=0.;
                int drop=-1,sourceDrop=-1;
            };
            QVector<Measure> stats(keys.size());
            for (int n=0;n<=1000 && valid;++n) {
                const auto fields=sourceFile.readLine().trimmed().split(',');
                if (fields.size()!=10) {valid=false;break;}
                const int i=n*sub;
                const double weight=(n==0 || n==1000)?.5:1.;
                bool parsed=false;
                const double time=fields[0].toDouble(&parsed);
                valid&=parsed && std::abs(time-result.frames[i].seconds)<1.e-10;
                for (int k=0;k<keys.size();++k) {
                    const double ref=fields[k+1].toDouble(&parsed);
                    valid&=parsed && std::isfinite(ref);
                    const double v=(k==4 || k==5) && !two?0.:value(keys[k],i,k<2?1:0);
                    auto& st=stats[k];
                    st.energy+=weight*ref*ref;
                    st.squared+=weight*(v-ref)*(v-ref);
                    st.maxDiff=qMax(st.maxDiff,std::abs(v-ref));
                    st.total+=weight*.0001*v;
                    st.expected+=weight*.0001*ref;
                    st.peak=qMax(st.peak,v);
                    st.sourcePeak=qMax(st.sourcePeak,ref);
                    if (k>=7 && v<1.e-5 && st.drop<0) st.drop=n;
                    if (k>=7 && ref<1.e-5 && st.sourceDrop<0) st.sourceDrop=n;
                }
            }
            verify(name+" 源端时刻与物理通道",valid && sourceFile.atEnd());
            if (!valid) continue;
            QJsonArray metrics;
            for (int k=0;k<keys.size();++k) {
                const auto& st=stats[k];
                const bool absolute=st.energy<1.e-20 || (opposite && k==6);
                const double threshold=absolute?(k==6?1.e-5:1.e-8):k>=6?.005:.002;
                const double diff=absolute?st.maxDiff:std::sqrt(st.squared/st.energy);
                const auto channel=name+" "+keys[k];
                verify(channel+" 同源对照",diff<threshold,QString::number(diff,'g',9));
                const double work=std::abs(st.total-st.expected);
                if (k>=6) verify(channel+(k==6?" 收放功":" 冲量"),work<(absolute?5.e-8:.005*std::abs(st.expected)));
                if (k>=7) verify(channel+" 峰值与松弛时刻",std::abs(st.peak-st.sourcePeak)<.02*st.sourcePeak &&
                    st.drop>0 && st.sourceDrop>0 && std::abs(st.drop-st.sourceDrop)<10);
                metrics.append(QJsonObject{{"variable",keys[k]},{"absolute",absolute},{"difference",diff},
                    {"limit",threshold},{"maximumAbsolute",st.maxDiff},{"integral",st.total},{"sourceIntegral",st.expected},
                    {"peak",st.peak},{"sourcePeak",st.sourcePeak},{"dropSample",st.drop},{"sourceDropSample",st.sourceDrop}});
            }
            comparisons.append(QJsonObject{{"test",name},{"samples",1001},{"frames",frames},{"step",run.scenario.step},
                       {"powerBalanceErrorW",maxPowerError},{"metrics",metrics}});
        }
        if (benchmark) verify("五组卷扬参考和逐列误差已保存",comparisons.size()==5 &&
            write(output.filePath("winch-reference.json"),QJsonDocument(comparisons).toJson()));
        QFile sample(source.filePath("winchStart.cmd"));
        if (!sample.open(QIODevice::ReadOnly)) {verify("卷扬源命令",false);return;}
        const auto bytes=sample.readAll();
        const auto invalid=output.filePath("卷扬反例.cmd");
        for (const auto& header:QList<QByteArray>{"STEP(TIME,0,1,0.05,2)","STEP(TIME,0,0,0.051,2)",
            "STEP(TIME,0,0,0.05,-900)","STEP(DX(1),0,0,0.05,2)","STEP5(TIME,0,0,0.05,2)"}) {
            const auto wrong=QByteArray(bytes).replace("STEP(TIME,0,0,0.05,2)",header);
            verify("卷扬初始偏移、交叠、超程、反馈与混阶阻断",wrong!=bytes && write(invalid,wrong) &&
                   !inspect(invalid,options).canImport());
        }
    }

    void ropeReference()
    {
        Options options;
        options.allowCableApproximation=true;
        options.restorePulleyBodies=false;
        const QDir dir(fixtures);
        const auto plain=inspect(dir.filePath("movingPulley.cmd"),options);
        const auto packaged=inspect(dir.filePath("movingPulleyExport.cmd"),options);
        verify("命令和专业实例都还原为一根拉索",plain.canImport() && packaged.canImport() &&
            plain.document.collection("pulleyCables").size()==1 && packaged.document.collection("pulleyCables").size()==1 &&
            plain.document.collection("tensionCables").isEmpty() && packaged.document.collection("tensionCables").isEmpty());
        if (!plain.canImport() || !packaged.canImport()) return;
        const auto first=plain.document.entity("pulleyCables",0);
        const auto second=packaged.document.entity("pulleyCables",0);
        bool equal=true;
        for (auto field:{"pulleys","localI","localJ","preloadForce","bodyIId","bodyJId","stiffness","damping"})
            equal&=first.contains(field) && first.value(field)==second.value(field);
        verify("轮序、绳端、轴向、刚度和预紧一致",equal);
        QFile source(dir.filePath("movingPulley.csv"));
        if (!source.open(QIODevice::ReadOnly) ||
            source.readLine().trimmed()!="time_s,carriage_y_mm,carriage_vy_mm_s,pulley_load_y_N,span_i_N,span_j_N,arc_mm") {
            verify("动滑轮外部结果列",false);return;
        }
        QVector<QVector<double>> values;
        bool parsed=true;
        while (!source.atEnd()) {
            const auto fields=source.readLine().trimmed().split(',');
            if (fields.size()!=7 || values.size()>1000) {parsed=false;break;}
            QVector<double> row;
            for (auto field:fields) {
                bool valid=false;
                const double x=field.toDouble(&valid);
                parsed&=valid && std::isfinite(x);
                row<<x;
            }
            if (!parsed || (!values.isEmpty() && values.last()[0]>=row[0])) {parsed=false;break;}
            values.append(row);
        }
        verify("独立动滑轮原始时刻",parsed && values.size()==1001);
        if (!parsed || values.size()!=1001) return;
        QJsonArray reports;
        const QStringList vars{"Position","Velocity","PulleyReaction_1","SpanTension_1","SpanTension_2"};
        QVector<double> original;
        for (int factor:{1,5}) {
            const auto input=bench(factor==1?plain.document:packaged.document,.01,.00001/factor);
            RigidResult actual;
            auto result=solve(input,&actual);
            if (!result["ok"].toBool() || actual.frames.size()!=1000*factor+1) {
                verify("动滑轮时间序列",false,result["error"].toString());continue;
            }
            bool aligned=true;
            for (int n=0;n<values.size();++n) aligned&=std::abs(actual.frames[n*factor].seconds-values[n][0])<1.e-10;
            verify("同一时刻抽取物理量",aligned);
            if (!aligned) continue;
            QJsonArray stats;
            for (int i=0;i<vars.size();++i) {
                const auto type=i<2?"bodies":"pulleyCables";
                const int id=i<2?1:0,axis=i<3?1:0;
                const ResultChannel* found=nullptr;
                for (const auto& channel:actual.channels)
                    if (channel.sourceType==type && channel.sourceId==id && channel.variable==vars[i]) found=&channel;
                if (!found || found->components<=axis || found->values.size()!=actual.frames.size()*found->components) {
                    verify("缺少对照列 "+vars[i],false);continue;
                }
                double scale=0,error=0,max=0,referenceArea=0,actualArea=0;
                int slack=-1,refSlack=-1;
                for (int n=0;n<values.size();++n) {
                    const auto sample=found->values[n*factor*found->components+axis];
                    // 源端记录滑轮对载体的反向测量，本地通道为绳对轮作用力。
                    const double y=i==2?-sample:sample,ref=values[n][i+1];
                    error+=(y-ref)*(y-ref);scale+=ref*ref;
                    max=std::max(max,std::abs(y-ref));
                    if (i>=2) {
                        const auto weight=(n==0 || n==values.size()-1)?.5:1.;
                        actualArea+=y*weight;
                        referenceArea+=ref*weight;
                        if (slack<0 && std::abs(y)<.01) slack=n;
                        if (refSlack<0 && std::abs(ref)<.01) refSlack=n;
                    }
                }
                const auto rms=scale>0.?std::sqrt(error/scale):1.e50;
                QJsonObject detail{{"channel",vars[i]},{"relativeRms",rms},{"maxDeviation",max},{"unit",found->unit}};
                if (i>=2 && std::abs(referenceArea)>1.e-12) {
                    const auto areaError=std::abs(actualArea/referenceArea-1.);
                    detail["impulseError"]=areaError;
                    detail["slackTime"]=slack*1.e-5;
                    detail["referenceSlackTime"]=refSlack*1.e-5;
                    if (factor==5) verify("动滑轮冲量及松弛 "+vars[i],areaError<.005 && slack>0 && refSlack>0 &&
                        std::abs(slack-refSlack)<100,QString::number(areaError,'g',7));
                }
                if (factor==1) original<<rms;
                else verify("动滑轮 2 微秒复算 "+vars[i],rms<(i<2?.002:.005),QString::number(rms,'g',7));
                stats.append(detail);
            }
            reports.append(QJsonObject{{"stepSec",.00001/factor},{"frames",int(actual.frames.size())},
                {"matchedFrames",values.size()},{"metrics",stats}});
        }
        verify("两档步长分别留证",reports.size()==2 && original.size()==5 &&
            write(output.filePath("hoist-reference.json"),QJsonDocument(reports).toJson()));
    }
    // 吊重带动自由轮正反转。角速度、两跨张力、轮轴功率分项留证，
    // 不能因为悬挂质量的平动通过就将整个专业轮组件判为等价。
    void contactReference()
    {
        const QDir dir(fixtures);
        for (const QString name:{"normalPush","slideSlow","slideBlend","slideFast"}) {
            const auto imported=inspect(dir.filePath(name+".adm"));
            verify(name+" 球面与两端载荷定义",imported.canImport() && imported.document.collection("contacts").size()==1);
            if (!imported.canImport()) continue;
            const auto doc=imported.document;
            const auto row=doc.collection("contacts").at(0).toObject();
            const bool friction=name!="normalPush";
            const auto cfg=row["analyticContact"].toObject();
            verify(name+" 三轴直径与滑移速度",cfg["actionShape"].toObject()["radius"]==10. &&
                cfg["baseShape"].toObject()["radius"]==50. && row["frictionEnabled"]==friction &&
                (!friction || (row["stictionVelocity"]==10. && row["frictionVelocity"]==40.)));
            for (int sub:{10,20}) {
                RigidResult result;
                const auto solved=solve(bench(doc,.01,.0001/sub),&result);
                const auto compare=compareResults(doc,result,dir.filePath(name+".req"));
                const auto file=name+"-"+QString::number(sub)+"-errors.json";
                write(output.filePath(file),QJsonDocument(compare.report()).toJson());
                const bool valid=solved["ok"].toBool() && compare.compared()==21 &&
                    compare.seconds.size()==101 && compare.localStride==sub;
                verify(name+" 101 帧位姿速度及两端接触请求",valid,
                    compare.errors.join("、")+compare.differences.join("、")+solved["error"].toString());
                if (!valid) continue;
                double force=0.,motion=0.,atRest=0.,impulse=0.,peak=0.;
                for (const auto& ch:compare.signalsList) {
                    if (ch.referenceRms<1.e-7) {atRest=std::max(atRest,ch.maxDeviation);continue;}
                    if (ch.request<=2) {motion=std::max(motion,ch.relativeRms);continue;}
                    force=std::max(force,ch.relativeRms);
                    double sum=0.,target=0.,p=0.,pRef=0.;
                    for (int n=0;n<ch.reference.size();++n) {
                        const double w=(n==0 || n+1==ch.reference.size())?.5:1.;
                        sum+=w*ch.values[n];target+=w*ch.reference[n];
                        p=std::max(p,std::abs(ch.values[n]));pRef=std::max(pRef,std::abs(ch.reference[n]));
                    }
                    if (std::abs(target)>1.e-7) impulse=std::max(impulse,std::abs(sum/target-1.));
                    if (pRef>1.e-7) peak=std::max(peak,std::abs(p/pRef-1.));
                }
                const auto text=QString("运动 %1%，力和力矩 %2%，峰值 %3%，冲量 %4%，零分量 %5")
                    .arg(100*motion).arg(100*force).arg(100*peak).arg(100*impulse).arg(atRest);
                verify(name+" 同源接触曲线",force<.005 && motion<.002 && peak<.02 && impulse<.005 && atRest<1.e-6,text);
                if (sub==20) {
                    QString error;
                    verify(name+" 两端接触结果导出",compare.saveCsv(output.filePath(name+"-result.csv"),error),error);
                }
            }
        }
        QFile source(dir.filePath("slideFast.adm"));
        if (!source.open(QIODevice::ReadOnly)) {verify("接触校核原件",false);return;}
        const auto bytes=source.readAll();
        const auto dest=output.filePath("contact-check.adm");
        for (auto data:{QByteArray(bytes).replace("STICTION=OFF","STICTION=ON"),
                        QByteArray(bytes).replace("VELOCITY=10","VELOCITY=41"),
                        QByteArray(bytes).replace("COULOMB_FRICTION=ON","COULOMB_FRICTION=UNKNOWN"),
                        QByteArray(bytes).replace("XSCALE=100","RADIUS=50, XSCALE=100")}) {
            verify("粘着、速度倒置、未知摩擦与尺寸歧义均阻断",write(dest,data) && !inspect(dest).canImport());
        }
    }
    void tangentRates()
    {
        using namespace MotionOcc::PulleyPath;
        double largest=0.,spin=0.;
        int checked=0;
        // 包括公切线、异轴、单轮和无轮。逐项改变一个支座的平移或转动，
        // 每次都重新解切点，不能用两端随体点的投影替代直段长度差分。
        for (int mode=0;mode<5;++mode) {
            const Support l{V(11,7,5),V(0.,0.,1.),mode==2 || mode==4?0.:25.};
            const Support r{V(86.,108.,41.),mode==1?V(.04,.03,1.).GetNormalized():V(0.,0.,1.),
                            mode==3 || mode==4?0.:17.};
            Span span;
            if (!tangent(l,r,span)) continue;
            for (int i=0;i<12;++i) {
                const V axis(i%3==0,i%3==1,i%3==2),zero(0.,0.,0.);
                const V vl=i<3?axis:zero, vr=i>=6 && i<9?axis:zero;
                const V wl=i>=3 && i<6?axis:zero,wr=i>=9?axis:zero;
                const auto adv=[&](double h) {
                    Support a=l,b=r;
                    a.center+=vl*h;b.center+=vr*h;
                    if (wl.Length2()>0) a.axis=(a.axis+Vcross(wl,a.axis)*h).GetNormalized();
                    if (wr.Length2()>0) b.axis=(b.axis+Vcross(wr,b.axis)*h).GetNormalized();
                    Span trial;
                    if (!tangent(a,b,trial)) return -1.;
                    return trial.length;
                };
                const double h=i%6<3?1.e-4:1.e-6;
                const double va=adv(h),vb=adv(-h);
                if (!(va>0. && vb>0.)) continue;
                const auto rate=span.straightRate(vl+Vcross(wl,span.start-l.center),
                    vr+Vcross(wr,span.end-r.center),wl,wr);
                const auto measured=(va-vb)/(2.*h);
                largest=std::max(largest,std::abs(rate-measured)/std::max(1.,std::abs(measured)));
                ++checked;
            }
            spin=std::max(spin,std::abs(span.straightRate(Vcross(l.axis,span.start-l.center),
                Vcross(r.axis,span.end-r.center),l.axis,r.axis)));
        }
        verify("直跨导数与轮心自转",checked==60 && largest<3.e-6 && spin<1.e-8,
               QString("%1 项，微分 %2，自转 %3").arg(checked).arg(largest).arg(spin));
    }
    void spinningReference()
    {
        const QDir dir(fixtures);
        Options options;
        options.allowCableApproximation=true;
        const auto imported=inspect(dir.filePath("spinningPulley.cmd"),options);
        const auto line=imported.document.entity("pulleyCables",0);
        const auto pulleys=line.value("pulleys").toArray();
        const bool mounted=imported.canImport() && pulleys.size()==1 &&
            pulleys.first().toObject()["bodyId"]==2 && pulleys.first().toObject()["slipTransitionMmS"]==20 &&
            line["axialLaw"]=="CurrentSpan" && line["tensionMode"]=="CapstanFriction";
        verify("自由轮有独立转轴并保留摩擦过渡速度",mounted);
        if (!mounted) return;
        QVector<QVector<double>> rows;
        QFile source(dir.filePath("spinningPulley.csv"));
        bool ok=source.open(QIODevice::ReadOnly) &&
            source.readLine().trimmed()=="s,y_mm,vy_mm_s,wz_rad_s,span1_N,span2_N";
        while (ok && !source.atEnd()) {
            QVector<double> values;
            for (auto x:source.readLine().trimmed().split(',')) {
                bool number=false;
                const auto value=x.toDouble(&number);
                ok&=number && std::isfinite(value);
                values.append(value);
            }
            ok&=values.size()==6 && std::abs(values.value(0)-.0001*rows.size())<1.e-11;
            rows.append(values);
        }
        verify("换向试验的独立参考列与原始时刻",ok && rows.size()==801);
        if (!ok || rows.size()!=801) return;
        QJsonArray comparisons;
        for (int stride:{10,20}) {
            const double dt=.0001/stride;
            RigidResult history;
            const auto result=solve(bench(imported.document,.08,dt),&history);
            const size_t count=history.frames.size();
            const QStringList vars{"Position","Velocity","AngularVelocity","SpanTension_1","SpanTension_2",
                                   "PulleySlip_1","PulleyLoss_1","PulleyMoment_1","CableElasticEnergy"};
            QVector<QVector<double>> channels;
            bool valid=result["ok"].toBool() && count==size_t(800*stride+1);
            for (int index=0;index<vars.size();++index) {
                const QString group=index<3?"bodies":"pulleyCables";
                const int axis=index<2?1:index==2 || index==7?2:0;
                const int id=index<2?1:index==2?2:0;
                QVector<double> samples;
                for (const auto& c:history.channels) {
                    if (c.sourceType!=group || c.sourceId!=id || c.variable!=vars[index] ||
                        c.components<=axis || c.values.size()!=count*c.components) continue;
                    for (size_t n=0;n<count;++n) {
                        const double v=c.values[n*c.components+axis];
                        samples.append(index==2?v*std::acos(-1.)/180.:v);
                    }
                }
                valid&=samples.size()==int(count);
                channels.append(samples);
            }
            verify("自由轮换向实际计算与分量",valid,result["error"].toString());
            if (!valid) continue;
            bool aligned=true,forward=false,reverse=false;
            double previous=0.,work=0.,workError=0.,scale=0.,lossError=0.,maxLoss=0.,torqueError=0.,minLoss=0.;
            for (int n=0;n<int(count);++n) {
                const double vy=channels[1][n],omega=channels[2][n];
                const double a=channels[3][n],b=channels[4][n],slip=channels[5][n];
                const double loss=channels[6][n],moment=channels[7][n],energy=channels[8][n];
                const double power=(b*vy+moment*omega)*.001+loss;
                if (n>0) work+=.5*dt*(previous+power);
                previous=power;
                workError=std::max(workError,std::abs(work+energy-channels[8].first()));
                scale=std::max(scale,energy);
                torqueError=std::max(torqueError,std::abs(moment+24.*(b-a)));
                lossError=std::max(lossError,std::abs(loss-.001*(b-a)*slip));
                minLoss=std::min(minLoss,loss);
                maxLoss=std::max(maxLoss,loss);
                forward|=omega>1.;reverse|=omega<-1.;
                if (!(n%stride)) aligned&=std::abs(history.frames[n].seconds-rows[n/stride][0])<1.e-10;
            }
            verify("两侧张力差与轮轴扭矩",forward && reverse && aligned && torqueError<1.e-7);
            verify("滑移耗散非负并且功率闭合",minLoss>=-1.e-12 && maxLoss>1.e-9 && lossError<1.e-10 &&
                scale>1.e-6 && workError<.005*scale,QString::number(workError,'g',8));
            QJsonArray metrics;
            bool equivalent=true;
            for (int col=0;col<5;++col) {
                double norm=0.,error=0.,peak=0.,targetPeak=0.,impulse=0.,area=0.,worst=0.,when=0.;
                for (int n=0;n<rows.size();++n) {
                    const double v=channels[col][n*stride],ref=rows[n][col+1];
                    const double weight=n==0 || n+1==rows.size()?.5:1.;
                    norm+=weight*ref*ref;error+=weight*(v-ref)*(v-ref);
                    peak=std::max(peak,std::abs(v));targetPeak=std::max(targetPeak,std::abs(ref));
                    impulse+=weight*v;area+=weight*ref;
                    if (std::abs(v-ref)>worst) {worst=std::abs(v-ref);when=rows[n][0];}
                }
                const auto rms=norm>0.?std::sqrt(error/norm):1.e50;
                const auto tolerance=col<3?.002:.005;
                bool matched=rms<tolerance;
                QJsonObject metric{{"name",vars[col]},{"relativeRms",rms},{"threshold",tolerance},
                    {"maxError",worst},{"worstTime",when},{"unit",col==0?"mm":col==1?"mm/s":col==2?"rad/s":"N"}};
                if (col>=3) {
                    const double peakError=std::abs(peak/targetPeak-1.),areaError=std::abs(impulse/area-1.);
                    metric["peakError"]=peakError;metric["impulseError"]=areaError;
                    matched&=peakError<.02 && areaError<.005;
                }
                metric["passed"]=matched;
                equivalent&=matched;
                // 轮速有单独的未达标状态。等效模型的转向、功率核对不能替代逐时刻对照。
                if (stride==20) {
                    if (!matched) difference("自由轮换向",vars[col],rms,tolerance,"spinning-reference.json");
                    if (col==2) verify("换向轮速有限且方向正确",forward && reverse && std::isfinite(rms));
                    else verify("换向对照 "+vars[col],matched,QString::number(rms,'g',7));
                }
                metrics.append(metric);
            }
            comparisons.append(QJsonObject{{"step",dt},{"frames",int(count)},{"matchedFrames",rows.size()},
                {"workErrorJ",workError},{"workScaleJ",scale},{"lossErrorW",lossError},{"peakLossW",maxLoss},
                {"torqueErrorNmm",torqueError},{"channels",metrics},{"allWithinLimits",equivalent}});
        }
        verify("轮转速及绳力对照记录",comparisons.size()==2 &&
            write(output.filePath("spinning-reference.json"),QJsonDocument(comparisons).toJson()));
    }

    // 逐列从初始力和力矩反算刚度/阻尼。两组试验均有预载，中心差分将其消去。
    void fieldDirections(const NativeMotionDocument& source,bool matrix)
    {
        const QString group=matrix?"matrixFields":"vectorForces";
        const auto def=source.entity(group,0);
        const int i=def["markerIId"].toInt(-1),j=def["markerJId"].toInt(-1);
        const auto body=source.entity("markers",i)["bodyId"].toInt(-1);
        if (i<0 || j<0 || body<0) {verify("六向受力端",false);return;}
        const QString label=matrix?"矩阵场力":"衬套";
        const double k[6][6]={{10,1,2,3,4,5},{1.5,20,2,3,4,5},{2,3,30,4,0,5},
                              {4,5,6,2000,1,2},{1,3,4,5,4000,6},{10,11,13,1,2,6000}};
        const auto vector=[](int n,double x) {
            return QJsonObject{{"x",n==0?x:0.},{"y",n==1?x:0.},{"z",n==2?x:0.}};
        };
        const auto measure=[&](int column,double delta,bool damping) {
            auto doc=source;
            auto data=doc.root["motionData"].toObject();
            auto bodies=data["bodies"].toArray();
            auto markers=data["markers"].toArray();
            const bool rotation=column>=3;
            for (int n=0;n<bodies.size();++n) {
                auto b=bodies[n].toObject();
                if (b["id"].toInt(-1)!=body) continue;
                b["centerOfMass"]=vector(0,0.);
                b["initialVelocity"]=vector(column,damping&&!rotation?delta:0.);
                b["initialAngularVelocity"]=vector(column-3,damping&&rotation?delta*180./std::acos(-1.):0.);
                bodies[n]=b;
            }
            for (int n=0;n<markers.size();++n) {
                auto m=markers[n].toObject();
                const auto id=m["id"].toInt(-1);
                if (id!=i && id!=j) continue;
                const auto h=id==i && !damping?delta:0.;
                m["localPosition"]=vector(column,rotation?0.:h);
                auto q=vector(column-3,rotation?std::sin(h*.5):0.);
                q["w"]=rotation?std::cos(h*.5):1.;
                m["localRotation"]=q;
                markers[n]=m;
            }
            data["bodies"]=bodies;data["markers"]=markers;
            doc.root["motionData"]=data;
            const auto result=solve(bench(doc,.00001,.00001));
            QVector<double> quantities;
            if (result["ok"].toBool()) {
                for (const auto* name:{"ForceI","TorqueI"}) {
                    for (const auto& row:result.value("channels").toArray()) {
                        const auto c=row.toObject();
                        if (c["type"]==group && c["name"]==name && c["id"]==0)
                            for (const auto component:c["start"].toArray()) quantities<<component.toDouble();
                    }
                }
            }
            return quantities;
        };
        QJsonArray evidence;
        for (bool damping:{false,true}) {
            for (int col=0;col<6;++col) {
                const double h=damping?1.:.0001;
                const auto plus=measure(col,h,damping),minus=measure(col,-h,damping);
                double norm=0.,err=0.;
                QJsonArray values;
                if (plus.size()==6 && minus.size()==6) {
                    for (int row=0;row<6;++row) {
                        const double value=(minus[row]-plus[row])/(2.*h);
                        const double expected=matrix?k[row][col]*(damping?.001:1.):
                            row!=col?0.:!damping?k[row][row]:row<3?.01*(row+1):row-2;
                        norm+=expected*expected;
                        err+=(value-expected)*(value-expected);
                        values.append(value);
                    }
                }
                const double relative=norm>0.?std::sqrt(err/norm):1.e50;
                const QString axis=QString(damping?"阻尼 ":"刚度 ")+QStringList{"X","Y","Z","Rx","Ry","Rz"}[col];
                verify(label+" "+axis,relative<1.e-5,QString::number(relative,'g',6));
                evidence.append(QJsonObject{{"column",axis},{"values",values},{"relativeError",relative}});
            }
        }
        verify(label+" 六向差分记录",write(output.filePath(group+"-columns.json"),QJsonDocument(evidence).toJson()));
    }

    void markerFieldReference()
    {
        const QDir dir(fixtures);
        for (const auto& key:QStringList{"oblique","obliqueField"}) {
            const auto incoming=inspect(dir.filePath(key+".adm"));
            verify(key+" 双标记定义",incoming.canImport(),incoming.errors.join("、"));
            if (!incoming.canImport()) continue;
            const auto& doc=incoming.document;
            const auto inertia=doc.entity("bodies",1)["inertia"].toArray();
            verify(key+" 惯性积、质量和质心",inertia.size()==6 && doc.entity("bodies",1)["mass"]==2 &&
                doc.entity("bodies",1)["centerOfMass"].toObject()["z"]==6 &&
                inertia[3]==-10 && inertia[4]==20 && inertia[5]==-30);
            fieldDirections(doc,key=="obliqueField");
            for (int n:{5,10}) {
                RigidResult history;
                const auto run=solve(bench(doc,.01,.0001/n),&history);
                if (!run["ok"].toBool()) {verify(key+" 双端求解",false,run["error"].toString());continue;}
                auto comparison=compareResults(doc,history,dir.filePath(key+".req"));
                const auto file=key+"-"+QString::number(n)+"-errors.json";
                write(output.filePath(file),QJsonDocument(comparison.report()).toJson());
                int wrench=0,position=0;
                double worst=0.,displacement=0.;
                for (const auto& c:comparison.signalsList) {
                    if (c.reference.size()!=101) continue;
                    if (c.request==1 || c.request==2) {
                        ++wrench;worst=std::max(worst,c.relativeRms);
                    } else if (c.request==3) {
                        ++position;displacement=std::max(displacement,c.relativeRms);
                    }
                }
                const auto reason=QStringLiteral("两端 %1 分量，最大归一化均方根 %2%，位置 %3%，%4")
                    .arg(wrench).arg(worst*100).arg(displacement*100).arg(comparison.errors.join("、"));
                verify(key+" 对照 101 帧的双端六分力和质心轨迹",comparison.errors.isEmpty() && comparison.compared()==15 &&
                    wrench==12 && position==3 && worst>0. && worst<.005 && displacement<.002,reason);
            }
        }
    }

    void appliedLoadReference()
    {
        const QDir dir(fixtures);
        for (const auto& key:QStringList{"sixLoad","vectorInput","momentInput","loadMotion"}) {
            const auto preview=inspect(dir.filePath(key+".adm"));
            const auto data=preview.document.collection("markerLoads");
            verify(key+" 单一载荷与浮动反作用端",preview.canImport() && data.size()==1 &&
                   preview.document.collection("vectorForces").isEmpty(),preview.errors.join("、"));
            if (!preview.canImport() || data.isEmpty()) continue;
            RigidResult history;
            const auto run=solve(bench(preview.document,.01,.00001),&history);
            const auto report=compareResults(preview.document,history,dir.filePath(key+".req"));
            const auto file=key+"-errors.json";
            write(output.filePath(file),QJsonDocument(report.report()).toJson());
            int columns=0;
            double maximum=0.,maxForce=0.,maxTorque=0.,maxPosition=0.;
            for (const auto& c:report.signalsList) {
                if (c.reference.size()!=101) continue;
                ++columns;
                if (c.request==3) maxPosition=std::max(maxPosition,c.maxDeviation);
                else if (c.slot<5) maxForce=std::max(maxForce,c.maxDeviation);
                else maxTorque=std::max(maxTorque,c.maxDeviation);
                if (c.relativeRms>=0.) maximum=std::max(maximum,c.relativeRms);
            }
            const auto status=QStringLiteral("最大位置差 %1 mm，最大力差 %2 N，力矩差 %3 N·mm。%4")
                .arg(maxPosition).arg(maxForce).arg(maxTorque).arg(run["error"].toString()+report.errors.join("、"));
            verify(key+" 作用端、浮动端及质心共 15 列",run["ok"].toBool() && report.compared()==15 &&
                report.localFrames==1001 && report.localStride==10 && columns==15 &&
                maxPosition<.0001 && maxForce<.0001 && maxTorque<.0001 && maximum<.002,status);
            if (key=="loadMotion") {
                const auto functions=data.first().toObject()["components"].toArray();
                bool power=false;
                for (const auto& c:history.channels)
                    if (c.sourceType=="markerLoads" && c.variable=="Power" && c.values.size()==1001)
                        power=std::abs(c.values.back())>.001;
                verify("位移与速度同时进入力函数，角速度进入力矩函数",power &&
                   functions.first().toObject()["inputs"].toArray().size()==2 &&
                   functions.last().toObject()["inputs"].toArray().first().toObject()["variable"]=="WZ");
            }
        }
        QJsonArray last;
        for (const auto& name:QStringList{"rodLoad.cmd","rodLoadExport.cmd","rodLoadExport.adm"}) {
            const auto current=inspect(dir.filePath(name));
            if (!current.canImport()) {verify(name+" 矢量模型读取",false,current.errors.join("、"));continue;}
            const auto run=solve(bench(current.document,.01,.00001));
            const auto point=run["last"].toArray().at(1).toArray();
            bool same=point.size()==4;
            for (int col=1;col<4 && same && !last.isEmpty();++col)
                same&=std::abs(point.at(col).toDouble()-last.at(col).toDouble())<1.e-8;
            verify(name+" 表达式回填与实际轨迹",run["ok"].toBool() && same && point.at(3).toDouble()>.07);
            last=point;
        }
    }

    void cableOwnership()
    {
        const QDir dir(fixtures);
        Options opt;
        opt.allowCableApproximation=true;
        opt.restorePulleyBodies=true;
        auto readSource=[&](const QString& base) {
            QFile file(dir.filePath(base+".cmd"));
            if (!file.open(QIODevice::ReadOnly)) return QByteArray{};
            return file.readAll().replace("\r\n","\n");
        };
        auto declarations=[](const QByteArray& direct) {
            QByteArray lines;
            for (const auto& line:direct.split('\n'))
                if (line.trimmed().startsWith("amachinery cab ")) lines+=line+'\n';
            return lines;
        };
        const auto path=output.filePath("mixed-cable.cmd");
        for (const auto& name:QStringList{"movingPulley","sidePulley","hoistOne","hoistTwo","winchStart","winchCycle"}) {
            const auto direct=readSource(name),pack=readSource(name+"Export");
            const auto data=declarations(direct);
            const int at=pack.indexOf("ude create instance");
            const auto only=inspect(dir.filePath(name+"Export.cmd"),opt);
            if (at<0 || data.isEmpty() || !only.canImport()) {verify(name+" 两种绳路原件",false);continue;}
            for (const auto& both:{pack+'\n'+data,pack.left(at)+data+pack.mid(at)}) {
                if (!write(path,both)) {verify("双来源临时副本",false);return;}
                const auto pair=inspect(path,opt);
                const auto& doc=pair.document;
                int sources=0,links=0;
                for (const auto& row:pair.records) if (row.type=="CAB_ROUTE" && row.targets.contains("pulleyCables/0")) ++sources;
                for (const auto& v:doc.root.value("modelMigration").toObject()["bindings"].toArray())
                    if (v.toObject()["kind"]=="CAB_ROUTE") ++links;
                const bool one=pair.canImport() && pair.cableRoutes.size()==1 && sources==2 && links==1 &&
                    doc.collection("pulleyCables").size()==1 && doc.root.value("motionData")==only.document.root.value("motionData");
                verify(name+" 双来源共用一套轮体、连接、传力和收放",one,pair.errors.join("、"));
                if (!one) continue;
                const auto applied=reviseModel(doc,pair);
                const auto actual=solve(bench(doc,.0002,.000002)),expected=solve(bench(only.document,.0002,.000002));
                const bool equal=actual["ok"].toBool() && expected["ok"].toBool() &&
                    actual["frames"].toInt()==101 && actual["channels"]==expected["channels"] &&
                    actual["last"]==expected["last"];
                verify(name+" 重复更新无重复施力，逐通道和运动与单独组件一致",
                    equal && applied.ready() && applied.document.root==doc.root,actual["error"].toString());
            }
        }
        const auto direct=readSource("movingPulley"),pack=readSource("movingPulleyExport"),data=declarations(direct);
        const auto both=pack+'\n'+data;
        verify("两种定义并存也须确认折算",write(path,both) && !inspect(path).canImport());
        const auto changed=[&](QByteArray ext,const QString& label) {
            const auto file=pack+'\n'+ext;
            if (!write(path,file)) {verify("来源故障写入",false);return;}
            const auto p=inspect(path,opt);
            verify(label+" 双来源冲突不能提交",file!=both && !p.canImport() && p.document.root.isEmpty());
        };
        changed(QByteArray(data).replace("pre=100","pre=200"),"预紧");
        changed(QByteArray(data).replace("you=200000","you=400000"),"弹性模量");
        changed(QByteArray(data).replace("dia=50","dia=52"),"轮径");
        changed(QByteArray(data).replace("for=sim","for=dis"),"离散绳");
        changed(QByteArray(data).replace("ground.end_mount","ground.terminal"),"绳端");
        changed(QByteArray(data).replace("carriage.cm",".other.carriage.cm"),"跨模型");
        changed(data.left(data.indexOf("amachinery cab anc par")),"不完整参数");
        changed(data+data,"同名重复创建");
        auto extra=QByteArray(data).replace("hoistLine","second").replace("ins=line ","ins=otherline ")
            .replace("ins=groove ","ins=groove2 ").replace("pro=groove ","pro=groove2 ")
            .replace("ins=fixed ","ins=fix2 ").replace("ins=load ","ins=end2 ")
            .replace("beg=fixed ","beg=fix2 ").replace("end=load ","end=end2 ")
            .replace("ins=idler ","ins=wheel2 ").replace("tra=idler ","tra=wheel2 ");
        const QByteArray action="force create direct single_component_force single_component_force_name=.hoist.hoistLine.line._Egf_1_ "
            "i_marker_name=.hoist.carriage.cm j_marker_name=.hoist.ground.terminal action_only=off "
            "type_of_freedom=translational function=\"1\"\n";
        const QByteArray marks="defaults coordinate_system default_coordinate_system=.hoist.ground\n"
            "marker create marker_name=.hoist.ground.terminalB location=-25,180,40 orientation=0d,0d,0d\n"
            "marker create marker_name=.hoist.ground.end_mountB location=25,180,40 orientation=0d,0d,0d\n"
            "defaults coordinate_system default_coordinate_system=.hoist.carriage\n"
            "marker create marker_name=.hoist.carriage.cmB location=0,0,40 orientation=0d,0d,0d\n";
        const auto shifted=QByteArray(extra).replace("ref=ground.terminal","ref=ground.terminalB")
            .replace("ref=ground.end_mount","ref=ground.end_mountB").replace("ref=carriage.cm","ref=carriage.cmB");
        const auto block=[&](const QByteArray& second,const QString& reason) {
            if (!write(path,direct+'\n'+second)) {verify("重叠绳路副本",false);return;}
            const auto p=inspect(path,opt);
            bool explicitReason=false;
            for (const auto& row:p.records) explicitReason|=row.level==Level::Blocked && row.notes.join("、").contains(reason);
            verify("重复传力已阻止并定位"+reason,!p.canImport() && explicitReason);
        };
        block(extra,"切点重合");
        block(QByteArray(extra).replace("beg=fix2","beg=end2").replace("end=end2","end=fix2").replace("fli=off","fli=on"),"切点重合");
        block(QByteArray(marks).replace(",40 orientation",",0 orientation")+shifted,"切点重合");
        block(action,"独立展开");
        if (!write(path,direct+'\n'+marks+shifted)) {verify("双绳副本",false);return;}
        const auto parallel=inspect(path,opt);
        verify("相隔 40 mm 的独立绳路分别保留",parallel.canImport() && parallel.cableRoutes.size()==2 &&
            parallel.document.collection("pulleyCables").size()==2 && parallel.document.collection("bodies").size()==4);
        write(output.filePath("independent-routes.json"),QJsonDocument(parallel.report()).toJson());
    }

    void mechanics()
    {
        const QDir dir(fixtures);
        auto run=[&](const QString& name,Options opts={},double duration=.01,double dt=.0001) {
            const auto preview=inspect(dir.filePath(name),opts);
            if (!preview.canImport()) {
                verify(name+" 预检",false,preview.errors.join("、"));
                return QJsonObject{};
            }
            const auto result=solve(bench(preview.document,duration,dt));
            verify(name+" 求解",result["ok"].toBool(),result["error"].toString());
            write(output.filePath(name+".json"),QJsonDocument(result).toJson());
            return result;
        };
        const auto pos=[](const QJsonObject& result,int axis) {
            for (const auto& item:result.value("last").toArray()) {
                auto body=item.toArray();
                if (body.at(0).toInt(-1)==1) return body.at(axis+1).toDouble();
            }
            return 1.e50;
        };
        const auto channel=[](const QJsonObject& result,const QString& group,const QString& type,
                              const QString& at,int component=0,int id=0) {
            for (const auto& v:result["channels"].toArray()) {
                auto c=v.toObject();
                if (c["type"]==group && c["name"]==type && c["id"]==id) return c[at].toArray().at(component).toDouble(1.e50);
            }
            return 1.e50;
        };
        const auto both=run("axial.adm"),one=run("axialOnly.adm"),time=run("timeForce.adm");
        verify("正两点力沿连线推开",std::abs(pos(both,0)-100.1)<.00035 && std::abs(pos(both,2))<1.e-9);
        verify("单向力只沿参考轴",std::abs(pos(one,2)-.1)<.00035 && std::abs(pos(one,0)-100.)<1.e-9);
        verify("三次渐升载荷的一次和二次积分",std::abs(pos(time,2)-.0575)<.00025);
        const auto smoothLoad=run("smoothForce.adm");
        // 五次平滑段的一阶矩为 5/14，恒载段再积分。对照 2 kg 质量的末位移和速度。
        verify("五次平滑曲线位置和末速",std::abs(pos(smoothLoad,2)-.057142857142857)<.00028 &&
            std::abs(channel(smoothLoad,"bodies","Velocity","end",2,1)-15.)<.04);
        const auto velocity=run("velocity.adm");
        verify("初速轴向与绕点偏置",std::abs(channel(velocity,"bodies","Velocity","start",1,1)-210.)<1.e-7 &&
            std::abs(pos(velocity,1)-2.1)<1.e-7 && std::abs(pos(velocity,0)-100)<1.e-7);
        const auto vin=inspect(dir.filePath("velocity.adm"));
        if (vin.canImport()) {
            RigidResult measured;
            const auto state=solve(bench(vin.document,.01,.001),&measured);
            auto comparison=compareResults(vin.document,measured,dir.filePath("velocity.req"));
            write(output.filePath("velocity-errors.json"),QJsonDocument(comparison.report()).toJson());
            int count=0;
            for (const auto& signal:comparison.signalsList)
                if (signal.slot==3 && signal.maxDeviation<1.e-7 && signal.reference.size()==11) ++count;
            verify("位置及速度对照源端 11 帧",state["ok"].toBool() && count==2,comparison.errors.join("、"));
        }
        auto torque=run("twist.adm");
        const double omega=channel(torque,"bodies","AngularVelocity","end",2,1);
        verify("正扭矩的右手旋转方向",std::abs(omega-180./std::acos(-1.))<.05,QString::number(omega));
        const auto linear=run("constantDrive.adm"),smooth=run("stepDrive.adm");
        verify("平移驱动方向与单位",std::abs(pos(linear,2)-1.)<1.e-6 && std::abs(pos(smooth,2)-5.)<1.e-5);
        const auto cycle=run("cycle.adm",{},1.,.001);
        verify("回转一周及中点",std::abs(pos(cycle,0)-100.)<.01 && std::abs(pos(cycle,1))<.01 &&
            std::abs(channel(cycle,"bodies","Position","center",0,1)+100.)<.01);
        const auto bush=run("bushing.adm");
        const double expected=-.1962*(1-std::cos(std::sqrt(50000.)*.01));
        const auto action=channel(bush,"vectorForces","ForceI","end",2);
        const auto reaction=channel(bush,"vectorForces","ForceJ","end",2);
        verify("衬套静刚度、频率与两端平衡",std::abs(pos(bush,2)-expected)<.006 &&
            std::abs(action+100.*pos(bush,2))<1.e-6 && std::abs(action+reaction)<1.e-7,
            QString("y %1 mm，I %2 N，J %3 N").arg(pos(bush,2)).arg(action).arg(reaction));
        const auto separate=run("separated.cmd");
        verify("分离球体不会因直径误读而接触",std::abs(pos(separate,2)-59.9)<1.e-7 &&
            std::abs(channel(separate,"contacts","NormalForce","start"))<1.e-9);
        const auto contact=run("impact.cmd");
        const auto normal=channel(contact,"contacts","NormalForce","start");
        verify("两球初始压入及脱离",pos(contact,2)>60. &&
            std::abs(normal-1000.*std::pow(.1,1.5))<.02 &&
            std::abs(channel(contact,"contacts","Penetration","start")-.1)<.0001 &&
            std::abs(channel(contact,"contacts","NormalForce","end"))<1.e-8,QString::number(normal,'g',12));
        const auto tension=run("unilateral.adm");
        verify("只拉绳指向定端",pos(tension,0)<99.8 && pos(tension,0)>98.);
        const auto preview=inspect(dir.filePath("pulley.cmd"));
        verify("简化模型须明确同意折算",!preview.canImport() && preview.cableRoutes.size()==1);
        Options allow;allow.allowCableApproximation=true;allow.restorePulleyBodies=false;
        const auto rope=run("pulley.cmd",allow);
        const double length=2*std::sqrt(160.*160.-24.*24.)+48.*std::asin(24./160.);
        const auto force=channel(rope,"pulleyCables","MaxTension","start");
        verify("初始直段与圆弧解析长度",std::abs(length-channel(rope,"pulleyCables","TotalLength","start"))<1.e-6);
        verify("初始预紧和松弛",std::abs(force-100.)<.01 &&
            std::abs(channel(rope,"pulleyCables","MaxTension","end"))<1.e-7,QString::number(force));
        double sum=0;
        for (int i=0;i<3;++i)
            sum+=std::abs(channel(rope,"pulleyCables","AnchorForceI","start",i)+
                channel(rope,"pulleyCables","AnchorForceJ","start",i)+
                channel(rope,"pulleyCables","PulleyReaction_1","start",i));
        verify("轮端、锚点力闭合",sum<1.e-6,QString::number(sum,'g',12));
        const auto single=run("hoistOne.cmd",allow),doubled=run("hoistTwo.cmd",allow);
        const auto loadCheck=[&](const QJsonObject& result,double expected,int strands) {
            for (const auto* when:{"start","center","end"}) {
                const double span=channel(result,"pulleyCables","MaxTension",when);
                const double opposite=channel(result,"pulleyCables","MinTension",when);
                const double support=channel(result,"pulleyCables","PulleyReaction_1",when,1);
                if (std::abs(span-expected)>.001 || std::abs(opposite-expected)>.001 ||
                    std::abs(support-2.*span*(strands==1?-1.:1.))>.002 ||
                    std::abs(channel(result,"pulleyCables","WrapAngle_1",when)-180)>.0001) return false;
            }
            return true;
        };
        verify("固定滑轮单股悬挂 200 kg",loadCheck(single,1961.33,1));
        verify("动滑轮双股悬挂 200 kg",loadCheck(doubled,980.665,2));
        Options rollers=allow;
        rollers.restorePulleyBodies=true;
        const double weight=9.80665*.088951060208;
        const auto journal=run("hoistOneExport.cmd",rollers);
        const auto carrier=run("hoistTwoExport.cmd",rollers);
        verify("固定滑轮不把轮重计入悬挂质量",loadCheck(journal,1961.33,1));
        verify("双股共同承担载荷与轮重",loadCheck(carrier,(1961.33+weight)*.5,2));
        // 同一吊重装配在源端先做静力再做 10 ms 仿真。比较两个方向的位姿和张力。
        verify("固定轮静平衡对照",std::abs(pos(journal,1)+1.06983)<1.06983*.0005 &&
            std::abs(channel(journal,"pulleyCables","MaxTension","end")-1961.33)<.002);
        verify("移动轮静平衡对照",std::abs(pos(carrier,1)+.252818)<.252818*.0005 &&
            std::abs(channel(carrier,"pulleyCables","MaxTension","end")-981.102)<.002);
        const auto full=inspect(dir.filePath("hoistTwoExport.cmd"),rollers);
        const auto wheel=full.document.entity("bodies",2);
        verify("显式质量惯量只恢复一次",full.canImport() && full.document.collection("bodies").size()==3 &&
            full.document.collection("joints").size()==2 && std::abs(wheel["mass"].toDouble()-.088951060208)<1.e-10 &&
            std::abs(wheel["inertia"].toArray().at(2).toDouble()-22.8755029488)<1.e-7);
        for (auto name:{"threeGuides","sidePulley"}) {
            const QString file=QString::fromLatin1(name);
            const auto record=inspect(dir.filePath(file+".cmd"),rollers);
            const auto exported=inspect(dir.filePath(file+"Export.cmd"),rollers);
            const auto path=record.document.entity("pulleyCables",0);
            const auto restored=exported.document.entity("pulleyCables",0);
            verify(file+" 专业实例不重复旋转、偏移",record.canImport() && exported.canImport() &&
                path["pulleys"]==restored["pulleys"] && path["localI"]==restored["localI"] && path["localJ"]==restored["localJ"]);
        }
        for (const auto& file:QStringList{"threeGuides.cmd","fourGuides.cmd","sidePulley.cmd"}) {
            auto result=run(file,allow,.0001,.00001);
            const QVector<double> arcs=file=="threeGuides.cmd"?QVector<double>{214.5374931,33.5495359,25.0834439}:
                file=="fourGuides.cmd"?QVector<double>{88.9994571,125.5380360,33.5495359,25.0834439}:
                QVector<double>{179.3636226};
            for (int i=0;i<arcs.size();++i) {
                const auto angle=channel(result,"pulleyCables","WrapAngle_"+QString::number(i+1),"start");
                verify(file+" 逐轮核对初始包角 "+QString::number(i+1),std::abs(angle-arcs[i])<1.e-5,QString::number(angle,'g',10));
            }
        }
        ropeReference();
        cableOwnership();
        QFile src(dir.filePath("pulley.cmd"));
        if (!src.open(QIODevice::ReadOnly)) {verify("绳路原件",false);return;}
        const auto original=src.readAll();
        const QString alternate=output.filePath("alternate.cmd");
        for (const auto& broken:QList<QByteArray>{QByteArray(original).replace("for=sim","for=dis"),
             QByteArray(original).replace("tra=idler","tra=missing"),QByteArray(original).replace("pro=groove","pro=absent"),
             QByteArray(original).replace("len=(NONE)","len=winch"),QByteArray(original).replace("dia=50","dia=0")}) {
            write(alternate,broken);
            auto rejected=inspect(alternate,allow);
            verify("未满足的绳路条件阻断提交",broken!=original && !rejected.canImport() && !rejected.cableRoutes.isEmpty());
        }
        write(alternate,QByteArray(original).replace("pre=100","pre=250"));
        const auto adjusted=inspect(alternate,allow);
        if (adjusted.canImport()) {
            const auto check=solve(bench(adjusted.document,.01,.0001));
            verify("预紧力修改并复算",check["ok"].toBool() &&
                std::abs(channel(check,"pulleyCables","MaxTension","start")-250.)<.01);
        } else verify("预紧力修改并复算",false);
        for (const auto& invalid:QList<QByteArray>{{},"file command read file_name=alternate.cmd\n",
              "file command read file_name=../unrelated.cmd\n","model create model_name=empty &\n"}) {
            write(alternate,invalid);
            verify("空文件、循环、越界引用和断行受控",!inspect(alternate).canImport());
        }
        verify("错误扩展名",!inspect(output.filePath("progress.txt")).canImport());
    }
    void captureModel(const QString& name)
    {
        auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
        auto* surface=vm?vm->getPreRenderWidget():nullptr;
        auto* gl=surface?qobject_cast<QOpenGLWidget*>(surface->getOsgWidget()):nullptr;
        if (!gl) {verify(name+" 渲染窗口",false);return;}
        surface->updatePaint();gl->update();
        QEventLoop loop;
        QTimer::singleShot(250,&loop,&QEventLoop::quit);
        loop.exec();
        const auto pixels=MxMotionViewport::opaqueFrame(gl->grabFramebuffer());
        verify(name+" 三维实体",!pixels.isNull() && pixels.save(output.filePath(name+"-cad.png")));
        if (name=="modal" || name=="modal-open" || name=="modal-redo") {
            // 排除左下角坐标系和边栏，单独检查中部是否有足够多的模型像素。
            const int w=pixels.width(),h=pixels.height();
            const auto bg=pixels.pixelColor(0,0);
            int count=0;
            for (int y=h*15/100;y<h*85/100;++y) for (int x=w*17/100;x<w*83/100;++x) {
                const auto c=pixels.pixelColor(x,y);
                if (std::abs(c.red()-bg.red())+std::abs(c.green()-bg.green())+
                    std::abs(c.blue()-bg.blue())>35) ++count;
            }
            verify(name+" 模态网格可见",count>0.005*w*h,QString::number(count)+" 像素");
        }
    }
    static bool click(QPushButton* button)
    {
        if (!button || !button->isVisible() || !button->isEnabled() || button->height()<18) return false;
        const QPoint center=button->rect().center();
        const QPoint p=button->mapToGlobal(center);
        QMouseEvent down(QEvent::MouseButtonPress,center,p,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        QMouseEvent up(QEvent::MouseButtonRelease,center,p,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(button,&down);
        QApplication::sendEvent(button,&up);
        return down.isAccepted() && up.isAccepted();
    }
    bool dialog(QWidget* parent,const QString& path,bool accept,bool blocked,const QString& label,bool repeat=false)
    {
        int step=0;
        bool clicked=false;
        QTimer timer;
        QElapsedTimer watch;
        watch.start();
        QObject::connect(&timer,&QTimer::timeout,&timer,[&] {
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            if (watch.elapsed()>45000) {
                dialog->reject();return;
            }
            if (dialog->objectName()!="mxExternalModel") return;
            auto* apply=dialog->findChild<QPushButton*>("mxMigrationAccept");
            auto* report=dialog->findChild<QPushButton*>("mxMigrationReport");
            auto* cancel=dialog->findChild<QPushButton*>("mxMigrationCancel");
            auto* table=dialog->findChild<QTableView*>("mxMigrationTable");
            auto* summary=dialog->findChild<QLabel*>("mxMigrationSummary");
            if (!report || !report->isEnabled() || !apply || !cancel || !table || !summary) return;
            if (step==0 && label=="source-units") {
                auto* choices=dialog->findChild<QComboBox*>("mxMigrationUnits");
                if (!choices || !choices->isVisible()) return;
                const auto n=choices->findData("MMKS");
                if (choices->currentIndex()==0) {
                    verify("单位待确认时不允许提交，仅列出系数匹配的选项",n>0 && choices->findData("MKS")==-1 &&
                           !apply->isEnabled() && dialog->grab().save(output.filePath("source-units-before.png")));
                    if (n<0) {dialog->reject();return;}
                    choices->setCurrentIndex(n);
                    return;
                }
            }
            if (step==0) {
                ++step;
                verify(label+" 检查状态",table->model()->rowCount()>0 && apply->isEnabled()!=blocked,summary->text());
                verify(label+" 常规布局",dialog->grab().save(output.filePath(label+"-normal.png")) &&
                    dialog->width()<=1000 && dialog->rect().contains(apply->mapTo(dialog,apply->rect().center())));
                dialog->resize(680,465);
                return;
            }
            if (step==1) {
                ++step;
                verify(label+" 窄窗布局",dialog->grab().save(output.filePath(label+"-narrow.png")) &&
                    dialog->width()<=700 && dialog->height()<=490 && table->height()>=72 &&
                    dialog->rect().contains(report->mapTo(dialog,report->rect().center())));
                if (label=="modal") {
                    auto* show=dialog->findChild<QPushButton*>("mxImpactAction");
                    auto* rows=table->model();
                    bool picked=false;
                    for (int i=0;i<rows->rowCount();++i) if (rows->index(i,1).data().toString().startsWith("柔性体")) {
                        table->selectRow(i);picked=true;break;
                    }
                    bool checked=false;
                    QObject timeout;
                    QTimer::singleShot(180,&timeout,[&]{
                        auto* child=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                        if (!child || child->objectName()!="mxMigrationImpact") return;
                        auto* list=child->findChild<QTableView*>("mxImpactTable");
                        auto* filter=child->findChild<QComboBox*>();
                        if (list && filter && list->model()->rowCount()>=7 && child->width()<=700 &&
                            child->grab().save(output.filePath("modal-impact.png"))) {
                            filter->setCurrentIndex(2);
                            checked=list->model()->rowCount()>=3;
                        }
                        child->reject();
                    });
                    verify("窄窗检查柔性体到约束及输出请求的引用",picked && click(show) && checked);
                }
                auto* button=accept?apply:cancel;
                clicked=click(button);
                if (!clicked) dialog->reject();
                return;
            }
            if (repeat && step==2 && summary->text().contains("已导入当前工程")) {
                ++step;
                verify("同源再次导入不覆盖本地编辑",click(cancel));
                return;
            }
            if (step>=2 && apply->isEnabled() && !repeat) {
                verify(label+" 写入未完成",false,summary->text());
                dialog->reject();
            }
        });
        timer.start(45);
        const bool result=importExternalModel(parent,path);
        timer.stop();
        verify(label+" 按钮",clicked && step>1 && (!repeat || step==3) && (result==(accept && !repeat)));
        return result;
    }

    void referenceResults(const NativeMotionInput& input,const RigidResult& result,const QString& tag,bool negatives=false)
    {
        const auto ref=QDir(fixtures).filePath(tag+".req");
        auto report=compareResults(input.document,result,ref);
        write(output.filePath(tag+"-errors.json"),QJsonDocument(report.report()).toJson());
        QString reason;
        verify(tag+" 结果映射与原始采样",report.errors.isEmpty() && report.hasReference &&
            report.compared()==13 && report.seconds.size()==1001 && report.complete,report.errors.join("、"));
        if (!report.errors.isEmpty() || report.compared()!=13) return;
        double maxPos=0.,maxForce=0.,motor=-1.,axial=0.;
        for (const auto& ch:report.signalsList) {
            if (ch.request==1 || ch.request==2) maxPos=std::max(maxPos,ch.maxDeviation);
            if (ch.request==3 && (ch.slot==2 || ch.slot==3)) maxForce=std::max(maxForce,ch.relativeRms);
            if (ch.request==4 && ch.slot==2) motor=ch.relativeRms;
            if (ch.request==3 && ch.slot==4) axial=ch.maxDeviation;
            // 逐列核对原反力。按日志重新分配的结果单独验收，不能覆盖原值。
            if (ch.request==3 || ch.request==4) {
                if (ch.request==3 && ch.slot>=6 && ch.referenceRms<1.e-7) {
                    if (ch.maxDeviation>=.001)
                        absoluteDifference(tag,ch.label,ch.maxDeviation,.001,"N·mm",tag+"-errors.json");
                } else if (ch.relativeRms>=.005)
                    difference(tag,ch.label,ch.relativeRms,.005,tag+"-errors.json");
            }
        }
        verify(tag+" 闭环平面轨迹与平面内承力",maxPos<.00051 && maxForce>0 && maxForce<.005 &&
               motor>0 && motor<.005,
               QString("最大位置差 %1 mm，平面力归一化均方根 %2%，驱动力矩 %3%，另列轴向力最大差 %4 N")
                   .arg(maxPos).arg(maxForce*100).arg(motor*100).arg(axial));
        const auto releases=QDir(fixtures).filePath(tag+".msg");
        const auto balanced=compareResults(input.document,result,ref,releases);
        write(output.filePath(tag+"-balance.json"),QJsonDocument(balanced.report()).toJson());
        const auto& balance=balanced.releaseReport;
        const bool supported=balanced.errors.isEmpty() && balanced.compared()==13 &&
            balance["released"].toArray().size()==3 && balance["frames"]==1001;
        verify(tag+" 按求解日志分配",supported,balanced.errors.join("、"));
        if (supported) {
            int corrected=0;
            double errForce=0.,errMoment=0.,nearZero=0.;
            bool continuous=true;
            for (int k=0;k<balanced.signalsList.size();++k) {
                const auto& ch=balanced.signalsList[k];
                const auto& raw=report.signalsList[k];
                if (ch.request==3) {
                    ++corrected;
                    continuous&=ch.original==raw.values && ch.originalRelative==raw.relativeRms;
                    if (ch.slot<=4) errForce=std::max(errForce,ch.relativeRms);
                    else if (ch.referenceRms<1.e-7) nearZero=std::max(nearZero,ch.maxDeviation);
                    else errMoment=std::max(errMoment,ch.relativeRms);
                } else continuous&=ch.values==raw.values && ch.original.isEmpty();
            }
            verify(tag+" 运动体附加合力与力矩为零",balance["maxForceResidualN"].toDouble(1.)<1.e-8 &&
               balance["maxMomentResidualNmm"].toDouble(1.)<1.e-6 && balance["maxReleaseResidualNmm"].toDouble(1.)<1.e-6);
            verify(tag+" 反力按方程复核，保留原值",continuous && corrected==6 && errForce>0 && errForce<.005 &&
               errMoment>0 && errMoment<.005 && nearZero<.001,
               QString("力 %1%，弯矩 %2%，近零转矩最大绝对差 %3 N·mm").arg(errForce*100).arg(errMoment*100).arg(nearZero));
            verify(tag+" 导出原始复算与重分配两套数值",balanced.saveCsv(output.filePath(tag+"-balance.csv"),reason)
                 && !balanced.saveCsv(releases,reason));
            if (negatives) {
                QFile log(releases);
                if (log.open(QIODevice::ReadOnly)) {
                    const auto records=log.readAll();
                    // 只用文件中明示的关节名。纯序号、重复名称和错名应拒绝按照日志分配。
                QFile adm(QDir(fixtures).filePath("linkage.adm"));
                if (adm.open(QIODevice::ReadOnly)) {
                    auto bytes=adm.readAll();
                    auto path=output.filePath("旋转副名称.adm");
                    const auto namedInput=[&](const QByteArray& text) {
                        return write(path,text)?inspect(path):Preview{};
                    };
                    const auto raw=namedInput(bytes);
                    int n=0;
                    for (const auto* name:{"input","wrist","knuckle","output"}) {
                        const auto id="JOINT/"+QByteArray::number(++n)+"\n";
                        bytes.replace("\r\n","\n");
                        bytes.replace(id,"! adams_view_name='"+QByteArray(name)+"'\n"+id);
                    }
                    const auto named=namedInput(bytes);
                    const auto ambiguous=namedInput(QByteArray(bytes).replace("'wrist'","'output'"));
                    RigidResult frames;
                    const auto outcome=named.canImport()?solve(bench(named.document,1.,.001),&frames):QJsonObject{};
                    const auto checked=compareResults(named.document,frames,ref,releases);
                    verify("保留求解文件中的关节名并复核原始反力",outcome.value("ok").toBool() &&
                           checked.errors.isEmpty() && checked.compared()==13 &&
                           checked.releaseReport.value("released").toArray().size()==3,checked.errors.join("、"));
                    verify("序号或重名不能代替明确的原始关节名",raw.canImport() && ambiguous.canImport() &&
                           !compareResults(raw.document,frames,ref,releases).errors.isEmpty() &&
                           !compareResults(ambiguous.document,frames,ref,releases).errors.isEmpty());
                } else verify("读取转动关节测试输入",false);
                const auto bad=output.filePath("invalid.msg");
                    for (auto payload:{records+records,records.left(records.lastIndexOf(" - ")),
                            QByteArray(records).replace("model.input","model.absent"),
                            QByteArray(records).replace("Zi.Xj","Xi.Xj")}) {
                        verify("停用记录重复、缺项、错名或类型不符均阻止分配",write(bad,payload) &&
                            !compareResults(input.document,result,ref,bad).errors.isEmpty());
                    }
                } else verify("读取方程日志",false);
            }
        }
        const auto comparedFile=output.filePath(tag+"-comparison.csv");
        verify(tag+" 导出参考及差值",report.saveCsv(comparedFile,reason) && !report.saveCsv(ref,reason));
        if (!negatives) return;
        auto local=compareResults(input.document,result);
        const auto file=output.filePath("measured.csv");
        if (!local.saveCsv(file,reason)) {verify("数据导出",false,reason);return;}
        const auto exact=compareResults(input.document,result,file);
        bool identical=exact.compared()==13 && exact.errors.isEmpty();
        for (const auto& signal:exact.signalsList) identical=identical && signal.maxDeviation<1.e-9;
        verify("导出数据按列和单位读回",identical,exact.errors.join("、"));
        auto src=QFile(ref);
        if (!src.open(QIODevice::ReadOnly)) {verify("参考数据原件",false);return;}
        auto bytes=src.readAll();
        const auto alt=output.filePath("truncated.req");
        verify("截断与单位冲突不能给出一致结论",write(alt,bytes.left(bytes.size()-119)) &&
            !compareResults(input.document,result,alt).errors.isEmpty() &&
            write(alt,QByteArray(bytes).replace("MMKGS_N_RACA","INLBS_LBF_US")) &&
            !compareResults(input.document,result,alt).errors.isEmpty());
        QFile csv(file);
        if (!csv.open(QIODevice::ReadOnly)) {verify("本地数据读取",false);return;}
        bytes=csv.readAll();
        const auto invalid=output.filePath("bad.csv");
        const int first=bytes.indexOf('\n')+1;
        const int pos=bytes.indexOf(',',first)+1;
        auto absent=bytes;
        absent.remove(pos,absent.indexOf(',',pos)-pos);
        verify("缺测不补零",write(invalid,absent) && !compareResults(input.document,result,invalid).errors.isEmpty());
        bytes.replace("[N]","[kN]");
        write(invalid,bytes);
        auto mixed=compareResults(input.document,result,invalid);
        verify("部分单位冲突逐列隔离",mixed.compared()==10 && mixed.differences.size()>=3);
    }
    void transmissionChecks()
    {
        const QDir dir(fixtures);
        const QStringList examples{"linearPair","returnPair","opposite","sameSpin","feedScrew","leverTransfer","branchDrive"};
        for (const auto& tag:examples) {
            auto imported=inspect(dir.filePath(tag+".acf"));
            if (!imported.canImport()) {
                auto notes=imported.errors;
                for (const auto& e:imported.records) if (e.level==Level::Blocked) notes<<e.notes;
                verify(tag+" 传动预检",false,notes.join("、"));continue;
            }
            const auto& base=imported.document;
            const bool slides=tag=="linearPair" || tag=="returnPair";
            const bool triple=tag=="branchDrive";
            const auto relation=base.entity(slides?"couplings":"coordinateCouplings",0);
            verify(tag+" 一个传动方程且不重复展开绳段",
                   (slides?relation["couplingType"]=="Cable":relation["terms"].toArray().size()==(triple?3:2)) &&
                   base.collection("couplings").size()+base.collection("coordinateCouplings").size()==1 &&
                   base.collection("tensionCables").isEmpty() && base.collection("pulleyCables").isEmpty() &&
                   base.collection("drives").size()==1);
            QString error;
            NativeMotionDocument doc;
            if (!writeNativeMotionDocument(output.filePath(tag+".motion.json"),base,error) ||
                !readNativeMotionDocument(output.filePath(tag+".motion.json"),doc,error)) {
                verify(tag+" 传动重开",false,error);continue;
            }
            const auto repeated=reviseModel(doc,imported);
            verify(tag+" 重开重复更新不产生第二条传动方程",repeated.ready() && repeated.changes.isEmpty() &&
                   repeated.document.root["motionData"]==doc.root["motionData"],repeated.errors.join("、"));
            auto compare=[&](const NativeMotionDocument& input,const QString& label) {
                RigidResult actual;
                const auto summary=solve(bench(input,.3,.001),&actual);
                const auto r=compareResults(input,actual,dir.filePath(tag+".req"));
                write(output.filePath(label+"-source.json"),QJsonDocument(r.report()).toJson());
                double dx=0,dv=0,effort=0,nearZero=0,power=0,analytic=0;
                int energyTerms=0,forceTerms=0,positionTerms=0;
                for (const auto& q:r.signalsList) {
                    if (q.referenceRms<1.e-8) nearZero=std::max(nearZero,q.maxDeviation);
                    else if (q.request==(triple?7:5)) effort=std::max(effort,q.relativeRms);
                    else if (q.request%2==1) dx=std::max(dx,q.maxDeviation);
                    else dv=std::max(dv,q.relativeRms);
                }
                // 输入侧动惯量加上折算的从动侧动惯量。三副用其余两体的动量方程独立求解。
                const double needed=tag=="opposite"?100.:tag=="sameSpin"?400.:tag=="feedScrew"?97.28:
                    tag=="leverTransfer"?0.96+960.*std::pow(std::acos(-1.)/2.,2):tag=="returnPair"?6.72:1.32;
                const bool inputTorque=tag=="opposite" || tag=="sameSpin" || tag=="feedScrew";
                const double accel=inputTorque?40.:480.;
                const double outputAccel=tag=="opposite"?-20.:tag=="sameSpin"?80.:tag=="feedScrew"?480.:
                    tag=="leverTransfer"?240.*std::acos(-1.):triple?120.:0.;
                for (const auto& channel:actual.channels) {
                    if (channel.sourceType=="drives" && channel.variable==(inputTorque?"ActuationTorque":"ActuationForce")) {
                        for (int k=2;k<int(channel.values.size());k+=3)
                            analytic=std::max(analytic,std::abs(channel.values[k]/needed+1.));
                        ++forceTerms;
                    }
                    if (channel.sourceType!="coordinateCouplings") continue;
                    if (channel.variable=="PowerSum") {
                        ++energyTerms;
                        for (auto x:channel.values) power=std::max(power,std::abs(x));
                    }
                    if (channel.variable.startsWith("Travel")) {
                        ++positionTerms;
                        const auto number=channel.variable.right(1).toInt();
                        const double slope=number==1?accel:number==2?outputAccel:-180.;
                        for (int k=0;k<int(channel.values.size());++k) {
                            const double t=k*.001;
                            analytic=std::max(analytic,std::abs(channel.values[k]-.5*slope*t*t));
                        }
                    }
                    if (channel.variable=="Effort2" || channel.variable=="Effort3") {
                        ++forceTerms;
                        const bool rotary=tag=="opposite" || tag=="sameSpin" || tag=="leverTransfer";
                        const double expected=channel.variable=="Effort3"?-.72:outputAccel*(rotary?2.:.003);
                        for (auto f:channel.values) analytic=std::max(analytic,std::abs(f/expected-1.));
                    }
                }
                const auto note=QString("对照 %1 列，位置差 %2 mm，速度 %3%，输入 %4%，近零差 %5，功率 %6 W，解析差 %7 ")
                    .arg(r.compared()).arg(dx).arg(dv*100).arg(effort*100).arg(nearZero).arg(power).arg(analytic);
                verify(label+" 偏轴测点和输入载荷 301 帧",summary["ok"].toBool() && r.complete && r.errors.isEmpty() &&
                       r.compared()==(triple?28:19) && actual.frames.size()==301 && dx<1.e-4 && dv<.002 &&
                       effort<.005 && nearZero<1.e-6,note+r.errors.join("、")+summary["error"].toString());
                verify(label+" 多圈行程、各端广义力与功率平衡",energyTerms==int(!slides) &&
                       forceTerms==(slides?1:triple?3:2) && positionTerms==(slides?0:triple?3:2) &&
                       power<1.e-7 && analytic<.0005,note);
                verify(label+" 传动与参考数据导出",r.saveCsv(output.filePath(label+"-compare.csv"),error),error);
            };
            compare(doc,tag);
            if (tag=="feedScrew" || tag=="leverTransfer" || triple) {
                QStringList variants{tag,tag+"Export"};
                if (tag=="feedScrew") variants<<"feedScrewSplit"<<"feedScrewSplitExport";
                for (const auto& other:variants) {
                    const auto commands=inspect(dir.filePath(other+".cmd"));
                    auto copy=commands.document;
                    bool valid=commands.canImport();
                    if (valid) {
                        auto data=copy.root["motionData"].toObject();
                        auto scenario=copy.entity("scenarios",0);
                        scenario["maxInternalStep"]=.0001;
                        data["scenarios"]=QJsonArray{scenario};
                        copy.root["motionData"]=data;
                    }
                    verify(other+" 建模命令传动关系",valid,commands.errors.join("、"));
                    if (valid) compare(copy,other+"-cmd");
                }
            }
        }
        QFile src(dir.filePath("feedScrew.adm"));
        if (!src.open(QIODevice::ReadOnly)) {verify("读取传动反例",false);return;}
        const auto bytes=src.readAll();
        const QString file=output.filePath("未确认传动.adm");
        for (const auto& pair:QList<QPair<QByteArray,QByteArray>>{
            {"TYPE=R:T","TYPE=R:R"},{"JOINTS=1,2","JOINTS=1,1"},{"-12,1","0,1"},{"-12,1","-12,1,3"},
            {"-12,1","-12,1, FUNCTION=USER(1)"},{"-12,1","-12,1, TYPE_OF_FREEDOM=ROT_TRAN"}}) {
            auto trial=bytes;trial.replace(pair.first,pair.second);
            verify("传动自由度、非法系数或外部关系阻断",trial!=bytes && write(file,trial) && !inspect(file).canImport(),
                   QString::fromLatin1(pair.second));
        }
    }

    void transmissionOffsets()
    {
        const QDir dir(fixtures);
        const QStringList cases{"feedScrewEdited","carrier","cylinderRT","shifted","screwMetric","returnSpin",
                                "angMarker","angDrive","tranDrive","tranPair"};
        for (const auto& tag:cases) {
            const auto p=inspect(dir.filePath(tag+".acf"));
            const double end=tag=="returnSpin"?.6:.3;
            if (!p.canImport()) {verify(tag+" 初态预检",false,p.errors.join("、"));continue;}
            const auto& doc=p.document;
            RigidResult actual;
            const auto summary=solve(bench(doc,end,.001),&actual);
            const auto comp=compareResults(doc,actual,dir.filePath(tag+".req"));
            write(output.filePath(tag+"-source.json"),QJsonDocument(comp.report()).toJson());
            double dp=0,dv=0,load=0,power=0,first=0,zero=0;
            int n=0;
            for (const auto& c:comp.signalsList) {
                if (c.request<5 && c.request%2==1 && c.values.size() && c.reference.size())
                    first=std::max(first,std::abs(c.values.first()-c.reference.first()));
                if (c.referenceRms<1.e-7) zero=std::max(zero,c.maxDeviation);
                else if (c.request>=5) load=std::max(load,c.relativeRms);
                else if (c.request%2==1) dp=std::max(dp,c.relativeRms);
                else dv=std::max(dv,c.relativeRms);
            }
            for (const auto& c:actual.channels) {
                if (c.sourceType!="coordinateCouplings" || c.variable!="PowerSum") continue;
                ++n;
                for (auto x:c.values) power=std::max(power,std::abs(x));
            }
            verify(tag+" 运动参考系、轴向装配偏置和传递功率",summary["ok"].toBool() && comp.complete &&
                   comp.compared()==(tag=="carrier"?20:19) && comp.errors.isEmpty() && n==1 &&
                   comp.seconds.size()==(tag=="returnSpin"?601:301) && first<1.e-4 &&
                   dp<.0005 && dv<.002 && load<.005 && zero<1.e-5 && power<(tag=="carrier"?.002:1.e-7),
                   QString("对照 %1 列，首帧差 %2 mm，位移 %3%，速度 %4%，输入 %5%，近零差 %6，功率和峰值 %7 W ")
                     .arg(comp.compared()).arg(first).arg(dp*100).arg(dv*100).arg(load*100).arg(zero).arg(power)+
                     comp.errors.join("、")+summary["error"].toString());
            if (tag=="carrier") {
                double previous=power;
                for (const auto step:{.00005,.000025}) {
                    auto refined=doc;
                    auto motion=doc.root["motionData"].toObject();
                    auto scenario=doc.entity("scenarios",0);
                    scenario["maxInternalStep"]=step;
                    motion["scenarios"]=QJsonArray{scenario};
                    refined.root["motionData"]=motion;
                    RigidResult result;
                    const auto state=solve(bench(refined,end,.001),&result);
                    double current=0.;
                    for (const auto& c:result.channels)
                        if (c.sourceType=="coordinateCouplings" && c.variable=="PowerSum")
                            for (auto x:c.values) current=std::max(current,std::abs(x));
                    verify("载体旋转时逐级减半内部步长检查功率平衡",state["ok"].toBool() && result.frames.size()==301 &&
                           current<previous*.62 && current>0.,QString("%1 s，%2 W").arg(step).arg(current));
                    previous=current;
                }
            }
        }
    }

    void revisionChecks()
    {
        const QByteArray header="Paired update\nUNITS/\n, FORCE=NEWTON, MASS=KILOGRAM, LENGTH=MILLIMETER, TIME=SECOND\n"
                                "PART/1, GROUND\nMARKER/1, PART=1\nPART/2, MASS=2, CM=2, IP=1000,1000,1000\n";
        const QByteArray point="MARKER/2, PART=2, QP=100,0,0\n",extra="MARKER/4, PART=1, QP=100,0,0\n";
        const QByteArray one="SFORCE/1, TRANSLATION, I=2, J=1, FUNCTION=4\n";
        const QByteArray two="SFORCE/2, TRANSLATION, I=2, J=1, FUNCTION=3\n";
        const QByteArray three="SFORCE/3, TRANSLATION, I=2, J=1, FUNCTION=2\n";
        const QByteArray request="REQUEST/1, D, I=2, J=1, C=Position\nEND\n";
        const auto file=output.filePath("载荷更新.adm");
        auto source=[&](const QByteArray& body) {
            if (!write(file,header+body+request)) {verify("写入临时更新文件",false);return Preview{};}
            return inspect(file);
        };
        const auto start=source(point+one+two);
        const auto swapped=source(point+two+one);
        const auto fresh=source(extra+point+three+QByteArray(one).replace("=4\n","=6\n"));
        const auto removed=source(point+one);
        const auto mixed=source(point+"MARKER/5, PART=1, FLOATING\n"
            "GFORCE/1, I=2, JFLOAT=5, RM=1, FX=\n, 1\\\n, FY=0, FZ=0, TX=\n, 0\\\n, TY=0, TZ=0\n"+one+two);
        verify("增删与重排用的各版模型均可独立预检",start.canImport() && fresh.canImport() && swapped.canImport() &&
               removed.canImport() && mixed.canImport());
        if (!start.canImport() || !fresh.canImport() || !swapped.canImport() || !removed.canImport() || !mixed.canImport()) return;
        const auto& initial=start.document;
        auto local=initial;
        auto data=initial.root["motionData"].toObject();
        auto first=initial.entity("scalarForces",0),second=initial.entity("scalarForces",1),third=first;
        first["name"]="本地设置的牵引力";
        second["magnitude"]=-9.;
        third["id"]=2; third["magnitude"]=-1.;third["name"]="本地附加载荷";
        data["scalarForces"]=QJsonArray{first,second,third};
        local.root["motionData"]=data;
        const auto reordered=reviseModel(local,swapped);
        verify("仅重排两力时保留本地名称、幅值与附加力",reordered.ready() && reordered.changes.isEmpty() &&
               reordered.document.root["motionData"]==data,reordered.errors.join("、")+reordered.changes.join("、"));
        const auto pending=reviseModel(local,fresh);
        const QString deletion="scalarForces/1/remove";
        verify("本地已编辑且来源删除的力必须确认",!pending.ready() && pending.conflicts.size()==1 &&
               pending.conflictDetails.at(0).toObject()["path"]==deletion && local.root["motionData"]==data,
               pending.errors.join("、")+pending.conflicts.join("、"));
        const auto merged=reviseModel(local,fresh,{{deletion,true}});
        const auto& doc=merged.document;
        const auto more=doc.entity("scalarForces",3);
        const auto requestList=doc.root["modelMigration"].toObject()["sourceRequests"].toArray();
        const auto requests=requestList.at(0).toObject()["columns"].toArray();
        verify("更新合并新增、删除、改值并重定向标记点和曲线",merged.ready() && !merged.newGeometry &&
               doc.collection("scalarForces").size()==3 && doc.collection("markers").size()==3 &&
               doc.entity("scalarForces",0)["magnitude"]==-6. && doc.entity("scalarForces",0)["name"]==first["name"] &&
               doc.entity("scalarForces",1).isEmpty() && doc.entity("scalarForces",2)==third &&
               more["magnitude"]==-2. && more["markerIId"]==1 && more["markerJId"]==0 &&
               doc.entity("markers",1)["bodyId"]==1 && requests.at(0).toObject()["sourceId"]==1 &&
               doc.entity("scenarios",0)["curveRequests"].toArray().at(0).toObject()["sourceId"]==1,
               merged.errors.join("、")+merged.conflicts.join("、"));
        if (merged.ready()) {
            QString reason;
            NativeMotionDocument reopened;
            const auto path=output.filePath("载荷更新.motion.json");
            const bool readBack=writeNativeMotionDocument(path,doc,reason) && readNativeMotionDocument(path,reopened,reason);
            const auto twice=reviseModel(reopened,fresh);
            verify("更新保存重开再导入不产生第二份载荷",readBack && twice.ready() && twice.changes.isEmpty() &&
                   twice.document.root==reopened.root,reason+twice.errors.join("、"));
            if (readBack) {
                RigidResult result;
                const auto trace=solve(bench(reopened,.01,.0001),&result);
                const auto values=compareResults(reopened,result);
                double x=0.;
                for (const auto& signal:values.signalsList)
                    if (signal.slot==2 && signal.values.size()==101) x=signal.values.last();
                int loads=0;
                double forceError=0,velocityError=0,accelerationError=0;
                bool checkedSpeed=false,checkedAcc=false;
                for (const auto& channel:result.channels) {
                    if (channel.components!=3 || channel.values.size()!=303) continue;
                    const bool load=channel.sourceType=="scalarForces" && channel.variable=="ForceI";
                    const bool body=channel.sourceType=="bodies" && channel.sourceId==1;
                    if (load) ++loads;
                    for (int k=0;k<=100;++k) {
                        const double value=channel.values[3*k];
                        if (load) forceError=std::max(forceError,std::abs(value-
                            (channel.sourceId==0?6.:channel.sourceId==2?1.:channel.sourceId==3?2.:-1.)));
                        if (body && channel.variable=="Velocity") {
                            velocityError=std::max(velocityError,std::abs(value-.45*k));checkedSpeed=true;
                        }
                        if (body && channel.variable=="Acceleration") {
                            accelerationError=std::max(accelerationError,std::abs(value-4500.));checkedAcc=true;
                        }
                    }
                }
                verify("合并后的三力合计 9 N，2 kg 运动体完成 101 帧",trace["ok"].toBool() &&
                       loads==3 && forceError<1.e-8 && values.errors.isEmpty() && std::abs(x-100.225)<2.e-6,
                       QString::number(x,'g',14)+" mm  "+values.errors.join("、")+trace["error"].toString());
                verify("三力合并的初加速度与逐帧速度",checkedAcc && checkedSpeed &&
                       accelerationError<1.e-5 && velocityError<1.e-7,
                       QString("速度差 %1 mm/s，加速度差 %2 mm/s²").arg(velocityError).arg(accelerationError));
            }
        }
        const auto held=reviseModel(local,removed,{{deletion,false}});
        const auto again=reviseModel(held.document,removed);
        const auto question=reviseModel(again.document,start);
        const auto restore=reviseModel(again.document,start,{{"scalarForces/1/restore",true}});
        const auto keep=reviseModel(again.document,start,{{"scalarForces/1/restore",false}});
        verify("保留被删除的本地力，源端恢复时逐项选择且不重复施力",held.ready() && again.ready() &&
               again.document.root==held.document.root && !question.ready() && question.conflicts.size()==1 &&
               restore.ready() && keep.ready() && restore.document.entity("scalarForces",1)["magnitude"]==-3. &&
               keep.document.entity("scalarForces",1)["magnitude"]==-9. && keep.document.collection("scalarForces").size()==3 &&
               restore.document.collection("scalarForces").size()==3,question.errors.join("、")+restore.errors.join("、"));
        auto missing=local;
        data["scalarForces"]=QJsonArray{third};missing.root["motionData"]=data;
        const auto askMissing=reviseModel(missing,fresh);
        const auto recover=reviseModel(missing,fresh,{{"scalarForces/0/restore",true}});
        verify("本地已删除而来源改值的载荷可以按选择恢复",!askMissing.ready() &&
               askMissing.conflicts.size()==1 && recover.ready() && recover.document.entity("scalarForces",0)["magnitude"]==-6.,
               askMissing.errors.join("、")+recover.errors.join("、"));
        const auto upgrade=reviseModel(initial,mixed);
        const auto downgrade=reviseModel(upgrade.document,start);
        verify("增删整个标记载荷类别，保存所需格式且不降级",upgrade.ready() && downgrade.ready() &&
               upgrade.document.collection("markerLoads").size()==1 && upgrade.document.root["formatVersion"]==2 &&
               downgrade.document.root["formatVersion"]==2 && downgrade.document.collection("markerLoads").isEmpty(),
               upgrade.errors.join("、")+downgrade.errors.join("、"));
        auto ambiguous=fresh;
        auto meta=fresh.document.root["modelMigration"].toObject();
        auto bindings=meta["bindings"].toArray();
        for (int i=0;i<bindings.size();++i) {
            auto row=bindings[i].toObject();
            if (row["kind"]=="SFORCE") {row["source"]="1";bindings[i]=row;}
        }
        meta["bindings"]=bindings;ambiguous.document.root["modelMigration"]=meta;
        const auto conflict=reviseModel(initial,ambiguous);
        verify("重复源身份拒绝覆盖，旧原生工程不自动匹配",!conflict.ready() && !conflict.errors.isEmpty() &&
               !reviseModel(NativeMotionDocument{},fresh).ready());
        const auto param=inspect(QDir(fixtures).filePath("linkage.cmd"));
        const auto changed=recalculateDesign(param.document,{{".linkage.rpm",75.}});
        const auto reread=reviseModel(changed.document,param);
        verify("重新读取同一参数化模型保留本地设计值",changed.canImport() && reread.ready() && reread.changes.isEmpty() &&
               std::abs(reread.document.entity("scenarios",0)["endTime"].toDouble()-0.8)<1.e-10,
               reread.errors.join("、")+reread.changes.join("、"));
    }

    void designModels()
    {
        const auto imported=inspect(QDir(fixtures).filePath("linkage.cmd"));
        verify("参数化四连杆预检",imported.canImport() &&
               imported.document.collection("joints").size()==4 &&
               imported.document.root["modelMigration"].toObject()["designValues"].toArray().size()==4);
        if (!imported.canImport()) return;
        const auto& original=imported.document;
        QString reason;
        const auto file=output.filePath("linkage.motion.json");
        NativeMotionDocument saved;
        if (!writeNativeMotionDocument(file,original,reason) || !readNativeMotionDocument(file,saved,reason)) {
            verify("参数工程保存并重开",false,reason);return;
        }
        auto other=recalculateDesign(saved,{{".linkage.crank_length",54},{".linkage.rpm",75}});
        const auto change=reviseModel(saved,other);
        verify("无源文件重算参数和外形",other.canImport() && change.ready() && change.newGeometry &&
            std::abs(change.document.entity("scenarios",0)["endTime"].toDouble()-.8)<1.e-10 &&
            std::abs(change.document.entity("bodies",1)["centerOfMass"].toObject()["x"].toDouble()-27.)<1.e-9 &&
            std::abs(change.document.entity("bodies",1)["mass"].toDouble()-.1086513589)<1.e-9 &&
            std::abs(change.document.entity("joints",1)["origin"].toObject()["x"].toDouble()-54.)<1.e-9,
            change.errors.join("、")+change.conflicts.join("、"));
        verify("超范围、无效参数、直接改公式均阻断",
            !recalculateDesign(saved,{{".linkage.rpm",9000}}).canImport() &&
            !recalculateDesign(saved,{{".linkage.typing_error",42}}).canImport() &&
            !recalculateDesign(saved,{{".linkage.period",.2}}).canImport());
        QFile cmd(QDir(fixtures).filePath("linkage.cmd"));
        if (!cmd.open(QIODevice::ReadOnly)) {verify("打开参数原件",false);return;}
        const auto source=cmd.readAll();
        for (const auto replacement:{"(.linkage.period)","(.linkage.unknown)","(1/0)","(sqrt(-5))","(log(0))","(cmd(42))"}) {
            QByteArray altered=source;
            altered.replace("real_value=60 ",QByteArray("real_value=")+replacement+" ");
            const auto path=output.filePath("invalid-design.cmd");
            verify("参数循环及无效表达式阻断",altered!=source && write(path,altered) && !inspect(path).canImport(),replacement);
        }
        const auto speed=recalculateDesign(saved,{{".linkage.rpm",75.}});
        const auto adjust=reviseModel(saved,speed);
        verify("单独改转速时保留外形和联动步长",adjust.ready() && !adjust.newGeometry &&
               std::abs(adjust.document.entity("scenarios",0)["stepSize"].toDouble()-.0008)<1.e-12);
        auto local=saved;
        auto data=local.root["motionData"].toObject();
        auto scenarios=data["scenarios"].toArray();
        auto row=scenarios.at(0).toObject();
        row["endTime"]=2.;row["name"]=QStringLiteral("保留我的工况名");
        scenarios[0]=row;data["scenarios"]=scenarios;local.root["motionData"]=data;
        const auto unresolved=reviseModel(local,speed);
        const auto keep=reviseModel(local,speed,{{"scenarios/0/endTime",false}});
        const auto replace=reviseModel(local,speed,{{"scenarios/0/endTime",true}});
        verify("双边修改冲突不覆盖，按选择合并",!unresolved.ready() && unresolved.conflicts.size()==1 &&
            keep.ready() && replace.ready() && keep.document.entity("scenarios",0)["endTime"]==2. &&
            replace.document.entity("scenarios",0)["endTime"]==.8 &&
            replace.document.entity("scenarios",0)["name"]==QStringLiteral("保留我的工况名"));
        if (!change.ready()) return;
        auto independent=[&](const NativeMotionDocument& model,double r,double t,const QString& tag) {
            auto input=bench(model,t,t/1000.);
            RigidResult solved;
            const auto results=solve(input,&solved);
            referenceResults(input,solved,tag,tag=="linkage");
            write(output.filePath(tag+"-one-cycle.json"),QJsonDocument(results).toJson());
            double midX=1.e50,endX=1.e50,midB=1.e50;
            for (const auto& item:results["channels"].toArray()) {
                auto ch=item.toObject();
                if (ch["name"]!="Position") continue;
                if (ch["type"]=="bodies" && ch["id"]==1) {
                    midX=ch["center"].toArray().at(0).toDouble();
                    endX=ch["end"].toArray().at(0).toDouble();
                }
                if (ch["type"]=="markers" && ch["id"]==8)
                    midB=ch["center"].toArray().at(0).toDouble();
            }
            // 半周时 AB 和 DB 的圆交点。A 位于 (-r,0)，D 位于 (230,0)。
            const double expectedB=-r+((230.-r)*(230.-r)+(230.+r)*(230.+r))/(2.*(230.+r));
            verify(tag+" 闭环半周圆交点和整周回位",results["ok"].toBool() &&
                   results["frames"].toInt()==1001 && std::abs(midX+r*.5)<1.e-4 &&
                   std::abs(endX-r*.5)<1.e-4 && std::abs(midB-expectedB)<1.e-4,
                   QString("曲柄质心 %1，连杆端 %2，末帧 %3 mm").arg(midX).arg(midB).arg(endX));
        };
        independent(saved,48.,1.,"linkage");
        independent(change.document,54.,.8,"variant");
        verify("修改后独立保存并再读",writeNativeMotionDocument(output.filePath("variant.motion.json"),change.document,reason) &&
               readNativeMotionDocument(output.filePath("variant.motion.json"),saved,reason) &&
               saved.root["modelMigration"]==change.document.root.value("modelMigration") &&
               recalculateDesign(saved,{}).document.root.value("motionData")==change.document.root.value("motionData"),reason);
    }
    void comparisonUi(QWidget* parent,const NativeMotionInput& input,const RigidResult& actual)
    {
        auto* md=current();
        auto& rec=mxMotionRecord(md);
        const auto issues=syncSolvedResultToScenario(md,rec,0,input,actual);
        if (rec.solvedInputs.empty() || rec.solvedResults.empty()) {
            verify("求解结果归入当前方案",false,issues.join("、"));return;
        }
        syncRecordToDocument(md,rec);
        const bool matches=trialSourceKey(rec.solvedInputs.at(0)->document,0)==trialSourceKey(rec.extDoc,0);
        verify("核对当前工况与结果快照",matches);
        if (!matches) {
            write(output.filePath("result-origin.json"),QJsonDocument(rec.solvedInputs.at(0)->document.root).toJson());
            write(output.filePath("actual-origin.json"),QJsonDocument(rec.extDoc.root).toJson());
            return;
        }
        int stage=0;
        bool closed=false;
        QTimer pulse;
        QElapsedTimer time;
        time.start();
        QObject::connect(&pulse,&QTimer::timeout,&pulse,[&]{
            auto* panel=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!panel) return;
            if (time.elapsed()>16000) {panel->reject();return;}
            if (panel->objectName()!="mxMigrationResults") return;
            auto* button=panel->findChild<QPushButton*>("mxComparisonReport");
            auto* table=panel->findChild<QTableView*>("mxComparisonTable");
            auto* status=panel->findChild<QLabel*>("mxComparisonStatus");
            auto* modes=panel->findChild<QComboBox*>("mxComparisonMode");
            auto* log=panel->findChild<QPushButton*>("mxComparisonRelease");
            if (!button || !table || !status || !modes || !log) return;
            if (!button->isEnabled()) {
                if(time.elapsed()>6000) {
                    verify("参考文件载入",false,status->text());panel->reject();
                }
                return;
            }
            if (stage==0) {
                table->selectRow(table->model()->rowCount()-1);
                ++stage;
            } else if (stage==1) {
                verify("外部结果时程叠加",table->model()->rowCount()==13 && modes->isEnabled() &&
                    panel->grab().save(output.filePath("compare.png")),status->text());
                modes->setCurrentIndex(1);
                panel->resize(695,505);
                ++stage;
            } else if (stage==2) {
                verify("窄窗口查看差值",modes->currentIndex()==1 && button->isVisible() &&
                    panel->rect().contains(button->mapTo(panel,button->rect().center())) &&
                    panel->grab().save(output.filePath("compare-narrow.png")));
                table->selectRow(8);
                ++stage;
                if (!click(log)) {verify("日志操作入口",false);panel->reject();}
            } else if (stage==3) {
                verify("反力按日志分配可查看",table->currentIndex().row()==8 && log->text()=="恢复原始反力" &&
                       table->model()->index(8,5).data()=="按日志分配" &&
                       panel->rect().contains(log->mapTo(panel,log->rect().bottomRight())) &&
                       panel->grab().save(output.filePath("balance-narrow.png")),status->text());
                panel->resize(945,650);
                modes->setCurrentIndex(0);
                ++stage;
            } else if (stage==4) {
                verify("反力可切换回原值",panel->grab().save(output.filePath("balance.png")) && click(log));
                ++stage;
            } else if (stage==5) {
                verify("恢复求解原始通道",table->currentIndex().row()==8 && log->text()=="按日志核对反力" &&
                    table->model()->index(8,5).data()=="已对照");
                ++stage;
                closed=click(panel->findChild<QPushButton*>("mxComparisonClose"));
            }
        });
        pulse.start(130);
        showResultComparison(parent,0,QDir(fixtures).filePath("variant.req"));
        pulse.stop();
        verify("结果窗关闭及保留本地复算",stage==6 && closed && rec.solvedResults.at(0)->frames.size()==1001);
    }
    void discreteChecks()
    {
        QFile q(QDir(fixtures).filePath("discreteHoist.cmd"));
        if (!q.open(QIODevice::ReadOnly)) {verify("离散绳只读样本",false);return;}
        auto original=q.readAll();
        const auto base=inspect(q.fileName());
        verify("离散建模命令只读检查不启动程序或降级",canExpandDiscreteCable(base) && !base.canImport() &&
               !base.assisted && !base.expansionWorkspace && base.document.root.isEmpty());
        verify("已识别的锚点与轮槽不再逐项要求用户修复",base.problemCount(true)==1 &&
               !base.warnings.join("、").contains("仅建立") && std::none_of(base.records.cbegin(),base.records.cend(),
                    [](const Entry& e){return e.notes.join("、").contains("未映射的对象");}));
        const auto path=output.filePath("未展开绳路.cmd");
        for (const auto& text:QList<QByteArray>{
                QByteArray(original).replace("pre=100","pre=100 flag=1"),
                QByteArray(original).replace("pre=100","pre=(run_task())"),
                QByteArray(original).replace("mes=0.6","mes=0"),
                QByteArray(original).replace("friction_Mu=0","friction_Mu=0.8"),
                QByteArray(original).replace("ref=carriage.cm","ref=ground.end_mount"),
                QByteArray(original).replace("pro=groove","pro=missing"),
                QByteArray(original).replace("sys=hoistLine beg","sys=empty beg"),
                QByteArray(original).replace("ground.end_mount","ground.not-a-name!'"),
                original+"\nfile command read file_name=\"not-run.cmd\"\n",
                original+"\nvariable create variable_name=.hoist.more real_value=3\n"}) {
            const bool saved=text!=original && write(path,text);
            const auto test=saved?inspect(path):Preview{};
            verify("外部命令、额外行为、无效数值或关联歧义不能用于展开",
                   saved && !canExpandDiscreteCable(test) && !test.canImport() && !test.assisted);
        }
    }
    void discreteUi(QWidget* parent,const QString& path)
    {
        if (path.isEmpty()) return;
        const auto expected=option("--migration-trusted-digest").toLower().toLatin1();
        const auto release=option("--migration-source-release");
        const int segments=option("--migration-segments").toInt();
        const auto trusted=[&]{
            QFile q(path);
            if (!QFileInfo(path).isFile() || QFileInfo(path).isSymLink() ||
                !path.endsWith(".cmd",Qt::CaseInsensitive) || !q.open(QIODevice::ReadOnly)) return false;
            QCryptographicHash digest(QCryptographicHash::Sha256);
            return digest.addData(&q) && expected.size()==64 && digest.result().toHex()==expected;
        };
        if ((segments!=15 && segments!=60) || release!="2024.1" || !trusted()) {
            verify("本机辅助展开需核对自建输入、版次和段数",false);return;
        }
        auto* original=current();
        QTimer pulse;
        QElapsedTimer time;time.start();
        int stage=0;
        QObject::connect(&pulse,&QTimer::timeout,&pulse,[&] {
            auto* panel=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!panel) return;
            if (time.elapsed()>210000) {panel->reject();return;}
            if (panel->objectName()!="mxExternalModel") return;
            auto* review=panel->findChild<QPushButton*>("mxMigrationReview");
            auto* programs=panel->findChild<QComboBox*>("mxMigrationPrograms");
            auto* trust=panel->findChild<QCheckBox*>("mxMigrationTrust");
            auto* apply=panel->findChild<QPushButton*>("mxMigrationAccept");
            auto* approx=panel->findChild<QCheckBox*>("mxAllowCable");
            auto* summary=panel->findChild<QLabel*>("mxMigrationSummary");
            if (!review || !trust || !apply || !summary || !programs || !approx || !review->isEnabled()) return;
            if (stage==0) {
                int selected=-1;
                for (int n=0;n<programs->count();++n) {
                    auto folder=QFileInfo(programs->itemData(n).toString()).dir();
                    folder.cdUp();
                    if (folder.dirName().replace('_','.')==release) {selected=n;break;}
                }
                if (selected<0) {panel->reject();return;}
                if (programs->currentIndex()!=selected) {programs->setCurrentIndex(selected);return;}
                const bool gated=!trust->isChecked() && trust->isVisible() && !apply->isEnabled() && !approx->isVisible() && current()==original;
                verify("未确认的命令保持只读，不提供简化绳折算",gated &&
                       panel->grab().save(output.filePath("discrete-input.png")),summary->text());
                if (!gated) {panel->reject();return;}
                trust->click();
                panel->resize(690,480);
                ++stage;
            } else if (stage==1) {
                const bool allowed=trusted() && trust->isChecked() && review->text()=="展开离散绳" &&
                    panel->rect().contains(review->mapTo(panel,review->rect().bottomRight())) &&
                    panel->rect().contains(trust->mapTo(panel,trust->rect().bottomRight()));
                verify("核对本机程序后明确选择展开",allowed && panel->grab().save(output.filePath("discrete-allow.png")));
                if (!allowed || !click(review)) {panel->reject();return;}
                ++stage;
            } else if (stage==2) {
                const bool ready=apply->isEnabled() && !trust->isChecked() && !approx->isVisible() &&
                        summary->text().contains(QString::number(segments)+" 段") && current()==original;
                verify("展开后核对段数与导入范围",ready && panel->grab().save(output.filePath("discrete-ready.png")),summary->text());
                if (!ready || !trusted() || !click(apply)) {panel->grab().save(output.filePath("discrete-error.png"));panel->reject();return;}
                ++stage;
            } else if (stage==3) {
                verify("展开结果写入失败",false,summary->text());panel->reject();
            }
        });
        pulse.start(180);
        const bool accepted=importExternalModel(parent,path);
        pulse.stop();
        verify("辅助展开导入单独工程",accepted && stage==3 && current() && current()!=original && trusted());
        if (!accepted || !current() || current()==original) return;
        auto& record=mxMotionRecord(current());
        const auto model=record.extDoc;
        const auto meta=model.root["modelMigration"].toObject();
        const auto info=meta["cableExpansion"].toObject();
        verify("完整保留离散绳段、相互作用和轮槽载荷，未重复生成等效绳",
               info.value("segments")==segments && info.value("sourceHash").toString().toLatin1()==expected &&
               meta["assisted"].toBool() && info.value("sourceVersion")==release &&
               model.collection("markerLoads").size()==2*segments-1 && model.collection("pulleyCables").isEmpty() &&
               meta["shapes"].toArray().size()==2*segments+2);
        captureModel("discrete");
        QString reason;
        NativeMotionDocument loaded;
        const auto saved=output.filePath("discrete.motion.json");
        const auto same=writeNativeMotionDocument(saved,model,reason,true) &&
                        readNativeMotionDocument(saved,loaded,reason) && loaded.root==model.root;
        verify("不依赖临时求解文件保存及重开离散绳",same,reason);
        NativeMotionInput input;
        const bool ready=prepareBaseNativeMotion(current(),record,0,input,reason);
        verify("按工作台几何和质量属性准备求解",ready,reason);
        if (!ready) return;
        const auto scenario=input.document.entity("scenarios",0);
        const bool brief=std::abs(input.scenario.duration-2.e-5)<1.e-14 && std::abs(input.scenario.step-2.e-7)<1.e-15 &&
            std::abs(scenario["maxInternalStep"].toDouble()-2.e-8)<1.e-16 && scenario["name"].toString().contains("试算") &&
            !meta["hasSourceScenario"].toBool();
        verify("无原工况时明确标注短时试算，输出步长和内部步长相互独立",brief,
               QString("时长 %1 s，采样 %2 s，内部上限 %3 s").arg(input.scenario.duration).arg(input.scenario.step)
                   .arg(scenario["maxInternalStep"].toDouble()));
        if (!brief) return;
        RigidResult response;
        const auto state=solve(input,&response);
        verify("按工作台默认值复算离散绳初始响应到末帧",state["ok"].toBool() && state["frames"]==101 &&
            response.complete() && response.frames.size()==101 && std::abs(response.frames.back().seconds-2.e-5)<1.e-13 &&
            write(output.filePath("discrete-start.json"),QJsonDocument(state).toJson()),state["error"].toString());
    }
    void trustedDatabaseUi(QWidget* parent,const QString& path)
    {
        if (path.isEmpty()) return;
        const auto expected=option("--migration-trusted-digest").toLower().toLatin1();
        const auto release=option("--migration-source-release");
        const auto model=option("--migration-generated-model");
        const bool cable=model=="hoist";
        const auto verifyFile=[&] {
            QFile sample(path);
            if (!QFileInfo(path).isFile() || !path.endsWith(".bin",Qt::CaseInsensitive) ||
                expected.size()!=64 || !sample.open(QIODevice::ReadOnly)) return false;
            QCryptographicHash digest(QCryptographicHash::Sha256);
            return digest.addData(&sample) && digest.result().toHex()==expected;
        };
        if ((model!="linkage" && !cable) || release.isEmpty() || !verifyFile()) {
            verify("只允许预先核对过的自建数据库副本",false);return;
        }
        auto* original=current();
        int stage=0;
        bool applied=false;
        QTimer pulse;
        QElapsedTimer time;
        time.start();
        QObject::connect(&pulse,&QTimer::timeout,&pulse,[&]{
            auto* panel=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!panel) return;
            if (time.elapsed()>180000) {panel->reject();return;}
            if (panel->objectName()!="mxExternalModel") return;
            auto* summary=panel->findChild<QLabel*>("mxMigrationSummary");
            auto* programs=panel->findChild<QComboBox*>("mxMigrationPrograms");
            auto* models=panel->findChild<QComboBox*>("mxMigrationModel");
            auto* mode=panel->findChild<QComboBox*>("mxMigrationMethod");
            auto* trust=panel->findChild<QCheckBox*>("mxMigrationTrust");
            auto* approximate=panel->findChild<QCheckBox*>("mxAllowCable");
            auto* inspect=panel->findChild<QPushButton*>("mxMigrationReview");
            auto* apply=panel->findChild<QPushButton*>("mxMigrationAccept");
            auto* dismiss=panel->findChild<QPushButton*>("mxMigrationCancel");
            auto* report=panel->findChild<QPushButton*>("mxMigrationReport");
            if (!summary || !trust || !programs || !models || !mode || !approximate || !inspect || !apply || !dismiss || !report) return;
            if (stage==0) {
                const bool gated=!trust->isChecked() && !apply->isEnabled() && !inspect->isEnabled() &&
                    models->count()==0 && original==current();
                verify("数据库初始只读，未经选择不能转换",gated && panel->grab().save(output.filePath("db-initial.png")));
                if (!gated) {panel->reject();return;}
                int selected=-1;
                for (int n=0;n<programs->count();++n) {
                    auto home=QFileInfo(programs->itemData(n).toString()).dir();
                    home.cdUp();
                    if (home.dirName().replace('_','.')==release) {selected=n;break;}
                }
                if (selected<0) {verify("未找到所选源程序版本",false);panel->reject();return;}
                programs->setCurrentIndex(selected);
                trust->click();
                if (!verifyFile() || !click(inspect)) {panel->reject();return;}
                ++stage;
            } else if (stage==1) {
                const bool busy=dismiss->text()=="取消检查" && !apply->isEnabled();
                verify("用户中断本次数据库转换",busy && click(dismiss));
                if (!busy) {panel->reject();return;}
                ++stage;
            } else if (stage==2 && inspect->isEnabled()) {
                const bool cancelled=!apply->isEnabled() && current()==original && summary->text().contains("已取消");
                verify("取消后原工程保留，允许重试",cancelled);
                if (!cancelled || !verifyFile() || !click(inspect)) {panel->reject();return;}
                ++stage;
            } else if (stage==3 && inspect->isEnabled()) {
                const bool ready=report->isEnabled() && models->currentText()==model && mode->currentIndex()==0;
                verify("辅助转换返回预定模型及报告",ready,summary->text());
                if (!ready) {panel->grab().save(output.filePath("db-error.png"));panel->reject();return;}
                if (cable) {
                    verify("绳路折算先确认",!apply->isEnabled() && approximate->isVisible() && !approximate->isChecked());
                    approximate->click();
                    if (!click(inspect)) {panel->reject();return;}
                } else mode->setCurrentIndex(1);
                ++stage;
            } else if (stage==4 && inspect->isEnabled()) {
                if (!cable) {
                    verify("同一副本可改为求解模型检查",mode->currentIndex()==1 && report->isEnabled() &&
                        panel->grab().save(output.filePath("db-solver.png")),summary->text());
                    mode->setCurrentIndex(0);
                }
                ++stage;
            } else if (stage==5 && inspect->isEnabled()) {
                verify("辅助转换常规窗",apply->isEnabled() && panel->grab().save(output.filePath("db-import.png")),summary->text());
                panel->resize(690,480);
                ++stage;
            } else if (stage==6) {
                verify("辅助转换窄窗",apply->isEnabled() && panel->rect().contains(apply->mapTo(panel,apply->rect().bottomRight())) &&
                    panel->rect().contains(inspect->mapTo(panel,inspect->rect().bottomRight())) &&
                    panel->grab().save(output.filePath("db-import-narrow.png")));
                if (!verifyFile() || !(applied=click(apply))) {panel->reject();return;}
                ++stage;
            } else if (stage==7 && inspect->isEnabled()) {
                verify("辅助转换提交失败",false,summary->text());panel->reject();
            }
        });
        pulse.start(180);
        const auto accepted=importExternalModel(parent,path);
        pulse.stop();
        verify("数据库副本导入单独工程",accepted && stage==7 && applied && current() && current()!=original && verifyFile());
        if (!accepted || !current() || current()==original) return;
        auto& rec=mxMotionRecord(current());
        const auto& doc=rec.extDoc;
        const auto origin=doc.root["modelMigration"].toObject();
        const auto entries=origin["files"].toArray();
        verify("辅助转换标识和版本随工程保留",origin["assisted"].toBool() && entries.size()>=2 &&
               entries.at(0).toObject()["digest"].toString().toLatin1()==expected &&
               entries.at(0).toObject()["version"].toString()==release && origin["model"]==model);
        QString error;
        NativeMotionInput input;
        bool ready=prepareBaseNativeMotion(current(),rec,0,input,error);
        if (ready) {
            input.scenario.duration=cable?.01:1.;
            input.scenario.step=cable?.00001:.001;
            auto job=input.document.entity("scenarios",0);
            job["endTime"]=input.scenario.duration;job["stepSize"]=input.scenario.step;
            auto data=input.document.root.value("motionData").toObject();
            data["scenarios"]=QJsonArray{job};
            input.document.root["motionData"]=data;
        }
        const auto state=ready?solve(input):QJsonObject{};
        write(output.filePath("db-solve.json"),QJsonDocument(state).toJson());
        verify("辅助转换实际运行",ready && state["ok"].toBool() && state["frames"]==1001 &&
               (cable?doc.collection("pulleyCables").size()==1:doc.collection("joints").size()==4),
               error+state["error"].toString());
        verify("源库未变，工作台工程可独立保留",verifyFile() && writeNativeMotionDocument(output.filePath("db.motion.json"),doc,error),error);
    }
    void contactUi(QWidget* parent)
    {
        auto* original=current();
        if (!dialog(parent,QDir(fixtures).filePath("slideBlend.adm"),true,false,"slide")) return;
        auto* md=current();
        if (!md || md==original) {verify("接触单独建模",false);return;}
        auto& rec=mxMotionRecord(md);
        captureModel("slide");
        const auto currentRow=[&]{return rec.extDoc.entity("contacts",0);};
        const auto first=currentRow();
        if (first.value("normalLaw")!="PowerStep" || first.value("stictionVelocity")!=10.) {
            verify("接触面板保留外部材料",false);return;
        }
        int stage=0;
        QTimer pulse;
        QElapsedTimer time;
        time.start();
        QObject::connect(&pulse,&QTimer::timeout,&pulse,[&]{
            auto* panel=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!panel) return;
            if (time.elapsed()>16000) {panel->reject();return;}
            if (panel->objectName()!="mxImportedElements") return;
            auto* apply=panel->findChild<QPushButton*>("mxApplyElements");
            auto* table=panel->findChild<QTableWidget*>("mxElementGrid");
            if (!apply || !table || !table->item(7,1)) return;
            if (stage==0) {
                ++stage;
                table->item(6,1)->setText("60");
                verify("速度次序检查",click(apply) && panel->isVisible() && currentRow()==first);
                table->item(6,1)->setText("25");
            } else if (stage==1) {
                ++stage;
                verify("接触参数与单位",panel->grab().save(output.filePath("contact-parameters.png")) && click(apply));
            } else panel->reject();
        });
        pulse.start(105);
        const bool applied=editImportedDesign(parent);
        pulse.stop();
        verify("工作台修改静摩擦过渡速度",applied && stage==2 && currentRow()["stictionVelocity"]==25.);
        if (!applied) return;
        QString error;
        NativeMotionInput actual;
        const bool ready=prepareBaseNativeMotion(md,rec,0,actual,error);
        verify("从接触工作台读取求解模型",ready,error);
        if (ready) {
            actual.scenario.duration=.001;
            actual.scenario.step=.00001;
            auto job=actual.document.entity("scenarios",0);
            job["endTime"]=actual.scenario.duration;
            job["stepSize"]=actual.scenario.step;
            auto data=actual.document.root.value("motionData").toObject();
            data["scenarios"]=QJsonArray{job};
            actual.document.root["motionData"]=data;
            const auto state=solve(actual);
            write(output.filePath("contact-edited.json"),QJsonDocument(state).toJson());
            double fx=0.,fn=0.;
            for (const auto& value:state["channels"].toArray()) {
                const auto ch=value.toObject();
                if (ch["type"]=="contacts" && ch["name"]=="ForceI") {
                    fx=ch["start"].toArray().at(0).toDouble();
                    fn=ch["start"].toArray().at(2).toDouble();
                }
            }
            verify("改参后首帧处于静摩擦峰值",state["ok"].toBool() && fn>31.6 && std::abs(fx/fn+.45)<1.e-6,
                QString("%1 N / %2 N ").arg(fx).arg(fn)+state["error"].toString());
        }
        verify("接触参数可整体撤销",undoTrialEdit(md) && currentRow()==first);
    }
    void elementsUi(QWidget* parent,bool marker)
    {
        const auto file=marker?"rodLoad.cmd":"obliqueField.adm";
        const QString tag=marker?"load":"matrix";
        auto* original=current();
        if (!dialog(parent,QDir(fixtures).filePath(file),true,false,tag)) return;
        auto* md=current();
        if (!md || md==original) {verify(tag+" 独立模型",false);return;}
        auto& rec=mxMotionRecord(md);
        const auto initial=rec.extDoc;
        const auto key=marker?"markerLoads":"matrixFields";
        if (initial.collection(key).size()!=1) {verify(tag+" 元件写入",false);return;}
        const auto before=initial.collection(key).first().toObject();
        const auto arguments=[&] {
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog || dialog->objectName()!="mxLoadArguments") {verify("打开测量定义",false);return;}
            auto* type=dialog->findChild<QComboBox*>("mxInputType0");
            auto* i=dialog->findChild<QComboBox*>("mxInputMarker0");
            auto* save=dialog->findChild<QPushButton*>("mxApplyArguments");
            if (!type || !i || !save) {dialog->reject();return;}
            type->setCurrentIndex(type->findData("DX"));
            i->setCurrentIndex(i->findData(before["markerIId"].toInt(-1)));
            verify("按名称选择位移输入",i->isEnabled() && i->currentIndex()>=0 &&
                dialog->grab().save(output.filePath("load-arguments.png")) && click(save));
            if (dialog->isVisible()) dialog->reject();
        };
        int stage=0;
        bool clicked=false;
        QTimer pulse;
        QElapsedTimer time;
        time.start();
        QObject::connect(&pulse,&QTimer::timeout,&pulse,[&]{
            auto* panel=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!panel) return;
            if (time.elapsed()>16000) {panel->reject();return;}
            if (panel->objectName()!="mxImportedElements") return;
            auto* apply=panel->findChild<QPushButton*>("mxApplyElements");
            auto* status=panel->findChild<QLabel*>("mxElementStatus");
            auto* table=panel->findChild<QTableWidget*>("mxElementGrid");
            auto* page=panel->findChild<QComboBox*>("mxElementBlock");
            if (!apply || !status || !table || !page || !table->item(0,1)) return;
            if (stage==0) {
                ++stage;
                verify(tag+" 初始值只读检查",!apply->isEnabled() && table->rowCount()==6 &&
                    table->columnCount()==(marker?3:7));
                table->item(0,1)->setText(marker?"x+1":"NaN");
                verify(tag+" 无效引用或数字不能提交",click(apply) && panel->isVisible() &&
                    !status->text().isEmpty() && rec.extDoc.collection(key)==initial.collection(key),status->text());
                if (marker) {
                    QTimer::singleShot(150,&pulse,arguments);
                    verify("打开输入量窗口",click(panel->findChild<QPushButton*>("mxElementInputs")));
                    table->item(0,1)->setText("0.5 + 0.05*x + 100*t");
                } else {
                    table->item(0,1)->setText("14.2");
                    page->setCurrentIndex(1);
                    table->item(2,3)->setText("0.048");
                    page->setCurrentIndex(2);
                    table->item(0,3)->setText("7.25");
                    page->setCurrentIndex(0);
                    verify("矩阵分页保留修改",table->item(0,1)->text()=="14.2");
                }
            } else if (stage==1) {
                ++stage;
                verify(tag+" 元件布局",panel->grab().save(output.filePath(tag+"-edit.png")));
                panel->resize(540,450);
            } else if (stage==2) {
                ++stage;
                const auto* action=marker?static_cast<QWidget*>(panel->findChild<QPushButton*>("mxElementInputs")):static_cast<QWidget*>(page);
                verify(tag+" 元件窄窗",action && panel->rect().contains(action->mapTo(panel,action->rect().bottomRight())) &&
                    panel->rect().contains(apply->mapTo(panel,apply->rect().center())) &&
                    (!marker || status->text().contains("位移 X")) &&
                    panel->grab().save(output.filePath(tag+"-edit-narrow.png")));
                clicked=click(apply);
            } else {verify(tag+" 提交失败",false,status->text());panel->reject();}
        });
        pulse.start(110);
        const auto accepted=editImportedDesign(parent);
        pulse.stop();
        verify(tag+" 修改元件",accepted && clicked && stage==3);
        if (!accepted) return;
        const auto changed=rec.extDoc;
        const auto row=changed.collection(key).first().toObject();
        verify(tag+" 修改值",changed.bodyPartBindings==initial.bodyPartBindings &&
               (marker?row["components"].toArray().at(0).toObject()["inputs"].toArray().size()==1:
                (row["stiffnessMatrix"].toArray().at(0)==14.2 && row["dampingMatrix"].toArray().at(14)==.048 &&
                 row["preload"].toArray().at(0)==7.25)));
        verify(tag+" 撤销重做",undoTrialEdit(md) && rec.extDoc.collection(key)==initial.collection(key) &&
               undoTrialEdit(md,true) && rec.extDoc.collection(key)==changed.collection(key));
        QString error;
        NativeMotionDocument saved;
        const auto dest=output.filePath(tag+".motion.json");
        verify(tag+" 保存重开",writeNativeMotionDocument(dest,rec.extDoc,error) &&
            readNativeMotionDocument(dest,saved,error) && saved.collection(key)==changed.collection(key),error);
        const auto oldResults=solve(bench(initial,.001,.00001));
        const auto newResults=solve(bench(saved,.001,.00001));
        write(output.filePath(tag+"-edited.json"),QJsonDocument(newResults).toJson());
        bool physical=!marker;
        for (const auto& value:newResults["channels"].toArray()) {
            const auto ch=value.toObject();
            if (marker && ch["type"]=="markerLoads" && ch["name"]=="ReferenceForce")
                physical=std::abs(ch["start"].toArray().at(0).toDouble()-10.5)<1.e-8;
        }
        verify(tag+" 变参后复算",physical && oldResults["ok"].toBool() && newResults["ok"].toBool() &&
               newResults["last"]!=oldResults["last"],newResults["error"].toString());
    }
    void batchUi(QWidget* parent)
    {
        auto* previous=current();
        const auto dest=output.filePath("批量导出");
        if (!QDir().mkpath(dest) || !previous) {verify("批量测试目录和原模型",false);return;}
        const auto prior=mxMotionRecord(previous).extDoc.root;
        QTimer timer;
        QElapsedTimer watch;
        int stage=0;
        watch.start();
        QObject::connect(&timer,&QTimer::timeout,&timer,[&] {
            auto* panel=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!panel) return;
            if (watch.elapsed()>45000) {panel->reject();return;}
            if (panel->objectName()=="mxBatchSettings" && stage==1) {
                auto* folder=panel->findChild<QLineEdit*>("mxBatchFolder");
                auto* confirm=panel->findChild<QPushButton*>("mxBatchConfirm");
                if (!folder || !confirm) return;
                ++stage;
                verify("批量导出先指定有效目录",!confirm->isEnabled());
                folder->setText(dest);
                verify("批量选择输出位置",panel->grab().save(output.filePath("batch-settings.png")) && click(confirm));
                return;
            }
            if (panel->objectName()!="mxExternalModel") return;
            auto* action=panel->findChild<QPushButton*>("mxMigrationBatch");
            auto* files=panel->findChild<QComboBox*>("mxMigrationSources");
            auto* status=panel->findChild<QLabel*>("mxMigrationSummary");
            if (!action || !action->isVisible() || !action->isEnabled() || !files || !status) return;
            if (!stage) {
                if (files->count()!=7) return;
                ++stage;
                panel->resize(680,465);
                // 进入子对话框前退出本次计时回调，允许下一次在子对话框中操作。
                QTimer::singleShot(0,action,[action]{click(action);});
            } else if (stage==2 && status->text().contains("部分完成")) {
                ++stage;
                auto* table=panel->findChild<QTableView*>("mxMigrationTable");
                auto* search=panel->findChild<QLineEdit*>("mxMigrationSearch");
                verify("目录批量状态与导出文件相符",status->text().contains("已导出模型 3") &&
                       table && table->model()->rowCount()==7 &&
                       panel->grab().save(output.filePath("batch-finished.png")),status->text());
                if (!search || !table) {panel->reject();return;}
                search->setText("rod.acf");
                if (table->model()->rowCount()!=1) {verify("批量按来源检索",false);panel->reject();return;}
                const auto index=table->model()->index(0,1);
                const auto local=table->visualRect(index).center();
                const auto global=table->viewport()->mapToGlobal(local);
                for (const auto type:{QEvent::MouseButtonPress,QEvent::MouseButtonRelease,
                                      QEvent::MouseButtonDblClick,QEvent::MouseButtonRelease}) {
                    QMouseEvent event(type,local,global,Qt::LeftButton,
                        type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton,Qt::NoModifier);
                    QApplication::sendEvent(table->viewport(),&event);
                }
            } else if (stage==3 && files->currentText().endsWith("rod.acf")) {
                ++stage;
                auto* importButton=panel->findChild<QPushButton*>("mxMigrationAccept");
                auto* pair=panel->findChild<QLineEdit*>("mxMigrationPair");
                auto* recheck=panel->findChild<QPushButton*>("mxMigrationReview");
                verify("双击筛选结果定位需处理的文件",pair && pair->isVisible() &&
                    importButton && !importButton->isEnabled());
                if (!pair || !recheck) {panel->reject();return;}
                pair->setText(batchSource().filePath("分支/rod.adm"));
                click(recheck);
            } else if (stage==4) {
                ++stage;
                auto* importButton=panel->findChild<QPushButton*>("mxMigrationAccept");
                verify("补齐指定文件重新检查可提交",importButton && importButton->isEnabled(),status->text());
                panel->reject();
            }
        });
        timer.start(95);
        importExternalModel(parent,batchSource().absolutePath());
        timer.stop();
        const auto groups=QDir(dest).entryList(QDir::Dirs|QDir::NoDotAndDotDot);
        const bool unchanged=current()==previous;
        verify("取消批量预检后保留原窗口",stage==5 && unchanged,QString::number(stage));
        verify("只生成一份独立汇总",groups.size()==1 &&
               QFileInfo::exists(QDir(dest).filePath(groups.value(0)+"/summary.csv")),groups.join("、"));
        if (!unchanged) return;
        const auto result=mxMotionRecord(previous).extDoc.root;
        if (result!=prior) {
            write(output.filePath("batch-before.json"),QJsonDocument(prior).toJson());
            write(output.filePath("batch-after.json"),QJsonDocument(result).toJson());
        }
        verify("批量操作不修改当前工程",prior==result);
    }

    void winchComparisonUi(QWidget* parent,const NativeMotionInput& input,const RigidResult& actual,const QString& csv)
    {
        auto* md=current();
        auto& rec=mxMotionRecord(md);
        const auto issues=syncSolvedResultToScenario(md,rec,0,input,actual);
        if (rec.solvedInputs.empty() || rec.solvedResults.empty()) {
            verify("卷扬结果归入当前方案",false,issues.join("、"));return;
        }
        syncRecordToDocument(md,rec);
        const bool matches=trialSourceKey(rec.solvedInputs.at(0)->document,0)==trialSourceKey(rec.extDoc,0);
        verify("卷扬结果与原始求解设置一致",matches);
        if (!matches) return;
        QTimer pulse;
        QElapsedTimer time;
        bool selected=false,closed=false;
        time.start();
        QObject::connect(&pulse,&QTimer::timeout,&pulse,[&]{
            auto* panel=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!panel) return;
            if (time.elapsed()>15000) {panel->reject();return;}
            if (panel->objectName()!="mxMigrationResults") return;
            auto* table=panel->findChild<QTableView*>("mxComparisonTable");
            auto* log=panel->findChild<QPushButton*>("mxComparisonRelease");
            auto* save=panel->findChild<QPushButton*>("mxComparisonExport");
            if (!table || !log || !save || !save->isEnabled()) return;
            if (!selected) {
                for (int k=0;k<table->model()->rowCount();++k)
                    if (table->model()->index(k,0).data().toString().endsWith("首端放绳速度")) {
                        table->selectRow(k);
                        selected=true;
                        return;
                    }
            } else {
                verify("九个分量可查看，对照帧可导出，卷扬不提供约束日志",
                    table->model()->rowCount()==9 && !log->isEnabled() && save->text().contains("对照帧") &&
                    panel->grab().save(output.filePath("winch-compare.png")));
                closed=click(panel->findChild<QPushButton*>("mxComparisonClose"));
            }
        });
        pulse.start(165);
        showResultComparison(parent,0,csv);
        pulse.stop();
        verify("双端收放参考表对照后仍有全部时刻",selected && closed && rec.solvedResults.at(0)->frames.size()==40001);
    }

    void trialModels(QWidget* parent,const QString& directory)
    {
        const QDir root(directory);
        struct Example {const char* model;int bodies,frames,channels;};
        const Example examples[]={
            {"linkage",4,1001,0},{"oblique",2,1001,0},{"obliqueField",2,1001,0},{"loadMotion",2,1001,0},
            {"slideBlend",2,2001,0},{"winchStart",3,40001,7},{"winchCycle",3,40001,9},
            {"initial",3,201,18},
            {"feedScrew",3,301,19},
            {"branchDrive",4,301,28},
            {"spline",2,241,27},
            {"surface",2,241,27},
            {"damper",2,481,12},
            {"filter",3,751,15},
            {"ports",3,501,12},
            {"stages",2,35,9},
            {"gapload",2,321,21},
            {"forceTransfer",3,101,21},
            {"guide",4,101,4},
            {"acceleration",3,1001,12},
        };
        const auto folders=root.entryList(QDir::Dirs|QDir::NoDotAndDotDot);
        const int total=folders.size()==7?7:folders.size()==18?18:int(std::size(examples));
        verify("交付组数与复验清单一致",folders.size()==total,QString::number(folders.size()));
        auto* hub=MotionPanelHub::instance();
        for (int i=0;i<total;++i) {
            const auto& item=examples[i];
            const QString name=QString::fromLatin1(item.model);
            const bool winch=i==5 || i==6;
            const auto tag="demo-"+name;
            const auto dirs=root.entryList({QString("%1 *").arg(i+1,2,10,QChar('0'))},QDir::Dirs|QDir::NoDotAndDotDot);
            verify(name+" 样本目录唯一",dirs.size()==1);
            if (dirs.size()!=1) continue;
            const QDir dir(root.filePath(dirs.front()));
            const auto src=dir.filePath(name+(i==0 || winch?".cmd":".acf"));
            const auto path=dir.filePath(name+".motion.json");
            Options options;
            options.allowCableApproximation=winch;
            const auto preview=inspect(src,options);
            NativeMotionDocument doc;
            QString error;
            const bool saved=readNativeMotionDocument(path,doc,error);
            verify(name+" 原生工程与本次源文件导入一致",saved && preview.canImport() && doc.root==preview.document.root,error);
            if (!saved) continue;
            if (doc.root!=preview.document.root) write(output.filePath(tag+"-source.json"),QJsonDocument(preview.document.root).toJson());
            auto* previous=current();
            error=hub->importMotionJsonSync(path);
            auto* after=current();
            const bool opened=error.isEmpty() && after && previous!=after;
            verify(name+" 转交后独立重开",opened,error);
            if (!opened) continue;
            auto& record=mxMotionRecord(after);
            const int count=record.extDoc.bodyPartBindings.size();
            verify(name+" 实体与运动体逐一绑定",count==item.bodies &&
                after->getMeshData()->getAllPartIds().size()>=count,QString::number(count));
            captureModel(tag);
            NativeMotionInput input;
            RigidResult actual;
            const bool valid=prepareBaseNativeMotion(after,record,0,input,error);
            auto result=valid?solve(input,&actual):QJsonObject{};
            verify(name+" 交付工程使用原始设置完整计算",valid && result["ok"].toBool() &&
                   result["frames"].toInt()==item.frames,error+result["error"].toString()+QString::number(result["frames"].toInt()));
            if (result["ok"].toBool()) {
                const auto compared=compareResults(input.document,actual,dir.filePath(name+(winch?".csv":".req")));
                if (winch) {
                    const int columns=item.channels;
                    const auto local=compareResults(input.document,actual);
                    verify(name+" 运动体与绳路可以导出时程",local.errors.isEmpty() && local.signalsList.size()>=columns);
                    bool matched=compared.compared()==columns && compared.seconds.size()==1001 &&
                        compared.localStride==40 && compared.errors.isEmpty();
                    for (const auto& c:compared.signalsList) {
                        if (c.referenceRms>1.e-4) matched&=c.relativeRms>=0 && c.relativeRms<.005;
                        else matched&=c.absoluteRms<1.e-5;
                    }
                    const auto exported=output.filePath(name+"-matched.csv");
                    const auto savedRows=compared.saveCsv(exported,error);
                    const auto reread=compareResults(input.document,actual,exported);
                    verify(name+" 导出再读时程，无错位或插值",savedRows && reread.compared()==columns &&
                        reread.seconds==compared.seconds && std::all_of(reread.signalsList.cbegin(),reread.signalsList.cend(),
                            [](const Signal& c){return c.maxDeviation<1.e-10;}),error+reread.errors.join("、"));
                    if (i==6) winchComparisonUi(parent,input,actual,dir.filePath(name+".csv"));
                    verify(name+" 在原始参考时刻逐跨核对张力、运动和收放功率",matched,
                        QString("%1 / %2").arg(compared.compared()).arg(columns)+compared.errors.join("、"));
                }
                if (i>=7) {
                    bool close=compared.seconds.size()==item.frames && compared.compared()==item.channels;
                    QStringList failures;
                    for (const auto& c:compared.signalsList) {
                        if (c.values.size()!=item.frames || !(c.referenceRms>.001?
                            c.relativeRms>=0. && c.relativeRms<.002:c.absoluteRms<.00001)) {
                            failures<<c.label;
                            close=false;
                        }
                    }
                    verify(name+" 交付样本逐通道核对",close && compared.saveCsv(output.filePath(tag+".csv"),error),
                        QStringLiteral("%1 帧，%2 列 ").arg(compared.seconds.size()).arg(compared.compared())+
                        failures.join("、")+error);
                }
                result["reference"]=compared.report();
                verify(name+" 成功读取对照并复核测点",compared.hasReference && compared.compared()>0 &&
                       compared.errors.isEmpty(),compared.errors.join("、"));
            }
            verify(name+" 结果摘要保存",write(output.filePath(tag+".json"),QJsonDocument(result).toJson()));
        }
    }

    void portability()
    {
        const auto preview=inspect(QDir(fixtures).filePath("linkage.cmd"));
        auto* previous=current();
        const auto folder=output.filePath("转交后");
        const auto path=QDir(folder).filePath("四连杆.motion.json");
        const auto broken=QDir(folder).filePath("损坏外形.motion.json");
        QString error;
        const bool ready=previous && preview.canImport() && QDir().mkpath(folder) &&
            writeNativeMotionDocument(path,preview.document,error) && write(QDir(folder).filePath("四连杆.step"),"unrelated");
        verify("独立转交目录仅保存原生工程和无关同名文件",ready,error);
        if (!ready) return;
        auto root=preview.document.root;
        auto migration=root["modelMigration"].toObject();
        auto shapes=migration["shapes"].toArray();
        auto bad=shapes.at(0).toObject();
        bad["kind"]="STEP";
        bad["pieces"]=QJsonArray{QJsonObject{{"step","QQ=="},{"digest",QString(64,'0')}}};
        shapes[0]=bad;
        migration["shapes"]=shapes;
        root["modelMigration"]=migration;
        auto* hub=MotionPanelHub::instance();
        const auto prior=mxMotionRecord(previous).extDoc.root;
        write(output.filePath("portability-before.json"),QJsonDocument(prior).toJson());
        const bool saved=write(broken,QJsonDocument(root).toJson());
        const auto rejected=hub->importMotionJsonSync(broken);
        write(output.filePath("portability-after.json"),QJsonDocument(mxMotionRecord(previous).extDoc.root).toJson());
        verify("损坏的嵌入几何不提交、不产生新模型",saved && !rejected.isEmpty() && previous==current() &&
               prior==mxMotionRecord(previous).extDoc.root,rejected);
        error=hub->importMotionJsonSync(path);
        auto* after=current();
        const bool opened=error.isEmpty() && after && previous!=after &&
            prior==mxMotionRecord(previous).extDoc.root;
        verify("从运动数据入口重开独立模型，保留原工程",opened,error);
        if (!opened) return;
        auto& record=mxMotionRecord(after);
        verify("独立重开恢复四个实体及绑定，不拾取同名几何",
            after->getMeshData()->getAllPartIds().size()==4 &&
            record.extDoc.bodyPartBindings.size()==4 &&
            record.lastProjectOrJsonPath==path && record.sourceCadFilePath.isEmpty() &&
            record.extDoc.root["modelMigration"]==preview.document.root["modelMigration"]);
        NativeMotionInput input;
        const bool valid=prepareBaseNativeMotion(after,record,0,input,error);
        const auto result=valid?solve(input):QJsonObject{};
        verify("独立重开后实际工作台求解一个周期",valid && result["ok"].toBool() &&
               result["frames"].toInt()==1001,error+result["error"].toString());
        write(output.filePath("workbench-reopen.json"),QJsonDocument(result).toJson());
        verify("重开后可整组撤销并复原模型和几何",undoTrialEdit(after) &&
            after->getMeshData()->getAllPartIds().empty() && undoTrialEdit(after,true) &&
            record.extDoc.bodyPartBindings.size()==4 && after->getMeshData()->getAllPartIds().size()==4);
    }

    void transmissionUi(QWidget* parent)
    {
        const auto path=QDir(fixtures).filePath("feedScrew.acf");
        auto* initial=current();
        if (!dialog(parent,path,true,false,"transmission")) return;
        auto* model=current();
        if (!model || model==initial) {verify("行程关联建立独立工程",false);return;}
        auto& rec=mxMotionRecord(model);
        auto ratio=[&] {
            return rec.extDoc.entity("coordinateCouplings",0)["terms"].toArray().at(0).toObject()["weight"].toDouble();
        };
        auto edit=[&](bool apply) {
            QTimer timer;
            QElapsedTimer watch;
            watch.start();
            int stage=0;
            QObject::connect(&timer,&QTimer::timeout,&timer,[&] {
                auto* page=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!page) return;
                if (watch.elapsed()>18000) {page->reject();return;}
                if (page->objectName()!="mxImportedElements") return;
                auto* grid=page->findChild<QTableWidget*>("mxElementGrid");
                auto* button=page->findChild<QPushButton*>("mxApplyElements");
                auto* status=page->findChild<QLabel*>("mxElementStatus");
                if (!grid || !button || !status) return;
                if (!stage) {
                    if (grid->rowCount()!=2 || grid->columnCount()!=5) {
                        verify("行程关联参数行数",false);page->reject();return;
                    }
                    verify("行程关联按名称列出两个运动副、坐标与单位",!button->isEnabled() &&
                           grid->item(0,2)->text()=="rad" && grid->item(1,2)->text()=="mm" &&
                           !grid->item(0,0)->text().contains('#') &&
                           page->grab().save(output.filePath("transmission-parameters.png")));
                    ++stage;
                    grid->item(0,3)->setText("0");
                    click(button);return;
                }
                if (stage==1) {
                    ++stage;
                    verify("阻止零传动系数且未改变原值",status->text().contains("零") && ratio()==-12.,status->text());
                    grid->item(0,3)->setText("6");page->resize(540,445);return;
                }
                if (stage==2) {
                    ++stage;
                    verify("小窗口可以编辑传动系数和应用",button->isEnabled() &&
                           page->rect().contains(button->mapTo(page,button->rect().center())) &&
                           page->grab().save(output.filePath("transmission-narrow.png")));
                    if (apply) click(button);else page->reject();
                    return;
                }
                verify("关联参数更新",false,status->text());page->reject();
            });
            timer.start(70);
            const bool ok=editImportedDesign(parent);
            timer.stop();
            verify("传动参数确认和取消相互隔离",ok==apply && stage==3 && model==current() && ratio()==(apply?6.:-12.));
        };
        edit(false);
        edit(true);
        verify("运动副关联改值可撤销和重做",undoTrialEdit(model) && ratio()==-12. && undoTrialEdit(model,true) && ratio()==6.);
        NativeMotionInput input;
        QString reason;
        if (!prepareBaseNativeMotion(model,rec,0,input,reason)) {verify("更新后传动准备",false,reason);return;}
        RigidResult result;
        const auto summary=solve(input,&result);
        const auto comp=compareResults(input.document,result,QDir(fixtures).filePath("feedScrewEdited.req"));
        write(output.filePath("transmission-edited.json"),QJsonDocument(comp.report()).toJson());
        bool complete=comp.errors.isEmpty() && comp.complete && comp.compared()==19;
        double last=0,drive=0;
        for (const auto& c:comp.signalsList) {
            if (c.values.size()!=301) {complete=false;continue;}
            if (c.request==3 && c.slot==4) last=c.values.last();
            if (c.request==5 && c.slot==2) drive=c.values.last();
            complete&=c.referenceRms<1.e-8?c.maxDeviation<1.e-6:c.relativeRms<.002;
        }
        verify("工作台改传动方向后与独立源端复算一致",summary["ok"].toBool() && complete &&
               std::abs(last+10.8)<1.e-4 && std::abs(drive-84.32)<.01,
               QString("从动行程 %1 mm，输入力矩 %2 N·mm，%3 列 ").arg(last).arg(drive).arg(comp.compared())+
                   summary["error"].toString()+comp.errors.join("、"));
        verify("工作台导出传动结果",comp.saveCsv(output.filePath("transmission-edited.csv"),reason),reason);
    }

    void revisionUi(QWidget* parent)
    {
        const auto path=output.filePath("复核载荷.adm");
        const QByteArray header="Toolbar revision\nUNITS/\n, FORCE=NEWTON, MASS=KILOGRAM, LENGTH=MILLIMETER, TIME=SECOND\n"
            "PART/1, GROUND\nMARKER/1, PART=1\nPART/2, MASS=2, CM=2, IP=1000,1000,1000\n"
            "MARKER/2, PART=2, QP=100,0,0\n";
        const QByteArray old=header+"SFORCE/1, TRANSLATION, I=2, J=1, FUNCTION=4\n"
                                    "SFORCE/2, TRANSLATION, I=2, J=1, FUNCTION=3\nEND\n";
        const QByteArray fresh=header+"SFORCE/3, TRANSLATION, I=2, J=1, FUNCTION=2\n"
                                      "SFORCE/1, TRANSLATION, I=2, J=1, FUNCTION=6\nEND\n";
        if (!write(path,old) || !dialog(parent,path,true,false,"revision-load")) {verify("载荷更新的原始模型",false);return;}
        auto* md=current();
        if (!md) {verify("更新时当前工作台",false);return;}
        auto& rec=mxMotionRecord(md);
        auto edited=rec.extDoc;
        auto motion=edited.root["motionData"].toObject();
        auto forces=motion["scalarForces"].toArray();
        if (forces.size()!=2) {verify("更新前的两处力",false);return;}
        auto one=forces[0].toObject(),two=forces[1].toObject();
        one["magnitude"]=-5.;two["magnitude"]=-7.;two["name"]="夹紧力";
        forces[0]=one;forces[1]=two;motion["scalarForces"]=forces;edited.root["motionData"]=motion;
        commitTrialEdit(md,edited,"调整当前载荷");
        const auto before=rec.extDoc.root.value("modelMigration");
        const auto count=rec.undoEdits.size();
        auto retains=[&] {
            return md==current() && rec.extDoc.root["modelMigration"]==before && rec.undoEdits.size()==count &&
                rec.extDoc.entity("scalarForces",1)["magnitude"]==-7. && rec.extDoc.entity("scalarForces",0)["magnitude"]==-5.;
        };
        if (!retains()) {verify("本地已修改两处力",false);return;}
        auto review=[&](int attempt) {
            if (!write(path,fresh)) {verify("写入新版载荷",false);return false;}
            QTimer pulse;
            QElapsedTimer elapsed;
            elapsed.start();
            int stage=0;
            bool used=false;
            QString why;
            QObject::connect(&pulse,&QTimer::timeout,&pulse,[&]{
                auto* w=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!w) return;
                if (elapsed.elapsed()>16000) {w->reject();return;}
                if (w->objectName()=="mxExternalModel") {
                    if (stage==0) {
                        auto* update=w->findChild<QPushButton*>("mxMigrationUpdate");
                        if (!update || !update->isVisible() || !update->isEnabled()) return;
                        ++stage;used=click(update);return;
                    }
                    if (stage>=5) w->reject();
                    return;
                }
                if (w->objectName()!="mxMigrationRevision") return;
                auto* grid=w->findChild<QTableWidget*>("mxMigrationConflicts");
                auto* apply=w->findChild<QPushButton*>("mxRevisionAccept");
                auto* summary=w->findChild<QLabel*>("mxRevisionSummary");
                auto* reset=w->findChild<QPushButton*>("mxRevisionReset");
                if (!grid || !apply || !summary || !reset) return;
                why=summary->text();
                if (stage==1) {
                    ++stage;
                    if (attempt==0) {
                        verify("双边修改和来源删除均须确认",!apply->isEnabled() && grid->rowCount()==2 &&
                               w->grab().save(output.filePath("revision-normal.png")),why);
                        w->resize(615,375);return;
                    }
                }
                if (stage==2) {
                    if (attempt==0) {
                        verify("窄窗可见处理列与取消入口",w->width()<=635 && grid->rowCount()==2 &&
                               grid->viewport()->width()>=grid->columnViewportPosition(4)+grid->columnWidth(4)-2 &&
                               w->grab().save(output.filePath("revision-narrow.png")));
                        stage=5;w->reject();return;
                    }
                    bool picked=grid->rowCount()==2 && !apply->isEnabled();
                    for (int i=0;i<grid->rowCount();++i) {
                        auto* combo=qobject_cast<QComboBox*>(grid->cellWidget(i,4));
                        if (!combo) {picked=false;break;}
                        combo->setCurrentIndex(2);
                        if (i==0 && apply->isEnabled()) picked=false;
                    }
                    if (!picked || !apply->isEnabled()) {stage=5;w->reject();return;}
                    ++stage;click(apply);return;
                }
                if (stage==3) {
                    ++stage;
                    if (!reset->isVisible() || !apply->isEnabled() || grid->isVisible()) {stage=5;w->reject();return;}
                    if (attempt==1) {
                        verify("确认前替换来源样本",write(path,old));
                        click(apply);return;
                    }
                    verify("核对新增、修改与删除后再写入",w->grab().save(output.filePath("revision-review.png")));
                    stage=6;click(apply);return;
                }
                if (stage==4) {
                    verify("确认前源文件变化阻止更新",!why.isEmpty() && retains() &&
                           (why.contains("已更改") || why.contains("变化") || why.contains("改变") || why.contains("修改")),why);
                    stage=5;w->reject();return;
                }
                if (stage>=5) w->reject();
            });
            pulse.start(55);
            const bool accepted=importExternalModel(parent,path);
            pulse.stop();
            verify(attempt==2?"由导入窗口更新当前模型":attempt==1?"换源后退出保留本地编辑":"取消核对保留本地编辑",
                   used && (attempt==2?(accepted && stage==6):(!accepted && stage==5 && retains())),why);
            return accepted;
        };
        review(0);review(1);
        if (!review(2)) return;
        auto applied=[&] {
            return current()==md && rec.extDoc.root["modelMigration"]!=before && rec.extDoc.collection("scalarForces").size()==2 &&
                rec.extDoc.entity("scalarForces",0)["magnitude"]==-6. && rec.extDoc.entity("scalarForces",1).isEmpty() &&
                rec.extDoc.entity("scalarForces",2)["magnitude"]==-2.;
        };
        verify("多项更新仅新增一条撤销记录",applied() && rec.undoEdits.size()==count+1,
               QString("撤销数 %1 → %2，力元 %3").arg(int(count)).arg(int(rec.undoEdits.size())).arg(rec.extDoc.collection("scalarForces").size()));
        write(output.filePath("revision-applied.json"),QJsonDocument(rec.extDoc.root).toJson());
        verify("撤销还原载荷和来源，重做同步恢复",undoTrialEdit(md) && retains() && undoTrialEdit(md,true) && applied());
        NativeMotionInput input;
        QString why;
        const bool prepared=prepareBaseNativeMotion(md,rec,0,input,why);
        const auto result=prepared?solve(input):QJsonObject{};
        verify("更新后工作台复算",prepared && result["ok"].toBool() && result["frames"].toInt()>1,why+result["error"].toString());
    }

    void parameterUi(QWidget* parent)
    {
        auto* original=current();
        if (!dialog(parent,QDir(fixtures).filePath("linkage.cmd"),true,false,"linkage")) return;
        auto* md=current();
        if (original==md || !md) {verify("四连杆生成独立模型",false);return;}
        captureModel("linkage");
        auto& rec=mxMotionRecord(md);
        const auto initial=rec.extDoc;
        auto edit=[&](bool geometry){
            int stage=0;
            bool clicked=false;
            QTimer pulse;
            QElapsedTimer time;
            time.start();
            QObject::connect(&pulse,&QTimer::timeout,&pulse,[&]{
                auto* panel=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!panel) return;
                if (time.elapsed()>30000) {panel->reject();return;}
                if (panel->objectName()!="mxImportedDesign") return;
                auto* apply=panel->findChild<QPushButton*>("mxDesignAccept");
                auto* status=panel->findChild<QLabel*>("mxDesignSummary");
                auto* table=panel->findChild<QTableView*>("mxDesignTable");
                if (!status || !apply || !table) return;
                if (stage==0) {
                    ++stage;
                    if (!geometry) verify("原值未改变不能提交",!apply->isEnabled());
                    for (auto* box:panel->findChildren<QLineEdit*>("mxDesignValue")) {
                        if (box->property("parameter").toString()==(geometry?".linkage.crank_length":".linkage.rpm")) {
                            box->setFocus();box->selectAll();box->insert(geometry?"54":"75");
                        }
                    }
                } else if (stage==1 && apply->isEnabled()) {
                    ++stage;
                    verify("参数窗联动及确认方式",apply->text()==(geometry?"生成新模型":"应用") &&
                        table->model()->rowCount()==4 && panel->grab().save(output.filePath(geometry?"design-length.png":"design-speed.png")),
                        status->text());
                    panel->resize(592,365);
                } else if (stage==2 && apply->isEnabled()) {
                    ++stage;
                    verify("参数窄窗口可操作",panel->rect().contains(apply->mapTo(panel,apply->rect().center())) &&
                        panel->grab().save(output.filePath(geometry?"design-length-narrow.png":"design-speed-narrow.png")));
                    clicked=click(apply);
                } else if ((stage==1 && time.elapsed()>8000) || stage==3) {
                    verify("参数编辑未提交",false,status->text());panel->reject();
                }
            });
            pulse.start(70);
            const auto accepted=editImportedDesign(parent);
            pulse.stop();
            verify("参数窗实操提交",accepted && clicked && stage==3);
            return accepted;
        };
        if (!edit(false)) return;
        verify("转速更新不替换三维零件",current()==md &&
            rec.extDoc.bodyPartBindings==initial.bodyPartBindings &&
            std::abs(rec.extDoc.entity("scenarios",0)["endTime"].toDouble()-.8)<1.e-9);
        verify("参数更新撤销重做",undoTrialEdit(md) && rec.extDoc.entity("scenarios",0)["endTime"]==1. &&
            undoTrialEdit(md,true) && std::abs(rec.extDoc.entity("scenarios",0)["endTime"].toDouble()-.8)<1.e-9);
        if (!edit(true)) return;
        captureModel("variant");
        auto* after=current();
        if (!after) {verify("未找到改参后模型",false);return;}
        const auto& doc=mxMotionRecord(after).extDoc;
        const double x=doc.entity("bodies",1)["centerOfMass"].toObject()["x"].toDouble();
        verify("改尺寸后原几何和新部件同时保留",after!=md && std::abs(x-27.)<1.e-7 &&
            doc.bodyPartBindings.size()==4 && rec.extDoc.bodyPartBindings==initial.bodyPartBindings &&
            std::abs(rec.extDoc.entity("bodies",1)["centerOfMass"].toObject()["x"].toDouble()-24.)<1.e-7,
            QString("质心 %1 mm，部件数 %2").arg(x).arg(doc.bodyPartBindings.size()));
        QString error;
        NativeMotionInput input;
        auto& newRec=mxMotionRecord(after);
        bool valid=prepareBaseNativeMotion(after,newRec,0,input,error);
        RigidResult actual;
        auto result=valid?solve(input,&actual):QJsonObject{};
        verify("实际工作台四连杆改参后一整周",valid && result["ok"].toBool() &&
            result["frames"].toInt()==1001,error+result["error"].toString());
        write(output.filePath("workbench-variant.json"),QJsonDocument(result).toJson());
        if (result["ok"].toBool()) comparisonUi(parent,input,actual);
    }
    void assembly(QWidget* parent,const QString& recipe)
    {
        QFile source(recipe);
        if (!source.open(QIODevice::ReadOnly) || source.size()>1024*1024) {verify("外部几何表",false);return;}
        const auto spec=QJsonDocument::fromJson(source.readAll()).object();
        const auto file=spec["file"].toString();
        const auto groups=spec["geometry"].toObject();
        Options opts;
        opts.allowCableApproximation=true;
        opts.restorePulleyBodies=spec.value("rollers").toBool(true);
        const auto before=inspect(file,opts);
        verify("缺外形不能导入",!before.canImport() && !groups.isEmpty() && before.geometryLinks.size()==groups.size());
        if (groups.isEmpty()) return;
        // 先打开真实的关联窗口，关闭后不能把尚未确认的分配写回模型。
        int stage=0;
        auto* original=current();
        QElapsedTimer watch;
        watch.start();
        auto poll=[&]{
            auto* dlg=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            if (watch.elapsed()>20000) {dlg->reject();return;}
            if (dlg->objectName()=="mxExternalModel") {
                if (!stage) {
                    auto* open=dlg->findChild<QPushButton*>("mxLinkGeometry");
                    if (!open || !open->isVisible() || !open->isEnabled()) return;
                    stage=1;
                    QTimer::singleShot(0,open,[open]{click(open);});
                } else if (stage==3) {
                    stage=4;
                    dlg->reject();
                }
            } else if (dlg->objectName()=="mxMigrationGeometry") {
                auto* table=dlg->findChild<QTableView*>("mxGeometryTable");
                auto* ok=dlg->findChild<QPushButton*>("mxApplyStep");
                if (stage==1) {
                    verify("三维外形匹配表",table && table->model()->rowCount()==groups.size() &&
                        dlg->grab().save(output.filePath("assembly-table.png")));
                    dlg->resize(594,380);
                    stage=2;
                    return;
                }
                verify("关联几何窄窗可用",ok && dlg->rect().contains(ok->mapTo(dlg,ok->rect().center())) &&
                    dlg->width()<620 && dlg->grab().save(output.filePath("assembly-narrow.png")));
                stage=3;
                dlg->reject();
            }
        };
        QTimer timer;
        QObject::connect(&timer,&QTimer::timeout,&timer,poll);
        timer.start(70);
        const bool accepted=importExternalModel(parent,file);
        timer.stop();
        verify("关闭关联保留原工程",!accepted && stage==4 && original==current());
        int pieces=0;
        for (auto it=groups.begin();it!=groups.end();++it) for (const auto& value:it.value().toArray()) {
            auto ref=value.toString();
            if (QDir::isRelativePath(ref)) ref=QFileInfo(source).dir().filePath(ref);
            opts.geometryOverrides[it.key()]<<ref;
            ++pieces;
        }
        const auto preview=inspect(file,opts);
        write(output.filePath("assembly-map.json"),QJsonDocument(preview.report()).toJson());
        QString error;
        verify("几何关联后来源完整",preview.canImport() && preview.unchanged(error) &&
              preview.geometryLinks.size()==groups.size(),error+QString("　%1 组，%2 份几何").arg(groups.size()).arg(pieces));
        if (!preview.canImport()) return;
        const auto msg=importAsVariant(current(),preview);
        verify("载入所选实体",msg.isEmpty(),msg);
        if (!msg.isEmpty()) return;
        auto* md=current();
        auto& rec=mxMotionRecord(md);
        syncRecordToDocument(md,rec);
        const auto doc=rec.extDoc;
        const auto actual=md->getMeshData()->getAllPartIds();
        QSet<int> expected;
        for (const auto& item:doc.root["modelMigration"].toObject()["shapes"].toArray())
            expected.insert(item.toObject()["bodyId"].toInt(-1));
        bool correct=expected.size()==doc.bodyPartBindings.size() && actual.size()==expected.size();
        for (int id:expected) correct&=doc.bodyPartBindings.value(id).size()==1;
        verify("每个运动体只绑定自己的零件",correct,QString::number(actual.size()));
        captureModel("assembly");
        NativeMotionInput input;
        const bool ready=prepareBaseNativeMotion(md,rec,0,input,error);
        verify("工作台选取真实接触网格",ready && input.geometry && !input.geometry->bodyMeshes.empty(),error);
        if (!ready) return;
        auto parts=input.document.root["motionData"].toObject();
        auto sim=parts["scenarios"].toArray().first().toObject();
        const double end=spec["endTime"].toDouble(.01);
        const double step=spec["stepSize"].toDouble(.0001);
        if (!(step>0 && end>=step && end/step<=50000)) {verify("试算参数",false);return;}
        sim["endTime"]=end;sim["stepSize"]=step;
        if (spec["dynamicOnly"].toBool()) sim["analysisType"]="Dynamic";
        parts["scenarios"]=QJsonArray{sim};
        input.document.root["motionData"]=parts;
        input.scenario.duration=end;input.scenario.step=step;
        RigidResult history;
        auto actualRun=solve(input,&history);
        QJsonArray columns;
        for (const auto& c:history.channels) {
            if ((c.sourceType=="pulleyCables" && (c.variable.startsWith("WrapAngle_") || c.variable=="MaxTension" ||
                 c.variable=="MinTension" || c.variable=="TotalLength" || c.variable.startsWith("PulleyLoss_") ||
                    c.variable.startsWith("SpanTension_") || c.variable.startsWith("PulleyMoment_") ||
                    c.variable.startsWith("PulleySlip_") || c.variable=="CableLengthRate")) ||
                (c.sourceType=="bodies" && (c.variable=="Position" || c.variable=="Rotation")) ||
                c.sourceType=="contacts" || c.sourceType=="scalarForces") {
                QJsonArray series;
                for (double entry:c.values) series.append(entry);
                columns.append(QJsonObject{{"type",c.sourceType},{"id",c.sourceId},{"name",c.variable},{"unit",c.unit},
                    {"components",c.components},{"series",series}});
            }
        }
        actualRun["history"]=columns;
        QJsonArray times;
        for (const auto& frame:history.frames) times.append(frame.seconds);
        actualRun["seconds"]=times;
        actualRun["experiment"]=sim;
        actualRun["sourceAnalysis"]=doc.collection("scenarios").at(0).toObject();
        write(output.filePath("assembly-dynamics.json"),QJsonDocument(actualRun).toJson());
        verify("装配体真实网格试算",actualRun["ok"].toBool() && actualRun["frames"].toInt()>1 &&
               !history.frames.empty() && std::abs(history.frames.back().seconds-end)<1.e-8,
               actualRun["error"].toString()+QStringLiteral("　%1 帧").arg(actualRun["frames"].toInt()));
    }
    void workbench(QWidget* parent)
    {
        const auto file=QDir(fixtures).filePath("rod.acf");
        auto* initial=current();
        dialog(parent,output.filePath("系统命令.cmd"),false,true,"blocked");
        verify("关闭错误预检保留工程",initial==current());
        if (!dialog(parent,file,true,false,"paired")) return;
        auto* md=current();
        if (!md) {verify("活动模型",false);return;}
        auto& rec=mxMotionRecord(md);
        captureModel("paired");
        syncRecordToDocument(md,rec);
        const auto doc=rec.extDoc;
        const auto manifest=doc.root.value("modelMigration");
        const auto count=rec.undoEdits.size();
        verify("模型树已接收原生运动体与副",rec.bodies.getAllIDs().size()==2 && rec.joints.getAllIDs().size()==1 &&
            rec.markers.getAllIDs().size()==5 && count==1 && !manifest.toObject().isEmpty());
        const auto readBack=[&](const QString& action) {
            NativeMotionInput input;
            QString error;
            if (!prepareBaseNativeMotion(md,rec,0,input,error)) {verify(action+" 准备",false,error);return QJsonObject{};}
            const auto result=solve(input);
            verify(action+" 求解",result["ok"].toBool() && result["frames"].toInt()==101,result["error"].toString());
            write(output.filePath(action+".json"),QJsonDocument(result).toJson());
            return result;
        };
        const auto first=readBack("initial");
        verify("工作台和直接输入位移一致",std::abs(rodY(first)-rodY(solve(bench(doc,.01,.0001))))<1.e-7,
               QString::number(rodY(first),'g',14));
        QString error;
        const auto save=output.filePath("rod.motion.json");
        NativeMotionDocument reread;
        verify("导出后重开并保留来源",writeNativeMotionDocument(save,doc,error) &&
            readNativeMotionDocument(save,reread,error) && reread.root.value("modelMigration")==manifest &&
            reread.collection("bodies")==doc.collection("bodies"),error);
        if (!rec.undoEdits.empty()) {
            write(output.filePath("before_undo.json"),QJsonDocument(rec.extDoc.root).toJson());
            write(output.filePath("undo_expected.json"),QJsonDocument(rec.undoEdits.back().after.root).toJson());
        }
        const bool undo=undoTrialEdit(md);
        verify("单步撤销导入",undo && mxMotionRecord(md).bodies.getAllIDs().empty() &&
            !mxMotionRecord(md).extDoc.root.contains("modelMigration") && md->getMeshData()->getAllPartIds().empty(),
            QString("undo %1  bodies %2  parts %3  saved %4").arg(undo).arg(int(rec.bodies.getAllIDs().size()))
                .arg(int(md->getMeshData()->getAllPartIds().size()))
                .arg(md->getGeoManager()->getGeoPartMgr()->getPartList().size()));
        const bool redo=undo && undoTrialEdit(md,true);
        verify("重做恢复来源和对象",redo && mxMotionRecord(md).extDoc.root.value("modelMigration")==manifest &&
            mxMotionRecord(md).bodies.getAllIDs().size()==2);
        if (!redo) return;
        auto revised=mxMotionRecord(md).extDoc;
        auto data=revised.root["motionData"].toObject();
        auto bodies=data["bodies"].toArray();
        for (int i=0;i<bodies.size();++i) {
            auto row=bodies.at(i).toObject();
            if (row["id"]==1) {row["mass"]=4.;bodies[i]=row;}
        }
        data["bodies"]=bodies;
        revised.root["motionData"]=data;
        commitTrialEdit(md,revised,"修改刚杆质量");
        const auto changed=readBack("edited");
        verify("改参引起可预期的惯性变化",std::abs(rodY(changed))>1.2*std::abs(rodY(first)) &&
            std::abs(rodY(changed))<1.3*std::abs(rodY(first)));
        dialog(parent,file,true,false,"repeated",true);
        verify("重复导入后质量保留",md==current() && rec.extDoc.entity("bodies",1)["mass"]==4. &&
            rec.undoEdits.size()==count+1);
        dialog(parent,QDir(fixtures).filePath("rod.cmd"),false,false,"canceled");
        verify("取消有效导入不生成模型",md==current() && rec.undoEdits.size()==count+1);
        if (dialog(parent,QDir(fixtures).filePath("rod.cmd"),true,false,"command")) {
            captureModel("command");
            verify("已有工程不覆盖",current()!=md && rec.extDoc.entity("bodies",1)["mass"]==4. &&
                   mxMotionRecord(current()).extDoc.root.value("modelMigration").toObject()["format"]=="CMD");
        }
    }
};
} // namespace

int runChecks(QWidget* mainWindow,const QString& output)
{
    Checks run;
    run.output=QDir(output);
    const auto report=run.output.filePath("migration.json");
    if (QFileInfo::exists(report) || QFileInfo::exists(run.output.filePath("progress.txt"))) return 3;
    const auto replay=option("--migration-replay");
    if (!replay.isEmpty()) {
        try {run.replay(replay);}
        catch (const std::exception& e) {run.verify("独立复算",false,QString::fromUtf8(e.what()));}
        catch (...) {run.verify("独立复算",false,"未完成计算，请检查求解诊断");}
        const QJsonObject data{{"version",1},{"ok",run.ok},{"replay",true},{"files",run.files},
                               {"batch",run.batchStatus},{"checks",run.checks}};
        if (!write(report,QJsonDocument(data).toJson())) return 2;
        return run.ok?0:1;
    }
    const auto source=option("--migration-directory");
    run.fixtures=option("--migration-fixtures");
    const bool only=QCoreApplication::arguments().contains("--migration-preview");
    run.verify("样本目录",!source.isEmpty() && QDir(source).exists());
    if (run.ok) run.batch(source,only);
    if (!only) {
        run.verify("校核文件",!run.fixtures.isEmpty() && QDir(run.fixtures).exists());
        if (!run.fixtures.isEmpty() && QDir(run.fixtures).exists()) {
            run.examples();
            run.scheduleChecks();
            run.accelerationChecks();
            run.algebraicChecks();
            run.discreteChecks();
            run.feedbackChecks();
            run.portChecks();
        run.tableChecks();
        run.unitChecks();
        run.filteredForceChecks();
        run.stopChecks();
        run.startChecks();
        run.loadNetworkChecks();
        run.revisionChecks();
        run.transmissionChecks();
        run.transmissionOffsets();
            run.reportChecks();
            run.batchChecks();
            run.reviewChecks();
            run.mechanics();
            run.winchChecks(QCoreApplication::arguments().contains("--migration-winch"));
            const auto modalSource=option("--migration-modal-source");
            if (!modalSource.isEmpty()) run.modalTests(modalSource);
            run.markerFieldReference();
            run.appliedLoadReference();
            run.contactReference();
            run.tangentRates();
            run.spinningReference();
            run.designModels();
            if (!QCoreApplication::arguments().contains("--migration-no-ui")) {
                run.reviewUi(mainWindow);
                run.workbench(mainWindow);
                run.parameterUi(mainWindow);
                run.revisionUi(mainWindow);
                run.transmissionUi(mainWindow);
                run.portability();
                run.batchUi(mainWindow);
                run.elementsUi(mainWindow,true);
                run.stopUi(mainWindow);
                run.loadNetworkUi(mainWindow);
                run.elementsUi(mainWindow,false);
                run.contactUi(mainWindow);
                run.scheduleUi(mainWindow);
                run.feedbackUi(mainWindow);
                run.portUi(mainWindow);
                run.tableUi(mainWindow);
                run.unitUi(mainWindow);
                if (!modalSource.isEmpty()) run.modalUi(mainWindow);
                run.trustedDatabaseUi(mainWindow,option("--migration-trusted-database"));
                run.discreteUi(mainWindow,option("--migration-trusted-discrete"));
                const auto models=option("--migration-trial-models");
                if (!models.isEmpty()) run.trialModels(mainWindow,models);
                const auto assembly=option("--migration-assembly");
                if (!assembly.isEmpty()) run.assembly(mainWindow,assembly);
            }
        }
    }
    const QJsonObject data{{"version",1},{"ok",run.ok},{"previewOnly",only},
                           {"files",run.files},{"batch",run.batchStatus},{"checks",run.checks},{"differences",run.differences}};
    if (!write(report,QJsonDocument(data).toJson())) return 2;
    return run.ok?0:1;
}
} // namespace MxMotionExt::Migration
