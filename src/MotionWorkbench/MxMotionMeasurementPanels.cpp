#include "MotionCore/UI/MotionCurveTable.h"
#include "MotionWorkbench/MxMotionPanelHelpers.h"
#include "NativePhysicalInput.h"
#include "mFramelessDialog.h"

#include <QDialogButtonBox>
#include <QApplication>
#include <QEventLoop>
#include <QKeyEvent>
#include <QToolTip>
#include <QFileDialog>
#include "MotionFunctionInputs.h"
#include "motion/functions/Function_Expr.h"
#include <QJsonDocument>
#include <QInputDialog>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTreeWidget>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace MxMotionUi {
namespace {
using namespace MotionOcc;
using MxFunctions::UiMetrics;
bool acceptsFeedback(bool drive,const QString& unit) {
    return !drive || unit=="N" || unit=="N·mm";
}

bool validateFormula(const QString& expr,const QString& unit,const NativeMotionDocument& doc,
                     bool spring,bool permitState,QString* error,QStringList* used=nullptr) {
    if(used) used->clear();
    if(expr.trimmed().isEmpty()) { if(error) *error="请填写表达式"; return false; }
    if(usesPhysicalInput(expr))
        return checkPhysicalInput(expr,unit,doc,error,used,permitState,spring);
    if(!permitState && QRegularExpression(R"(\b(?:x|v)\b)",QRegularExpression::CaseInsensitiveOption).match(expr).hasMatch()) {
        if(error) *error="目标指令只能使用时间、常量和全局参数。";
        return false;
    }
    // 与求解时装配的普通表达式共用编译器。附加载荷曲线的局部语法只在其专用编辑器可用。
    const motion::MotionFunction_Expr plain(expr.toStdString());
    if(plain.IsValid()){
        if(used)for(const auto& key:QStringList{"x","v"})
            if(QRegularExpression("\\b"+key+"\\b").match(expr).hasMatch())used->append(key);
        return true;
    }
    if(error){
        *error=QRegularExpression(R"(\b(?:if_pos|clamp|lerp)\s*\()").match(expr).hasMatch()
            ?QStringLiteral("该函数需要带单位的常量或模型变量。请核对输入与输出量纲。")
            :QStringLiteral("请检查变量、函数参数和括号。");
    }
    return false;
}

QString numberText(double x) { return QString::number(x,'g',8); }

class FunctionGraph final : public QWidget {
public:
    explicit FunctionGraph(QWidget* parent):QWidget(parent) {
        setMinimumHeight(120);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
        setMouseTracking(true);
    }
    void plot(QVector<double> x,QVector<double> y,QString label,QString unit) {
        xs=std::move(x); ys=std::move(y);
        abscissa=std::move(label); ordinate=std::move(unit);
        cursor=-1; update();
    }
    void clear() { ys.clear(); update(); }
protected:
    void mouseMoveEvent(QMouseEvent* event) override {
        if(ys.isEmpty()) return;
        cursor=std::clamp(qRound((event->pos().x()-area.left())/std::max(area.width(),1.)*(ys.size()-1)),0,ys.size()-1);
        update();
    }
    void leaveEvent(QEvent*) override { cursor=-1; update(); }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        const auto fg=palette().color(QPalette::Text);
        const auto line=palette().color(QPalette::Mid);
        const auto accent=palette().color(QPalette::Highlight);
        p.fillRect(rect(),palette().base());
        p.setPen(line); p.drawRect(rect().adjusted(0,0,-1,-1));
        if(ys.isEmpty()) {
            p.setPen(palette().color(QPalette::PlaceholderText));
            p.drawText(rect(),Qt::AlignCenter,QStringLiteral("设置输入后，按所选变量扫描曲线"));
            return;
        }
        const auto extremes=std::minmax_element(ys.cbegin(),ys.cend());
        double lo=*extremes.first,hi=*extremes.second;
        if(lo==hi) {const double pad=std::max(1.,std::abs(hi)*.1); lo-=pad; hi+=pad;}
        auto fmt=[](double x){return QString::number(x,'g',5);};
        const int gutter=std::max(fontMetrics().horizontalAdvance(fmt(lo)),fontMetrics().horizontalAdvance(fmt(hi)))+16;
        area=QRectF(gutter,25,width()-gutter-14,height()-50);
        if(area.isEmpty()) return;
        for(int k=0;k<=2;++k) {
            const auto y=area.top()+area.height()*.5*k;
            p.setPen(line); p.drawLine(QPointF(area.left(),y),QPointF(area.right(),y));
            p.setPen(fg); p.drawText(QRectF(2,y-10,area.left()-9,20),Qt::AlignRight|Qt::AlignVCenter,fmt(hi-(hi-lo)*.5*k));
        }
        p.drawText(QRectF(gutter,area.bottom()+2,area.width(),20),Qt::AlignLeft|Qt::AlignVCenter,fmt(xs.first()));
        p.drawText(QRectF(gutter,area.bottom()+2,area.width(),20),Qt::AlignRight|Qt::AlignVCenter,fmt(xs.last()));
        p.drawText(QRectF(gutter,area.bottom()+2,area.width(),20),Qt::AlignCenter,abscissa);
        p.drawText(8,17,ordinate);
        const auto pt=[&](int k) {
            return QPointF(area.left()+area.width()*k/(ys.size()-1),area.bottom()-(ys[k]-lo)*area.height()/(hi-lo));
        };
        QPainterPath path(pt(0));
        for(int i=1;i<ys.size();++i) path.lineTo(pt(i));
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(accent,1.8)); p.drawPath(path);
        if(cursor>=0) {
            p.setBrush(accent); p.drawEllipse(pt(cursor),3.5,3.5);
            p.setPen(fg);
            p.drawText(QRectF(50,2,width()-62,20),Qt::AlignRight|Qt::AlignVCenter,
                       numberText(xs[cursor])+"   →   "+numberText(ys[cursor])+" "+ordinate);
        }
    }
