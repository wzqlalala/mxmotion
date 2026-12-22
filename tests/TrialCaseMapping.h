#pragma once
#pragma execution_character_set("utf-8")

#include <QCheckBox>
#include <QComboBox>
#include <QPushButton>
#include <QListWidget>
#include <QLabel>
#include <QLineEdit>
#include <QFileDialog>
#include <QTimer>
#include <QApplication>
#include <QSpinBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace MxCaseRegression {
inline bool writeText(const QString& file,const QByteArray& bytes) {
    QFile f(file);
    return !f.exists() && f.open(QIODevice::WriteOnly) && f.write(bytes)==bytes.size() && f.flush();
}

template<class Tap>
inline QByteArray fileDialog(QPushButton* button,const QString& path,bool save,Tap tap)
{
    const auto name=QFileInfo(path);
    if (!button || !button->isEnabled() || !button->isVisible() || name.exists()==save) return {};
    const auto original=qApp->testAttribute(Qt::AA_DontUseNativeDialogs);
    qApp->setAttribute(Qt::AA_DontUseNativeDialogs,true);
    bool accepted=false;
    QTimer timer;
    QObject::connect(&timer,&QTimer::timeout,&timer,[&] {
        auto* file=qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        if (!file) return;
        timer.stop();
        if ((file->acceptMode()==QFileDialog::AcceptSave)!=save) {file->reject();return;}
        QObject::connect(file,&QDialog::accepted,&timer,[&,file]{
            const auto paths=file->selectedFiles();
            accepted=paths.size()==1 && QFileInfo(paths.first()).absoluteFilePath()==name.absoluteFilePath();
        });
        file->setDirectory(name.absolutePath());
        if (auto* field=file->findChild<QLineEdit*>("fileNameEdit")) field->setText(name.fileName());
        else file->selectFile(path);
        QMetaObject::invokeMethod(file,"accept",Qt::DirectConnection);
    });
    QTimer::singleShot(4500,&timer,[]{if (auto* file=qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) file->reject();});
    timer.start(100);
    tap(button);
    timer.stop();
    qApp->setAttribute(Qt::AA_DontUseNativeDialogs,original);
    if (!accepted) return {};
    QFile f(path);
    return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};
}

