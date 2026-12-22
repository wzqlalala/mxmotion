#include "../MotionFunctionTemplates.h"
#include "MotionMeasurementPanels.h"
#include "NativePhysicalInput.h"
#include "../MotionFunctionInputs.h"
#include <QPointer>
#include "mMotionExprBuilderWidget.h"
#include "MotionModelStore.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "UiPalette.h"
#include "motion/functions/Function_Expr.h"

#include "mCurveWindow.h"
#include "mFoldSection.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mModelData.h"
#include "mMotionScenarioManager.h"
#include "mMotionScenario.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QSignalBlocker>
#include <QTextCursor>
#include <QTimer>

#include <vector>

namespace MechMainWindow
{
    namespace {
        void notifyParentFoldSections(QWidget* self)
        {
            if (!self)
                return;
            auto refreshNow = [w = QPointer<QWidget>(self)]() {
                if (!w)
                    return;
                if (w->layout())
                    w->layout()->activate();
                w->updateGeometry();
                for (QWidget* p = w->parentWidget(); p != nullptr; p = p->parentWidget())
                {
                    if (auto* fold = qobject_cast<FoldSection*>(p))
                        fold->refreshLayout();
                }
            };
            refreshNow();
            QTimer::singleShot(0, self, refreshNow);
        }
    }

    mMotionExprBuilderWidget::mMotionExprBuilderWidget(QWidget* parent)
        : QWidget(parent)
    {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        QVBoxLayout* mainLay = new QVBoxLayout(this);
        mainLay->setContentsMargins(0, 2, 0, 6);
        mainLay->setSpacing(4);

        // ---- 表达式编辑区 ----
        m_edit = new QPlainTextEdit(this);
        m_edit->setObjectName("mxMotionExprEdit");
        MxFormulaUi::usePanelFont(m_edit);
        m_edit->setPlaceholderText(QStringLiteral("输入表达式"));
        m_edit->setToolTip(QStringLiteral("支持 + - * / ^ ( ) 与内置函数组合，自变量 t 为时间（s）"));
        m_edit->setFixedHeight(2*MxFunctions::UiMetrics::controlHeight()+8);
        m_edit->setMinimumWidth(60);
        mainLay->addWidget(m_edit);

        // ---- 校验状态 + 输出物理单位（同行左右排布，零额外行高，适配窄停靠栏） ----
        QHBoxLayout* statusRow = new QHBoxLayout();
        statusRow->setContentsMargins(0, 0, 0, 0);
        statusRow->setSpacing(6);

        m_lblStatus = new QLabel(QStringLiteral(""));
        m_lblStatus->setObjectName("mxFormulaValidation");
        m_lblStatus->setWordWrap(true);
        m_lblStatus->setMinimumWidth(0);
        m_lblStatus->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
        statusRow->addWidget(m_lblStatus, 1);

        m_lblUnit = new QLabel(QStringLiteral(""));
        m_lblUnit->setObjectName(QStringLiteral("mxExprUnitLabel"));
        m_lblUnit->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_lblUnit->setMinimumWidth(0);
        m_lblUnit->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Minimum);
        m_lblUnit->setStyleSheet(QStringLiteral("color:%1;").arg(MxFunctions::UiPalette::labelHex()));
        m_lblUnit->setVisible(false);
        statusRow->addWidget(m_lblUnit, 0);

        mainLay->addLayout(statusRow);

        // ---- 函数目录行（两行紧凑排布，适配窄参数停靠栏） ----
        m_cmbCategory = new QComboBox();
        m_cmbCategory->setObjectName("mxFormulaGroup");
        MxMotionExt::makeComboCompactShrinkable(m_cmbCategory, 4);
        m_cmbCategory->addItems({"数学函数","变量与常数"});
        mainLay->addWidget(m_cmbCategory);

        QHBoxLayout* catLay = new QHBoxLayout();
        catLay->setContentsMargins(0, 0, 0, 0);
        catLay->setSpacing(4);
        m_cmbFunction = new QComboBox();
        m_cmbFunction->setObjectName("mxFormulaChoice");
        MxMotionExt::makeComboCompactShrinkable(m_cmbFunction, 4);
        m_btnInsert = new QPushButton(QStringLiteral("插入"));
        MxMotionExt::styleMotionSecondaryButton(m_btnInsert);
        m_btnInsert->setObjectName("mxFormulaInsert");
        m_btnInsert->setStyleSheet(QStringLiteral("QPushButton#mxFormulaInsert{width:auto;min-width:0px;padding:0 3px;}"));
        m_btnInsert->setFixedWidth(qMax(48,m_btnInsert->fontMetrics().horizontalAdvance(m_btnInsert->text())+14));
        catLay->addWidget(m_cmbFunction, 1);
        catLay->addWidget(m_btnInsert);
        mainLay->addLayout(catLay);