private:
    QVector<double> xs,ys;
    QString abscissa,ordinate;
    QRectF area;
    int cursor=-1;
};

// 拾取时暂存面板原有接收器。只放行视口导航和拾取，避免临时离开对话框时误改原面板。
class VariablePick final : public QObject {
    QWidget* viewport;
    QEventLoop wait;
    int body=-1;
    bool eventFilter(QObject* item,QEvent* ev) override {
        const auto t=ev->type();
        // 视口和主窗口都可注册 Esc 快捷键。先声明本次拾取拥有按键，避免 Qt 把按键转换成随后被屏蔽的快捷键事件。
        if(t==QEvent::ShortcutOverride && static_cast<QKeyEvent*>(ev)->key()==Qt::Key_Escape) {
            ev->accept();
            return true;
        }
        if(t==QEvent::KeyPress) {
            const auto key=static_cast<QKeyEvent*>(ev)->key();
            if(key==Qt::Key_Escape) wait.quit();
            return key!=Qt::Key_Shift && key!=Qt::Key_Control;
        }
        if(t==QEvent::Shortcut) return true;
        if(t==QEvent::Close && item==viewport->window()) {wait.quit();ev->ignore();return true;}
        if(t==QEvent::MouseButtonPress || t==QEvent::MouseButtonDblClick) {
            auto* widget=qobject_cast<QWidget*>(item);
            if(widget && widget!=viewport && !viewport->isAncestorOf(widget)) {wait.quit();return true;}
        }
        return false;
    }
public:
    explicit VariablePick(QWidget* view):viewport(view) {}
    int select(const NativeMotionDocument& doc) {
        if(!viewport || !viewport->isVisible()) return -1;
        auto& hub=MxUi::MxPickTargetHub::instance();
        auto saved=hub.detachIfOwnedBySubtree(hub.activeOwner());
        hub.activateReceiver(this,[&](const MxGeo::MxAssemblyDocument& assembly,const MxGeo::SmartPickHit& hit,float){
            const auto seed=MxMotionCore::MxNextMotionBridge::resolvePickToMotionSeed(assembly,doc,hit);
            if(!seed.valid || seed.bodyId<0) {
                QToolTip::showText(QCursor::pos(),"所选零件尚未绑定运动体。请重选，按 Esc 返回。",viewport);
                return true;
            }
            body=seed.bodyId;
            wait.quit();
            return true;
        },[this]{wait.quit();},MxRender::PickFilterMode::PartOnly);
        viewport->setFocus();
        QToolTip::showText(viewport->mapToGlobal(QPoint(15,18)),"选择一个运动体以查看变量，按 Esc 返回函数编辑器。",viewport,{},60000);
        qApp->installEventFilter(this);
        wait.exec();
        qApp->removeEventFilter(this);
        QToolTip::hideText();
        hub.deactivateReceiver(this);
        hub.restoreDetachedSession(std::move(saved));
        return body;
    }
};