template<class Test,class Tap,class Wait,class Visible>
inline void checkMapping(QWidget* panel,const QDir& out,const QString& prefix,const QString& json,
                         Test test,Tap tap,Wait wait,Visible visible)
{
    auto* mode=panel->findChild<QComboBox*>("mxLoadPanelModeCombo");
    if (!mode) {test("结构载荷映射入口",false,{});return;}
    mode->setCurrentIndex(mode->findText("结构载荷映射"));
    wait();
    auto* load=panel->findChild<QPushButton*>("mxCaseFileBrowse");
    auto* readGrid=panel->findChild<QPushButton*>("mxCaseGridBrowse");
    auto* select=panel->findChild<QComboBox*>("mxMappingFormat");
    auto* names=panel->findChild<QLineEdit*>("mxMappingSurfaceNames");
    auto* joints=panel->findChild<QListWidget*>("mxMappingJoints");
    auto* surfaces=panel->findChild<QListWidget*>("mxMappingSurfaces");
    auto* start=panel->findChild<QSpinBox*>("mxMappingFirstNode");
    auto* generate=panel->findChild<QPushButton*>("mxGenerateRbe3StaticCasesBtn");
    auto* state=panel->findChild<QLabel*>("mxMappingStatus");
    auto* scenario=panel->findChild<QComboBox*>("mxLoadScenario");
    if (!load || !readGrid || !names || !joints || !surfaces || !start || !generate || !state || !select || !scenario) {
        test("结构载荷映射控件",false,{});return;
    }
    test("未选工况不生成结构文件",!scenario->isVisible() && !generate->isEnabled() && visible(load),state->text());
    const auto read=[&](QPushButton* b,const QString& file) {fileDialog(b,file,false,tap);wait();};
    const auto save=[&](const QString& file) {const auto contents=fileDialog(generate,file,true,tap);wait();return contents;};
    read(load,json);
    test("已载入工况，承载面不可省略",joints->count()==1 && visible(names) && !generate->isEnabled(),state->text());
    if (joints->count()!=1) return;
    names->setText("Ring_A, ring_a");
    test("面名重名与顺序无关",!generate->isEnabled() && state->text().contains("重复"),state->text());
    names->setText("Ring_A, Ring_B");
    test("手动指定承载面需标注未核对",generate->isEnabled() && state->text().contains("未对照"),state->text());
    const auto path=[&](const QString& suffix){return out.filePath(prefix+suffix);};
    const auto grid=path("-grid.inp");
    const auto raw=QByteArray("*Node\n11,0,0,0\n12,0,30,0\n13,0,0,30\n14,30,0,0\n"
        "*Element, type=C3D4\n101,11,12,13,14\n*Surface, Name=Inner\n101,S1\n"
        "*Surface, Type=Element, Name=Outer\n101,S2\n*Surface, Type=Node, Name=Wrong\n11,\n");
    test("写入接收模型测试夹具",writeText(grid,raw),grid);
    read(readGrid,grid);
    test("读取两张真实单元面，排除节点面",surfaces->count()==2 && visible(surfaces) &&
         !names->isVisible() && !generate->isEnabled(),state->text());
    if (surfaces->count()!=2) return;
    for (int i=0;i<2;++i) surfaces->item(i)->setCheckState(Qt::Checked);
    start->setValue(11);wait();
    test("接收模型同号节点阻止导出",!generate->isEnabled() && state->text().contains("11"),state->text());
    start->setValue(811);wait();
    test("已选两面可在窄面板导出",generate->isEnabled() && visible(generate) && visible(joints) &&
         visible(readGrid) && visible(select),state->text());
    joints->item(0)->setCheckState(Qt::Unchecked);wait();
    test("未勾选运动副拒绝生成",!generate->isEnabled(),state->text());
    joints->item(0)->setCheckState(Qt::Checked);wait();
    panel->grab().save(path("-mapping.png"));
    const auto bytes=save(path("-mapped.inp"));
    test("多面并集分布耦合与完整载荷步",bytes.contains("NAME=MX_LOAD_UNION_811") &&
         bytes.contains("INNER\nOUTER\n") && bytes.contains("REF NODE=811, SURFACE=MX_LOAD_UNION_811") &&
         bytes.contains("*DISTRIBUTING\n1, 6\n") && bytes.contains("*CLOAD, OP=NEW") &&
         bytes.contains("811, 6, ") && !bytes.contains("FACE_1"),state->text());
    select->setCurrentIndex(1);wait();
    test("MX 只写参考节点并明确连接条件",!surfaces->isVisible() && !readGrid->isVisible() &&
         state->text().contains("连接参考节点"),state->text());
    const auto mx=save(path("-mapped.mx"));
    test("按用户编号写入节点和载荷",mx.contains("*node") && mx.contains("811, 6, ") && mx.contains("*subcase") &&
         !mx.contains("*rbe3"),state->text());
    select->setCurrentIndex(0);wait();
    test("切回后面名分配保留",generate->isEnabled() && surfaces->isVisible() &&
         surfaces->item(1)->checkState()==Qt::Checked,state->text());
    const auto invalid=path("-broken.json");
    const auto damaged=QByteArray("{\"cases\":[{}]}");
    const bool written=writeText(invalid,damaged);
    // 回到工况输入行后再点击，区分对话框未打开和读取后未清空。
    const bool selected=written && visible(load) && fileDialog(load,invalid,false,tap)==damaged;
    wait();
    test("重新选择不完整的工况文件",selected,invalid);
    test("无效文件清空上次工况和可写状态",!generate->isEnabled() && joints->count()==0 && !names->isVisible(),state->text());
    mode->setCurrentIndex(0);
    wait();
}
} // namespace MxCaseRegression
