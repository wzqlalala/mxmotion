#pragma once
#pragma execution_character_set("utf-8")
#include "mCalcLineEdit.h"
#include "MotionUiHelpers.h"
#include "NativePhysicalInput.h"
#include <QFocusEvent>
#include <QKeyEvent>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QRegularExpression>
#include <limits>
#include <QToolTip>
#include <algorithm>
#include <cmath>
#include <functional>

namespace MechMainWindow {
// 当面板较窄时仅缩短非编辑态的读数。浮点值、编辑文本与单位始终分开保存。
class MotionBodyQuantity final : public MxFunctions::mCalcLineEdit {
    QString unit;
    bool strictlyPositive;
    bool entering=false, rejected=false, pending=false;
    double exact=0.;
    QString full()const {return QString::number(exact,'g',17);}
    void formatValue(){
        if(pending || rejected)return;
        const QSignalBlocker guard(this);
        const auto fm=fontMetrics();
        const int unitSpace=fm.horizontalAdvance(unit)+14;
        const int room=std::max(24,width()-unitSpace-14);
        auto shown=full();
        if(!entering){
            for(int n=15;n>=2 && fm.horizontalAdvance(shown)>room;--n)
                shown=QString::number(exact,'g',n);
        }
        setTextMargins(0,0,unitSpace,0);
        if(text()!=shown)setText(shown);
        setModified(false);
        if(!entering)setCursorPosition(0);
        setToolTip(full()+" "+unit);
    }
    bool acceptInput(){
        if(!pending)return !rejected;
        double v=0.;QString error;
        const auto s=text().trimmed();
        bool ok=MotionOcc::parsePhysicalValue(s,unit,v,error);
        if(!ok && !s.contains('[') && !s.contains(']') && !QRegularExpression("[0-9.]\\s*[a-zA-Z°µμ][a-zA-Z0-9°µμ²³·*/^]*$").match(s).hasMatch() && !MotionOcc::usesPhysicalInput(s))
            ok=MxMotionExt::evalMotionCalcText(s,v);
        if(unit.endsWith("/s") && std::abs(v)>std::numeric_limits<float>::max()){
            ok=false;error="速度超出可用范围。";
        }
        if(!ok || !std::isfinite(v) || (strictlyPositive && v<=0.)){
            if(ok && strictlyPositive && v<=0.)error="质量必须大于 0 kg。";
            if(error.isEmpty())error="请检查数值和单位。";
            rejected=true;
            applyEditorStyle(true);
            setToolTip(error+QString(" 保留原值 %1 %2。").arg(full(),unit));
            if(isVisible() && isActiveWindow())QToolTip::showText(mapToGlobal(rect().bottomLeft()),toolTip(),this);
            return false;
        }
        const bool changed=v!=exact;
        setReading(v);
        if(changed && commit)commit(v);
        return true;
    }
public:
    std::function<void(double)> commit;
    MotionBodyQuantity(const QString& suffix,bool positive=false)
        :mCalcLineEdit(CalcMode::NoEmpty),unit(suffix),strictlyPositive(positive){
        // 计算行编辑器的旧校验器仅识别算术表达式，带单位的输入交给量纲解析器。
        setValidator(nullptr);
        setUnit(suffix);
        setReading(0.);
        connect(this,&QLineEdit::textEdited,this,[this]{
            pending=true;
            if(rejected){rejected=false;applyEditorStyle(false);}
        });
    }
    void setReading(double v){
        exact=v;
        pending=rejected=false;
        applyEditorStyle(false);
        formatValue();
    }
protected:
    void resizeEvent(QResizeEvent* e)override{QLineEdit::resizeEvent(e);formatValue();}
    void changeEvent(QEvent* e)override{
        QLineEdit::changeEvent(e);
        if(e->type()==QEvent::FontChange)formatValue();
    }
    void focusInEvent(QFocusEvent* e)override{
        entering=true;formatValue();QLineEdit::focusInEvent(e);
    }
    void focusOutEvent(QFocusEvent* e)override{
        entering=false;acceptInput();formatValue();QLineEdit::focusOutEvent(e);
    }
    void keyPressEvent(QKeyEvent* e)override{
        if(e->key()==Qt::Key_Escape && (pending || rejected)){
            setReading(exact);selectAll();e->accept();return;
        }
        if((e->key()==Qt::Key_Enter || e->key()==Qt::Key_Return) && !acceptInput()){
            e->accept();return;
        }
        QLineEdit::keyPressEvent(e);
    }
};
}
