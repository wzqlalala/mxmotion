#pragma execution_character_set("utf-8")

#include "mMotionScriptAutomationPanel.h"

#include "BaseMotionPrepare.h"
#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "MotionPanelHub.h"
#include "MotionPostSignalAnalyzer.h"
#include "MotionPythonBridge.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "NativeMotionDocument.h"
#include "NativeMotionLoadExport.h"
#include "NativeMotionSolver.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mAppConfiguration.h"
#include "mFramelessMessageBox.h"
#include "mGlobalSignals.h"
#include "mModelData.h"
#include "mMotionCurvePanel.h"
#include "mMotionScenario.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"

#include <QAbstractItemView>
#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>
#include <cmath>

using namespace MxFunctions;

namespace MechMainWindow
{
    namespace
    {
        constexpr int kRoleCollection = Qt::UserRole + 1;
        constexpr int kRoleEntityId = Qt::UserRole + 2;
        constexpr int kRoleFieldKey = Qt::UserRole + 3;

        ModelData::mModelData* activeAutomationModel()
        {
            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            return vm ? vm->getModelData() : nullptr;
        }

        struct ParamFieldSpec
        {
            const char* collection;
            const char* fieldKey;
            const char* cnLabel;
        };

        const std::vector<ParamFieldSpec>& globalParamSpecs()
        {
            static const std::vector<ParamFieldSpec> kSpecs = {
                {"bodies", "mass", "质量(kg)"},
                {"springs", "stiffness", "刚度"},
                {"springs", "damping", "阻尼"},
                {"springs", "preload", "预载"},
                {"vectorForces", "magnitude", "载荷幅值"},
                {"couplings", "gearRatio", "传动比"},
                {"couplings", "pitchRadius1", "节圆半径1(mm)"},
                {"drives", "effortLimit", "出力限幅"},
                {"electricMotors", "torqueConstant", "转矩常数"},
                {"electricMotors", "windingResistance", "绕组电阻(Ω)"},
                {"hydraulicCylinders", "pistonAreaA", "A腔面积(mm²)"},
                {"scenarios", "endTime", "仿真时长(s)"},
                {"scenarios", "stepSize", "输出步长(s)"}
            };
            return kSpecs;
        }
    } // namespace

    mMotionScriptAutomationPanel::mMotionScriptAutomationPanel(QWidget* parent)
        : mPanelBase(parent)
    {
        setupUI();
    }

    mMotionScriptAutomationPanel::~mMotionScriptAutomationPanel() = default;

