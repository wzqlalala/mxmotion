#pragma once
#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollBar>
#include <QTableWidget>
#include <QTabWidget>
#include <QJsonDocument>
#include <QFile>
#include <QTimer>
#include <QTreeWidget>

// 重名缸用编号区分。单缸也不能因为活塞直径和行程都是长度就互相代用。
inline bool checkParameterMatching(MotionOcc::NativeMotionDocument doc)
{
    using MotionOcc::ParameterExchange::matchTargets;
    struct Row { QString name,unit="m",currentValue="0.04",targetBinding,valueType="Real"; };
    auto data=doc.root["motionData"].toObject();
    auto cylinders=data["hydraulicCylinders"].toArray();
    if(cylinders.size()!=2)return false;
    for(int i=0;i<cylinders.size();++i){
        auto cylinder=cylinders[i].toObject();
        cylinder["name"]="作动缸";cylinders[i]=cylinder;
    }
    data["hydraulicCylinders"]=cylinders;
    doc.root["motionData"]=data;
    const QString first="hydraulicCylinders:1:pistonDiameter";
    const QString second="hydraulicCylinders:2:pistonDiameter";
    QVector<Row> qualified{{"pistonDiameter"},{"hydraulicCylinders.2.pistonDiameter"},
                           {"hydraulicCylinders:99:pistonDiameter"}};
    if(matchTargets(qualified,doc)!=1 || qualified[1].targetBinding!=second)return false;
    cylinders.removeLast();
    data["hydraulicCylinders"]=cylinders;
    doc.root["motionData"]=data;
    QVector<Row> unique{{"pistonStroke"},{"pistonDiameter"},{"hydraulicCylinders.99.rodDiameter"}};
    if(matchTargets(unique,doc)!=1 || unique[1].targetBinding!=first)return false;
    MotionOcc::ParameterExchange::SourcePolicy explicitEmpty;
    explicitEmpty.read(QJsonObject{{"parameters",QJsonArray{QJsonObject{{"name","pistonDiameter"},{"targetBinding",""}}}}});
    QVector<Row> unbound{{"pistonDiameter"}};
    if(matchTargets(unbound,doc,false,explicitEmpty)!=0 || matchTargets(unbound,doc)!=1)return false;
    QVector<Row> occupied{{"pistonDiameter"}};
    if(matchTargets(occupied,doc,false,{},{{first,"现有参数表"}})!=0)return false;
    QVector<Row> claimed{{"D","m","0.04","hydraulicCylinders:1.pistonDiameter"},{"缸径"}};
    if(matchTargets(claimed,doc)!=1 || claimed[0].targetBinding!=first || !claimed[1].targetBinding.isEmpty())return false;
    QVector<Row> duplicate{{"pistonDiameter"},{"pistonDiameter"}};
    QVector<Row> aliases{{"缸径"},{"pistonDiameter"}};
    QVector<Row> mismatch{{"pistonDiameter","N","40"}};
    return matchTargets(duplicate,doc)==0 && matchTargets(aliases,doc)==0 && matchTargets(mismatch,doc)==0;
}

// 使用练习 21 当前面板，从正装缸更换到反装缸，再撤销选择、解除和恢复。
// 不依赖翻译后的项目名称，核对的是完整三维属性键及工程内实际保存的映射。
template<class KeyReader>
bool checkParameterEditing(QWidget* panel,QTableWidget* table,const QDir& out,KeyReader binding,QString& why)
{
    auto settle=[]{
        QEventLoop wait; QTimer::singleShot(85,&wait,&QEventLoop::quit);wait.exec();
    };
    const QString first="hydraulicCylinders:1:pistonDiameter";
    const QString second="hydraulicCylinders:2:pistonDiameter";
    const QString rod="hydraulicCylinders:1:rodDiameter";
    QPointer<QTableWidget> guard(table);
    auto* start=panel->findChild<QPushButton*>("mxChooseParameterTarget");
    auto* clear=panel->findChild<QPushButton*>("mxUnbindParameter");
    auto* tree=panel->findChild<QTreeWidget*>("mxTargetTree");
    auto* edit=panel->findChild<QLineEdit*>("mxTargetSearch");
    auto* preview=panel->findChild<QLabel*>("mxTargetPreview");
    auto* apply=panel->findChild<QPushButton*>("mxTargetApply");
    auto* cancel=panel->findChild<QPushButton*>("mxTargetCancel");
    auto* picker=panel->findChild<QWidget*>("mxParameterPicker");
    if(!start || !clear || !tree || !edit || !preview || !apply || !cancel || !picker){
        why="缺少绑定区控件。";return false;
    }
    auto go=[&](const QString& key){
        for(QTreeWidgetItemIterator it(tree);*it;++it)
            if((*it)->data(0,Qt::UserRole).toString()==key) {
                tree->setCurrentItem(*it);
                tree->scrollToItem(*it);settle();
                return true;
            }
        return false;
    };
    table->setCurrentCell(0,0);settle();
    bool ok=table->horizontalScrollBar()->maximum()==0 && binding()==first;
    start->click();settle();
    if(!guard || QApplication::activeModalWidget() || !tree->isVisible()){
        why="未在参数栏打开三维目标。";return false;
    }
    const bool collision=go(rod) && !apply->isEnabled() && preview->text().contains("杆径");
    edit->setText("缸径");settle();
    const bool candidate=go(second) && apply->isEnabled() && preview->text().contains("40 mm") &&
        binding()==first && picker->grab().save(out.filePath("parameter-target.png"));
    const bool visible=apply->visibleRegion().contains(apply->rect().center()) && cancel->visibleRegion().contains(cancel->rect().center());
    cancel->click();settle();
    const bool cancelled=guard && !tree->isVisible() && binding()==first;
    if(!guard)return false;
    start->click();settle();
    const bool found=go(second);
    if(found && apply->isEnabled()){apply->click();settle();}
    const bool replaced=guard && binding()==second;
    if(!guard)return false;
    clear->click();settle();
    const bool cleared=guard && binding().isEmpty() && !clear->isEnabled();
    if(!guard)return false;
    start->click();settle();
    if(go(first) && apply->isEnabled()){apply->click();settle();}
    const bool restored=guard && binding()==first && !tree->isVisible();
    why=QString("原值与表宽 %1，已占用 %2，预览 %3，操作区 %4，取消 %5，替换 %6，解除 %7，还原 %8。")
        .arg(ok).arg(collision).arg(candidate).arg(visible).arg(cancelled).arg(replaced).arg(cleared).arg(restored);
    return ok && collision && candidate && visible && cancelled && replaced && cleared && restored;
}