class FunctionDialog final : public MechMainWindow::mFramelessDialog {
public:
    static constexpr int PickBody=3;
    bool editWithViewport(QWidget* view) {
        for(;;) {
            const int result=exec();
            if(result!=PickBody) return result==Accepted;
            const int id=VariablePick(view).select(doc);
            if(id<0) continue;
            const QString prefix="B"+QString::number(id)+"_";
            findChild<QLineEdit*>("mxVariableFilter")->setText(prefix);
            const auto rows=tree->findItems(prefix+"P_X",Qt::MatchExactly|Qt::MatchRecursive,1);
            if(!rows.isEmpty()) {
                tree->setCurrentItem(rows.front());
                tree->scrollToItem(rows.front());
            }
        }
    }
    FunctionDialog(QWidget* parent,const NativeMotionDocument& model,const QString& expr,
                   const QString& unit,bool spring,bool allowState,double duration,bool acceptedFrame=false)
        :mFramelessDialog(parent),doc(model),output(unit),isSpring(spring),permitState(allowState),accepted(acceptedFrame),endTime(duration) {
        setObjectName("mxMeasurementFunction");
        setWindowTitle(QStringLiteral("函数编辑器   ·   输出 %1").arg(unit));
        resize(940,620);
        auto* root=new QVBoxLayout;
        const int pad=UiMetrics::windowInset();
        root->setContentsMargins(pad,pad,pad,pad);
        root->setSpacing(UiMetrics::rowGap());
        auto* panes=new QSplitter(Qt::Horizontal);
        panes->setChildrenCollapsible(false);
        root->addWidget(panes,1);
        auto* left=new QWidget;
        auto* side=new QVBoxLayout(left);
        side->setContentsMargins(0,0,6,0);
        panes->addWidget(left);
        auto* filter=new QLineEdit;
        filter->setObjectName("mxVariableFilter");
        filter->setClearButtonEnabled(true);
        filter->setPlaceholderText("按名称、标识或单位查找");
        filter->setToolTip("多个关键词用空格分隔。");
        auto* search=new QHBoxLayout;
        search->setSpacing(UiMetrics::rowGap());
        search->addWidget(filter,1);
        auto* pick=new QPushButton("拾取体");
        pick->setObjectName("mxPickFunctionBody");
        pick->setToolTip("在视口中选择运动体，双击所需变量插入函数。");
        pick->setVisible(!qobject_cast<QDialog*>(parent) && !QApplication::activeModalWidget());
        search->addWidget(pick);
        side->addLayout(search);
        connect(pick,&QPushButton::clicked,this,[this]{done(PickBody);});
        tree=new QTreeWidget;
        tree->setObjectName("mxFunctionVariables");
        tree->setHeaderLabels({"模型变量","标识","单位"});
        tree->setUniformRowHeights(true);
        tree->setAlternatingRowColors(true);
        tree->setIndentation(14);
        tree->header()->setStretchLastSection(false);
        tree->header()->setMinimumSectionSize(56);
        tree->header()->setSectionResizeMode(0,QHeaderView::Stretch);
        tree->header()->setSectionResizeMode(1,QHeaderView::ResizeToContents);
        tree->header()->setSectionResizeMode(2,QHeaderView::ResizeToContents);
        side->addWidget(tree,1);
        auto* insert=new QPushButton("插入变量");
        insert->setObjectName("mxInsertFunctionVariable");
        insert->setEnabled(false);
        tree->setToolTip("双击变量插入到光标处。灰色项可查看原因。");
        auto* hint=new QLabel;
        hint->hide();
        hint->setWordWrap(true);
        hint->setMinimumHeight(40);
        side->addWidget(hint);
        auto* delayed=new QPushButton("插入上一步");
        auto* seed=new QLineEdit;
        seed->setObjectName("mxPreviousSeed");
        seed->setToolTip("仿真首步的输入值。可填写带单位的数值。");
        seed->setMinimumWidth(45);
        seed->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        seed->hide();
        delayed->setObjectName("mxInsertPreviousVariable");
        delayed->setToolTip("读取上个已接受结果帧的值。首次求解前使用您指定的初始值。");
        delayed->setEnabled(false);
        delayed->setVisible(!accepted && permitState);
        auto* variableButtons=new QHBoxLayout;
        variableButtons->addWidget(insert);variableButtons->addWidget(seed,1);variableButtons->addWidget(delayed);
        side->addLayout(variableButtons);
        auto* right=new QWidget;
        panes->addWidget(right);
        auto* work=new QVBoxLayout(right);
        work->setContentsMargins(6,0,0,0);
        auto* bar=new QHBoxLayout;
        auto* examples=new QComboBox;examples->setObjectName("mxFunctionTemplates");
        examples->addItem("插入函数…");
        examples->addItem("最小值","min(, )");
        examples->addItem("最大值","max(0, )");
        examples->addItem("限幅","clamp(, 0, 1["+unit+"])");
        examples->addItem("条件分支","if_pos(, 1["+unit+"], 0)");
        examples->addItem("线性过渡","lerp(t, 0s, 0, 1s, 1["+unit+"])");
        examples->addItem("平滑过渡","step(t, 0s, 0, 1s, 1["+unit+"])");
        if(unit=="N" && permitState) {
            examples->addItem("压缩弹簧","20[N/mm] * max(0mm, 100mm - )");
            examples->addItem("分级弹簧","10[N/mm] * max(0mm, 100mm - ) + 30[N/mm] * max(0mm, 80mm - )");
        }
        examples->addItem("两分量方向角","atan2(, )");
        examples->addItem("平方根","sqrt( )");
        examples->addItem("绝对值","abs( )");
        examples->addItem("正弦","sin( )");
        examples->addItem("余弦","cos( )");
        auto* curveButton=new QPushButton("试验曲线…");
        curveButton->setObjectName("mxMeasuredCurve");
        auto* readButton=new QPushButton("载入公式…");
        auto* saveButton=new QPushButton("保存公式…");
        bar->addWidget(new QLabel("表达式"));
        bar->addWidget(examples,1);
        bar->addWidget(curveButton);
        bar->addWidget(readButton);
        bar->addWidget(saveButton);
        work->addLayout(bar);
        edit=new QPlainTextEdit;
        edit->setObjectName("mxFunctionExpression");
        MxFormulaUi::usePanelFont(edit);
        edit->setPlaceholderText(accepted?"t 为全局时间，tau 从开始判定起计时，单位为秒。":"使用 t 表示秒。复合单位用方括号，如 20[N/mm]。");
        edit->setMinimumHeight(68); edit->setMaximumHeight(114);
        work->addWidget(edit,1);
        status=new QLabel;
        status->setObjectName("mxFunctionStatus");
        status->setWordWrap(true);
        status->setTextFormat(Qt::PlainText);
        work->addWidget(status);
        inputs=new QTableWidget(0,4);
        inputs->setObjectName("mxFunctionInputs");
        inputs->setHorizontalHeaderLabels({"输入","标识","单位","试算值"});
        inputs->verticalHeader()->hide();
        inputs->verticalHeader()->setDefaultSectionSize(UiMetrics::controlHeight());
        inputs->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
        inputs->setColumnWidth(1,80); inputs->setColumnWidth(2,65); inputs->setColumnWidth(3,100);
        inputs->setMinimumHeight(90); inputs->setMaximumHeight(165);
        work->addWidget(inputs,1);
        auto* trial=new QHBoxLayout;
        auto* evaluate=new QPushButton("单点试算");
        evaluate->setObjectName("mxTryFunction");
        result=new QLabel;
        result->setObjectName("mxFunctionOutput");
        result->setTextInteractionFlags(Qt::TextSelectableByMouse);
        result->setTextFormat(Qt::PlainText);
        result->setWordWrap(true);
        trial->addWidget(evaluate);
        trial->addWidget(result,1);
        work->addLayout(trial);
        auto* scanBar=new QHBoxLayout;
        axis=new QComboBox;
        axis->setObjectName("mxScanAxis");
        from=new QLineEdit("0"); to=new QLineEdit(numberText(endTime));
        from->setObjectName("mxScanMinimum");to->setObjectName("mxScanMaximum");
        from->setMinimumWidth(48); to->setMinimumWidth(48);
        auto* scan=new QPushButton("扫描曲线");
        scan->setObjectName("mxScanFunction");
        scanBar->addWidget(axis,2);scanBar->addWidget(from,1);
        scanBar->addWidget(new QLabel("至")); scanBar->addWidget(to,1);scanBar->addWidget(scan);
        work->addLayout(scanBar);
        graph=new FunctionGraph(right);
        work->addWidget(graph,2);
        panes->setSizes({345,535});
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
        ok=buttons->button(QDialogButtonBox::Ok);
        ok->setText("确定"); ok->setObjectName("mxAcceptFunction");
        buttons->button(QDialogButtonBox::Cancel)->setText("取消");
        root->addWidget(buttons);
        setExternalLayout(root);
        for(auto* b:findChildren<QPushButton*>()) b->setAutoDefault(false);
        populateTree();
        connect(filter,&QLineEdit::textChanged,this,[this](const QString& text){
            MxFormulaUi::filterInputs(tree,text);
        });
        connect(tree,&QTreeWidget::itemCollapsed,this,[this](QTreeWidgetItem* group){
            if(tree->currentItem() && tree->currentItem()->parent()==group)tree->setCurrentItem(group);
        });
        connect(tree,&QTreeWidget::currentItemChanged,this,[=](QTreeWidgetItem* row){
            const auto info=variables.value(row?row->text(1):QString());
            delayed->setEnabled(info.canDelay);
            seed->clear();
            seed->setVisible(info.canDelay && !accepted && permitState);
            seed->setPlaceholderText("初值 ("+(info.unit.isEmpty()?QStringLiteral("1"):info.unit)+")");
            insert->setEnabled(!info.key.isEmpty() && info.unavailable.isEmpty());
            hint->setText(!info.unavailable.isEmpty()?info.unavailable:
                          (info.key.isEmpty()?QString():
                           info.title+"   "+info.key+"   "+(info.constant?numberText(info.value)+" ":"")+info.unit));
            hint->setVisible(!hint->text().isEmpty());
        });
        connect(delayed,&QPushButton::clicked,this,[this,seed]{
            auto* row=tree->currentItem();
            if(!MxFormulaUi::selectable(row))return;
            const auto info=variables.value(row?row->text(1):QString());
            if(!info.canDelay) return;
            const auto u=info.unit.isEmpty()?QStringLiteral("1"):info.unit;
            double value=0;
            QString error;
            if(!parsePhysicalValue(seed->text(),u,value,error)){
                result->setText(seed->text().trimmed().isEmpty()?QStringLiteral("请输入初值。"):error);
                seed->setFocus();seed->selectAll();return;
            }
            insertText("prev("+info.key+", "+QString::number(value,'g',17)+"["+u+"])");
        });
        connect(curveButton,&QPushButton::clicked,this,[this]{insertTable();});
        connect(insert,&QPushButton::clicked,this,[this]{
            auto* row=tree->currentItem();
            if(MxFormulaUi::selectable(row) && variables.value(row->text(1)).unavailable.isEmpty())insertText(row->text(1));
        });
        connect(tree,&QTreeWidget::itemDoubleClicked,this,[this](QTreeWidgetItem* row) {
            const auto info=variables.value(row->text(1));
            if(!info.key.isEmpty() && info.unavailable.isEmpty()) insertText(info.key);
        });
        connect(examples,qOverload<int>(&QComboBox::activated),this,[=](int index){
            if(index>0) MxFormulaUi::insertTemplate(edit,examples->itemData(index).toString());
            examples->setCurrentIndex(0);
        });
        connect(edit,&QPlainTextEdit::textChanged,this,[this]{ refresh(); });
        connect(inputs,&QTableWidget::cellChanged,this,[this](int,int){clearPreview();});
        connect(axis,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{resetAxis();});
        for(auto* line:{from,to}) connect(line,&QLineEdit::textChanged,this,[this]{clearPreview();});
        connect(evaluate,&QPushButton::clicked,this,[this]{preview(false);});
        connect(scan,&QPushButton::clicked,this,[this]{preview(true);});
        connect(saveButton,&QPushButton::clicked,this,[this]{formulaFile(true);});
        connect(readButton,&QPushButton::clicked,this,[this]{formulaFile(false);});
        connect(buttons,&QDialogButtonBox::accepted,this,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
        edit->setPlainText(expr);
        refresh();
        if(expr.isEmpty() || expr=="0") edit->selectAll();
        else edit->moveCursor(QTextCursor::End);
        edit->setFocus();
    }
    QString expression() const {return edit->toPlainText().trimmed();}
    void preview(bool scan) {
        if(!ok->isEnabled()) return;
        clearPreview();
        QMap<QString,double> test;
        QString error;
        const auto horizontal=axis->currentData().toString();
        for(int i=0;i<inputs->rowCount();++i) {
            const auto key=inputs->item(i,1)->text();
            if(variables[key].constant || (scan && key==horizontal)) continue;
            double value=0;
            if(!parsePhysicalValue(inputs->item(i,3)->text(),variables[key].unit,value,error)) {
                inputs->setCurrentCell(i,3);
                result->setText(QString("请给 %1 输入试算值（%2）").arg(variables[key].title,variables[key].unit));
                return;
            }
            test[key]=value;
        }
        QVector<double> xs,ys;
        if(scan) {
            double start=0,end=0;
            if(!parsePhysicalValue(from->text(),variables[horizontal].unit,start,error) ||
               !parsePhysicalValue(to->text(),variables[horizontal].unit,end,error) || start>=end) {
                result->setText("请填写单位相符且递增的扫描范围");return;
            }
            for(int i=0;i<=200;++i) xs.push_back(start+(end-start)*i/200.);
        } else xs.push_back(test["t"]);
        if(accepted || usesPhysicalInput(expression())) {
            if(!scanPhysicalInput(expression(),output,doc,test,test["t"],scan?horizontal:"t",xs,ys,error,
                                  permitState,isSpring,accepted)) {
                graph->clear(); result->setText(error);return;
            }
        } else {
            // 旧工程的纯数字表达式沿用字段单位及原有时间求值器。
            const motion::MotionFunction_Expr plain(expression().toStdString());
            if(!plain.IsValid())return;
            for(double sample:xs){
                if(scan)test[horizontal]=sample;
                try{
                    const auto y=plain.Evaluate(test.value("t"),test.value("x"),test.value("v"));
                    if(!std::isfinite(y))throw std::domain_error("non-finite");
                    ys.append(y);
                }catch(const std::exception&){
                    graph->clear();
                    result->setText(QString("在 %1 = %2 %3 处无法求值，请检查分母和函数定义域。")
                        .arg(scan?horizontal:"t",numberText(sample),variables.value(scan?horizontal:"t").unit));
                    return;
                }
            }
        }
        if(!scan) result->setText("结果   "+numberText(ys[0])+" "+output);
        else {
            graph->plot(xs,ys,axis->currentText(),output);
            auto bounds=std::minmax_element(ys.cbegin(),ys.cend());
            result->setText("最小 "+numberText(*bounds.first)+"   最大 "+numberText(*bounds.second)+" "+output+"   ·   201 点试算");
        }
    }
private:
    NativeMotionDocument doc;
    QString output;
    bool isSpring,permitState,accepted;
    double endTime;
    QTreeWidget* tree=nullptr;
    QPlainTextEdit* edit=nullptr;
    QTableWidget* inputs=nullptr;
    QComboBox* axis=nullptr;
    QLineEdit *from=nullptr,*to=nullptr;
    QLabel *result=nullptr,*status=nullptr;
    QPushButton* ok=nullptr;
    FunctionGraph* graph=nullptr;
    QMap<QString,PhysicalInputVariable> variables;
    QMap<QString,QString> testValues;

    void populateTree() {
        auto vars=physicalInputVariables(doc,accepted);
        if(accepted) vars.prepend({"tau","局部时间 · 从开始判定起","s","本元件",{}});
        vars.prepend({"t",accepted?"全局时间":"时间","s","本元件",{}});
        if(isSpring) {
            vars.prepend({"v","变形速度",output=="N"?"mm/s":"°/s","本元件",{}});
            vars.prepend({"x","变形量",output=="N"?"mm":"°","本元件",{}});
        }
        QStringList groups{"本元件","测量","全局参数","运动体","标记点","运动副","驱动"};
        for(const auto& item:vars) if(!groups.contains(item.category)) groups<<item.category;
        for(const auto& group:groups) {
            QTreeWidgetItem* parent=nullptr;
            for(auto item:vars) {
                if(item.category!=group) continue;
                if(!permitState && item.key!="t") {
                    item.canDelay=false;
                    if(!item.constant)
                        item.unavailable="目标指令只能使用时间、常量或参数。需要实时反馈时请使用控制器或时序条件。";
                }
                variables.insert(item.key,item);
                if(!parent) {
                    parent=new QTreeWidgetItem(tree,QStringList{group});
                    parent->setFirstColumnSpanned(true);
                    parent->setExpanded(group=="本元件" || group=="测量");
                }
                auto* row=new QTreeWidgetItem(parent,{item.title,item.key,item.unit});
                for(int i=0;i<3;++i) {
                    row->setToolTip(i,item.unavailable.isEmpty()?item.title:item.unavailable);
                    if(!item.unavailable.isEmpty()) row->setForeground(i,palette().brush(QPalette::Disabled,QPalette::Text));
                }
            }
        }
    }
    void insertText(const QString& text) {
        QTextCursor cursor=edit->textCursor();
        cursor.insertText(text);
        edit->setTextCursor(cursor);edit->setFocus();
    }
    void clearPreview() {
        graph->clear();result->clear();
    }
    void resetAxis() {
        from->setText("0");
        to->setText(axis->currentData().toString()=="t"?numberText(endTime):QString());
        to->setPlaceholderText(variables[axis->currentData().toString()].unit);
        clearPreview();
    }
    void refresh() {
        QStringList used;
        QString error;
        const auto expr=expression();
        const bool typed=accepted || usesPhysicalInput(expr);
        const bool valid=accepted?checkAcceptedCondition(expr,output,doc,&error,&used):validateFormula(expr,output,doc,isSpring,permitState,&error,&used);
        ok->setEnabled(valid);
        status->setStyleSheet(valid?"":"color:#bb3326;");
        status->setText(valid?(typed?"量纲正确   ·   输出 "+output:"按字段单位 "+output+" 计算。带单位的常量可写成 1["+output+"]。"):error);
        QList<QTextEdit::ExtraSelection> selections;
        if(!valid) {
            const auto pos=QRegularExpression(" @(\\d+)$").match(error);
            if(pos.hasMatch()) {
                QTextEdit::ExtraSelection sel;
                sel.format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
                sel.format.setUnderlineColor(QColor(195,45,35));
                sel.cursor=edit->textCursor();
                const int idx=QString::fromUtf8(expr.toUtf8().left(pos.captured(1).toInt()-1)).size();
                sel.cursor.setPosition(std::min(idx,expr.size()));
                sel.cursor.movePosition(QTextCursor::PreviousWord,QTextCursor::KeepAnchor);
                selections.append(sel);
            }
        }
        edit->setExtraSelections(selections);
        clearPreview();
        QSignalBlocker tableBlock(inputs),axisBlock(axis);
        for(int i=0;i<inputs->rowCount();++i)
            testValues[inputs->item(i,1)->text()]=inputs->item(i,3)->text();
        const QString oldAxis=axis->currentData().toString();
        axis->clear();
        if(!used.contains("t")) used.prepend("t");
        // 旧式标量力与力矩的相对位移和速率由载荷回调提供。试算中明确要求输入，不随时间臆设。
        if(!isSpring && !typed){
            const bool torque=output=="N·mm" || output=="N*mm";
            if(used.contains("x"))variables["x"]={"x",torque?"相对转角":"相对位移",torque?"rad":"mm","本元件",{}};
            if(used.contains("v"))variables["v"]={"v",torque?"相对角速度":"相对速度",torque?"rad/s":"mm/s","本元件",{}};
        }
        inputs->setRowCount(0);
        for(const auto& key:used) {
            auto it=variables.constFind(key);
            if(it==variables.cend()) continue;
            auto& v=it.value();
            if(!v.constant) axis->addItem(key+"  ("+v.unit+")",key);
            const int row=inputs->rowCount();
            inputs->insertRow(row);
            const QString val=v.constant?numberText(v.value):testValues.value(key,key=="t"?"0":"");
            QStringList text{v.title,key,v.unit,val};
            for(int col=0;col<4;++col) {
                auto* cell=new QTableWidgetItem(text[col]);
                cell->setToolTip(text[col]);
                if(col<3 || v.constant) cell->setFlags(cell->flags()&~Qt::ItemIsEditable);
                else cell->setBackground(palette().alternateBase());
                inputs->setItem(row,col,cell);
            }
        }
        int previous=axis->findData(oldAxis);
        if(previous<0 || (oldAxis=="t" && axis->count()==2 && !expr.contains(QRegularExpression("\\b(t|time)\\b"))))
            previous=axis->count()>1?1:0;
        axis->setCurrentIndex(previous);
        if(axis->currentData().toString()!=oldAxis) resetAxis();
    }
    void insertTable() {
        QStringList choices{"t   ·   时间  (s)"},keys{"t"};
        int start=0;
        for(const auto& info:variables) {
            if(info.constant || info.key=="t" || !info.unavailable.isEmpty()) continue;
            if(tree->currentItem() && tree->currentItem()->text(1)==info.key) start=choices.size();
            choices<<info.key+"   ·   "+info.title+"  ("+info.unit+")";
            keys<<info.key;
        }
        bool confirmed=false;
        auto pick=QInputDialog::getItem(this,"试验曲线","请选择横坐标。文件首行示例为 位移[mm],载荷[N]。",
                                       choices,start,false,&confirmed);
        if(!confirmed) return;
        const auto key=keys[choices.indexOf(pick)];
        QStringList policies{"超过范围时报错","保持两端值"};
        pick=QInputDialog::getItem(this,"线性插值","超出试验区间时",policies,0,false,&confirmed);
        if(!confirmed) return;
        const auto path=QFileDialog::getOpenFileName(this,"导入两列试验数据","","试验曲线 (*.csv *.tsv *.txt)");
        if(path.isEmpty()) return;
        QFile file(path);
        if(!file.open(QIODevice::ReadOnly)) {result->setText(file.errorString());return;}
        QString expr,err;
        if(!MxMotionExt::reviewMeasuredCurve(this,file.read(4*1024*1024+1),key,variables.value(key).unit,
                                    pick==policies.last(),expr,err)) {result->setText(err);return;}
        insertText(expr);
    }
    void formulaFile(bool save) {
        const QString filter="函数文件 (*.json)";
        const auto path=save?QFileDialog::getSaveFileName(this,"保存公式","",filter)
                            :QFileDialog::getOpenFileName(this,"载入公式","",filter);
        if(path.isEmpty()) return;
        if(save) {
            if(!ok->isEnabled()) {result->setText("请先修正表达式");return;}
            QJsonObject names;
            for(int i=0;i<inputs->rowCount();++i)
                names[inputs->item(i,1)->text()]=inputs->item(i,0)->text();
            const auto bytes=QJsonDocument(QJsonObject{{"kind","MotionFunction/1"},{"unit",output},
                {"expression",expression()},{"variables",names}}).toJson();
            QSaveFile file(path);
            if(!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())
                result->setText(file.errorString());
            else result->setText("公式已保存");
        } else {
            QFile file(path);
            if(!file.open(QIODevice::ReadOnly)) {result->setText(file.errorString());return;}
            const auto data=QJsonDocument::fromJson(file.read(3*1024*1024)).object();
            if(data.value("kind")!="MotionFunction/1" || data.value("unit").toString()!=output) {
                result->setText("文件无效或输出单位与当前字段不同");return;
            }
            auto expr=data.value("expression").toString();
            const auto names=data.value("variables").toObject();
            QStringList replaced;
            for(const auto& key:names.keys()) {
                if(variables.value(key).title==names.value(key).toString()) continue;
                expr.replace(QRegularExpression("\\b"+QRegularExpression::escape(key)+"\\b"),"UNBOUND_"+key);
                replaced.append(names.value(key).toString());
            }
            edit->selectAll(); edit->insertPlainText(expr);
            if(!replaced.isEmpty()) result->setText("请重新选择变量   "+replaced.join("、"));
        }
    }
};
} // namespace