    void mMotionScriptAutomationPanel::setupUI()
    {
        m_mainLayout = new QVBoxLayout(this);
        m_mainLayout->setContentsMargins(0, 0, 0, 0);
        m_mainLayout->setSpacing(UiMetrics::rowGap());

        auto wrapNarrowRow = [this](QHBoxLayout* rowLayout) -> QWidget* {
            auto* host = new QWidget(this);
            host->setMinimumWidth(0);
            host->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            host->setLayout(rowLayout);
            return host;
        };

        auto styleCompactBtn = [](QPushButton* btn, bool primary) {
            if (primary)
                MxMotionExt::styleMotionPrimaryButton(btn);
            else
                MxMotionExt::styleMotionSecondaryButton(btn);
            btn->setProperty("mxBtnNoTheme", true);
            btn->setProperty("mxBtnNoMinCap", true);
            btn->setStyleSheet(btn->styleSheet() + QStringLiteral(" QPushButton { width: auto; min-width: 0px; padding: 0px 6px; }"));
            btn->setMinimumWidth(44);
            btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        };

        // --- 1. 全局参数表（双击数值即时修改并自动录制宏） ---
        m_foldParamTable = new FoldSection(QStringLiteral("全局参数表"), this);
        m_foldParamTable->setObjectName(QStringLiteral("motionGlobalParamTableSection"));

        m_tableParams = new QTableWidget(0, 3, this);
        m_tableParams->setObjectName(QStringLiteral("motionGlobalParamTable"));
        m_tableParams->setHorizontalHeaderLabels({
            QStringLiteral("对象"),
            QStringLiteral("参数"),
            QStringLiteral("数值")
        });
        m_tableParams->verticalHeader()->setVisible(false);
        m_tableParams->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_tableParams->setSelectionMode(QAbstractItemView::SingleSelection);
        m_tableParams->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
        m_tableParams->horizontalHeader()->setStretchLastSection(true);
        m_tableParams->setMinimumWidth(64);
        m_tableParams->setMinimumHeight(120);
        m_tableParams->setMaximumHeight(190);
        m_tableParams->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_foldParamTable->addRow(m_tableParams);

        m_btnRefreshParams = new QPushButton(QStringLiteral("刷新参数表"), this);
        m_btnMacroFromParams = new QPushButton(QStringLiteral("生成快照宏"), this);
        styleCompactBtn(m_btnRefreshParams, false);
        styleCompactBtn(m_btnMacroFromParams, false);

        auto* paramBtnRow = new QHBoxLayout();
        paramBtnRow->setContentsMargins(0, 0, 0, 0);
        paramBtnRow->setSpacing(4);
        paramBtnRow->addWidget(m_btnRefreshParams, 1);
        paramBtnRow->addWidget(m_btnMacroFromParams, 1);
        m_foldParamTable->addRow(wrapNarrowRow(paramBtnRow));
        m_mainLayout->addWidget(m_foldParamTable);

        // --- 2. 自动化定制脚本控制台与 Python 3.7 命令流 ---
        m_foldScriptConsole = new FoldSection(QStringLiteral("Python 3.7 命令流与自动化控制台"), this);
        m_foldScriptConsole->setObjectName(QStringLiteral("motionScriptConsoleSection"));

        m_cmbScriptMode = new QComboBox(this);
        m_cmbScriptMode->setObjectName(QStringLiteral("motionScriptModeCombo"));
        m_cmbScriptMode->addItem(QStringLiteral("自动识别 (Python / 批处理)"), 0);
        m_cmbScriptMode->addItem(QStringLiteral("Python 3.7 命令流"), 1);
        m_cmbScriptMode->addItem(QStringLiteral("批处理指令 (DSL)"), 2);
        MxMotionExt::makeComboCompactShrinkable(m_cmbScriptMode, 4);
        m_foldScriptConsole->addRow(m_cmbScriptMode);

        m_editScript = new QPlainTextEdit(this);
        m_editScript->setObjectName(QStringLiteral("motionAutomationScriptEdit"));
        m_editScript->setMinimumWidth(64);
        m_editScript->setMinimumHeight(130);
        m_editScript->setMaximumHeight(200);
        m_editScript->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_editScript->setPlainText(QStringLiteral(
            "# 支持直接运行 Python 3.7 命令流（内置 mxmotion 与 numpy）或旧版批处理指令:\n"
            "import mxmotion\n"
            "print(mxmotion.info())\n"
            "# mxmotion.set_param('bodies', 2, 'mass', 0.8)\n"
            "# res = mxmotion.solve()\n"
            "# print(res)"));
        m_foldScriptConsole->addRow(m_editScript);

        m_btnRunScript = new QPushButton(QStringLiteral("运行脚本"), this);
        m_btnRunScript->setObjectName(QStringLiteral("motionRunAutomationScriptBtn"));
        m_btnLoadScript = new QPushButton(QStringLiteral("打开脚本…"), this);
        m_btnLoadScript->setObjectName(QStringLiteral("motionLoadScriptBtn"));
        m_btnInsertPyDemo = new QPushButton(QStringLiteral("Python示例"), this);
        m_btnInsertPyDemo->setObjectName(QStringLiteral("motionInsertPyDemoBtn"));
        m_btnExportPython = new QPushButton(QStringLiteral("导出Python…"), this);
        m_btnExportPython->setObjectName(QStringLiteral("motionExportPythonScriptBtn"));
        styleCompactBtn(m_btnRunScript, true);
        styleCompactBtn(m_btnLoadScript, false);
        styleCompactBtn(m_btnInsertPyDemo, false);
        styleCompactBtn(m_btnExportPython, false);

        auto* scriptBtnRow = new QHBoxLayout();
        scriptBtnRow->setContentsMargins(0, 0, 0, 0);
        scriptBtnRow->setSpacing(4);
        scriptBtnRow->addWidget(m_btnRunScript, 1);
        scriptBtnRow->addWidget(m_btnLoadScript, 1);
        m_foldScriptConsole->addRow(wrapNarrowRow(scriptBtnRow));

        auto* scriptBtnRow2 = new QHBoxLayout();
        scriptBtnRow2->setContentsMargins(0, 0, 0, 0);
        scriptBtnRow2->setSpacing(4);
        scriptBtnRow2->addWidget(m_btnInsertPyDemo, 1);
        scriptBtnRow2->addWidget(m_btnExportPython, 1);
        m_foldScriptConsole->addRow(wrapNarrowRow(scriptBtnRow2));

        m_lblConsoleOutput = new QLabel(QStringLiteral("内置 Python 3.7 (Win7~Win11 跨平台) 与批处理指令就绪；可直接使用 mxmotion API。"), this);
        m_lblConsoleOutput->setObjectName(QStringLiteral("motionConsoleOutputLabel"));
        m_lblConsoleOutput->setWordWrap(true);
        m_lblConsoleOutput->setMinimumWidth(0);
        m_lblConsoleOutput->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblConsoleOutput->setStyleSheet(QStringLiteral(
            "QLabel { font-size: 11px; color: %1; background-color: %2; border: 1px solid %3; "
            "border-radius: 4px; padding: 4px 6px; }")
            .arg(UiPalette::textHex(), UiPalette::panelHex(), UiPalette::borderHex()));
        m_foldScriptConsole->addRow(m_lblConsoleOutput);

        m_mainLayout->addWidget(m_foldScriptConsole);
        m_mainLayout->addStretch(1);

        connect(m_btnRefreshParams, &QPushButton::clicked, this, &mMotionScriptAutomationPanel::refreshParameterTable);

        connect(m_tableParams, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
            if (m_rebuildingTable || !item || item->column() != 2)
                return;
            bool ok = false;
            const double val = item->text().trimmed().toDouble(&ok);
            if (!ok || !std::isfinite(val))
            {
                refreshParameterTable();
                return;
            }
            const QString col = item->data(kRoleCollection).toString();
            const int id = item->data(kRoleEntityId).isValid() ? item->data(kRoleEntityId).toInt() : -1;
            const QString key = item->data(kRoleFieldKey).toString();
            QString err;
            if (!setEntityNumericParameter(col, id, key, val, &err))
            {
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("修改参数失败"), err);
                refreshParameterTable();
            }
        });

        connect(m_btnMacroFromParams, &QPushButton::clicked, this, [this]() {
            QStringList lines;
            lines << QStringLiteral("# 自动导出的当前模型关键参数宏");
            for (int r = 0; r < m_tableParams->rowCount(); ++r)
            {
                auto* valItem = m_tableParams->item(r, 2);
                if (!valItem)
                    continue;
                lines << QStringLiteral("set %1.%2.%3 = %4")
                             .arg(valItem->data(kRoleCollection).toString())
                             .arg(valItem->data(kRoleEntityId).toInt())
                             .arg(valItem->data(kRoleFieldKey).toString(), valItem->text().trimmed());
            }
            lines << QStringLiteral("solve all");
            m_editScript->setPlainText(lines.join(QLatin1Char('\n')));
        });

        connect(m_btnRunScript, &QPushButton::clicked, this, [this]() {
            QStringList logs;
            QString err;
            if (!executeAutomationScript(m_editScript->toPlainText(), &logs, &err))
            {
                if (m_lblConsoleOutput)
                    m_lblConsoleOutput->setText(QStringLiteral("执行失败：%1").arg(err));
                mGlobalSignals::getInstance()->outputMessageSig(
                    ErrorMessage, QStringLiteral("[脚本控制台] 执行失败：\n%1").arg(err), false);
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("脚本执行失败"), err);
                return;
            }
            const QString summary = logs.isEmpty() ? QStringLiteral("脚本执行完成。") : logs.join(QLatin1Char('\n'));
            if (m_lblConsoleOutput)
            {
                m_lblConsoleOutput->setText(summary);
                m_lblConsoleOutput->setToolTip(summary);
            }
            mGlobalSignals::getInstance()->outputMessageSig(
                NormalMessage, QStringLiteral("[脚本控制台] 执行完成：\n%1").arg(summary), false);
            refreshParameterTable();
        });

        connect(m_btnLoadScript, &QPushButton::clicked, this, [this]() {
            QString defaultDir = MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
            if (defaultDir.isEmpty() || !QFileInfo::exists(defaultDir))
                defaultDir = QDir(QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir")).absolutePath();
            const QString filePath = QFileDialog::getOpenFileName(
                MxMotionExt::motionDialogParent(this),
                QStringLiteral("打开 Python 或批处理脚本"),
                defaultDir,
                QStringLiteral("脚本文件 (*.py *.txt);;所有文件 (*.*)"));
            if (filePath.isEmpty())
                return;
            QFile f(filePath);
            if (!f.open(QIODevice::ReadOnly))
            {
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this),
                                              QStringLiteral("读取脚本失败"),
                                              QStringLiteral("无法打开文件：%1").arg(filePath));
                return;
            }
            m_editScript->setPlainText(QString::fromUtf8(f.readAll()));
            if (filePath.endsWith(QStringLiteral(".py"), Qt::CaseInsensitive) && m_cmbScriptMode)
                m_cmbScriptMode->setCurrentIndex(1);
            if (m_lblConsoleOutput)
                m_lblConsoleOutput->setText(QStringLiteral("已载入脚本：%1").arg(QFileInfo(filePath).fileName()));
        });

        connect(m_btnInsertPyDemo, &QPushButton::clicked, this, [this]() {
            if (m_cmbScriptMode)
                m_cmbScriptMode->setCurrentIndex(1);
            m_editScript->setPlainText(QStringLiteral(
                "import mxmotion\n"
                "info = mxmotion.info()\n"
                "print('模型:', info['modelName'], '统计:', info['counts'])\n"
                "res = mxmotion.solve()\n"
                "for s in res['solved']:\n"
                "    sid = s['scenarioId']\n"
                "    chs = mxmotion.list_channels(sid)\n"
                "    print('方案 #%d (%s): %d 帧, %d 通道' % (sid, s['name'], s['frames'], len(chs)))\n"
                "    if chs:\n"
                "        c0 = chs[0]\n"
                "        print('  首通道:', c0['name'], '峰值=', c0['stats'].get('absPeak'))\n"));
        });

        connect(m_btnExportPython, &QPushButton::clicked, this, [this]() {
            QString defaultDir = MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
            if (defaultDir.isEmpty() || !QFileInfo::exists(defaultDir))
                defaultDir = QDir(QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir")).absolutePath();

            const QString pyPath = QFileDialog::getSaveFileName(
                MxMotionExt::motionDialogParent(this),
                QStringLiteral("导出 Python 参数化定制与批处理脚本"),
                QDir(defaultDir).filePath(QStringLiteral("mxsim_motion_batch_sdk.py")),
                QStringLiteral("Python 脚本 (*.py)"));
            if (pyPath.isEmpty())
                return;
            QString err;
            if (!exportPythonBatchScript(pyPath, &err))
            {
                mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), QStringLiteral("导出 Python 脚本失败"), err);
                return;
            }
            mFramelessMessageBox::information(
                MxMotionExt::motionDialogParent(this),
                QStringLiteral("Python 定制脚本已导出"),
                QStringLiteral("已生成多体动力学 Python 参数化定制脚本：\n%1").arg(QDir::toNativeSeparators(pyPath)));
        });
    }

    void mMotionScriptAutomationPanel::openAutomationPanel(int focusSection)
    {
        setEditing(true);
        refreshParameterTable();
        if (focusSection == 1 && m_tableParams)
            m_tableParams->setFocus();
        else if (m_editScript)
            m_editScript->setFocus();
    }

    void mMotionScriptAutomationPanel::uneditAutomationPanel()
    {
        setEditing(false);
    }

    void mMotionScriptAutomationPanel::refreshParameterTable()
    {
        if (!m_tableParams)
            return;

        m_rebuildingTable = true;
        m_tableParams->setRowCount(0);

        ModelData::mModelData* md = activeAutomationModel();
        if (!md)
        {
            m_rebuildingTable = false;
            return;
        }

        auto& rec = MxMotionExt::mxMotionRecord(md);
        MxMotionExt::syncRecordToDocument(md, rec);

        int row = 0;
        for (const auto& spec : globalParamSpecs())
        {
            const QString col = QString::fromLatin1(spec.collection);
            const QString field = QString::fromLatin1(spec.fieldKey);
            const QString label = QString::fromUtf8(spec.cnLabel);

            for (const auto& v : rec.extDoc.collection(col))
            {
                const QJsonObject obj = v.toObject();
                if (!obj.contains(field) || !obj.value(field).isDouble())
                    continue;
                const int id = obj.value(QStringLiteral("id")).toInt(-1);
                if (col == QLatin1String("bodies") && obj.value(QStringLiteral("isFixed")).toBool())
                    continue;
                const QString name = obj.value(QStringLiteral("name")).toString(QStringLiteral("%1#%2").arg(col).arg(id));
                const double val = obj.value(field).toDouble();

                m_tableParams->insertRow(row);

                auto* objItem = new QTableWidgetItem(name);
                objItem->setFlags(objItem->flags() & ~Qt::ItemIsEditable);
                objItem->setToolTip(QStringLiteral("%1.%2.%3").arg(col).arg(id).arg(field));

                auto* propItem = new QTableWidgetItem(label);
                propItem->setFlags(propItem->flags() & ~Qt::ItemIsEditable);

                auto* valItem = new QTableWidgetItem(QString::number(val, 'g', 8));
                valItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                valItem->setData(kRoleCollection, col);
                valItem->setData(kRoleEntityId, id);
                valItem->setData(kRoleFieldKey, field);

                m_tableParams->setItem(row, 0, objItem);
                m_tableParams->setItem(row, 1, propItem);
                m_tableParams->setItem(row, 2, valItem);
                ++row;
            }
        }

        m_rebuildingTable = false;
    }

    void mMotionScriptAutomationPanel::appendRecordedMacroLine(const QString& cmdLine)
    {
        m_recordedMacroLines.push_back(cmdLine);
        if (m_lblConsoleOutput)
            m_lblConsoleOutput->setText(QStringLiteral("已同步参数并记录宏：%1").arg(cmdLine));
    }

    bool mMotionScriptAutomationPanel::setEntityNumericParameter(
        const QString& collection,
        int entityId,
        const QString& fieldKey,
        double newValue,
        QString* outError)
    {
        ModelData::mModelData* md = activeAutomationModel();
        if (!md)
        {
            if (outError)
                *outError = QStringLiteral("当前没有活动多体模型。");
            return false;
        }
        if (!std::isfinite(newValue))
        {
            if (outError)
                *outError = QStringLiteral("参数数值必须为有限实数。");
            return false;
        }

        auto& rec = MxMotionExt::mxMotionRecord(md);
        MxMotionExt::syncRecordToDocument(md, rec);

        QJsonObject rootObj = rec.extDoc.root;
        QJsonObject motionData = rootObj.value(QStringLiteral("motionData")).toObject();
        QJsonArray arr = motionData.value(collection).toArray();
        bool found = false;
        for (int i = 0; i < arr.size(); ++i)
        {
            QJsonObject row = arr[i].toObject();
            if (row.value(QStringLiteral("id")).toInt(-1) == entityId)
            {
                row.insert(fieldKey, newValue);
                if (collection == QLatin1String("bodies") && fieldKey == QLatin1String("mass"))
                    row.insert(QStringLiteral("isCustomMassProps"), true);
                arr[i] = row;
                found = true;
                break;
            }
        }
        if (!found)
        {
            if (outError)
                *outError = QStringLiteral("未找到目标参数实体：%1[%2].%3").arg(collection).arg(entityId).arg(fieldKey);
            return false;
        }

        motionData.insert(collection, arr);
        rootObj.insert(QStringLiteral("motionData"), motionData);

        MotionOcc::NativeMotionDocument updatedDoc = rec.extDoc;
        updatedDoc.root = rootObj;
        QString validateErr;
        if (!MotionOcc::validateNativeMotionDocument(updatedDoc, validateErr))
        {
            if (outError)
                *outError = QStringLiteral("参数值不满足物理或模型约束：%1").arg(validateErr);
            return false;
        }

        // 保留已有未失效的几何绑定与其它信息，将修改加载回各类型管理器
        const auto savedSolved = rec.solvedResults;
        const auto savedInputs = rec.solvedInputs;
        QString warn;
        if (!MxMotionExt::loadDocumentIntoRecord(updatedDoc, md, rec, &warn))
        {
            if (outError)
                *outError = warn;
            return false;
        }
        rec.solvedResults = savedSolved;
        rec.solvedInputs = savedInputs;

        emit MxMotionExt::MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(md->getModelDataID());
        appendRecordedMacroLine(QStringLiteral("set %1.%2.%3 = %4")
                                    .arg(collection).arg(entityId).arg(fieldKey).arg(newValue, 0, 'g', 10));
        return true;
    }

    bool mMotionScriptAutomationPanel::executePythonScript(
        const QString& pythonCode,
        QString* outStdout,
        QString* outError,
        const QString& scriptFilename)
    {
        return MxMotionExt::MotionPythonBridge::executeEmbeddedPython(pythonCode, outStdout, outError, scriptFilename);
    }

    bool mMotionScriptAutomationPanel::executeAutomationScript(
        const QString& scriptText,
        QStringList* outExecutionLogs,
        QString* outError)
    {
        const int modeIdx = m_cmbScriptMode ? m_cmbScriptMode->currentData().toInt() : 0;
        const bool runAsPython = (modeIdx == 1)
            || (modeIdx == 0 && MxMotionExt::MotionPythonBridge::looksLikePythonScript(scriptText));
        if (runAsPython)
        {
            QString pyStdout, pyErr;
            if (!executePythonScript(scriptText, &pyStdout, &pyErr))
            {
                if (outError)
                    *outError = pyErr;
                return false;
            }
            if (outExecutionLogs)
            {
                const QString trimmed = pyStdout.trimmed();
                if (!trimmed.isEmpty())
                {
                    for (const QString& l : trimmed.split(QRegularExpression(QStringLiteral("[\\r\\n]+"))))
                        outExecutionLogs->push_back(l);
                }
                else
                {
                    outExecutionLogs->push_back(QStringLiteral("[OK] Python 3.7 命令流执行完成。"));
                }
            }
            return true;
        }

        ModelData::mModelData* md = activeAutomationModel();
        if (!md)
        {
            if (outError)
                *outError = QStringLiteral("当前没有活动视口模型。");
            return false;
        }

        const QStringList lines = scriptText.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), QString::SkipEmptyParts);
        const QRegularExpression setRe(QStringLiteral("^set\\s+([A-Za-z]+)\\.(\\d+)\\.([A-Za-z0-9_]+)\\s*=\\s*(.+)$"),
                                       QRegularExpression::CaseInsensitiveOption);
        const QRegularExpression wsRe(QStringLiteral("\\s+"));

        int lineNo = 0;
        for (const QString& rawLine : lines)
        {
            ++lineNo;
            const QString line = rawLine.trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QStringLiteral("//")))
                continue;

            const auto mSet = setRe.match(line);
            if (mSet.hasMatch())
            {
                const QString col = mSet.captured(1);
                const int id = mSet.captured(2).toInt();
                const QString key = mSet.captured(3);
                const QString valStr = mSet.captured(4).trimmed();
                bool okNum = false;
                const double numVal = valStr.toDouble(&okNum);
                if (okNum)
                {
                    QString err;
                    if (!setEntityNumericParameter(col, id, key, numVal, &err))
                    {
                        if (outError)
                            *outError = QStringLiteral("第 %1 行失败：%2").arg(lineNo).arg(err);
                        return false;
                    }
                }
                else
                {
                    auto& rec = MxMotionExt::mxMotionRecord(md);
                    QString cleanStr = valStr;
                    if (cleanStr.startsWith(QLatin1Char('"')) && cleanStr.endsWith(QLatin1Char('"')) && cleanStr.size() >= 2)
                        cleanStr = cleanStr.mid(1, cleanStr.size() - 2);
                    MxMotionExt::setRecordExtensionFields(md, rec, col, id, QJsonObject{{key, cleanStr}});
                }
                if (outExecutionLogs)
                    outExecutionLogs->push_back(QStringLiteral("[OK] %1").arg(line));
                continue;
            }

            const QStringList toks = line.split(wsRe, QString::SkipEmptyParts);
            const QString cmd = toks.first().toLower();

            if (cmd == QLatin1String("clone_scenario"))
            {
                if (toks.size() < 4)
                {
                    if (outError)
                        *outError = QStringLiteral("第 %1 行用法：clone_scenario <源方案ID> <Kinematic|Dynamic|Static|QuasiStatic> <新方案名>").arg(lineNo);
                    return false;
                }
                auto& rec = MxMotionExt::mxMotionRecord(md);
                MxMotionExt::syncRecordToDocument(md, rec);
                const int baseId = toks[1].toInt();
                const QString aType = toks[2];
                const QString newName = toks.mid(3).join(QLatin1Char(' '));
                const auto* src = rec.scenarios.getData(baseId);
                if (!src)
                {
                    if (outError)
                        *outError = QStringLiteral("第 %1 行：源方案 %2 不存在。").arg(lineNo).arg(baseId);
                    return false;
                }
                const int newId = rec.scenarios.createID();
                const QString finalName = rec.createMotionName(Physical_MotionScenario, newName);
                auto* cloned = new MechMotionData::mMotionScenario(newId, finalName);
                cloned->setEndTime(src->getEndTime());
                cloned->setStepSize(src->getStepSize());
                cloned->setGravity(src->getGravity());
                for (const auto& cr : src->getCurveRequests())
                    cloned->addCurveRequest(cr);
                rec.scenarios.addData(cloned);
                MxMotionExt::syncRecordToDocument(md, rec);
                MxMotionExt::setRecordExtensionFields(md, rec, QStringLiteral("scenarios"), newId,
                                                      QJsonObject{{QStringLiteral("analysisType"), aType}});
                emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(true, newId);
                emit MxMotionExt::MotionWorkbenchSignals::instance()->extendedDocumentChangedSig(md->getModelDataID());
                if (outExecutionLogs)
                    outExecutionLogs->push_back(QStringLiteral("[OK] 已克隆方案 #%1 (%2, %3)").arg(newId).arg(finalName, aType));
            }
            else if (cmd == QLatin1String("solve"))
            {
                auto& rec = MxMotionExt::mxMotionRecord(md);
                MxMotionExt::syncRecordToDocument(md, rec);
                QVector<int> targets;
                if (toks.size() < 2 || toks[1].compare(QStringLiteral("all"), Qt::CaseInsensitive) == 0)
                {
                    for (int sid : rec.scenarios.getAllIDs())
                        targets.push_back(sid);
                }
                else
                {
                    targets.push_back(toks[1].toInt());
                }
                if (targets.isEmpty())
                {
                    if (outError)
                        *outError = QStringLiteral("第 %1 行：当前模型没有可求解的方案。").arg(lineNo);
                    return false;
                }
                for (int sid : targets)
                {
                    MotionOcc::NativeMotionInput prepared;
                    QString err;
                    if (!MxMotionExt::prepareBaseNativeMotion(md, rec, sid, prepared, err))
                    {
                        if (outError)
                            *outError = QStringLiteral("第 %1 行：方案 %2 前处理失败：%3").arg(lineNo).arg(sid).arg(err);
                        return false;
                    }
                    MotionOcc::RigidResult result;
                    MotionOcc::SolverCallbacks cb;
                    if (MotionOcc::solveNativeMotion(prepared, result, err, cb) != MotionOcc::SolveStatus::Completed)
                    {
                        if (outError)
                            *outError = QStringLiteral("第 %1 行：方案 %2 求解失败：%3").arg(lineNo).arg(sid).arg(err);
                        return false;
                    }
                    MxMotionExt::syncSolvedResultToScenario(md, rec, sid, prepared, result);
                    emit MxMotionExt::MotionWorkbenchSignals::instance()->solveFinishedSig(sid, true);
                    if (outExecutionLogs)
                        outExecutionLogs->push_back(QStringLiteral("[OK] 方案 #%1 求解完成（%2 帧）").arg(sid).arg(result.frames.size()));
                }
            }
            else if (cmd == QLatin1String("export_loads"))
            {
                // export_loads <scenarioId> <csv|mx|bdf|inp|cdb> <jointId> <nodeId> <outputPath>
                if (toks.size() < 6)
                {
                    if (outError)
                        *outError = QStringLiteral("第 %1 行用法：export_loads <方案ID> <csv|mx|bdf|inp|cdb> <运动副ID> <有限元节点ID> <路径>").arg(lineNo);
                    return false;
                }
                auto& rec = MxMotionExt::mxMotionRecord(md);
                const int sid = toks[1].toInt();
                const QString fmtStr = toks[2].toLower();
                const int jointId = toks[3].toInt();
                const int nodeId = toks[4].toInt();
                const QString outPath = toks.mid(5).join(QLatin1Char(' '));

                const auto itRes = rec.solvedResults.find(sid);
                const auto itInp = rec.solvedInputs.find(sid);
                if (itRes == rec.solvedResults.end() || !itRes->second || itInp == rec.solvedInputs.end() || !itInp->second)
                {
                    if (outError)
                        *outError = QStringLiteral("第 %1 行：方案 %2 尚未求解，无法导出载荷。").arg(lineNo).arg(sid);
                    return false;
                }
                MotionOcc::NativeLoadExportOptions opts;
                opts.nodeId = nodeId;
                opts.frames = MotionOcc::NativeLoadFrames::Maximum;
                if (fmtStr == QLatin1String("mx")) opts.format = MotionOcc::NativeLoadFormat::MxSimMx;
                else if (fmtStr == QLatin1String("bdf")) opts.format = MotionOcc::NativeLoadFormat::NastranBdf;
                else if (fmtStr == QLatin1String("inp")) opts.format = MotionOcc::NativeLoadFormat::AbaqusInp;
                else if (fmtStr == QLatin1String("cdb")) opts.format = MotionOcc::NativeLoadFormat::AnsysCdb;
                else opts.format = MotionOcc::NativeLoadFormat::Csv;

                QString err;
                if (!MotionOcc::exportNativeLoads(outPath, *itInp->second, *itRes->second, {QStringLiteral("joints"), jointId}, opts, err))
                {
                    if (outError)
                        *outError = QStringLiteral("第 %1 行载荷导出失败：%2").arg(lineNo).arg(err);
                    return false;
                }
                if (outExecutionLogs)
                    outExecutionLogs->push_back(QStringLiteral("[OK] 载荷已导出 -> %1").arg(outPath));
            }
            else if (cmd == QLatin1String("export_report"))
            {
                if (toks.size() < 3)
                {
                    if (outError)
                        *outError = QStringLiteral("第 %1 行用法：export_report <方案ID> <输出路径.html|.pdf>").arg(lineNo);
                    return false;
                }
                const int sid = toks[1].toInt();
                const QString outPath = toks.mid(2).join(QLatin1Char(' '));
                auto* hub = MxMotionExt::MotionPanelHub::instance();
                hub->openCurvePanel(sid);
                QString err;
                if (!hub->activeCurvePanel() || !hub->activeCurvePanel()->exportScenarioAnalysisReport(outPath, &err))
                {
                    if (outError)
                        *outError = QStringLiteral("第 %1 行报告导出失败：%2").arg(lineNo).arg(err);
                    return false;
                }
                if (outExecutionLogs)
                    outExecutionLogs->push_back(QStringLiteral("[OK] 分析报告已导出 -> %1").arg(outPath));
            }
            else
            {
                if (outError)
                    *outError = QStringLiteral("第 %1 行包含未识别的批处理指令：%2").arg(lineNo).arg(toks.first());
                return false;
            }
        }

        emit mGlobalSignals::getInstance()->updateModelTree();
        return true;
    }

    bool mMotionScriptAutomationPanel::exportPythonBatchScript(
        const QString& pyFilePath,
        QString* outError) const
    {
        if (pyFilePath.trimmed().isEmpty())
        {
            if (outError)
                *outError = QStringLiteral("Python 脚本保存路径为空。");
            return false;
        }

        const QString exePath = QDir::fromNativeSeparators(QCoreApplication::applicationFilePath());
        QString py;
        py += QStringLiteral("#!/usr/bin/env python3\n");
        py += QStringLiteral("# -*- coding: utf-8 -*-\n");
        py += QStringLiteral("\"\"\"\nMxSim.Motion 多体系统动力学 Python 3.7+ 定制开发与无界面批算 SDK\n"
                             "兼容 Windows 7 SP1 / Windows 10 / Windows 11（可直接使用安装包内置 bin/python/python.exe 运行）。\n"
                             "支持 JSON 参数化建模、多工况派生、调用 MxMotion.exe --motion-solve 无界面批算及 --motion-run-py 内嵌命令流。\n\"\"\"\n\n");
        py += QStringLiteral("import json\nimport os\nimport pathlib\nimport subprocess\nimport tempfile\nfrom typing import Any, Dict, List, Optional\n\n");
        py += QStringLiteral("MXMOTION_EXE = r\"%1\"\n\n").arg(exePath);
        py += QStringLiteral(
            "def resolve_mxmotion_exe(explicit_exe: Optional[str] = None) -> str:\n"
            "    candidates = []\n"
            "    if explicit_exe:\n"
            "        candidates.append(explicit_exe)\n"
            "    env_exe = os.environ.get('MXMOTION_EXE')\n"
            "    if env_exe:\n"
            "        candidates.append(env_exe)\n"
            "    candidates.append(MXMOTION_EXE)\n"
            "    here = pathlib.Path(__file__).resolve().parent\n"
            "    candidates.append(str(here / 'MxMotion.exe'))\n"
            "    candidates.append(str(here.parent / 'bin' / 'MxMotion.exe'))\n"
            "    for c in candidates:\n"
            "        if c and os.path.isfile(c):\n"
            "            return c\n"
            "    raise FileNotFoundError('未找到 MxMotion.exe，请设置环境变量 MXMOTION_EXE 或传入 exe_path 参数。')\n\n"
            "class MxMotionBatchModel:\n"
            "    def __init__(self, json_path: str, exe_path: Optional[str] = None) -> None:\n"
            "        self.path = pathlib.Path(json_path).resolve()\n"
            "        self.exe_path = exe_path\n"
            "        self.doc: Dict[str, Any] = json.loads(self.path.read_text(encoding='utf-8'))\n\n"
            "    def set_param(self, collection: str, entity_id: int, field: str, value: Any) -> None:\n"
            "        for item in self.doc.setdefault('motionData', {}).get(collection, []):\n"
            "            if int(item.get('id', -1)) == int(entity_id):\n"
            "                item[field] = value\n"
            "                if collection == 'bodies' and field == 'mass':\n"
            "                    item['isCustomMassProps'] = True\n"
            "                return\n"
            "        raise KeyError('%s[%s].%s not found' % (collection, entity_id, field))\n\n"
            "    def add_entity(self, collection: str, entity: Dict[str, Any]) -> int:\n"
            "        arr: List[Dict[str, Any]] = self.doc.setdefault('motionData', {}).setdefault(collection, [])\n"
            "        row = json.loads(json.dumps(entity))\n"
            "        if 'id' not in row or int(row['id']) <= 0:\n"
            "            row['id'] = max((int(x.get('id', 0)) for x in arr), default=0) + 1\n"
            "        arr.append(row)\n"
            "        return int(row['id'])\n\n"
            "    def clone_scenario(self, base_id: int, analysis_type: str, new_name: str) -> int:\n"
            "        scenarios: List[Dict[str, Any]] = self.doc.setdefault('motionData', {}).setdefault('scenarios', [])\n"
            "        src = next(s for s in scenarios if int(s.get('id', -1)) == int(base_id))\n"
            "        new_id = max((int(s.get('id', 0)) for s in scenarios), default=0) + 1\n"
            "        cloned = json.loads(json.dumps(src))\n"
            "        cloned['id'] = new_id\n"
            "        cloned['name'] = new_name\n"
            "        cloned['analysisType'] = analysis_type\n"
            "        scenarios.append(cloned)\n"
            "        return new_id\n\n"
            "    def save_variant(self, out_path: str) -> pathlib.Path:\n"
            "        dst = pathlib.Path(out_path).resolve()\n"
            "        dst.parent.mkdir(parents=True, exist_ok=True)\n"
            "        dst.write_text(json.dumps(self.doc, ensure_ascii=False, indent=2), encoding='utf-8')\n"
            "        return dst\n\n"
            "    def solve(\n"
            "        self,\n"
            "        scenario: Any = 'all',\n"
            "        out_dir: Optional[str] = None,\n"
            "        export_csv: bool = True,\n"
            "        export_mxmres: Optional[str] = None,\n"
            "        timeout: int = 600,\n"
            "    ) -> Dict[str, Any]:\n"
            "        exe = resolve_mxmotion_exe(self.exe_path)\n"
            "        work_dir = pathlib.Path(out_dir).resolve() if out_dir else self.path.parent\n"
            "        work_dir.mkdir(parents=True, exist_ok=True)\n"
            "        variant_json = work_dir / (self.path.stem + '_batch_run.motion.json')\n"
            "        self.save_variant(str(variant_json))\n"
            "        summary_json = work_dir / (self.path.stem + '_summary.json')\n"
            "        cmd = [\n"
            "            exe,\n"
            "            '--motion-solve', str(variant_json),\n"
            "            '--scenario', str(scenario),\n"
            "            '--out-dir', str(work_dir),\n"
            "            '--summary', str(summary_json),\n"
            "        ]\n"
            "        if export_csv:\n"
            "            cmd.append('--export-csv')\n"
            "        if export_mxmres:\n"
            "            cmd.extend(['--export-mxmres', str(pathlib.Path(export_mxmres).resolve())])\n"
            "        proc = subprocess.run(\n"
            "            cmd,\n"
            "            cwd=str(pathlib.Path(exe).parent),\n"
            "            stdout=subprocess.PIPE,\n"
            "            stderr=subprocess.PIPE,\n"
            "            timeout=timeout,\n"
            "        )\n"
            "        if summary_json.is_file():\n"
            "            summary = json.loads(summary_json.read_text(encoding='utf-8'))\n"
            "        else:\n"
            "            summary = {'ok': False, 'error': proc.stderr.decode('utf-8', errors='replace')}\n"
            "        if proc.returncode != 0 or not summary.get('ok', False):\n"
            "            raise RuntimeError('MxMotion 批算失败 (rc=%d): %s' % (proc.returncode, summary.get('error', '')))\n"
            "        return summary\n\n"
            "def run_in_app_python(\n"
            "    py_script_path: str,\n"
            "    model_json: Optional[str] = None,\n"
            "    out_log: Optional[str] = None,\n"
            "    exe_path: Optional[str] = None,\n"
            "    timeout: int = 600,\n"
            ") -> str:\n"
            "    exe = resolve_mxmotion_exe(exe_path)\n"
            "    cmd = [exe, '--motion-run-py', str(pathlib.Path(py_script_path).resolve())]\n"
            "    if model_json:\n"
            "        cmd.extend(['--model', str(pathlib.Path(model_json).resolve())])\n"
            "    if out_log:\n"
            "        cmd.extend(['--out-log', str(pathlib.Path(out_log).resolve())])\n"
            "    proc = subprocess.run(\n"
            "        cmd,\n"
            "        cwd=str(pathlib.Path(exe).parent),\n"
            "        stdout=subprocess.PIPE,\n"
            "        stderr=subprocess.PIPE,\n"
            "        timeout=timeout,\n"
            "    )\n"
            "    out_txt = proc.stdout.decode('utf-8', errors='replace')\n"
            "    err_txt = proc.stderr.decode('utf-8', errors='replace')\n"
            "    if proc.returncode != 0:\n"
            "        raise RuntimeError('内嵌 Python 脚本失败 (rc=%d): %s' % (proc.returncode, err_txt or out_txt))\n"
            "    return out_txt\n\n"
            "# 当前控制台脚本记录:\n"
            "RECORDED_AUTOMATION_COMMANDS = \"\"\"\n%1\n\"\"\"\n\n"
            "if __name__ == '__main__':\n"
            "    print('MxSim.Motion Python Customization SDK Ready:', MXMOTION_EXE)\n")
                  .arg(currentScriptText());

        QFileInfo fi(pyFilePath);
        QDir().mkpath(fi.absolutePath());
        QSaveFile sf(pyFilePath);
        if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate) || sf.write(py.toUtf8()) < 0 || !sf.commit())
        {
            if (outError)
                *outError = QStringLiteral("写入 Python 定制脚本失败：%1").arg(pyFilePath);
            return false;
        }
        return true;
    }

    QString mMotionScriptAutomationPanel::currentScriptText() const
    {
        return m_editScript ? m_editScript->toPlainText() : QString();
    }

    void mMotionScriptAutomationPanel::setScriptText(const QString& scriptText)
    {
        if (m_editScript)
            m_editScript->setPlainText(scriptText);
    }
} // namespace MechMainWindow
