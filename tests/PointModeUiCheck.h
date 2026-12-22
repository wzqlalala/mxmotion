#pragma once
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QFile>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QPointer>
#include <QThread>
#include <QUuid>

namespace PointModeUiCheck {
inline void settle(int ms=120) {
    QElapsedTimer watch; watch.start();
    do {
        QCoreApplication::processEvents(QEventLoop::AllEvents,12);
        QThread::msleep(3);
    } while (watch.elapsed()<ms);
}
inline QComboBox* visible(const QString& name,int* number=nullptr) {
    QComboBox* result=nullptr;
    int count=0;
    for (auto* w:QApplication::allWidgets()) {
        if (w->objectName()!=name || !w->isVisible()) continue;
        if (auto* box=qobject_cast<QComboBox*>(w)) {result=box;++count;}
    }
    if(number)*number=count;
    return count==1?result:nullptr;
}
// 经控件按键路径触发 activated，不直接发信号，不直接写入模型。
inline bool moveOne(QComboBox* combo,int step) {
    if(!combo || !combo->isEnabled() || !combo->isVisible())return false;
    QPointer<QComboBox> box(combo);
    const int at=combo->currentIndex();
    if(at<0 || at+step<0 || at+step>=combo->count())return false;
    const int code=step>0?Qt::Key_Down:Qt::Key_Up;
    QKeyEvent press(QEvent::KeyPress,code,Qt::NoModifier);
    QKeyEvent release(QEvent::KeyRelease,code,Qt::NoModifier);
    QApplication::sendEvent(combo,&press);
    if(box)QApplication::sendEvent(box.data(),&release);
    settle();
    // 类型切换允许原面板被重建，调用方必须再查实时对象和控件。
    return press.isAccepted() && (!box || box->currentIndex()==at+step);
}
template<class Load,class Save,class Read,class Open,class Undo,class Test>
bool run(const QDir& dst,const QString& source,const QString& kindName,
         Load load,Save save,Read read,Open open,Undo undo,Test test) {
    const QString modeName="mxVectorActionPointMode";
    const auto check=[&](bool ok,const QString& stage,const QString& why=QString()){
        test(ok,"POINT-"+stage,why);
        return ok;
    };
    const QString folder=dst.absoluteFilePath("point-"+QUuid::createUuid().toString(QUuid::WithoutBraces));
    if(!check(QFileInfo(source).isFile() && QDir().mkpath(folder),"SOURCE",source+" -> "+folder))return false;
    QString error;
    const auto rowText=[](const QJsonObject& row){
        return QString::fromUtf8(QJsonDocument(row).toJson(QJsonDocument::Compact)).left(600);
    };
    auto neutral=[](const QJsonObject& row){
        return row.value("actionPointMode").toString("GlobalFixed")=="GlobalFixed"
            && (!row.contains("actionPointMode") || row.value("actionPointMode").isString());
    };
    if(!check(load(source,error),"IMPORT",error))return false;
    const auto origin=read();
    const auto point=origin.value("actionPoint").toObject();
    const auto direction=origin.value("direction").toObject();
    if(!check(origin.value("id").toInt(-1)==1 && origin.value("loadType")=="Force" &&
              origin.value("bodyId").toInt(-1)==1 && origin.value("magnitude").toDouble()==10. &&
              point.value("x").toDouble()==100. && direction.value("y").toDouble()==1. &&
              neutral(origin),"FIXTURE",rowText(origin)))return false;
    const auto intact=[&](const QJsonObject& row,bool follows) {
        if(row.value("id").toInt(-1)!=1 || row.value("loadType")!="Force" ||
            (follows ? row.value("actionPointMode")!="BodyFixed" : !neutral(row))) return false;
        for(const char* k:{"actionPoint","direction","bodyId","magnitude","cadReferences"})
            if(row.value(k)!=origin.value(k))return false;
        return row.value("directionMode").toString("GlobalFixed")==origin.value("directionMode").toString("GlobalFixed");
    };
    const auto panel=[&](bool follows,const QString& stage){
        const auto live=read();
        auto* box=visible(modeName);
        auto* kind=visible(kindName);
        const bool valid=box && kind && kind->currentText()=="矢量力" &&
            box->isEnabled() && box->count()==2 && box->currentData().toString()==(follows?"BodyFixed":"GlobalFixed")
            && box->currentText()==(follows?"随作用体":"世界固定");
        if(box)box->grab().save(QDir(folder).filePath(stage+".png"));
        return check(valid && intact(live,follows),stage,
            QString("mode=%1 kind=%2 ").arg(box?box->currentText():"-",kind?kind->currentText():"-")+rowText(live));
    };
    const auto edit=[&](){open();settle(180);};
    const auto toggle=[&](bool follows,const QString& stage){
        if(!check(moveOne(visible(modeName),follows?1:-1),stage+"-KEY"))return false;
        return panel(follows,stage);
    };
    edit();
    if(!panel(false,"INITIAL") || !toggle(true,"FOLLOW"))return false;
    for(bool redo:{false,true}) {
        const QString label=redo?"REDO":"UNDO";
        const bool moved=undo(redo);settle();
        const auto state=read();
        if(!check(moved && intact(state,redo),label+"-DOC",rowText(state)))return false;
        // 主版撤销可能关闭面板；Next 打开时应自行反显，禁止先重开掩盖失效。
        if(!visible(modeName))edit();
        if(!panel(redo,label+"-UI"))return false;
    }
    const auto store=[&](bool follows,const QString& tag){
        const auto path=QDir(folder).filePath(tag+"/"+tag+".motion.json");
        error.clear();
        const auto dir=QFileInfo(path).absoluteDir();
        if (!check(QDir().mkpath(dir.absolutePath()),tag+"-DIR",path))return QString();
        const auto name=QStringLiteral("support-moment.step");
        const QByteArray original("unrelated-part");
        QFile reserved(dir.filePath(name));
        if (follows) {
            if (!check(!reserved.exists() && reserved.open(QIODevice::WriteOnly) &&
                       reserved.write(original)==original.size(),tag+"-PREEXIST",reserved.fileName()))return QString();
            reserved.close();
        }
        const bool ok=!QFileInfo::exists(path) && save(path,error);
        if(!check(ok && QFileInfo(path).size()>0,tag+"-SAVE",path+" "+error))return QString();
        MotionOcc::NativeMotionDocument disk;
        const bool parsed=MotionOcc::readNativeMotionDocument(path,disk,error);
        const auto saved=disk.entity("vectorForces",1);
        const auto ref=disk.root.value("geometryExchange").toObject().value("stepFile").toString();
        const auto digest=[](const QString& p) {
            QFile f(p);
            if (!f.open(QIODevice::ReadOnly)) return QByteArray{};
            QCryptographicHash h(QCryptographicHash::Sha256);
            return h.addData(&f)?h.result():QByteArray{};
        };
        const auto hash=digest(QFileInfo(source).absoluteDir().filePath(name));
        const auto base=dir.canonicalPath()+"/";
        const auto actual=QFileInfo(disk.assetPath(ref)).canonicalFilePath();
        const bool independent=QDir::isRelativePath(ref) && actual.startsWith(base) &&
                               !hash.isEmpty() && digest(actual)==hash;
        if (!check(independent,tag+"-STEP",ref))return QString();
        if (follows && !check(reserved.open(QIODevice::ReadOnly) &&
                reserved.readAll()==original,tag+"-PRESERVE",reserved.fileName()))return QString();
        if(!check(parsed && intact(saved,follows),tag+"-DISK",error+" "+rowText(saved)))return QString();
        return path;
    };
    const auto bodyFile=store(true,"BODY");
    if(bodyFile.isEmpty() || !toggle(false,"WORLD"))return false;
    const auto worldFile=store(false,"WORLD");
    if(worldFile.isEmpty())return false;
    // 每次导入前都清空旧状态，并从相反模式重开，避免读到残留缓存。
    for(bool follows:{true,false}){
        const QString tag=follows?"BODY-REOPEN":"WORLD-REOPEN";
        error.clear();
        const bool ok=load(follows?bodyFile:worldFile,error);
        if(!check(ok,tag+"-IMPORT",error))return false;
        edit();
        if(!panel(follows,tag))return false;
    }
    if(!toggle(true,"BEFORE-TORQUE"))return false;
    auto* kind=visible(kindName);
    if(!check(kind && kind->itemText(kind->currentIndex()+1)=="矢量力矩" &&
             moveOne(kind,1),"TORQUE-KEY"))return false;
    const auto torque=read();
    kind=visible(kindName);
    int count=-1;visible(modeName,&count);
    if(kind)kind->grab().save(QDir(folder).filePath("torque-kind.png"));
    if(!check(kind && kind->currentText()=="矢量力矩" && count==0 &&
        torque.value("loadType")=="Torque" && !torque.contains("actionPointMode"),
        "TORQUE-HIDDEN",QString("visible=%1 ").arg(count)+rowText(torque)))return false;
    if(!check(moveOne(kind,-1),"FORCE-KEY"))return false;
    const auto restored=read();
    auto* combo=visible(modeName);
    const bool follow=restored.value("actionPointMode")=="BodyFixed";
    return check(combo && combo->isEnabled() && restored.value("id").toInt(-1)==1 &&
        restored.value("loadType")=="Force" && (follow || neutral(restored)) &&
        combo->currentData().toString()==(follow?"BodyFixed":"GlobalFixed") &&
        restored.value("actionPoint")==origin.value("actionPoint") && restored.value("bodyId")==origin.value("bodyId"),
        "FORCE-RESTORED",rowText(restored));
}
}