bool MxMotionWorkbench::editAcceptedCondition(QWidget* owner,const QString& unit,QString& expression) {
    FunctionDialog dialog(owner,m_motionDoc,expression,unit,false,true,activeScenarioEndTimeSec(1.),true);
    if(!dialog.editWithViewport(m_host.primaryViewport)) return false;
    expression=dialog.expression();
    return true;
}

void MxMotionWorkbench::attachModelFunctionEditor(MxUi::MxExprBuilderWidget* editor,bool spring,bool drive) {
    editor->setProperty("mxDriveFormula",drive);
    const auto permitState=[editor,drive](const QString& unit) {
        return !editor->property("mxTimeOnly").toBool() && acceptsFeedback(drive,unit);
    };
    new MxFormulaUi::InputCatalog(editor,[this,editor,permitState]{
        auto items=MotionOcc::physicalInputVariables(m_motionDoc);
        if(!permitState(editor->property("mxOutputUnit").toString()))
            for(int i=items.size()-1;i>=0;--i)if(!items[i].constant)items.removeAt(i);
        return items;
    });
    editor->setModelFunctions(
        [this,editor,spring,permitState](const QString& expr,const QString& unit,QString* error) {
            editor->setProperty("mxUsesMeasurement",MotionOcc::usesPhysicalInput(expr));
            return validateFormula(expr,unit,m_motionDoc,spring,permitState(unit),error);
        },
        [this,editor,spring,permitState](const QString& unit,bool preview) {
            QPointer<MxUi::MxExprBuilderWidget> safe=editor;
            auto* owner=qobject_cast<QDialog*>(editor->window())?editor->window():static_cast<QWidget*>(m_host.mainWindow);
            FunctionDialog dialog(owner,m_motionDoc,editor->expression(),unit,spring,permitState(unit),activeScenarioEndTimeSec(1));
            if(preview) dialog.preview(true);
            if(dialog.editWithViewport(m_host.primaryViewport) && safe) safe->applyEditedExpression(dialog.expression());
        });
}
} // namespace MxMotionUi