        // ---- 运算符快捷按钮（2×4 网格，零横向溢出） ----
        QGridLayout* opLay = new QGridLayout();
        opLay->setContentsMargins(0, 0, 0, 0);
        opLay->setSpacing(3);
        const QString ops[] = { "+", "-", "*", "/", "^", "(", ")", "," };
        for (int i = 0; i < 8; ++i) {
            const QString op = ops[i];
            QPushButton* btn = new QPushButton(op);
            MxMotionExt::styleMotionSecondaryButton(btn);
            btn->setMinimumWidth(26);
            btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            connect(btn, &QPushButton::clicked, this, [this, op]() {
                insertAtCursor(op, 0);
                });
            opLay->addWidget(btn, i / 4, i % 4);
        }
        mainLay->addLayout(opLay);

        // ---- 预览 ----
        m_btnPreview = new QPushButton(QStringLiteral("预览曲线"));
        MxMotionExt::styleMotionSecondaryButton(m_btnPreview);
        m_btnPreview->setMinimumWidth(64);
        auto* modelButton = new QPushButton(QStringLiteral("函数编辑器…"), this);
        modelButton->setObjectName("mxModelFunctionEditor");
        MxMotionExt::styleMotionSecondaryButton(modelButton);
        auto* functions = new QHBoxLayout;
        functions->addWidget(modelButton,1);
        functions->addWidget(m_btnPreview,1);
        mainLay->addLayout(functions);
        connect(modelButton,&QPushButton::clicked,this,[this]{ openEditor(false); });

        // ---- 信号 ----
        connect(m_cmbCategory, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { refreshFunctionList(); });
        connect(m_btnInsert, &QPushButton::clicked, this, [this]() {
            if(m_cmbCategory->currentIndex()>=2)return;
            const auto token=m_cmbFunction->currentData().toStringList().value(0);
            MxFormulaUi::insertTemplate(m_edit,token);
        });
        connect(m_btnPreview, &QPushButton::clicked, this, [this]() {
            const QString expr = expression();
            if (MotionOcc::usesPhysicalInput(expr) || QRegularExpression(QStringLiteral("\\b(?:x|v)\\b")).match(expr).hasMatch()) {
                openEditor(true);
                return;
            }
            // 只含时间的普通表达式可以直接在曲线窗口预览。
            motion::MotionFunction_Expr f(expr.toStdString());
            if (f.IsValid() && getCVM) {
                double T = 10.0;
                auto& scenarioMgr = MxMotionExt::mxMotionModel(getCVM->getModelData())
                    ->getManager<MechMotionData::mMotionScenarioManager>(Physical_MotionScenario);
                const auto ids = scenarioMgr.getAllIDs();
                if (!ids.empty()) {
                    auto* scenario = scenarioMgr.getData(ids.front());
                    if (scenario && scenario->getEndTime() > 0.0)
                        T = scenario->getEndTime();
                }
                const int N = 400;
                QVector<double> xs, ys;
                xs.reserve(N);
                ys.reserve(N);
                for (int i = 0; i <= N; ++i) {
                    const double t = T * i / N;
                    xs.push_back(t);
                    try {
                        ys.push_back(f.Evaluate(t, 0.0, 0.0));
                    } catch (const std::exception&) {
                        openEditor(true);
                        return;
                    }
                }
                auto* curveWindow = mCurveWindow::getInstance();
                curveWindow->setPlotTitle(QStringLiteral("表达式预览"));
                curveWindow->SetAxisTitle(QStringLiteral("时间 t (s)"), true);
                curveWindow->SetAxisTitle(
                    m_unit.isEmpty() ? QStringLiteral("函数值")
                                     : QStringLiteral("函数值 (%1)").arg(m_unit),
                    false);
                curveWindow->updateCurve(xs, ys, PlotView::LineChart, expr, true, true);
            }
            emit previewRequested(expr);
            });

        m_cmbCategory->setCurrentIndex(0);
        refreshFunctionList();