// 在练习 21 上临时增删输入与输出，逐次检查实际工程。最后恢复无端口状态。
template<class Reader>
bool checkPortEditing(QWidget* panel,const QDir& out,Reader package,QString& detail)
{
    using namespace MotionOcc::ParameterExchange;
    auto* tabs=panel->findChild<QTabWidget*>("mxElectroPortsTab");
    auto* add=panel->findChild<QPushButton*>("mxAddImportPort");
    auto* remove=panel->findChild<QPushButton*>("mxRemoveImportPort");
    auto* wide=panel->findChild<QPushButton*>("mxElectroPopoutBtn");
    if(!tabs || !add || !remove || !wide){detail="未找到端口或展开按钮。";return false;}
    bool ok=true;
    for(int t:{0,1}){
        tabs->setCurrentIndex(t);
        QApplication::processEvents();
        auto* table=qobject_cast<QTableWidget*>(tabs->currentWidget());
        if(!table || table->rowCount()!=0 || remove->isEnabled()){detail="端口初值异常。";return false;}
        add->click();QApplication::processEvents();
        if(table->rowCount()!=1 || !remove->isEnabled() || !table->item(0,3)){
            detail="新增端口未选中。";return false;
        }
        const auto unit=t?"N":"mm";
        const auto channel=t?"sensors:10":"controlInputs:1";
        table->item(0,1)->setText(unit);
        table->item(0,2)->setText(channel);
        table->item(0,3)->setText(t?"反力":"输入位移");
        QApplication::processEvents();
        const auto rows=portRows(package(),t!=0).toArray();
        const auto row=rows.isEmpty()?QJsonObject():rows.first().toObject();
        const bool filled=rows.size()==1 && portName(row)==(t?"y_1":"u_1") && portChannel(row)==channel &&
            row["unit"]==unit && row["description"]==(t?"反力":"输入位移") && table->horizontalScrollBar()->maximum()==0;
        detail+=QString("列数 %1 端口 %2 写入 %3 ").arg(table->columnCount()).arg(t).arg(filled);
        ok=ok && filled && tabs->grab().save(out.filePath(QString("io-ports-%1.png").arg(t)));
        table->clearSelection();
        remove->click();
        if(table->rowCount()!=1 || remove->isEnabled()){detail+="未选择时删除了端口。";return false;}
        table->selectRow(0);remove->click();QApplication::processEvents();
        ok=ok && !table->rowCount() && portRows(package(),t!=0).toArray().isEmpty();
    }
    tabs->setCurrentIndex(0);
    bool seen=false;
    auto* timer=new QTimer(panel);
    timer->setSingleShot(true);
    QObject::connect(timer,&QTimer::timeout,panel,[&]{
        auto* dialog=QApplication::activeModalWidget();
        if(!dialog)dialog=wide->window()->findChild<QWidget*>("mxParameterDetails");
        if(dialog){
            auto* view=dialog->window()->findChild<QTableWidget*>("mxParameterDetails");
            if(view){
                seen=view->rowCount()==6 && view->columnCount()==8 && view->item(0,6) &&
                     view->item(0,6)->text().contains("40 mm") && view->item(0,5)->text().contains("正装作动缸") &&
                     !view->item(0,5)->text().contains('#') &&
                     !(view->item(0,4)->flags()&Qt::ItemIsEditable) && view->item(0,2)->flags()&Qt::ItemIsEditable &&
                     dialog->window()->grab().save(out.filePath("parameter-details.png"));
            }
            if(dialog->window()!=panel->window())dialog->window()->close();
        }
    });
    timer->start(320);
    wide->click();
    timer->stop();delete timer;
    detail+=QString("展开 %1").arg(seen);
    return ok && seen;
}

