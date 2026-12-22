#pragma once
#include "mFoldSection.h"
#include "NativePhysicalInput.h"
#include "UiMetrics.h"
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QPointer>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <functional>

namespace MxMotionUiCommon {
// 帧号面向用户从 1 开始，时刻以结果的真实首末时间为界。中止的结果不得跳到计划终时。
class FrameLocator final:public QWidget {
public:
    struct Range { int count; double start,end; };
    using Bounds=std::function<Range()>;
    using Jump=std::function<void(double,int)>;
    FrameLocator(MechMainWindow::FoldSection* box,Bounds range,Jump action):
        QWidget(box),section(box),bounds(std::move(range)),seek(std::move(action)) {
        setObjectName("mxAnimationLocator");
        auto* row=new QHBoxLayout(this);row->setContentsMargins(0,0,0,0);
        row->setSpacing(MxFunctions::UiMetrics::rowGap());
        mode=new QComboBox(this);mode->setObjectName("mxSeekMode");mode->addItems({"时刻","帧号"});
        mode->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        mode->setMinimumContentsLength(2);
        mode->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);
        const int h=MxFunctions::UiMetrics::controlHeight();
        mode->setFixedSize(mode->fontMetrics().horizontalAdvance("时刻")+h+14,h);
        mode->setToolTip("按全局仿真时刻或结果帧号定位。");
        edit=new QLineEdit(this);edit->setObjectName("mxSeekValue");
        edit->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);edit->setMinimumWidth(48);
        go=new QPushButton("定位",this);go->setObjectName("mxSeekApply");go->setAutoDefault(false);
        go->setProperty("mxBtnNoMinCap",true);
        go->setStyleSheet("QPushButton#mxSeekApply{width:auto;min-width:0px;padding:0 4px;}");
        go->setFixedSize(go->fontMetrics().horizontalAdvance("定位")+22,h);
        go->setToolTip("暂停并定位到输入的时刻或帧。也可按回车确认。");
        row->addWidget(mode);row->addWidget(edit,1);row->addWidget(go);
        box->addRow(this);
        message=new QLabel(box);message->setObjectName("mxSeekIssue");message->setTextFormat(Qt::PlainText);
        message->setWordWrap(true);message->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        box->addRow(message);message->hide();
        connect(mode,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{edit->clear();clearIssue();refresh();});
        connect(edit,&QLineEdit::textChanged,this,[this]{go->setEnabled(!edit->text().trimmed().isEmpty());clearIssue();});
        connect(edit,&QLineEdit::returnPressed,this,[this]{submit();});
        connect(go,&QPushButton::clicked,this,[this]{submit();});
        refresh();
    }
    void refresh(){
        const auto r=bounds();
        const bool frame=mode->currentIndex()==1;
        setEnabled(r.count>0);go->setEnabled(!edit->text().trimmed().isEmpty());
        const auto text=r.count<=0?QStringLiteral("无结果"):frame?QString("1 至 %1").arg(r.count):
            QString("%1 至 %2 s").arg(r.start,0,'g',9).arg(r.end,0,'g',9);
        auto hint=text;
        hint.replace(" 至 ","–");
        if (edit->fontMetrics().horizontalAdvance(hint)>edit->width()-20)
            hint=frame?QStringLiteral("帧号"):QStringLiteral("秒");
        edit->setPlaceholderText(hint);
        edit->setToolTip(frame?"从第 1 帧开始，范围 "+text+"。":"默认单位为秒，也可输入 250 ms 等带单位的时刻。范围 "+text+"。");
    }
protected:
    void resizeEvent(QResizeEvent* e) override {
        QWidget::resizeEvent(e);
        refresh();
    }
private:
    MechMainWindow::FoldSection* section;
    Bounds bounds;
    Jump seek;
    QComboBox* mode;
    QLineEdit* edit;
    QPushButton* go;
    QLabel* message;
    void clearIssue(){
        if(message->isHidden())return;
        message->hide();message->clear();section->refreshLayout();
    }
    void reject(const QString& error) {
        message->setText(error);message->show();section->refreshLayout();edit->setFocus();edit->selectAll();
    }
    void submit(){
        if(!isEnabled() || !go->isEnabled())return;
        const auto r=bounds();
        if(r.count<=0){refresh();return;}
        int frame=-1;double seconds=0.;
        const auto input=edit->text().trimmed();
        if(mode->currentIndex()==1) {
            bool ok=false;const int value=input.toInt(&ok);
            if(!ok || value<1 || value>r.count){reject(QString("请输入 1 至 %1 的整数帧号。").arg(r.count));return;}
            frame=value-1;
        }else{
            QString error;
            if(!MotionOcc::parsePhysicalValue(input,"s",seconds,error) || !std::isfinite(seconds)){
                reject("请输入时刻，单位可用 s 或 ms。");return;
            }
            const double tol=1.e-12*std::max({1.,std::abs(r.start),std::abs(r.end)});
            if(seconds<r.start-tol || seconds>r.end+tol){
                reject(QString("可定位的时刻为 %1 至 %2 s。").arg(r.start,0,'g',12).arg(r.end,0,'g',12));return;
            }
            seconds=std::clamp(seconds,r.start,r.end);
        }
        edit->clear();
        const auto action=seek;
        action(seconds,frame);
    }
};
}