        connect(m_edit, &QPlainTextEdit::textChanged, this, &mMotionExprBuilderWidget::slotValidate);
        new MxFormulaUi::InputCatalog(this,[this]{
            auto items=MotionOcc::physicalInputVariables(MxMotionExt::measurementDocument());
            if(timeOnly())for(int i=items.size()-1;i>=0;--i)if(!items[i].constant)items.removeAt(i);
            return items;
        });
    }

    QString mMotionExprBuilderWidget::expression() const
    {
        return m_edit->toPlainText().trimmed();
    }

    bool mMotionExprBuilderWidget::timeOnly() const
    {
        return property("mxTimeOnly").toBool() || (property("mxDriveFormula").toBool()
            && m_unit != "N" && m_unit != "N·mm");
    }

    void mMotionExprBuilderWidget::openEditor(bool preview)
    {
        QString text = expression();
        QPointer<mMotionExprBuilderWidget> guard(this);
        auto* model=MxMotionExt::activeMeasurementModel();
        const auto before=MxMotionExt::measurementDocument();
        if (!MxMotionExt::editModelFormula(this, text, m_unit, property("mxSpringFormula").toBool(),
                                           timeOnly(), false, preview, &before) || !guard || text == expression() ||
                                           model!=MxMotionExt::activeMeasurementModel()) return;
        m_edit->setPlainText(text);
        // 原面板通过 expressionAccepted 即时写入原始对象，避免在信号链内重建管理器。
        if(model && guard) {
            const auto after=MxMotionExt::measurementDocument();
            if(after.root!=before.root) {
                auto& rec=MxMotionExt::MotionModelStore::instance().ensure(model);
                rec.undoEdits.push_back({before,after,"编辑模型函数"});
                rec.redoEdits.clear();
            }
        }
    }

    bool mMotionExprBuilderWidget::isValid() const
    {
        QString error;
        return MxMotionExt::checkModelFormula(expression(),m_unit,property("mxSpringFormula").toBool(),timeOnly(),error);
    }

    void mMotionExprBuilderWidget::setExpression(const QString& expr)
    {
        const QSignalBlocker b(m_edit);
        m_edit->setPlainText(expr);
        m_lastAccepted.clear();
        validateText(false);
    }

    void mMotionExprBuilderWidget::slotValidate()
    {
        emit expressionChanged(expression());
        validateText(true);
    }

    void mMotionExprBuilderWidget::validateText(bool publish)
    {
        const auto text=expression();
        QString issue;
        const bool typed=MotionOcc::usesPhysicalInput(text);
        setProperty("mxUsesMeasurement",typed);
        if(m_cmbCategory->currentIndex()<2 &&
           (m_cmbFunction->property("physicalCatalog").toBool()!=typed ||
            m_cmbFunction->property("stateCatalog").toBool()!=(!timeOnly() && property("mxSpringFormula").toBool())))
            refreshFunctionList();
        const bool valid=MxMotionExt::checkModelFormula(text,m_unit,property("mxSpringFormula").toBool(),timeOnly(),issue);
        m_lblStatus->setStyleSheet(QStringLiteral("color:%1;").arg(valid?MxFunctions::UiPalette::successHex():MxFunctions::UiPalette::errorHex()));
        m_lblStatus->setText(text.trimmed().isEmpty()?QString():valid?(typed?"量纲正确":"语法正确"):issue);
        m_lblStatus->setToolTip(issue);
        if(valid && text!=m_lastAccepted) {
            m_lastAccepted=text;
            if(publish) emit expressionAccepted(text);
        }
        notifyParentFoldSections(this);
    }

    void mMotionExprBuilderWidget::insertAtCursor(const QString& text, int cursorBackOffset)
    {
        QTextCursor cursor = m_edit->textCursor();
        cursor.insertText(text);
        if (cursorBackOffset > 0)
            cursor.movePosition(QTextCursor::Left, QTextCursor::MoveAnchor, cursorBackOffset);
        m_edit->setTextCursor(cursor);
        m_edit->setFocus();
    }

    void mMotionExprBuilderWidget::setUnit(const QString& unit, const QString& varHint)
    {
        m_unit = unit.trimmed();
        m_varHint = varHint.trimmed();
        refreshUnitDisplay();
        if(!expression().isEmpty()) validateText(false);
    }

    void mMotionExprBuilderWidget::refreshUnitDisplay()
    {
        if (!m_lblUnit)
            return;
        if (m_unit.isEmpty()) {
            m_lblUnit->clear();
            m_lblUnit->setVisible(false);
            if (m_edit) {
                m_edit->setToolTip(QStringLiteral("支持 + - * / ^ ( ) 与内置函数组合，自变量 t 为时间（s）"));
            }
            return;
        }
        const QString display = m_varHint.isEmpty()
            ? QStringLiteral("单位: %1").arg(m_unit)
            : QStringLiteral("单位: %1 (%2)").arg(m_unit, m_varHint);
        m_lblUnit->setText(display);
        m_lblUnit->setToolTip(QStringLiteral("表达式输出物理量单位：%1%2")
            .arg(m_unit, m_varHint.isEmpty() ? QString() : QStringLiteral("；自变量：%1").arg(m_varHint)));
        m_lblUnit->setVisible(true);
        if (m_edit) {
            m_edit->setToolTip(QStringLiteral("输出单位：%1；支持 + - * / ^ ( ) 与内置函数组合（%2）")
                .arg(m_unit, m_varHint.isEmpty() ? QStringLiteral("t: s") : m_varHint));
        }
    }

    void mMotionExprBuilderWidget::refreshFunctionList()
    {
        const int group=m_cmbCategory->currentIndex();
        if(group<0 || group>1)return;
        MxFormulaUi::functionChoices(m_cmbFunction,group,MotionOcc::usesPhysicalInput(expression()),
                                     !timeOnly() && property("mxSpringFormula").toBool());
    }
}