// 使用带有局部状态和计算量的 XML 及两种旧端口格式，验证实际导入与导出路径。
template<class Convert>
bool checkParameterFiles(const QDir& out,Convert convert,QString& detail)
{
    using namespace MotionOcc::ParameterExchange;
    auto store=[](const QString& file,const QByteArray& value) {
        QFile f(file);
        return f.open(QIODevice::WriteOnly|QIODevice::Truncate) && f.write(value)==value.size();
    };
    const auto file=out.filePath("mixed-parameters.xml");
    const QByteArray xml=R"(<fmiModelDescription fmiVersion="2.0" modelName="试用" guid="trial">
      <ModelVariables>
        <ScalarVariable name="pistonDiameter" valueReference="1" causality="local" variability="continuous"><Real unit="m" start="0.01"/></ScalarVariable>
        <ScalarVariable name="rodDiameter" valueReference="2" causality="calculatedParameter" variability="fixed"><Real unit="m"/></ScalarVariable>
        <ScalarVariable name="initialStroke" valueReference="3" variability="fixed"><Real unit="m" start="0.01"/></ScalarVariable>
        <ScalarVariable name="stiffness" valueReference="4" causality="parameter" variability="fixed"><Real unit="N/m" start="700"/></ScalarVariable>
        <ScalarVariable name="u" valueReference="5" causality="input"><Real unit="mm" start="0"/></ScalarVariable>
        <ScalarVariable name="y" valueReference="6" causality="output"><Real unit="N"/></ScalarVariable>
      </ModelVariables>
    </fmiModelDescription>)";
    QJsonObject actual;
    if(!store(file,xml) || !convert(file,actual,detail))return false;
    const auto params=actual["parameters"].toArray();
    if(params.size()!=1 || params.first().toObject()["name"]!="stiffness" ||
       actual["inputPorts"].toArray().size()!=1 || actual["outputPorts"].toArray().size()!=1){
        detail+="局部、计算或未声明变量进入了可写参数。";return false;
    }
    const QJsonObject legacy{{"modelName","端口测试"},{"defaultStepSize",0.002},{"autoSyncToSolver",false},
          {"parameters",QJsonArray{QJsonObject{{"name","pistonDiameter"},{"currentValue","0.04"},{"unit","m"},{"targetBinding",""}}}},
          {"inputPorts",QJsonArray{QJsonObject{{"name","u"},{"motionBinding","controlInputs:1"},{"unit","mm"},{"description","位移"}}}},
          {"outputPorts",QJsonArray{QJsonObject{{"name","y"},{"binding","sensors:10"},{"unit","N"},{"description","反力"}}}}};
    const auto json=out.filePath("ports-old.json");
    if(!store(json,QJsonDocument(legacy).toJson()) || !convert(json,actual,detail))return false;
    const auto a=actual["inputPorts"].toArray();
    const auto b=actual["outputPorts"].toArray();
    if(a.size()!=1 || b.size()!=1 || actual["parameters"].toArray().size()!=1 || actual["autoSyncToSolver"].toBool(true)){
        detail+="端口、同步设置或参数数量不符。";return false;
    }
    const auto in=a.first().toObject(),ret=b.first().toObject();
    const auto item=actual["parameters"].toArray().first().toObject();
    if(item["defaultValue"]!="0.04" || item["currentValue"]!="0.04"){
        detail+="仅提供当前值时恢复默认值错误。";return false;
    }
    SourcePolicy policy;
    policy.read(actual);
    const auto nested=QJsonObject{{"oneDimPackage",QJsonObject{{"portDetails",QJsonObject{{"inputs",a},{"outputs",b}}}}}};
    const auto cleared=QJsonObject{{"oneDimPackage",QJsonObject{{"inputPorts",QJsonArray()}}},{"inputPorts",a}};
    return portChannel(in)=="controlInputs:1" && in["unit"]=="mm" && in["description"]=="位移" &&
        portChannel(ret)=="sensors:10" && ret["unit"]=="N" && ret["description"]=="反力" &&
        policy.unbound.contains("pistonDiameter") && policy.syncDeclared &&
        hasStoredData(nested) && hasStoredData(cleared) && !hasStoredData(QJsonObject{{"inputPorts",QJsonArray()}}) &&
        portRows(nested,false).toArray()==a && portRows(nested,true).toArray()==b && portRows(cleared,false).toArray().isEmpty();
}
