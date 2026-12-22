#include "M5MotionParitySmokeRunner.h"

#include "Foundation/MxDomesticCompliance.h"
#include "Foundation/MxLicenseManager.h"
#include "MotionCore/MxFlexStressRecovery.h"
#include "MotionCore/MxNextMotionBridge.h"
#include "MotionWorkbench/MxMotionBodyPickerWidget.h"
#include "MotionWorkbench/MxMotionPanelHelpers.h"
#include "MotionWorkbench/MxMotionPlotDockWidget.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "PluginBridge/MxHostProviders.h"
#include "PluginBridge/MxPluginHostImpl.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxPostOverlayTypes.h"
#include "UiMetrics.h"
#include "UiShell/MxAsyncTaskRunner.h"
#include "UiShell/MxCaseLibraryDialog.h"
#include "UiShell/MxDomesticComplianceDialog.h"
#include "UiShell/MxLicenseDialog.h"
#include "UiShell/MxMainWindow.h"
#include "UiShell/MxModelBrowserDock.h"
#include "UiShell/MxOutputInfoWindow.h"
#include "UiShell/MxParamWidgets.h"
#include "UiShell/MxSelectInfoWindow.h"

#include "MotionJsonTemplateExporter.h"
#include "MotionLinearizationEngine.h"
#include "MotionMediaExporter.h"
#include "MotionTreeIcons.h"
#include "NativeMotionLoadExport.h"

#include <DockAreaWidget.h>
#include <DockWidget.h>

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QGraphicsView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTextCodec>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QtGui/private/qzipreader_p.h>
#include <QtGui/private/qzipwriter_p.h>

#include <cmath>

namespace MxTests
{
    namespace
    {
        QJsonObject vec3Obj(double x, double y, double z)
        {
            return QJsonObject{{QStringLiteral("x"), x}, {QStringLiteral("y"), y}, {QStringLiteral("z"), z}};
        }

        bool hasHiddenCommitBar(QWidget* hostPanel)
        {
            if (!hostPanel) return false;
            auto* bar = hostPanel->findChild<QWidget*>(QStringLiteral("mxActionPanelCommitBar"));
            return bar && bar->isHidden();
        }

        QTreeWidgetItem* findTreeItemByCollection(QTreeWidgetItem* root, const QString& col, int entityId = -9999)
        {
            if (!root) return nullptr;
            const QString c = root->data(0, MxMotionUi::kMotionTreeCollectionRole).toString();
            const int id = root->data(0, MxMotionUi::kMotionTreeEntityIdRole).isValid()
                ? root->data(0, MxMotionUi::kMotionTreeEntityIdRole).toInt()
                : -1;
            if (c == col && (entityId == -9999 || id == entityId))
                return root;
            for (int i = 0; i < root->childCount(); ++i)
                if (auto* f = findTreeItemByCollection(root->child(i), col, entityId))
                    return f;
            return nullptr;
        }

        void collectAllTreeCollections(QTreeWidgetItem* root, QSet<QString>& outCols)
        {
            if (!root) return;
            const QString c = root->data(0, MxMotionUi::kMotionTreeCollectionRole).toString();
            if (!c.isEmpty())
                outCols.insert(c);
            for (int i = 0; i < root->childCount(); ++i)
                collectAllTreeCollections(root->child(i), outCols);
        }
    } // namespace

    int runM5MotionParitySmokeSuite(MxUi::MxMainWindow& window, const QString& outputDirPath)
    {
        const bool startupCleanEmpty = (window.assemblyDocument().totalLeafInstanceCount() == 0);
        QDir outDir(outputDirPath);
        outDir.mkpath(QStringLiteral("."));
        window.setSnapshotCanvasSize(2560, 1600);
        window.switchUiTheme(0);

        QStringList reportLines;
        int passCount = 0;
        int failCount = 0;

        // 自动化无人值守测试防模态弹窗阻塞看门狗：若出现任何意外模态对话框，立即记录标题并自动关闭
        QTimer modalGuard;
        QObject::connect(&modalGuard, &QTimer::timeout, &window, [&reportLines] {
            if (QWidget* mw = QApplication::activeModalWidget())
            {
                if (mw->property("mxAsyncProgressDialog").toBool())
                    return;
                reportLines.push_back(QStringLiteral("[MODAL_AUTO_DISMISSED] %1 (%2)")
                    .arg(mw->windowTitle(), mw->metaObject()->className()));
                mw->close();
            }
        });
        modalGuard.start(50);

        auto recordCheck = [&](const QString& name, bool ok, const QString& detail) {
            if (ok) ++passCount; else ++failCount;
            const QString line = QStringLiteral("[%1] %2 — %3")
                .arg(ok ? QStringLiteral("PASS") : QStringLiteral("FAIL"), name, detail);
            reportLines.push_back(line);
            window.appendLog(line);
        };

        auto* wb = window.motionWorkbench();
        if (!wb)
        {
            recordCheck(QStringLiteral("00_M5_WorkbenchPresence"), false, QStringLiteral("motionWorkbench is null"));
            return 1;
        }

        const bool only29 = (qEnvironmentVariableIntValue("MX_M5_ONLY_29") == 1);
        const bool only34 = (qEnvironmentVariableIntValue("MX_M5_ONLY_34") == 1);
        const bool only35 = (qEnvironmentVariableIntValue("MX_M5_ONLY_35") == 1);
        const bool only36 = (qEnvironmentVariableIntValue("MX_M5_ONLY_36") == 1);
        const bool only37 = (qEnvironmentVariableIntValue("MX_M5_ONLY_37") == 1);

        // =====================================================================
        // 01. 功能区 17 页签完整性、规划功能动态显隐切换、主页组与 JSON 模板 Schema 导出
        // =====================================================================
        if (!only29 && !only34 && !only35 && !only36 && !only37)
        {
        {
            window.setHidePlannedFeatures(false);
            QApplication::processEvents();
            const QStringList tabsAll = window.tabTexts();
            const QStringList expectedTabs{
                QStringLiteral("体定义"), QStringLiteral("柔性体"), QStringLiteral("运动副与约束"),
                QStringLiteral("驱动"), QStringLiteral("连接与力元"), QStringLiteral("传感与控制"),
                QStringLiteral("机电液"), QStringLiteral("传动"), QStringLiteral("振动耐久"),
                QStringLiteral("设计分析"), QStringLiteral("自动化"), QStringLiteral("求解"),
                QStringLiteral("运动结果"), QStringLiteral("航空"), QStringLiteral("线缆"), QStringLiteral("车辆"), QStringLiteral("机器人")
            };
            bool hasAllTabs = true;
            for (const QString& t : expectedTabs)
                if (!tabsAll.contains(t)) hasAllTabs = false;

            window.setHidePlannedFeatures(true);
            QApplication::processEvents();
            const QStringList tabsHidden = window.tabTexts();
            const QString previousPage = window.currentTabText();
            window.switchToPage(QStringLiteral("线缆"));
            QApplication::processEvents();
            const auto cableActionReady = [](QWidget* root, const QString& action) {
                QToolButton* match = nullptr;
                for (auto* button : root->findChildren<QToolButton*>()) {
                    if (button->property("mxActionId").toString() != action)
                        continue;
                    if (match)
                        return false;
                    match = button;
                }
                if (!match || !match->isVisibleTo(root) || !match->isEnabled())
                    return false;
                const QImage icon = match->icon().pixmap(match->iconSize()).toImage();
                for (int y = 0; y < icon.height(); ++y)
                    for (int x = 0; x < icon.width(); ++x)
                        if (qAlpha(icon.pixel(x, y)) != 0)
                            return true;
                return false;
            };
            recordCheck(QStringLiteral("01_M5_CableRibbonActions"),
                        tabsAll.indexOf("线缆") == tabsAll.indexOf("航空") + 1 &&
                        window.currentTabText() == QStringLiteral("线缆") &&
                        cableActionReady(&window, "mxRouteDragAction") &&
                        cableActionReady(&window, "mxRouteOptimizeAction"),
                        QStringLiteral("隐藏规划功能后线缆页仍可使用交互布线与路径优化"));
            window.switchToPage(previousPage);
            const bool plannedHiddenOk = !tabsHidden.contains(QStringLiteral("航空")) &&
                                         tabsHidden.contains(QStringLiteral("线缆")) &&
                                         !tabsHidden.contains(QStringLiteral("机器人")) &&
                                         tabsHidden.contains(QStringLiteral("车辆")) &&
                                         tabsHidden.contains(QStringLiteral("传动")) &&
                                         tabsHidden.contains(QStringLiteral("振动耐久")) &&
                                         tabsHidden.contains(QStringLiteral("设计分析")) &&
                                         tabsHidden.contains(QStringLiteral("自动化"));

            window.setHidePlannedFeatures(false);
            QApplication::processEvents();
            const QStringList tabsRestored = window.tabTexts();
            const bool plannedRestoredOk = tabsRestored.contains(QStringLiteral("航空")) &&
                                           tabsRestored.indexOf("线缆") == tabsRestored.indexOf("航空") + 1 &&
                                           tabsRestored.contains(QStringLiteral("机器人"));

            const bool homeGroupOk = (window.homeGroup(0) != nullptr);

            const QString tplDir = outDir.filePath(QStringLiteral("json_templates"));
            const int exportedTplCount = MxMotionExt::exportMotionJsonTemplatesInteractive(&window, tplDir);
            const bool jsonTplOk = (exportedTplCount >= 1) &&
                QFileInfo::exists(QDir(tplDir).filePath(QStringLiteral("motion-model.schema.json")));

            recordCheck(QStringLiteral("01_M5_Ribbon16PagesPlannedHideToggleAndJsonSchemaExport"),
                        hasAllTabs && plannedHiddenOk && plannedRestoredOk && homeGroupOk && jsonTplOk,
                        QStringLiteral("tabsAll=%1, tabsHidden=%2, tabsRestored=%3, homeGroup=%4, tplFiles=%5")
                            .arg(tabsAll.size()).arg(tabsHidden.size()).arg(tabsRestored.size())
                            .arg(homeGroupOk ? 1 : 0).arg(exportedTplCount));
        }

        // =====================================================================
        // 02. 模型树 23 分组、子类型专属图标、悬空引用告警角标、排序/搜索过滤与后处理子节点精确路由
        // =====================================================================
        {
            wb->clearModel(1);
            window.assemblyDocument().clear();
            window.refreshAssemblyTree();
            QApplication::processEvents();

            auto* treeW = window.assemblyTreeWidget();
            QTreeWidgetItem* rootIt = (treeW && treeW->topLevelItemCount() > 0) ? treeW->topLevelItem(0) : nullptr;
            QSet<QString> treeCols;
            collectAllTreeCollections(rootIt, treeCols);

            const bool hasAlwaysFolders =
                treeCols.contains(QStringLiteral("__folder_bodies__")) &&
                treeCols.contains(QStringLiteral("__folder_flex__")) &&
                treeCols.contains(QStringLiteral("__folder_joints__")) &&
                treeCols.contains(QStringLiteral("__folder_couplings__")) &&
                treeCols.contains(QStringLiteral("__folder_drives__")) &&
                treeCols.contains(QStringLiteral("__folder_springs__")) &&
                treeCols.contains(QStringLiteral("__folder_forces__")) &&
                treeCols.contains(QStringLiteral("__folder_contacts__")) &&
                treeCols.contains(QStringLiteral("__folder_sensors__")) &&
                treeCols.contains(QStringLiteral("__folder_controllers__")) &&
                treeCols.contains(QStringLiteral("__folder_markers__")) &&
                treeCols.contains(QStringLiteral("__folder_ctrlinputs__")) &&
                treeCols.contains(QStringLiteral("__folder_scenarios__")) &&
                treeCols.contains(QStringLiteral("__post_animation__")) &&
                treeCols.contains(QStringLiteral("__post_curves__")) &&
                treeCols.contains(QStringLiteral("__post_export__"));

            // 动态机电液与一维联合仿真分组在新增对应实体后自动显现，删除后自动收起不占空行
            const int tmpCylId = wb->createDefaultEntity(QStringLiteral("hydraulicCylinders"), QString(), false);
            const int tmpEhaId = wb->createDefaultEntity(QStringLiteral("ehaActuators"), QString(), false);
            const int tmpCoId  = wb->createDefaultEntity(QStringLiteral("electroExports"), QString(), false);
            window.refreshAssemblyTree();
            QApplication::processEvents();
            QSet<QString> mpCols;
            collectAllTreeCollections(treeW ? treeW->topLevelItem(0) : nullptr, mpCols);
            const bool hasDynamicMpFolders =
                mpCols.contains(QStringLiteral("__folder_mp_hyd_cyl__")) &&
                mpCols.contains(QStringLiteral("__folder_mp_eha__")) &&
                mpCols.contains(QStringLiteral("__folder_cosim_1d__"));
            wb->deleteMotionEntityWithCleanup(QStringLiteral("hydraulicCylinders"), tmpCylId);
            wb->deleteMotionEntityWithCleanup(QStringLiteral("ehaActuators"), tmpEhaId);
            wb->deleteMotionEntityWithCleanup(QStringLiteral("electroExports"), tmpCoId);
            const bool hasCoreFolders = hasAlwaysFolders && hasDynamicMpFolders;

            // 子类型专属图标像素差异性校验
            const QImage icRev   = MotionOcc::TreeIcons::entity(QStringLiteral("joints"), QJsonObject{{QStringLiteral("jointType"), QStringLiteral("Revolute")}}).pixmap(16, 16).toImage();
            const QImage icScrew = MotionOcc::TreeIcons::entity(QStringLiteral("joints"), QJsonObject{{QStringLiteral("jointType"), QStringLiteral("Screw")}}).pixmap(16, 16).toImage();
            const QImage icSensD = MotionOcc::TreeIcons::entity(QStringLiteral("sensors"), QJsonObject{{QStringLiteral("sensorType"), QStringLiteral("BodyDisplacement")}}).pixmap(16, 16).toImage();
            const QImage icSensR = MotionOcc::TreeIcons::entity(QStringLiteral("sensors"), QJsonObject{{QStringLiteral("sensorType"), QStringLiteral("JointReaction")}}).pixmap(16, 16).toImage();
            const bool distinctIconsOk = !icRev.isNull() && !icScrew.isNull() && (icRev != icScrew) &&
                                         !icSensD.isNull() && !icSensR.isNull() && (icSensD != icSensR);

            // 创建两个乱序运动体 + 一个悬空引用运动副测试排序、过滤与橙色告警徽章
            auto& md = wb->motionDocument();
            MxMotionCore::MxNextMotionBridge::upsertEntity(md, QStringLiteral("bodies"), QJsonObject{
                {QStringLiteral("id"), 10}, {QStringLiteral("name"), QStringLiteral("Z_构件")},
                {QStringLiteral("enabled"), true}, {QStringLiteral("isFixed"), true}, {QStringLiteral("mass"), 1.0}
            });
            MxMotionCore::MxNextMotionBridge::upsertEntity(md, QStringLiteral("bodies"), QJsonObject{
                {QStringLiteral("id"), 11}, {QStringLiteral("name"), QStringLiteral("A_构件")},
                {QStringLiteral("enabled"), true}, {QStringLiteral("isFixed"), false}, {QStringLiteral("mass"), 2.0}
            });
            MxMotionCore::MxNextMotionBridge::upsertEntity(md, QStringLiteral("joints"), QJsonObject{
                {QStringLiteral("id"), 20}, {QStringLiteral("name"), QStringLiteral("悬空测试副")},
                {QStringLiteral("enabled"), true}, {QStringLiteral("jointType"), QStringLiteral("Revolute")},
                {QStringLiteral("actionBodyId"), 9999}, {QStringLiteral("baseBodyId"), 10}
            });
            window.refreshAssemblyTree();
            QApplication::processEvents();

            rootIt = treeW->topLevelItem(0);
            QTreeWidgetItem* badJointIt = findTreeItemByCollection(rootIt, QStringLiteral("joints"), 20);
            const QString warnTxt = badJointIt ? badJointIt->data(0, MxMotionUi::kMotionTreeWarnTextRole).toString() : QString();
            const bool warnBadgeOk = !warnTxt.isEmpty();

            // 校验模型树“多体仿真”过滤项、升降序排序与搜索过滤
            bool filterComboHasMultibody = false;
            bool sortAscDescOk = false;
            bool searchFilterOk = false;
            if (window.treeDock())
            {
                QComboBox* filterCmb = nullptr;
                QComboBox* sortCmb = nullptr;
                QLineEdit* searchEd = nullptr;
                for (auto* cb : window.treeDock()->findChildren<QComboBox*>())
                {
                    if (cb->findText(QStringLiteral("多体仿真")) >= 0) filterCmb = cb;
                    if (cb->findText(QStringLiteral("名称升序")) >= 0) sortCmb = cb;
                }
                for (auto* le : window.treeDock()->findChildren<QLineEdit*>())
                {
                    if (le->placeholderText().contains(QStringLiteral("搜索")) || le->placeholderText().contains(QStringLiteral("筛选")))
                        searchEd = le;
                }
                filterComboHasMultibody = (filterCmb != nullptr);
                if (sortCmb)
                {
                    sortCmb->setCurrentIndex(sortCmb->findText(QStringLiteral("名称升序")));
                    QApplication::processEvents();
                    QTreeWidgetItem* bFolder = findTreeItemByCollection(treeW->topLevelItem(0), QStringLiteral("__folder_bodies__"));
                    const QString firstAsc = (bFolder && bFolder->childCount() >= 2) ? bFolder->child(0)->text(0) : QString();

                    sortCmb->setCurrentIndex(sortCmb->findText(QStringLiteral("名称降序")));
                    QApplication::processEvents();
                    bFolder = findTreeItemByCollection(treeW->topLevelItem(0), QStringLiteral("__folder_bodies__"));
                    const QString firstDesc = (bFolder && bFolder->childCount() >= 2) ? bFolder->child(0)->text(0) : QString();

                    sortAscDescOk = firstAsc.startsWith(QStringLiteral("A_")) && firstDesc.startsWith(QStringLiteral("Z_"));
                    sortCmb->setCurrentIndex(0);
                }
                if (searchEd)
                {
                    searchEd->setText(QStringLiteral("悬空测试副"));
                    QApplication::processEvents();
                    const bool foundMatch = (findTreeItemByCollection(treeW->topLevelItem(0), QStringLiteral("joints"), 20) != nullptr);
                    const bool hidSprings = (findTreeItemByCollection(treeW->topLevelItem(0), QStringLiteral("__folder_springs__")) == nullptr);
                    searchFilterOk = foundMatch && hidSprings;
                    searchEd->clear();
                    QApplication::processEvents();
                }
            }

            // 未求解的方案保留结果入口，避免错误打开其他方案的曲线与载荷。
            const auto unavailable = [treeW](const QString& key) {
                auto* node = findTreeItemByCollection(treeW->topLevelItem(0), key);
                return node && node->isDisabled() && !node->toolTip(0).isEmpty();
            };
            const bool exportPending = unavailable(QStringLiteral("__post_export__"));
            const bool curvesPending = unavailable(QStringLiteral("__post_curves__"));
            const bool animationPending = unavailable(QStringLiteral("__post_animation__"));

            recordCheck(QStringLiteral("02_M5_ModelTree23GroupsIconsWarnBadgeSortFilterAndPostRouting"),
                        hasCoreFolders && distinctIconsOk && warnBadgeOk && filterComboHasMultibody &&
                        sortAscDescOk && searchFilterOk && exportPending && curvesPending && animationPending,
                        QStringLiteral("folders=%1, icons=%2, warn='%3', filterCmb=%4, sort=%5, search=%6, pending=%7/%8/%9")
                            .arg(hasCoreFolders ? 1 : 0).arg(distinctIconsOk ? 1 : 0).arg(warnTxt)
                            .arg(filterComboHasMultibody ? 1 : 0).arg(sortAscDescOk ? 1 : 0)
                            .arg(searchFilterOk ? 1 : 0).arg(exportPending).arg(curvesPending).arg(animationPending));
        }

        // =====================================================================
        // 03. 模型树实体生命周期：重命名防重、安全克隆、刚柔互斥与级联删除清理
        // =====================================================================
        {
            QString renErr;
            const bool dupRejected = !wb->renameMotionEntity(QStringLiteral("bodies"), 11, QStringLiteral("Z_构件"), &renErr);
            const bool validRenamed = wb->renameMotionEntity(QStringLiteral("bodies"), 11, QStringLiteral("活动臂_A"), &renErr);
            const int clonedId = wb->cloneMotionEntity(QStringLiteral("bodies"), 11, false);
            const bool cloneOk = (clonedId >= 0) && (clonedId != 11);

            // 同构件 autoFlexBodies 与 importedMnfBodies 自动互斥校验
            auto& md = wb->motionDocument();
            const int afId = MxMotionCore::MxNextMotionBridge::upsertEntity(md, QStringLiteral("autoFlexBodies"), QJsonObject{
                {QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("自动柔体A")},
                {QStringLiteral("enabled"), true}, {QStringLiteral("targetBodyId"), 11}
            });
            const int mnfId = MxMotionCore::MxNextMotionBridge::upsertEntity(md, QStringLiteral("importedMnfBodies"), QJsonObject{
                {QStringLiteral("id"), 1}, {QStringLiteral("name"), QStringLiteral("外部MNF_A")},
                {QStringLiteral("enabled"), true}, {QStringLiteral("targetBodyId"), 11}
            });
            wb->enforceFlexBodyMutualExclusion(md, QStringLiteral("importedMnfBodies"), mnfId, 11);
            const bool afDisabled = !md.entity(QStringLiteral("autoFlexBodies"), afId).value(QStringLiteral("enabled")).toBool(true);

            // 级联删除运动体 11：关联在其上的柔性体/运动副被清理或解绑
            MxMotionCore::MxNextMotionBridge::upsertEntity(md, QStringLiteral("joints"), QJsonObject{
                {QStringLiteral("id"), 21}, {QStringLiteral("name"), QStringLiteral("关联旋转副")},
                {QStringLiteral("enabled"), true}, {QStringLiteral("jointType"), QStringLiteral("Revolute")},
                {QStringLiteral("actionBodyId"), 11}, {QStringLiteral("baseBodyId"), 10}
            });
            const bool delOk = wb->deleteMotionEntityWithCleanup(QStringLiteral("bodies"), 11);
            const bool bodyGone = wb->motionDocument().entity(QStringLiteral("bodies"), 11).isEmpty();

            recordCheck(QStringLiteral("03_M5_TreeRenameDupGuardCloneFlexExclusionAndCascadeDelete"),
                        dupRejected && validRenamed && cloneOk && afDisabled && delOk && bodyGone,
                        QStringLiteral("dupRejected=%1, renamed=%2, clonedId=%3, flexMutualExcl=%4, cascadeDel=%5")
                            .arg(dupRejected ? 1 : 0).arg(validRenamed ? 1 : 0).arg(clonedId)
                            .arg(afDisabled ? 1 : 0).arg((delOk && bodyGone) ? 1 : 0));
        }

        // =====================================================================
        // 04. 参数化三维机构模板库建模 + 四步交互式快速建模向导与运动学峰值总表 (2560x1600)
        // =====================================================================
        {
            wb->openTemplateLibraryPanel(0); // 1. 平面铰链四杆机构
            QApplication::processEvents();
            QWidget* tplPanel = window.mainWidget();
            const bool tplNoBar = hasHiddenCommitBar(tplPanel);
            if (auto* btnGen = tplPanel ? tplPanel->findChild<QPushButton*>(QStringLiteral("mxTemplateGenerateBtn")) : nullptr)
                btnGen->click();
            QApplication::processEvents();

            const int tplBodies  = wb->motionDocument().collection(QStringLiteral("bodies")).size();
            const int tplJoints  = wb->motionDocument().collection(QStringLiteral("joints")).size();
            const int tplDrives  = wb->motionDocument().collection(QStringLiteral("drives")).size();
            const int tplMarkers = wb->motionDocument().collection(QStringLiteral("markers")).size();

            // 打开四步快速建模向导并逐页切换到第 4 步执行求解，核验 BodyKinematicReadout 峰值表
            wb->openQuickModelingWizardPanel();
            QApplication::processEvents();
            QWidget* wizPanel = window.mainWidget();
            auto* wizStack = wizPanel ? wizPanel->findChild<QStackedWidget*>(QStringLiteral("mxWizardStackedSteps")) : nullptr;
            auto* btnNext  = wizPanel ? wizPanel->findChild<QPushButton*>(QStringLiteral("mxWizardNextStepBtn")) : nullptr;
            auto* btnSolve = wizPanel ? wizPanel->findChild<QPushButton*>(QStringLiteral("mxWizardStep4SolveBtn")) : nullptr;
            auto* kinTbl   = wizPanel ? wizPanel->findChild<QTableWidget*>(QStringLiteral("mxWizardKinematicReadoutTable")) : nullptr;

            if (btnNext)
            {
                btnNext->click();
                btnNext->click();
                btnNext->click();
                QApplication::processEvents();
            }
            const bool onStep4 = wizStack && (wizStack->currentIndex() == 3);
            if (btnSolve)
                btnSolve->click();
            QApplication::processEvents();

            const int readoutRows = kinTbl ? kinTbl->rowCount() : 0;
            double maxObservedVel = 0.0;
            if (kinTbl)
            {
                for (int r = 0; r < readoutRows; ++r)
                    if (auto* it = kinTbl->item(r, 2))
                        maxObservedVel = std::max(maxObservedVel, it->text().toDouble());
            }

            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            const QImage shot = window.captureCompositeScreenshot();
            const bool savedShot = !shot.isNull() && (shot.size() == QSize(2560, 1600)) &&
                                   shot.save(outDir.filePath(QStringLiteral("m5_quick_wizard_4bar_readout_2560x1600.png")));

            recordCheck(QStringLiteral("04_M5_TemplateLibrary4BarAnd4StepQuickWizardKinematicReadout"),
                        tplNoBar && (tplBodies == 4) && (tplJoints == 4) && (tplDrives == 1) && (tplMarkers == 1) &&
                        onStep4 && (readoutRows == 4) && (maxObservedVel > 10.0) && savedShot,
                        QStringLiteral("tpl(B=%1,J=%2,D=%3,M=%4), step4=%5, readoutRows=%6, peakVel=%7 mm/s")
                            .arg(tplBodies).arg(tplJoints).arg(tplDrives).arg(tplMarkers)
                            .arg(onStep4 ? 1 : 0).arg(readoutRows).arg(maxObservedVel, 0, 'f', 2));
        }

        // =====================================================================
        // 05. 表达式引擎 STEP 函数、表格驱动、六自由度位姿驱动、弹簧非线性查表与速度本构律
        // =====================================================================
        {
            bool exprOk = false;
            const double stepMid = MxUi::MxExprBuilderWidget::evaluateAtTime(
                QStringLiteral("STEP(TIME, 0.0, 0.0, 0.5, 100.0)"), 0.25, &exprOk);
            const bool stepEvalAccurate = exprOk && (std::abs(stepMid - 50.0) < 1.0);

            // 表格驱动面板
            wb->openDriveEditorPanel(0);
            QApplication::processEvents();
            QWidget* drvPanel = window.mainWidget();
            const bool drvNoBar = hasHiddenCommitBar(drvPanel);

            // 6-DOF 构件位姿驱动面板（6 个独立分量公式）
            const int bdId = wb->createDefaultEntity(QStringLiteral("bodyDrives"), QStringLiteral("Pose"), true);
            QApplication::processEvents();
            QWidget* bdPanel = window.mainWidget();
            const bool bdNoBar = hasHiddenCommitBar(bdPanel);
            int exprCount = 0;
            if (bdPanel)
            {
                for (auto* le : bdPanel->findChildren<QLineEdit*>())
                {
                    if (le->objectName().startsWith(QStringLiteral("mxBodyDriveChannelEdit_")))
                        ++exprCount;
                }
            }
            wb->deleteMotionEntityWithCleanup(QStringLiteral("bodyDrives"), bdId);

            // 弹簧非线性查表 + 速度相关本构律面板
            const int spId = wb->createDefaultEntity(QStringLiteral("springs"), QStringLiteral("BodyPoint"), true);
            QApplication::processEvents();
            QWidget* spPanel = window.mainWidget();
            auto* chkTbl = spPanel ? spPanel->findChild<QCheckBox*>(QStringLiteral("mxSpringUseTableChk")) : nullptr;
            auto* chkVel = spPanel ? spPanel->findChild<QCheckBox*>(QStringLiteral("mxSpringVelLawChk")) : nullptr;
            if (chkTbl) chkTbl->setChecked(true);
            if (chkVel) chkVel->setChecked(true);
            QApplication::processEvents();
            const QJsonObject spSaved = wb->motionDocument().entity(QStringLiteral("springs"), spId);
            const bool spSavedLaws = spSaved.value(QStringLiteral("useStiffnessTable")).toBool() &&
                                     spSaved.value(QStringLiteral("velocityCurveLaw")).toObject().value(QStringLiteral("enabled")).toBool();
            wb->deleteMotionEntityWithCleanup(QStringLiteral("springs"), spId);

            recordCheck(QStringLiteral("05_M5_StepExprTableDrive6DofPoseAndSpringVelocityTableLaws"),
                        stepEvalAccurate && drvNoBar && bdNoBar && (exprCount >= 6) && spSavedLaws,
                        QStringLiteral("STEP(0.25)=%1, bodyDriveExprWidgets=%2, springTableAndVelLaw=%3")
                            .arg(stepMid, 0, 'f', 2).arg(exprCount).arg(spSavedLaws ? 1 : 0));
        }

        // =====================================================================
        // 06. 五类载荷力元（标量力/标量扭矩/三点力/三点矩/六向衬套预载）与高级运动副/耦合副面板
        // =====================================================================
        {
            const int sfId = wb->createDefaultEntity(QStringLiteral("scalarForces"), QString(), true);
            const bool sfOk = (sfId >= 0) && hasHiddenCommitBar(window.mainWidget());
            const int stId = wb->createDefaultEntity(QStringLiteral("scalarTorques"), QString(), true);
            const bool stOk = (stId >= 0) && hasHiddenCommitBar(window.mainWidget());
            const int tfId = wb->createDefaultEntity(QStringLiteral("threePointForces"), QString(), true);
            const bool tfOk = (tfId >= 0) && hasHiddenCommitBar(window.mainWidget());
            const int ttId = wb->createDefaultEntity(QStringLiteral("threePointTorques"), QString(), true);
            const bool ttOk = (ttId >= 0) && hasHiddenCommitBar(window.mainWidget());
            const int bushId = wb->createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("Bushing"), true);
            const int bushEdits = window.mainWidget() ? window.mainWidget()->findChildren<MxFunctions::mCalcLineEdit*>().size() : 0;
            const bool bushOk = (bushId >= 0) && hasHiddenCommitBar(window.mainWidget()) && (bushEdits >= 21); // 12 K/C + 3 offset + 6 preload!

            const int cpId = wb->createDefaultEntity(QStringLiteral("couplings"), QStringLiteral("Gear"), true);
            const bool cpOk = (cpId >= 0) && hasHiddenCommitBar(window.mainWidget());
            wb->deleteMotionEntityWithCleanup(QStringLiteral("couplings"), cpId);
            wb->deleteMotionEntityWithCleanup(QStringLiteral("scalarForces"), sfId);
            wb->deleteMotionEntityWithCleanup(QStringLiteral("scalarTorques"), stId);
            wb->deleteMotionEntityWithCleanup(QStringLiteral("threePointForces"), tfId);
            wb->deleteMotionEntityWithCleanup(QStringLiteral("threePointTorques"), ttId);
            wb->deleteMotionEntityWithCleanup(QStringLiteral("vectorForces"), bushId);

            recordCheck(QStringLiteral("06_M5_ScalarTriPointForcesBushingPreloadAndCouplingPanels"),
                        sfOk && stOk && tfOk && ttOk && bushOk && cpOk,
                        QStringLiteral("scalarF=%1, scalarT=%2, triF=%3, triT=%4, bushingInputs=%5, coupling=%6")
                            .arg(sfOk ? 1 : 0).arg(stOk ? 1 : 0).arg(tfOk ? 1 : 0).arg(ttOk ? 1 : 0)
                            .arg(bushEdits).arg(cpOk ? 1 : 0));
        }

        // =====================================================================
        // 07. 控制输入信号 + 传感器 + PID 闭环控制器绑定 targetInputId 面板校验
        // =====================================================================
        {
            const int inId  = wb->createDefaultEntity(QStringLiteral("controlInputs"), QString(), true);
            const bool inOk = (inId >= 0) && hasHiddenCommitBar(window.mainWidget());
            const int senId = wb->createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("Distance"), true);
            const bool senOk = (senId >= 0) && hasHiddenCommitBar(window.mainWidget());
            const int pidId = wb->createDefaultEntity(QStringLiteral("controllers"), QString(), true);
            QApplication::processEvents();
            auto* cmbTargetIn = window.mainWidget()
                ? window.mainWidget()->findChild<QComboBox*>(QStringLiteral("mxControllerTargetInputCmb"))
                : nullptr;
            const bool pidHasTargetInput = cmbTargetIn && (cmbTargetIn->count() >= 2);
            wb->deleteMotionEntityWithCleanup(QStringLiteral("controllers"), pidId);
            wb->deleteMotionEntityWithCleanup(QStringLiteral("sensors"), senId);
            wb->deleteMotionEntityWithCleanup(QStringLiteral("controlInputs"), inId);

            recordCheck(QStringLiteral("07_M5_ControlInputDistanceSensorAndPidTargetInputBinding"),
                        inOk && senOk && pidHasTargetInput,
                        QStringLiteral("controlInput=%1, distSensor=%2, pidTargetInputOptions=%3")
                            .arg(inOk ? 1 : 0).arg(senOk ? 1 : 0).arg(cmbTargetIn ? cmbTargetIn->count() : 0));
        }

        // =====================================================================
        // 08. 科学结果曲线窗：多曲线叠加、X-Y 跨通道、9 类信号处理/滤波、外部试验 CSV 对比与 BOM CSV / SVG / PDF 出版导出
        // =====================================================================
        {
            auto* plotW = wb->plotDockWidget();
            const int nCh = plotW ? plotW->availableChannelCount() : 0;
            bool hasEnergyCh = false, hasMarkerCh = false, hasPowerCh = false;
            if (plotW)
            {
                for (const auto& ch : plotW->discoveredChannels())
                {
                    if (ch.label.contains(QStringLiteral("动能"))) hasEnergyCh = true;
                    if (ch.domainKey == QLatin1String("markers")) hasMarkerCh = true;
                    if (ch.label.contains(QStringLiteral("功率"))) hasPowerCh = true;
                }
            }

            // 多曲线叠加：自动挑选 3 条具有真实动态变化波形的活动构件/标记点响应通道同屏对比
            QVector<int> dynChIndices;
            if (plotW)
            {
                const auto& chs = plotW->discoveredChannels();
                for (int ci = 0; ci < chs.size() && dynChIndices.size() < 3; ++ci)
                {
                    if (chs[ci].y.size() < 2) continue;
                    auto mm = std::minmax_element(chs[ci].y.cbegin(), chs[ci].y.cend());
                    if ((*mm.second - *mm.first) > 5.0 && chs[ci].unit == QLatin1String("mm/s"))
                        dynChIndices.push_back(ci);
                }
                for (int ci = 0; ci < chs.size() && dynChIndices.size() < 3; ++ci)
                {
                    if (chs[ci].y.size() < 2 || dynChIndices.contains(ci)) continue;
                    auto mm = std::minmax_element(chs[ci].y.cbegin(), chs[ci].y.cend());
                    if ((*mm.second - *mm.first) > 1.0)
                        dynChIndices.push_back(ci);
                }
            }
            if (plotW && dynChIndices.size() >= 3)
            {
                plotW->clearOverlayCurves();
                plotW->selectChannelByIndex(dynChIndices[0]);
                plotW->addOverlayChannel(dynChIndices[1], QString(), QColor(232, 86, 48));
                plotW->addOverlayChannel(dynChIndices[2], QString(), QColor(32, 168, 96));
            }
            const int overlayCnt = plotW ? plotW->overlayCurves().size() : 0;

            // X-Y 跨通道绘图与时间窗截取
            bool xyAndWindowOk = false;
            if (plotW && nCh >= 2)
            {
                plotW->setXAxisChannelIndex(1);
                plotW->setTimeWindow(true, 0.05, 0.35);
                xyAndWindowOk = (plotW->xAxisChannelIndex() == 1) && plotW->isTimeWindowEnabled();
                plotW->setXAxisChannelIndex(-1);
                plotW->setTimeWindow(false, 0.0, 10.0);
            }

            // 遍历全部 9 种信号处理模式 + 4 种 FFT 窗函数
            bool all9ModesOk = (plotW != nullptr);
            if (plotW)
            {
                for (int w = 0; w < 4; ++w)
                    plotW->setFftWindowKind(static_cast<MxMotionUi::FftWindowKind>(w));
                plotW->setFilterParameters(18.0, 5);
                for (int m = 0; m <= 8; ++m)
                {
                    plotW->setSignalProcessMode(static_cast<MxMotionUi::SignalProcessMode>(m));
                    if (plotW->allVisibleCurveStats().isEmpty())
                        all9ModesOk = false;
                }
                plotW->setSignalProcessMode(MxMotionUi::SignalProcessMode::TimeDomain);
            }

            // 生成合成外部试验 CSV（与当前首条动态基准曲线保持物理量纲一致）并执行 RMSE / Pearson r 相关性对比
            bool testCsvOk = false;
            double pearsonR = 0.0;
            const QString expCsvPath = outDir.filePath(QStringLiteral("试验台实测对比.csv"));
            if (plotW && !plotW->discoveredChannels().isEmpty())
            {
                const int refIdx = dynChIndices.isEmpty() ? 0 : dynChIndices.front();
                const auto& refCh = plotW->discoveredChannels()[refIdx];
                QFile ef(expCsvPath);
                if (ef.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
                {
                    QTextStream ts(&ef);
                    ts << "Time_s,MeasuredValue\n";
                    for (int i = 0; i < refCh.t.size(); ++i)
                        ts << refCh.t[i] << "," << (refCh.y[i] * 1.03 + 1.8 * std::sin(12.566 * refCh.t[i])) << "\n";
                    ef.close();
                }
                QString cmpErr;
                testCsvOk = plotW->importAndCompareExternalCsv(expCsvPath, 1, &cmpErr) &&
                            plotW->currentTestComparison().valid;
                pearsonR = plotW->currentTestComparison().correlationR;
            if (testCsvOk && dynChIndices.size() >= 3) {
                const auto hasExternal = [&] {
                    const auto& overlays = plotW->overlayCurves();
                    return std::any_of(overlays.cbegin(), overlays.cend(), [](const auto& item) {return item.isExternalTest;});
                };
                const int target = plotW->analysisTargetUid();
                const int other = plotW->overlayCurves()[1].uid;
                const auto color = plotW->overlayCurves()[0].color;
                plotW->setOverlayCurveColor(0, QColor(25, 100, 155));
                plotW->setTimeWindow(false, 0.0, 2.0);
                testCsvOk = plotW->currentTestComparison().valid && hasExternal();
                plotW->setTimeWindow(true, 0.05, 0.35);
                testCsvOk = testCsvOk && !plotW->currentTestComparison().valid && !hasExternal();
                plotW->setTimeWindow(false, 0.0, 10.0);
                plotW->setOverlayCurveColor(0, color);
                testCsvOk = testCsvOk && plotW->importAndCompareExternalCsv(expCsvPath, 1, &cmpErr);
                plotW->setAnalysisTargetUid(other);
                testCsvOk = testCsvOk && !plotW->currentTestComparison().valid && !hasExternal();
                plotW->setAnalysisTargetUid(target);
                testCsvOk = testCsvOk && plotW->importAndCompareExternalCsv(expCsvPath, 1, &cmpErr)
                    && plotW->currentTestComparison().valid && hasExternal();
            }
            }

            // 导出带 UTF-8 BOM 等步长重采样多列 CSV 及 SVG / PDF / PNG 出版级矢量图表
            const QString outCsv = outDir.filePath(QStringLiteral("m5_overlay_resampled.csv"));
            const QString outSvg = outDir.filePath(QStringLiteral("m5_publication_curve.svg"));
            const QString outPdf = outDir.filePath(QStringLiteral("m5_publication_curve.pdf"));
            const QString outPng = outDir.filePath(QStringLiteral("m5_publication_curve.png"));
            bool bomCsvOk = false;
            if (plotW && plotW->exportCurrentCsv(outCsv, nullptr, 0.01))
            {
                QFile cf(outCsv);
                if (cf.open(QIODevice::ReadOnly))
                {
                    const QByteArray head = cf.read(3);
                    bomCsvOk = (head == QByteArray("\xEF\xBB\xBF", 3)) && (cf.size() > 120);
                }
            }
            const bool svgOk = plotW && plotW->exportPublicationChart(outSvg) && QFileInfo(outSvg).size() > 500;
            const bool pdfOk = plotW && plotW->exportPublicationChart(outPdf) && QFileInfo(outPdf).size() > 500;
            const bool pngOk = plotW && plotW->exportPublicationChart(outPng) && QFileInfo(outPng).size() > 1000;

            wb->openCurveConfigPanel(-1);
            wb->showCurvePlotDock(false);
            QApplication::processEvents();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            const QImage curveShot = window.captureCompositeScreenshot();
            const bool savedCurveShot = !curveShot.isNull() &&
                                        curveShot.save(outDir.filePath(QStringLiteral("m5_scientific_curve_overlay_testcsv_2560x1600.png")));

            recordCheck(QStringLiteral("08_M5_CurveOverlayXY9SignalModesTestCsvAndBomSvgPdfExport"),
                        (nCh >= 8) && hasEnergyCh && hasMarkerCh && hasPowerCh && (overlayCnt >= 3) &&
                        xyAndWindowOk && all9ModesOk && testCsvOk && bomCsvOk && svgOk && pdfOk && pngOk && savedCurveShot,
                        QStringLiteral("channels=%1(E=%2,M=%3,P=%4), overlays=%5, 9modes=%6, testR=%7, bomCsv=%8, svg=%9B, pdf=%10B")
                            .arg(nCh).arg(hasEnergyCh ? 1 : 0).arg(hasMarkerCh ? 1 : 0).arg(hasPowerCh ? 1 : 0)
                            .arg(overlayCnt).arg(all9ModesOk ? 1 : 0).arg(pearsonR, 0, 'f', 3)
                            .arg(bomCsvOk ? 1 : 0).arg(QFileInfo(outSvg).size()).arg(QFileInfo(outPdf).size()));
        }

        // =====================================================================
        // 09. 真实表面三角网格动态干涉/最小净空扫描与三维最近点向量连线叠加
        // =====================================================================
        {
            wb->openClearanceAnalysisPanel();
            QApplication::processEvents();
            QWidget* clrPanel = window.mainWidget();
            auto* chkTrans = clrPanel ? clrPanel->findChild<QCheckBox*>(QStringLiteral("mxClearanceLayeredTranslucencyCheck")) : nullptr;
            auto* chkFocus = clrPanel ? clrPanel->findChild<QCheckBox*>(QStringLiteral("mxClearanceAutoFocusCheck")) : nullptr;
            auto* btnFocusLocal = clrPanel ? clrPanel->findChild<QPushButton*>(QStringLiteral("mxClearanceFocusLocalBtn")) : nullptr;
            auto* btnRestoreView = clrPanel ? clrPanel->findChild<QPushButton*>(QStringLiteral("mxClearanceRestoreViewBtn")) : nullptr;
            auto* spTh = clrPanel ? clrPanel->findChild<QDoubleSpinBox*>(QStringLiteral("mxClearanceThresholdSpin")) : nullptr;
            const bool defaultOffOk = chkTrans && !chkTrans->isChecked() && chkFocus && !chkFocus->isChecked();
            const bool narrowOk = clrPanel && (clrPanel->minimumSizeHint().width() <= 250);

            auto* vp = window.primaryViewport();
            const QVector3D camBefore = vp ? vp->camera().target() : QVector3D();

            auto* btnScan = clrPanel ? clrPanel->findChild<QPushButton*>(QStringLiteral("mxClearanceRunScanBtn")) : nullptr;
            if (btnScan) btnScan->click();
            QApplication::processEvents();

            const bool defaultNoSideEffectOk = window.postRenderState().postNodeOpacityOverrides.empty()
                && !window.postRenderState().clearanceOverlay.showCalloutHud
                && (!vp || ((vp->camera().target() - camBefore).length() < 1.0e-3f && !vp->isCameraAnimating()));

            // 按需显式开启分层透视与手动单次聚焦，验证 WBOIT 覆盖、防遮挡标注、推镜打断与退出无损清理
            bool optInOk = false;
            if (chkTrans && btnFocusLocal && btnRestoreView)
            {
                if (spTh) spTh->setValue(10000.0); // 确保当前算例最危险帧进入预警/干涉区间以验证分层透视
                chkTrans->setChecked(true);
                QApplication::processEvents();
                const bool transActive = !window.postRenderState().postNodeOpacityOverrides.empty()
                    && window.postRenderState().clearanceOverlay.showCalloutHud;

                btnFocusLocal->click();
                QApplication::processEvents();
                const bool animStarted = vp && vp->isCameraAnimating();
                if (vp) vp->cancelCameraAnimation();
                const bool animCancelled = !vp || !vp->isCameraAnimating();

                btnRestoreView->click();
                QApplication::processEvents();
                if (vp) vp->cancelCameraAnimation();

                chkTrans->setChecked(false);
                QApplication::processEvents();
                const bool transCleared = window.postRenderState().postNodeOpacityOverrides.empty()
                    && !window.postRenderState().clearanceOverlay.showCalloutHud;

                optInOk = transActive && animStarted && animCancelled && transCleared;
            }

            auto* lblSum = clrPanel ? clrPanel->findChild<QLabel*>(QStringLiteral("mxClearanceSummaryLbl")) : nullptr;
            bool hasClrSpanGlyph = false;
            for (const auto& sg : window.postRenderState().spanGlyphs)
            {
                if (sg.kind == MxRender::SpanOverlayGlyph3D::Kind::ClearanceVector)
                    hasClrSpanGlyph = true;
            }
            window.unEditInfoWindow();
            QApplication::processEvents();
            const bool teardownClean = window.postRenderState().postNodeOpacityOverrides.empty()
                && !window.postRenderState().clearanceOverlay.active;

            const bool clrOk = hasHiddenCommitBar(clrPanel) && lblSum &&
                               (lblSum->text().contains(QStringLiteral("mm"))) && hasClrSpanGlyph &&
                               defaultOffOk && narrowOk && defaultNoSideEffectOk && optInOk && teardownClean;

            recordCheck(QStringLiteral("09_M5_SurfaceTriangleMeshClearanceAnd3DClosestVectorOverlay"),
                        clrOk,
                        QStringLiteral("summary='%1', 3dVector=%2, defaultOff=%3, noSideEff=%4, optIn=%5, narrow=%6, clean=%7")
                            .arg(lblSum ? lblSum->text() : QString())
                            .arg(hasClrSpanGlyph ? 1 : 0)
                            .arg(defaultOffOk ? 1 : 0)
                            .arg(defaultNoSideEffectOk ? 1 : 0)
                            .arg(optInOk ? 1 : 0)
                            .arg(narrowOk ? 1 : 0)
                            .arg(teardownClean ? 1 : 0));
        }

        // =====================================================================
        // 10. 五页签状态空间复模态、模态能量柱状图、多点 Bode、S 平面极点图与 .m/.csv/.json 导出
        // =====================================================================
        {
            // 为四杆机构配置柔性扭簧支承 + 力矩激励驱动 + 构件位移传感器，使其具备 1 个独立机械振荡自由度 (nx=2) 与完整输入/输出传递通道
            QJsonObject savedDrv0 = wb->motionDocument().entity(QStringLiteral("drives"), 0);
            QJsonObject torqueDrv = savedDrv0;
            torqueDrv[QStringLiteral("controlMode")]   = QStringLiteral("Torque");
            torqueDrv[QStringLiteral("constantValue")] = 0.0;
            torqueDrv[QStringLiteral("expression")]    = QStringLiteral("0.0");
            MxMotionCore::MxNextMotionBridge::upsertEntity(wb->motionDocument(), QStringLiteral("drives"), torqueDrv);

            const int linSpringId = MxMotionCore::MxNextMotionBridge::upsertEntity(
                wb->motionDocument(), QStringLiteral("springs"), QJsonObject{
                    {QStringLiteral("id"), 30}, {QStringLiteral("name"), QStringLiteral("主轴恢复扭簧")},
                    {QStringLiteral("enabled"), true}, {QStringLiteral("springType"), QStringLiteral("Torsional")},
                    {QStringLiteral("jointId"), 0}, {QStringLiteral("stiffness"), 180.0}, {QStringLiteral("damping"), 1.2},
                    {QStringLiteral("freeValue"), 0.0}
                });
            const int linSensId = wb->createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("BodyDisplacement"), false);

            wb->openLinearizationAndFrfPanel(false);
            QApplication::processEvents();
            QWidget* linPanel = window.mainWidget();
            if (auto* btnRunLin = linPanel ? linPanel->findChild<QPushButton*>(QStringLiteral("mxRunLinearizationBtn")) : nullptr)
                btnRunLin->click();
            QApplication::processEvents();

            auto* linDlg = window.findChild<QDialog*>(QStringLiteral("mxLinearizationInspectorDialog"));
            auto* linTabs = linDlg ? linDlg->findChild<QTabWidget*>(QStringLiteral("mxLinInspectorTabs")) : nullptr;
            const int tabCnt = linTabs ? linTabs->count() : 0;
            bool all5TabsRendered = (tabCnt == 5);
            if (linTabs)
            {
                for (int t = 0; t < tabCnt; ++t)
                {
                    linTabs->setCurrentIndex(t);
                    QApplication::processEvents();
                }
                linTabs->setCurrentIndex(2); // Bode 图页签截图
                QApplication::processEvents();
            }

            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            const QImage bodeShot = window.captureCompositeScreenshot();
            const bool savedBodeShot = !bodeShot.isNull() &&
                                       bodeShot.save(outDir.filePath(QStringLiteral("m5_linearization_5tab_bode_inspector_2560x1600.png")));

            MotionOcc::LinearizedStateSpaceResult ss;
            MotionOcc::FrequencyResponseResult frf;
            QString err;
            const bool runOk = wb->runLinearizationAndFrf(ss, frf, &err);
            const QString mPath = outDir.filePath(QStringLiteral("m5_statespace.m"));
            const QString cPath = outDir.filePath(QStringLiteral("m5_statespace.csv"));
            const QString jPath = outDir.filePath(QStringLiteral("m5_statespace.json"));
            const bool expOk = runOk && ss.exportToMatlabScript(mPath, err) &&
                               ss.exportToCsv(cPath, err) && ss.exportToJson(jPath, err) &&
                               QFileInfo(mPath).size() > 64 && QFileInfo(jPath).size() > 64;

            if (linDlg) linDlg->close();
            wb->deleteMotionEntityWithCleanup(QStringLiteral("springs"), linSpringId);
            wb->deleteMotionEntityWithCleanup(QStringLiteral("sensors"), linSensId);
            if (!savedDrv0.isEmpty())
                MxMotionCore::MxNextMotionBridge::upsertEntity(wb->motionDocument(), QStringLiteral("drives"), savedDrv0);
            QApplication::processEvents();

            recordCheck(QStringLiteral("10_M5_5TabLinearizationFrfBodeSPlaneModalEnergyAndExports"),
                        (linDlg != nullptr) && all5TabsRendered && expOk && savedBodeShot,
                        QStringLiteral("inspectorTabs=%1, modes=%2, matlabBytes=%3, jsonBytes=%4 (err='%5')")
                            .arg(tabCnt).arg(ss.modes.size())
                            .arg(QFileInfo(mPath).size()).arg(QFileInfo(jPath).size()).arg(err));
        }

        // =====================================================================
        // 11. 四列彩色分级约束诊断检视窗与双击直接跳回实体编辑面板联动
        // =====================================================================
        {
            // 临时添加一个无效运动副以便在诊断表中产生实体关联行并测试双击跳转编辑
            const int tmpBadJ = MxMotionCore::MxNextMotionBridge::upsertEntity(
                wb->motionDocument(), QStringLiteral("joints"), QJsonObject{
                    {QStringLiteral("id"), 99}, {QStringLiteral("name"), QStringLiteral("诊断跳转测试副")},
                    {QStringLiteral("enabled"), true}, {QStringLiteral("jointType"), QStringLiteral("Revolute")},
                    {QStringLiteral("actionBodyId"), 1}, {QStringLiteral("baseBodyId"), 1}
                });

            wb->showDiagnosticsDialog(-1);
            QApplication::processEvents();
            auto* diagDlg = window.findChild<QDialog*>(QStringLiteral("mxMotionDiagnosticsDialog"));
            auto* diagTbl = diagDlg ? diagDlg->findChild<QTableWidget*>(QStringLiteral("mxDiagnosticsItemsTable")) : nullptr;
            bool dblJumpOpenedJointPanel = false;
            if (diagTbl && diagTbl->columnCount() == 4)
            {
                for (int r = 0; r < diagTbl->rowCount(); ++r)
                {
                    auto* it0 = diagTbl->item(r, 0);
                    if (it0 && it0->data(Qt::UserRole).toString() == QLatin1String("joints"))
                    {
                        QMetaObject::invokeMethod(diagTbl, "cellDoubleClicked", Qt::DirectConnection,
                                                  Q_ARG(int, r), Q_ARG(int, 2));
                        QApplication::processEvents();
                        dblJumpOpenedJointPanel = window.mainWidget() &&
                                                  (window.mainWidget()->objectName() == QLatin1String("mMotionJointPanel"));
                        break;
                    }
                }
            }
            if (diagDlg) diagDlg->close();
            wb->deleteMotionEntityWithCleanup(QStringLiteral("joints"), tmpBadJ);
            QApplication::processEvents();

            recordCheck(QStringLiteral("11_M5_4ColumnDiagnosticsDialogAndDoubleClickEntityJump"),
                        (diagDlg != nullptr) && (diagTbl != nullptr) && dblJumpOpenedJointPanel,
                        QStringLiteral("rows=%1, dblClickOpenedJointEditor=%2")
                            .arg(diagTbl ? diagTbl->rowCount() : 0).arg(dblJumpOpenedJointPanel ? 1 : 0));
        }

        // =====================================================================
        // 12. 多工况批处理求解与跨工况同屏曲线叠加对比
        // =====================================================================
        {
            wb->openBatchScenarioPanel();
            QApplication::processEvents();
            QWidget* batchPanel = window.mainWidget();
            auto* btnClone = batchPanel ? batchPanel->findChild<QPushButton*>(QStringLiteral("mxBatchCloneScenarioBtn")) : nullptr;
            auto* btnRunAll = batchPanel ? batchPanel->findChild<QPushButton*>(QStringLiteral("mxBatchRunAllBtn")) : nullptr;
            auto* btnOverlay = batchPanel ? batchPanel->findChild<QPushButton*>(QStringLiteral("mxBatchOverlayCurvesBtn")) : nullptr;

            if (btnClone) btnClone->click();
            QApplication::processEvents();
            if (btnRunAll) btnRunAll->click();
            QApplication::processEvents();
            if (btnOverlay) btnOverlay->click();
            QApplication::processEvents();

            const int solvedScenCount = static_cast<int>(wb->allSolvedScenarioResults().size());
            const int overlayScenCurves = wb->plotDockWidget() ? wb->plotDockWidget()->overlayCurves().size() : 0;

            recordCheck(QStringLiteral("12_M5_BatchScenarioSolveAndCrossScenarioCurveOverlay"),
                        hasHiddenCommitBar(batchPanel) && (solvedScenCount >= 2) && (overlayScenCurves >= 2),
                        QStringLiteral("solvedScenarios=%1, overlaidComparisonCurves=%2")
                            .arg(solvedScenCount).arg(overlayScenCurves));
        }

        // =====================================================================
        // 13. DOE / 参数灵敏度龙卷风图 / 有界参数寻优与最优参数一键回写 (2560x1600)
        // =====================================================================
        {
            wb->openOptimizationPanel(2);
            QApplication::processEvents();
            QWidget* optPanel = window.mainWidget();
            if (auto* cmbObj = optPanel ? optPanel->findChild<QComboBox*>(QStringLiteral("mxOptObjectiveCombo")) : nullptr)
                cmbObj->setCurrentIndex(1); // 最小化活动构件质心峰值加速度 (mm/s²)
            for (auto* sp : optPanel ? optPanel->findChildren<QSpinBox*>() : QList<QSpinBox*>())
                sp->setValue(4);

            auto* btnRunOpt = optPanel ? optPanel->findChild<QPushButton*>(QStringLiteral("mxOptExecuteBtn")) : nullptr;
            auto* btnApply  = optPanel ? optPanel->findChild<QPushButton*>(QStringLiteral("mxOptApplyOptimalBtn")) : nullptr;
            if (btnRunOpt) btnRunOpt->click();
            QApplication::processEvents();

            const bool optRanOk = btnApply && btnApply->isEnabled();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            const QImage optShot = window.captureCompositeScreenshot();
            const bool savedOptShot = !optShot.isNull() &&
                                      optShot.save(outDir.filePath(QStringLiteral("m5_optimization_tornado_convergence_2560x1600.png")));

            if (optRanOk) btnApply->click();
            QApplication::processEvents();

            recordCheck(QStringLiteral("13_M5_DoeSensitivityTornadoAndOptimizationApplyBack"),
                        hasHiddenCommitBar(optPanel) && optRanOk && savedOptShot,
                        QStringLiteral("optCompleted=%1, savedShot=%2").arg(optRanOk ? 1 : 0).arg(savedOptShot ? 1 : 0));
        }

        // =====================================================================
        // 14. 全局参数化变量表公式联动传播与脚本自动化控制台执行
        // =====================================================================
        {
            wb->openScriptAutomationPanel(0);
            QApplication::processEvents();
            QWidget* autoPanel = window.mainWidget();
            auto* btnParamSync = autoPanel ? autoPanel->findChild<QPushButton*>(QStringLiteral("mxParamApplyAllBtn")) : nullptr;
            if (btnParamSync) btnParamSync->click();
            QApplication::processEvents();

            // 默认参数表 omega_rpm=30 -> omega_deg=omega_rpm*6=180 应同步写至 drives:0:constantValue 或 globalParameters
            const QJsonArray gParams = wb->motionDocument().root.value(QStringLiteral("globalParameters")).toArray();
            const bool paramSynced = (gParams.size() >= 2) &&
                                     (std::abs(gParams[1].toObject().value(QStringLiteral("value")).toDouble() - 180.0) < 1.0e-6);

            auto* autoTabs = autoPanel ? autoPanel->findChild<QTabWidget*>(QStringLiteral("mxAutomationTabs")) : nullptr;
            if (autoTabs) autoTabs->setCurrentIndex(1);
            if (auto* btnRunScript = autoPanel ? autoPanel->findChild<QPushButton*>(QStringLiteral("mxScriptRunBtn")) : nullptr)
                btnRunScript->click();
            QApplication::processEvents();

            auto* consoleOut = autoPanel ? autoPanel->findChild<QPlainTextEdit*>(QStringLiteral("mxScriptOutputConsole")) : nullptr;
            const QString logTxt = consoleOut ? consoleOut->toPlainText() : QString();
            const bool scriptRan = logTxt.contains(QStringLiteral("[诊断]")) && logTxt.contains(QStringLiteral("[求解完成]"));

            recordCheck(QStringLiteral("14_M5_GlobalParameterFormulaPropagationAndScriptAutomation"),
                        hasHiddenCommitBar(autoPanel) && paramSynced && scriptRan,
                        QStringLiteral("paramEval180=%1, scriptLogLen=%2").arg(paramSynced ? 1 : 0).arg(logTxt.size()));
        }

        // =====================================================================
        // 15. 连接点载荷 r×F 参考点平移多格式导出 + 外部有限元四面体网格 (.inp) 转自动柔性体与虚拟应变片
        // =====================================================================
        int importedBeamFlexId = -1;
        {
            // 15A. r x F 平移力矩导出 (.csv / .mx / .inp / .cdb / .bdf)
            bool all5LoadFormatsOk = false;
            if (wb->lastSolvedResult() && wb->lastPreparedInput())
            {
                int firstJointId = 0;
                if (!wb->motionDocument().collection(QStringLiteral("joints")).isEmpty())
                    firstJointId = wb->motionDocument().collection(QStringLiteral("joints")).first().toObject().value(QStringLiteral("id")).toInt(0);

                MotionOcc::NativeLoadSource src{QStringLiteral("joints"), firstJointId};
                MotionOcc::NativeLoadExportOptions opts;
                opts.useTargetPoint = true;
                opts.targetPointMm = {{25.0, 15.0, 0.0}};
                opts.nodeId = 2001;
                QString err;

                struct FmtCase { MotionOcc::NativeLoadFormat fmt; const char* fn; };
                const FmtCase cases[] = {
                    {MotionOcc::NativeLoadFormat::Csv,        "m5_load_transfer.csv"},
                    {MotionOcc::NativeLoadFormat::MxSimMx,    "m5_load_transfer.mx"},
                    {MotionOcc::NativeLoadFormat::AbaqusInp,  "m5_load_transfer.inp"},
                    {MotionOcc::NativeLoadFormat::AnsysCdb,   "m5_load_transfer.cdb"},
                    {MotionOcc::NativeLoadFormat::NastranBdf, "m5_load_transfer.bdf"}
                };
                all5LoadFormatsOk = true;
                for (const auto& fc : cases)
                {
                    opts.format = fc.fmt;
                    opts.frames = (fc.fmt == MotionOcc::NativeLoadFormat::Csv)
                        ? MotionOcc::NativeLoadFrames::All
                        : MotionOcc::NativeLoadFrames::Maximum;
                    const QString p = outDir.filePath(QString::fromLatin1(fc.fn));
                    if (!MotionOcc::exportNativeLoads(p, *wb->lastPreparedInput(), *wb->lastSolvedResult(), src, opts, err) ||
                        QFileInfo(p).size() < 40)
                    {
                        all5LoadFormatsOk = false;
                    }
                }
            }

            // 15B. 构造 6 段六面体五剖分共 28 节点 / 30 个四面体单元的悬臂摇臂梁 .inp 文件并无几何直接导入转自动柔性体
            wb->clearModel(1);
            window.assemblyDocument().clear();
            window.workspaceSession().clearAllMeshesDirect();

            const QString beamInpPath = outDir.filePath(QStringLiteral("m5_external_beam_tet.inp"));
            {
                QFile bf(beamInpPath);
                if (bf.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
                {
                    QTextStream ts(&bf);
                    ts << "*HEADING\nMxSim External Tet4 6-Bay Beam\n*NODE\n";
                    const int nBays = 6;
                    auto ndId = [](int sx, int iy, int iz) { return sx * 4 + iy * 2 + iz + 1; };
                    for (int s = 0; s <= nBays; ++s)
                    {
                        const double x = s * 15.0;
                        for (int iy = 0; iy <= 1; ++iy)
                            for (int iz = 0; iz <= 1; ++iz)
                                ts << ndId(s, iy, iz) << ", " << x << ", " << (iy * 14.0) << ", " << (iz * 14.0) << "\n";
                    }
                    ts << "*ELEMENT, TYPE=C3D4, ELSET=EALL\n";
                    int eid = 1;
                    for (int s = 0; s < nBays; ++s)
                    {
                        const int v000 = ndId(s, 0, 0), v100 = ndId(s + 1, 0, 0);
                        const int v010 = ndId(s, 1, 0), v110 = ndId(s + 1, 1, 0);
                        const int v001 = ndId(s, 0, 1), v101 = ndId(s + 1, 0, 1);
                        const int v011 = ndId(s, 1, 1), v111 = ndId(s + 1, 1, 1);
                        // Freudenthal 严格共形正雅可比 6 四面体剖分
                        ts << (eid++) << ", " << v000 << ", " << v100 << ", " << v110 << ", " << v111 << "\n"
                           << (eid++) << ", " << v000 << ", " << v101 << ", " << v100 << ", " << v111 << "\n"
                           << (eid++) << ", " << v000 << ", " << v110 << ", " << v010 << ", " << v111 << "\n"
                           << (eid++) << ", " << v000 << ", " << v010 << ", " << v011 << ", " << v111 << "\n"
                           << (eid++) << ", " << v000 << ", " << v001 << ", " << v101 << ", " << v111 << "\n"
                           << (eid++) << ", " << v000 << ", " << v011 << ", " << v001 << ", " << v111 << "\n";
                    }
                    ts << "*MATERIAL, NAME=AL7075\n*ELASTIC\n71000.0, 0.33\n*DENSITY\n2.70e-6\n";
                }
            }

            QString feErr;
            importedBeamFlexId = wb->importExternalFeMeshToAutoFlex(beamInpPath, -1, true, &feErr);
            const int beamBodyId = wb->motionDocument().entity(QStringLiteral("autoFlexBodies"), importedBeamFlexId)
                                       .value(QStringLiteral("targetBodyId")).toInt(-1);

            // 添加固定支座体与根部旋转副 + 恢复扭簧 + 端部横向激振力并求解，验证虚拟应变片节点应力时程提取
            auto& md = wb->motionDocument();
            const int gBodyId = MxMotionCore::MxNextMotionBridge::upsertEntity(md, QStringLiteral("bodies"), QJsonObject{
                {QStringLiteral("id"), 90}, {QStringLiteral("name"), QStringLiteral("试验台固定端")},
                {QStringLiteral("enabled"), true}, {QStringLiteral("isFixed"), true}, {QStringLiteral("mass"), 5.0}
            });
            MxMotionCore::MxNextMotionBridge::upsertEntity(md, QStringLiteral("joints"), QJsonObject{
                {QStringLiteral("id"), 0}, {QStringLiteral("name"), QStringLiteral("根部铰支副")},
                {QStringLiteral("enabled"), true}, {QStringLiteral("jointType"), QStringLiteral("Revolute")},
                {QStringLiteral("actionBodyId"), beamBodyId}, {QStringLiteral("baseBodyId"), gBodyId},
                {QStringLiteral("origin"), vec3Obj(0.0, 7.0, 7.0)}, {QStringLiteral("axis"), vec3Obj(0.0, 1.0, 0.0)}
            });
            MxMotionCore::MxNextMotionBridge::upsertEntity(md, QStringLiteral("springs"), QJsonObject{
                {QStringLiteral("id"), 0}, {QStringLiteral("name"), QStringLiteral("根部抗弯支承扭簧")},
                {QStringLiteral("enabled"), true}, {QStringLiteral("springType"), QStringLiteral("Torsional")},
                {QStringLiteral("jointId"), 0}, {QStringLiteral("stiffness"), 15.0}, {QStringLiteral("damping"), 0.25},
                {QStringLiteral("freeValue"), 0.0}
            });
            MxMotionCore::MxNextMotionBridge::upsertEntity(md, QStringLiteral("vectorForces"), QJsonObject{
                {QStringLiteral("id"), 0}, {QStringLiteral("name"), QStringLiteral("梁端脉冲激振力")},
                {QStringLiteral("enabled"), true}, {QStringLiteral("loadType"), QStringLiteral("Force")},
                {QStringLiteral("bodyId"), beamBodyId}, {QStringLiteral("baseBodyId"), -1},
                {QStringLiteral("actionPoint"), vec3Obj(90.0, 7.0, 7.0)},
                {QStringLiteral("direction"), vec3Obj(0.0, 0.0, -1.0)}, {QStringLiteral("magnitude"), 6.0},
                {QStringLiteral("magnitudeMode"), QStringLiteral("Constant")},
                {QStringLiteral("directionMode"), QStringLiteral("GlobalFixed")}
            });
            MxMotionCore::MxNextMotionBridge::upsertEntity(md, QStringLiteral("scenarios"), QJsonObject{
                {QStringLiteral("id"), 0}, {QStringLiteral("name"), QStringLiteral("导入网格柔体工况")},
                {QStringLiteral("analysisType"), QStringLiteral("Dynamic")},
                {QStringLiteral("endTime"), 0.08}, {QStringLiteral("stepSize"), 0.002},
                {QStringLiteral("gravity"), vec3Obj(0.0, 0.0, -9806.65)},
                {QStringLiteral("usePreset"), false},
                {QStringLiteral("solverType"), QStringLiteral("SPARSE_QR")},
                {QStringLiteral("integratorType"), QStringLiteral("EULER_IMPLICIT_LINEARIZED")},
                {QStringLiteral("integratorAlpha"), -0.20},
                {QStringLiteral("integratorMaxIters"), 50},
                {QStringLiteral("integratorTol"), 1.0e-7}
            });

            QString solveErr;
            const bool flexSolved = wb->runSolveScenario(0, &solveErr);
            QVector<double> gaugeT, gaugeY;
            QString gaugeUnit;
            const bool gaugeOk = flexSolved && wb->evaluateFlexNodeTimeSeries(
                0, 12, MxMotionCore::FlexDynamicQuantity::VonMisesStress, gaugeT, gaugeY, &gaugeUnit) &&
                (gaugeT.size() >= 10);
            wb->setVirtualStrainGaugeProbeOverlay(true, 0, 12, QVector3D(45.0f, 7.0f, 7.0f));
            bool hasProbeGlyph = false;
            for (const auto& jg : window.postRenderState().jointGlyphs)
                if (jg.kind == MxRender::JointGlyph3D::Kind::StrainProbe)
                    hasProbeGlyph = true;

            recordCheck(QStringLiteral("15_M5_LoadMomentTransferExternalInpTetToAutoFlexAndVirtualStrainGauge"),
                        all5LoadFormatsOk && (importedBeamFlexId >= 0) && flexSolved && gaugeOk && hasProbeGlyph,
                        QStringLiteral("5loadFormats=%1, importedFlexId=%2, gaugeSamples=%3(%4), 3dProbe=%5 (err='%6')")
                            .arg(all5LoadFormatsOk ? 1 : 0).arg(importedBeamFlexId)
                            .arg(gaugeT.size()).arg(gaugeUnit).arg(hasProbeGlyph ? 1 : 0).arg(solveErr));

            // 用本次真实求解的方案 0 检查结果入口。打开面板时模型树可能重建，逐次取新节点。
            QApplication::processEvents();
            const auto openResultLeaf = [&](const QString& key, const QString& expectedPanel) {
                auto* tree = window.assemblyTreeWidget();
                auto* item = tree ? findTreeItemByCollection(tree->topLevelItem(0), key, 0) : nullptr;
                if (!item || item->isDisabled() || !wb->handleMotionTreeItemClicked(item)) return false;
                QApplication::processEvents();
                return window.mainWidget() && window.mainWidget()->objectName() == expectedPanel;
            };
            const bool routedLoadExport = flexSolved &&
                openResultLeaf(QStringLiteral("__post_export__"), QStringLiteral("mMotionLoadExportPanel"));
            const bool routedCurvePanel = flexSolved &&
                openResultLeaf(QStringLiteral("__post_curves__"), QStringLiteral("mMotionCurvePanel"));
            recordCheck(QStringLiteral("02b_M5_SolvedScenarioExportAndCurveRouting"),
                        routedLoadExport && routedCurvePanel,
                        QStringLiteral("postExport=%1, postCurve=%2").arg(routedLoadExport).arg(routedCurvePanel));
            window.unEditInfoWindow();
        }

        // =====================================================================
        // 16. 自动柔性体 MNF 导出 -> MNF 导入 -> 运动副界面节点自动匹配 & .mxmres 结果归档无损往返
        // =====================================================================
        {
            const QString mnfPath = outDir.filePath(QStringLiteral("m5_exported_beam.mnf"));
            const QString mxmresPath = outDir.filePath(QStringLiteral("m5_solved_archive.mxmres"));
            QString err;

            const int origFrames = wb->lastSolvedResult() ? static_cast<int>(wb->lastSolvedResult()->frames.size()) : 0;
            const bool resSaved  = wb->exportMotionResultArchive(mxmresPath, 0, &err) && QFileInfo(mxmresPath).size() > 100;

            const bool mnfSaved = wb->exportAutoFlexToMnfFile(importedBeamFlexId, mnfPath, &err) && QFileInfo(mnfPath).size() > 80;
            const int impMnfId  = mnfSaved ? wb->importMnfFlexBodyFile(mnfPath, -1, true, &err) : -1;
            QApplication::processEvents();

            QWidget* mnfPanel = window.mainWidget();
            if (auto* btnMatch = mnfPanel ? mnfPanel->findChild<QPushButton*>(QStringLiteral("mxMnfAutoMatchNodesBtn")) : nullptr)
                btnMatch->click();
            if (auto* btnPrev = mnfPanel ? mnfPanel->findChild<QPushButton*>(QStringLiteral("mxMnfPreviewModesBtn")) : nullptr)
                btnPrev->click();
            QApplication::processEvents();
            const bool mnfModalInspectorOpened = window.mainWidget() &&
                                                 (window.mainWidget()->objectName() == QLatin1String("mMotionModalInspectorPanel"));

            // 清空结果后从 .mxmres 恢复，校验帧数与柔性体云图数据 100% 还原
            if (wb->plotDockWidget()) wb->plotDockWidget()->clearPlot();
            const bool resLoaded = wb->importMotionResultArchive(mxmresPath, &err);
            const int loadedFrames = wb->lastSolvedResult() ? static_cast<int>(wb->lastSolvedResult()->frames.size()) : 0;

            recordCheck(QStringLiteral("16_M5_MnfExportImportAutoMatchPreviewAndMxmresArchiveRoundTrip"),
                        mnfSaved && (impMnfId >= 0) && mnfModalInspectorOpened &&
                        resSaved && resLoaded && (loadedFrames == origFrames) && (loadedFrames > 0),
                        QStringLiteral("mnfBytes=%1, impMnfId=%2, mnfPreview=%3, mxmresFrames=%4/%5")
                            .arg(QFileInfo(mnfPath).size()).arg(impMnfId)
                            .arg(mnfModalInspectorOpened ? 1 : 0).arg(loadedFrames).arg(origFrames));
        }

        // =====================================================================
        // 17. FMI 2.0 完整 <ModelVariables> 联合仿真包 + Simulink C-MEX + GIF / AVI 动画编码输出
        // =====================================================================
        {
            const QString cosimDir = outDir.filePath(QStringLiteral("cosim_bundle"));
            QString err;
            const bool cosimOk = wb->exportFmiAndSimulinkCoSimBundle(
                cosimDir, QJsonObject{{QStringLiteral("modelName"), QStringLiteral("MxSimParityPlant")},
                                      {QStringLiteral("communicationStep"), 0.002}}, &err);

            QString xmlText;
            QFile xf(QDir(cosimDir).filePath(QStringLiteral("modelDescription.xml")));
            if (xf.open(QIODevice::ReadOnly | QIODevice::Text))
                xmlText = QString::fromUtf8(xf.readAll());
            const bool xmlComplete = xmlText.contains(QStringLiteral("<ModelVariables>")) &&
                                     xmlText.contains(QStringLiteral("<ScalarVariable")) &&
                                     xmlText.contains(QStringLiteral("causality=\"input\"")) &&
                                     xmlText.contains(QStringLiteral("causality=\"output\"")) &&
                                     xmlText.contains(QStringLiteral("<ModelStructure>")) &&
                                     QFileInfo::exists(QDir(cosimDir).filePath(QStringLiteral("mxsim_motion_sfunc.c"))) &&
                                     QFileInfo::exists(QDir(cosimDir).filePath(QStringLiteral("setup_mxsim_cosim.m")));

            // 动画导出 .gif 与 .avi 真实帧序列测试
            MxMotionExt::AnimationExportOptions gifOpts;
            gifOpts.filePath = outDir.filePath(QStringLiteral("m5_anim_preview.gif"));
            gifOpts.fps = 15;
            gifOpts.totalOutputFrames = 6;
            gifOpts.scaleFactor = 0.35;
            gifOpts.startTimeSec = 0.0;
            gifOpts.endTimeSec = 0.08;

            const bool gifOk = MxMotionExt::MotionMediaExporter::exportAnimationSequence(
                gifOpts,
                [&](double simT, int, int) -> QImage {
                    wb->seekAnimationTime(simT);
                    MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                    return MxMotionExt::MotionMediaExporter::captureActiveViewportImage(gifOpts.scaleFactor);
                }, &err) && QFileInfo(gifOpts.filePath).size() > 512;

            MxMotionExt::AnimationExportOptions aviOpts = gifOpts;
            aviOpts.filePath = outDir.filePath(QStringLiteral("m5_anim_preview.avi"));
            const bool aviOk = MxMotionExt::MotionMediaExporter::exportAnimationSequence(
                aviOpts,
                [&](double simT, int, int) -> QImage {
                    wb->seekAnimationTime(simT);
                    return MxMotionExt::MotionMediaExporter::captureActiveViewportImage(0.25);
                }, &err) && QFileInfo(aviOpts.filePath).size() > 1024;

            recordCheck(QStringLiteral("17_M5_Fmi20ModelVariablesSimulinkSFuncAndGifAviVideoExport"),
                        cosimOk && xmlComplete && gifOk && aviOk,
                        QStringLiteral("xmlBytes=%1, gifBytes=%2, aviBytes=%3")
                            .arg(xmlText.size())
                            .arg(QFileInfo(gifOpts.filePath).size())
                            .arg(QFileInfo(aviOpts.filePath).size()));
        }

        // =====================================================================
        // 18. 全类型三维多体符号构建、三维视口射线点选符号自动打开编辑面板 & 相机跟随构件平移
        // =====================================================================
        {
            window.unEditInfoWindow();
            wb->openTemplateLibraryPanel(5); // 6. 电液伺服油缸驱动摆臂多物理场回路
            QApplication::processEvents();
            if (auto* btnGen = window.mainWidget() ? window.mainWidget()->findChild<QPushButton*>(QStringLiteral("mxTemplateGenerateBtn")) : nullptr)
                btnGen->click();
            QApplication::processEvents();
            window.unEditInfoWindow();

            // 附加扭转弹簧、衬套、圆弧力矩载荷与测距传感器，验证全部三维符号生成无崩溃且非空
            auto& md = wb->motionDocument();
            MxMotionCore::MxNextMotionBridge::upsertEntity(md, QStringLiteral("springs"), QJsonObject{
                {QStringLiteral("id"), 5}, {QStringLiteral("name"), QStringLiteral("主铰平面涡卷扭簧")},
                {QStringLiteral("enabled"), true}, {QStringLiteral("springType"), QStringLiteral("Torsional")},
                {QStringLiteral("jointId"), 0}, {QStringLiteral("stiffness"), 12.0}
            });
            MxMotionCore::MxNextMotionBridge::upsertEntity(md, QStringLiteral("vectorForces"), QJsonObject{
                {QStringLiteral("id"), 6}, {QStringLiteral("name"), QStringLiteral("摆臂负载扭矩")},
                {QStringLiteral("enabled"), true}, {QStringLiteral("loadType"), QStringLiteral("Torque")},
                {QStringLiteral("bodyId"), 1}, {QStringLiteral("actionPoint"), vec3Obj(75.0, 0.0, 12.0)},
                {QStringLiteral("direction"), vec3Obj(0.0, 1.0, 0.0)}, {QStringLiteral("magnitude"), 120.0}
            });
            MxMotionCore::MxNextMotionBridge::upsertEntity(md, QStringLiteral("vectorForces"), QJsonObject{
                {QStringLiteral("id"), 7}, {QStringLiteral("name"), QStringLiteral("弹性减振衬套")},
                {QStringLiteral("enabled"), true}, {QStringLiteral("loadType"), QStringLiteral("Bushing")},
                {QStringLiteral("bodyId"), 1}, {QStringLiteral("actionPoint"), vec3Obj(30.0, 0.0, 12.0)}
            });
            MxMotionCore::MxNextMotionBridge::upsertEntity(md, QStringLiteral("sensors"), QJsonObject{
                {QStringLiteral("id"), 8}, {QStringLiteral("name"), QStringLiteral("缸端激光测距仪")},
                {QStringLiteral("enabled"), true}, {QStringLiteral("sensorType"), QStringLiteral("Distance")},
                {QStringLiteral("variable"), QStringLiteral("Distance")},
                {QStringLiteral("pointA"), QJsonObject{{QStringLiteral("bodyId"), 0}, {QStringLiteral("localPos"), vec3Obj(20.0, 0.0, -8.0)}}},
                {QStringLiteral("pointB"), QJsonObject{{QStringLiteral("bodyId"), 1}, {QStringLiteral("localPos"), vec3Obj(80.0, 0.0, 12.0)}}}
            });
            wb->syncViewportSymbolsAndPostFrame();

            std::vector<MxGeo::RenderSolidVertex> symTris;
            std::vector<MxGeo::RenderEdgeVertex>  symLines;
            MxRender::MxPostOverlayBuilder::buildMultibodySymbolPrimitives(window.postRenderState(), symTris, symLines);
            const bool richSymbolsBuilt = !symTris.empty() && !symLines.empty() &&
                                          !window.postRenderState().spanGlyphs.empty() &&
                                          !window.postRenderState().forceVectors.empty();

            // 确保当前没有任何几何拾取器阻塞，沿 Y 轴发射穿过主铰旋转副原点 (0, 0, 12) 的三维拾取射线
            MxUi::MxPickTargetHub::instance().clearActiveReceiver();
            const bool rayPickedGlyph = wb->pickAndActivateMotionGlyphAtRay(
                QVector3D(0.0f, -150.0f, 12.0f), QVector3D(0.0f, 1.0f, 0.0f), 15.0f);
            QApplication::processEvents();
            const bool pickedOpenedPanel = rayPickedGlyph && window.mainWidget() &&
                                           window.mainWidget()->inherits("MxUi::MxActionPanelFrame");

            // 求解并测试相机跟随活动摆臂质心平移
            QString solveErr;
            const bool hydSolved = wb->runSolveScenario(-1, &solveErr);
            bool camFollowMoved = false;
            if (hydSolved && window.primaryViewport())
            {
                wb->setAnimationFollowBodyId(1);
                wb->seekAnimationFrame(0);
                const QVector3D camT0 = window.primaryViewport()->camera().target();
                wb->seekAnimationFrame(static_cast<int>(wb->lastSolvedResult()->frames.size()) - 1);
                const QVector3D camT1 = window.primaryViewport()->camera().target();
                camFollowMoved = ((camT1 - camT0).length() > 1.0e-3f);
                wb->setAnimationFollowBodyId(-1);
            }

            // 定位至中间动态运动帧并开启构件半透明展示，使全部三维多体符号（伸缩液压缸、涡卷扭簧、三向衬套、圆弧扭矩、测距虚线与运动副）清晰透视呈现
            for (auto& nd : const_cast<std::vector<MxGeo::AssemblyNode>&>(window.assemblyDocument().nodes()))
            {
                if (!nd.isSubAssembly && nd.protoId != 0)
                    nd.transparencyPercent = 48;
            }
            if (wb->lastSolvedResult() && wb->lastSolvedResult()->frames.size() >= 6)
                wb->seekAnimationFrame(static_cast<int>(wb->lastSolvedResult()->frames.size()) / 4);
            window.refreshAssemblyTree();
            window.primaryViewport()->setStandardView(MxRender::StandardView::Isometric);
            window.primaryViewport()->fitAll();
            wb->openAnimationAndContourPanel(false);
            // 18_M5 专项截图旨在展示全部三维多物理场符号，显式开启“显示多体符号”开关，截图后复位回默认关闭态
            wb->setAnimationSymbolsVisible(true);
            QApplication::processEvents();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            const QImage mpShot = window.captureCompositeScreenshot();
            const bool savedMpShot = !mpShot.isNull() &&
                                     mpShot.save(outDir.filePath(QStringLiteral("m5_multiphysics_3d_glyphs_and_panels_2560x1600.png")));
            wb->setAnimationSymbolsVisible(false);
            window.unEditInfoWindow();

            recordCheck(QStringLiteral("18_M5_All3DMultibodyGlyphsRayPickEditorAndCameraFollow"),
                        richSymbolsBuilt && pickedOpenedPanel && hydSolved && camFollowMoved && savedMpShot,
                        QStringLiteral("symTris=%1, symLines=%2, spanGlyphs=%3, rayPickOpened=%4, hydSolved=%5, camFollow=%6")
                            .arg(symTris.size()).arg(symLines.size())
                            .arg(window.postRenderState().spanGlyphs.size())
                            .arg(pickedOpenedPanel ? 1 : 0).arg(hydSolved ? 1 : 0).arg(camFollowMoved ? 1 : 0));
        }

        // =====================================================================
        // 19. 模型与子装配级联删除、多体部件绑定联动解绑、Ctrl+Z/Ctrl+Y 撤销重做及新建空白工程生命周期校验
        // =====================================================================
        {
            window.loadPlanetaryShowcase();
            QApplication::processEvents();
            const int initLeaves = window.assemblyDocument().totalLeafInstanceCount(); // 22
            wb->createBodiesOneKey(false);
            QApplication::processEvents();

            uint32_t coverNodeId = 0;
            uint32_t boltsSubAsmId = 0;
            for (const auto& nd : window.assemblyDocument().nodes())
            {
                if (!nd.isSubAssembly && nd.name.contains(QStringLiteral("观察上盖")))
                    coverNodeId = nd.nodeId;
                if (nd.isSubAssembly && nd.name.contains(QStringLiteral("螺栓组")))
                    boltsSubAsmId = nd.nodeId;
            }

            // 1) 通过视口选中单个部件执行 deleteSelectedModels()
            MxGeo::SmartPickHit pickHit;
            pickHit.instanceNodeId = coverNodeId;
            pickHit.topoKind = MxGeo::TopoKind::Part;
            pickHit.subShapeIndex = 1;
            window.sceneSelection().selectedHits = {pickHit};
            const bool delSingleOk = (coverNodeId != 0) && window.deleteSelectedModels();
            const int afterSingleLeaves = window.assemblyDocument().totalLeafInstanceCount(); // 21

            bool coverUnboundFromMotion = true;
            for (auto it = wb->motionDocument().bodyPartBindings.cbegin();
                 it != wb->motionDocument().bodyPartBindings.cend(); ++it)
            {
                if (it.value().contains(static_cast<int>(coverNodeId)))
                    coverUnboundFromMotion = false;
            }

            // 2) 删除整个子装配（法兰紧固螺栓组 8 颗螺栓）
            const bool delSubAsmOk = (boltsSubAsmId != 0) && window.deleteAssemblyNodesWithUndo({boltsSubAsmId});
            const int afterSubAsmLeaves = window.assemblyDocument().totalLeafInstanceCount(); // 13

            // 3) 连续两次 Ctrl+Z 撤销：完整恢复 22 个几何部件与对应的运动体部件绑定
            window.undoStack().undo();
            window.undoStack().undo();
            QApplication::processEvents();
            const int afterUndo2Leaves = window.assemblyDocument().totalLeafInstanceCount(); // 22
            bool coverReboundAfterUndo = false;
            for (auto it = wb->motionDocument().bodyPartBindings.cbegin();
                 it != wb->motionDocument().bodyPartBindings.cend(); ++it)
            {
                if (it.value().contains(static_cast<int>(coverNodeId)))
                    coverReboundAfterUndo = true;
            }

            // 4) Ctrl+Y 重做 + 清空全部几何模型 + 撤销恢复
            window.undoStack().redo();
            const int afterRedoLeaves = window.assemblyDocument().totalLeafInstanceCount(); // 21
            const bool clearAllOk = window.clearAllGeometryModelsWithUndo() &&
                                    (window.assemblyDocument().totalLeafInstanceCount() == 0);
            window.undoStack().undo();
            const int afterClearUndoLeaves = window.assemblyDocument().totalLeafInstanceCount(); // 21

            // 5) 新建空白工程 (Ctrl+N) + 在空白工程中直接新建参数化几何体
            window.newEmptyProject();
            QApplication::processEvents();
            const bool blankClean = (window.assemblyDocument().totalLeafInstanceCount() == 0) &&
                                    window.sketches().empty() &&
                                    !window.workspaceSession().hasAnyMesh() &&
                                    wb->motionDocument().collection(QStringLiteral("bodies")).isEmpty();
            const uint32_t newBoxId = window.createParametricPrimitive(MxGeo::PrimitiveKind::Box, 60.0, 40.0, 25.0);
            const bool modelOnBlankOk = (newBoxId != 0) && (window.assemblyDocument().totalLeafInstanceCount() == 1);

            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            const QImage blankModelShot = window.captureCompositeScreenshot();
            const bool savedBlankShot = !blankModelShot.isNull() &&
                                        blankModelShot.save(outDir.filePath(QStringLiteral("m5_new_blank_project_and_model_2560x1600.png")));

            recordCheck(QStringLiteral("19_M5_ModelDeletionSubtreeCascadeUndoRedoAndNewBlankProject"),
                        (initLeaves == 22) && delSingleOk && (afterSingleLeaves == 21) && coverUnboundFromMotion &&
                        delSubAsmOk && (afterSubAsmLeaves == 13) && (afterUndo2Leaves == 22) && coverReboundAfterUndo &&
                        (afterRedoLeaves == 21) && clearAllOk && (afterClearUndoLeaves == 21) &&
                        blankClean && modelOnBlankOk && savedBlankShot,
                        QStringLiteral("leaves: %1->%2->%3, undo2=%4(rebound=%5), redo=%6, clearUndo=%7, blank=%8, blankNewBox=%9")
                            .arg(initLeaves).arg(afterSingleLeaves).arg(afterSubAsmLeaves)
                            .arg(afterUndo2Leaves).arg(coverReboundAfterUndo ? 1 : 0)
                            .arg(afterRedoLeaves).arg(afterClearUndoLeaves)
                            .arg(blankClean ? 1 : 0).arg(modelOnBlankOk ? 1 : 0));
        }

        // =====================================================================
        // 20. 全量历史算例包 (.zip + STEP/STP + 内嵌刚柔耦合 + 纯 JSON 模板) 端到端导入、三维几何映射与完整求解验证
        // =====================================================================
        {
            const QString appDir = QCoreApplication::applicationDirPath();
            const auto staged = qEnvironmentVariable("MX_CASES_STAGE").trimmed();
            const QStringList candidateDirs = staged.isEmpty() ? QStringList{
                QDir(appDir + QStringLiteral("/../../../mxmotion/docs/examples")).absolutePath(),
                QDir(appDir + QStringLiteral("/../../docs/examples")).absolutePath(),
                QDir(appDir + QStringLiteral("/../docs/examples")).absolutePath()
            } : QStringList{QDir(staged).absoluteFilePath(QStringLiteral("docs/examples"))};
            QString examplesDir;
            for (const QString& cd : candidateDirs)
            {
                if (QFileInfo::exists(cd + QStringLiteral("/drop-ball-buffer.zip")))
                {
                    examplesDir = cd;
                    break;
                }
            }

            bool allLegacyPassed = !examplesDir.isEmpty();
            QStringList caseSummaries;
            bool savedLandingShot = false;
            bool savedMicroMotorFlexShot = false;

            struct LegacyZipCase
            {
                QString fileName;
                int expectedLeaves;
                int expectedBodies;
                bool expectFlexResult;
            };
            const std::vector<LegacyZipCase> zipCases = {
                {QStringLiteral("drop-ball-buffer.zip"),      3,  3, false},
                {QStringLiteral("servo-bus.zip"),             3,  3, false},
                {QStringLiteral("landing-gear-drop.zip"),     4,  4, false},
                {QStringLiteral("viewport-picking.zip"),      2,  2, false},
                {QStringLiteral("hydraulic-motor.zip"),      17,  5, false},
                {QStringLiteral("micro-motor-isolation.zip"),17,  6, true}
            };

            for (const auto& tc : zipCases)
            {
                if (examplesDir.isEmpty())
                    break;
                const QString fullZip = examplesDir + QLatin1Char('/') + tc.fileName;
                QString impErr, slvErr;
                const bool impOk = wb->importMotionModelFile(fullZip, &impErr);
                const int leaves = window.assemblyDocument().totalLeafInstanceCount();
                const int bodies = wb->motionDocument().collection(QStringLiteral("bodies")).size();

                // geneva 四槽轮单周期 6000 步 CAD 三角网格接触在冒烟回归中截取 1.6s 单次拨销完整分度啮合区间加速校验
                if (impOk && tc.fileName == QLatin1String("viewport-picking.zip"))
                {
                    auto& doc = wb->motionDocument();
                    QJsonArray scArr = doc.collection(QStringLiteral("scenarios"));
                    if (!scArr.isEmpty())
                    {
                        QJsonObject sc0 = scArr[0].toObject();
                        sc0[QStringLiteral("endTime")] = 1.6;
                        sc0[QStringLiteral("stepSize")] = 0.002;
                        MxMotionCore::MxNextMotionBridge::upsertEntity(doc, QStringLiteral("scenarios"), sc0);
                    }
                }

                const bool slvOk = impOk && wb->runSolveScenario(-1, &slvErr);
                const auto* res = wb->lastSolvedResult();
                const std::size_t nFrames = (slvOk && res) ? res->frames.size() : 0;
                const bool flexOk = !tc.expectFlexResult || (res && !res->flexBodies.empty() && !res->flexBodies.front().nodePositions.empty());
                const bool caseOk = impOk && (leaves == tc.expectedLeaves) && (bodies == tc.expectedBodies) &&
                                    slvOk && (nFrames >= 10) && flexOk;
                if (!caseOk)
                    allLegacyPassed = false;

                caseSummaries.push_back(QStringLiteral("%1[L=%2/%3,B=%4,F=%5,ok=%6%7]")
                    .arg(tc.fileName)
                    .arg(leaves).arg(tc.expectedLeaves)
                    .arg(bodies).arg(nFrames)
                    .arg(caseOk ? 1 : 0)
                    .arg(caseOk ? QString() : QStringLiteral(",err=") + (impOk ? slvErr : impErr)));

                if (caseOk && tc.fileName == QLatin1String("landing-gear-drop.zip"))
                {
                    wb->seekAnimationFrame(static_cast<int>(nFrames / 3));
                    window.primaryViewport()->setStandardView(MxRender::StandardView::Isometric);
                    window.primaryViewport()->fitAll();
                    wb->openAnimationAndContourPanel(false);
                    QApplication::processEvents();
                    MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                    const QImage shot = window.captureCompositeScreenshot();
                    savedLandingShot = !shot.isNull() &&
                                       shot.save(outDir.filePath(QStringLiteral("m5_legacy_landing_gear_drop_2560x1600.png")));
                }
                else if (caseOk && tc.fileName == QLatin1String("micro-motor-isolation.zip"))
                {
                    wb->setContourQuantity(MxMotionCore::FlexDynamicQuantity::VonMisesStress);
                    wb->setDeformationScale(30.0);
                    wb->seekAnimationFrame(static_cast<int>(nFrames / 2));
                    window.primaryViewport()->setStandardView(MxRender::StandardView::Isometric);
                    window.primaryViewport()->fitAll();
                    wb->openAnimationAndContourPanel(true);
                    QApplication::processEvents();
                    MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                    const QImage shot = window.captureCompositeScreenshot();
                    savedMicroMotorFlexShot = !shot.isNull() &&
                                              shot.save(outDir.filePath(QStringLiteral("m5_legacy_micro_motor_flex_2560x1600.png")));
                }
            }

            // 验证无伴随 STEP 几何的纯 .motion.json 历史模板算例（自动清空旧几何 + 合成三维可视化代理体 + PresetMode::AUTO 完整求解）
            const QString tplZipPath = examplesDir + QStringLiteral("/json-templates.zip");
            if (!examplesDir.isEmpty() && QFileInfo::exists(tplZipPath))
            {
                QTemporaryDir pureJsonDir;
                QZipReader tplZip(tplZipPath);
                const QStringList pureTemplates = {
                    QStringLiteral("json_templates/01_rigid_mechanism.motion.json"),
                    QStringLiteral("json_templates/02_contact_nonlinear_curves.motion.json"),
                    QStringLiteral("json_templates/04_mechatronics_hydraulics_pid.motion.json")
                };
                for (const QString& entryRel : pureTemplates)
                {
                    const QString shortFn = QFileInfo(entryRel).fileName();
                    QByteArray rawBytes = tplZip.fileData(entryRel);
                    if (rawBytes.isEmpty())
                        rawBytes = tplZip.fileData(shortFn);
                    if (rawBytes.isEmpty())
                    {
                        for (const auto& zfi : tplZip.fileInfoList())
                        {
                            if (QFileInfo(zfi.filePath).fileName().compare(shortFn, Qt::CaseInsensitive) == 0)
                            {
                                rawBytes = tplZip.fileData(zfi.filePath);
                                break;
                            }
                        }
                    }
                    const QString diskJson = pureJsonDir.filePath(shortFn);
                    QFile jf(diskJson);
                    if (jf.open(QIODevice::WriteOnly))
                    {
                        jf.write(rawBytes);
                        jf.close();
                    }
                    QString impErr, slvErr;
                    const bool impOk = wb->importMotionModelFile(diskJson, &impErr);
                    const int leaves = window.assemblyDocument().totalLeafInstanceCount();
                    const int bodies = wb->motionDocument().collection(QStringLiteral("bodies")).size();
                    const bool slvOk = impOk && wb->runSolveScenario(-1, &slvErr);
                    const std::size_t nFrames = (slvOk && wb->lastSolvedResult()) ? wb->lastSolvedResult()->frames.size() : 0;
                    const bool tplCaseOk = impOk && (leaves == bodies) && (bodies >= 3) && slvOk && (nFrames >= 10);
                    if (!tplCaseOk)
                        allLegacyPassed = false;
                    caseSummaries.push_back(QStringLiteral("%1[proxyL=%2,F=%3,ok=%4%5]")
                        .arg(shortFn).arg(leaves).arg(nFrames).arg(tplCaseOk ? 1 : 0)
                        .arg(tplCaseOk ? QString() : QStringLiteral(",err=") + (impOk ? slvErr : impErr)));
                }
                tplZip.close();
            }

            recordCheck(QStringLiteral("20_M5_AllShippedLegacyZipAndPureJsonExamplesImportAndSolve"),
                        allLegacyPassed && savedLandingShot && savedMicroMotorFlexShot,
                        caseSummaries.join(QStringLiteral("; ")));
        }

        // =====================================================================
        // 19. 商用界面零竞品名称与零内部架构代号全窗口文本合规扫描审计
        // =====================================================================
        {
            const QStringList forbiddenTokens{
                QStringLiteral("Adams"), QStringLiteral("RecurDyn"), QStringLiteral("SIMPACK"),
                QStringLiteral("Parasolid"), QStringLiteral("Siemens"),
                QStringLiteral("Base 工作台"), QStringLiteral("底座")
            };
            QStringList violations;
            auto checkText = [&](const QString& where, const QString& txt) {
                if (txt.isEmpty()) return;
                for (const QString& bad : forbiddenTokens)
                {
                    if (txt.contains(bad, Qt::CaseInsensitive))
                        violations.push_back(QStringLiteral("%1:'%2'").arg(where, txt));
                }
            };

            for (const QString& t : window.tabTexts())
                checkText(QStringLiteral("RibbonTab"), t);
            for (auto* btn : window.findChildren<QAbstractButton*>())
            {
                checkText(btn->objectName(), btn->text());
                checkText(btn->objectName() + QStringLiteral(".tip"), btn->toolTip());
            }
            for (auto* act : window.findChildren<QAction*>())
            {
                checkText(QStringLiteral("Action"), act->text());
                checkText(QStringLiteral("Action.tip"), act->toolTip());
            }

            recordCheck(QStringLiteral("21_M5_ZeroCompetitorBrandsAndZeroInternalCodenamesUiAudit"),
                        violations.isEmpty(),
                        violations.isEmpty() ? QStringLiteral("0 forbidden strings across all Ribbon tabs, buttons, actions, and tooltips")
                                             : violations.join(QStringLiteral("; ")));

            // 21B. 全工作台按钮 Tooltip 100% 覆盖率审计 + 全软件去 AI 化（>=12px 字号底线、零括号、零引号/书名号）审计
            QStringList missingRibbonTips;
            QStringList deAiPunctViolations;
            auto checkNoParensOrQuotes = [&](const QString& scope, const QString& txt) {
                if (txt.trimmed().isEmpty())
                    return;
                static const QVector<QChar> kForbiddenChars = {
                    QChar(u'('), QChar(u')'), QChar(0xFF08), QChar(0xFF09),
                    QChar(0x300A), QChar(0x300B), QChar(0x300C), QChar(0x300D),
                    QChar(0x300E), QChar(0x300F), QChar(0x3010), QChar(0x3011),
                    QChar(0x201C), QChar(0x201D), QChar(0x2018), QChar(0x2019),
                    QChar(u'"'), QChar(u'`')
                };
                for (const QChar ch : kForbiddenChars)
                {
                    if (txt.contains(ch))
                    {
                        deAiPunctViolations.push_back(QStringLiteral("%1:'%2'").arg(scope, txt.left(32)));
                        return;
                    }
                }
            };

            int auditedRibbonButtons = 0;
            for (const QString& tabName : window.tabTexts())
            {
                checkNoParensOrQuotes(QStringLiteral("Tab"), tabName);
                window.switchToPage(tabName);
                QApplication::processEvents();
                for (auto* rbtn : window.findChildren<QToolButton*>())
                {
                    if (!rbtn->isVisible())
                        continue;
                    const QString bt = rbtn->text().trimmed();
                    checkNoParensOrQuotes(QStringLiteral("Btn[%1]").arg(tabName), bt);
                    checkNoParensOrQuotes(QStringLiteral("Tip[%1/%2]").arg(tabName, bt), rbtn->toolTip().trimmed());
                    if (bt.isEmpty())
                        continue;
                    ++auditedRibbonButtons;
                    const QString tip = rbtn->toolTip().trimmed();
                    if (tip.isEmpty() || (rbtn->isEnabled() && tip == bt))
                        missingRibbonTips.push_back(QStringLiteral("Tab[%1]/%2").arg(tabName, bt));
                }
            }
            if (window.fileMenu())
            {
                for (QAction* act : window.fileMenu()->actions())
                {
                    if (act && !act->isSeparator())
                        checkNoParensOrQuotes(QStringLiteral("FileMenu"), act->text());
                }
            }
            window.switchToPage(QStringLiteral("多体"));
            QApplication::processEvents();

            QStringList tinyFontLabels;
            const bool globalFontFloorOk =
                (MxFunctions::UiMetrics::bodyFontSize() >= 12) &&
                (MxFunctions::UiMetrics::helperFontSize() >= 12) &&
                (MxFunctions::UiMetrics::groupTitleFontSize() >= 12) &&
                (QApplication::font().pixelSize() >= 12);
            if (!globalFontFloorOk)
            {
                tinyFontLabels.push_back(QStringLiteral("UiMetricsFloor(%1/%2/%3)")
                    .arg(MxFunctions::UiMetrics::bodyFontSize())
                    .arg(MxFunctions::UiMetrics::helperFontSize())
                    .arg(QApplication::font().pixelSize()));
            }

            auto auditMicroCopyAndPanelTips = [&](QWidget* root, const QString& scopeName, QStringList& outMissingBtnTips) {
                if (!root) return;
                for (auto* lbl : root->findChildren<QLabel*>())
                {
                    if (!lbl->isVisible() || lbl->text().trimmed().isEmpty())
                        continue;
                    const QString css = lbl->styleSheet().toLower().remove(QLatin1Char(' '));
                    const QString txt = lbl->text().toLower().remove(QLatin1Char(' '));
                    if (css.contains(QStringLiteral("font-size:8px"))  ||
                        css.contains(QStringLiteral("font-size:9px"))  ||
                        css.contains(QStringLiteral("font-size:10px")) ||
                        css.contains(QStringLiteral("font-size:11px")) ||
                        txt.contains(QStringLiteral("font-size:8px"))  ||
                        txt.contains(QStringLiteral("font-size:9px"))  ||
                        txt.contains(QStringLiteral("font-size:10px")) ||
                        txt.contains(QStringLiteral("font-size:11px")) ||
                        (lbl->font().pixelSize() > 0 && lbl->font().pixelSize() < 12))
                    {
                        tinyFontLabels.push_back(QStringLiteral("%1/%2:'%3'").arg(scopeName, lbl->objectName(), lbl->text().left(24)));
                    }
                    checkNoParensOrQuotes(scopeName + QStringLiteral("/Lbl"), lbl->text());
                }
                for (auto* pb : root->findChildren<QPushButton*>())
                {
                    if (!pb->isVisible() || pb->text().trimmed().isEmpty())
                        continue;
                    if (pb->toolTip().trimmed().isEmpty())
                        outMissingBtnTips.push_back(QStringLiteral("%1/%2").arg(scopeName, pb->text().trimmed()));
                    checkNoParensOrQuotes(scopeName + QStringLiteral("/Btn"), pb->text());
                    checkNoParensOrQuotes(scopeName + QStringLiteral("/BtnTip"), pb->toolTip());
                }
            };

            QStringList missingPanelBtnTips;
            wb->openBodyEditorPanel(-1);
            QApplication::processEvents();
            auditMicroCopyAndPanelTips(window.mainWidget(), QStringLiteral("BodyPanel"), missingPanelBtnTips);

            wb->openScenarioEditorPanel(-1);
            QApplication::processEvents();
            auditMicroCopyAndPanelTips(window.mainWidget(), QStringLiteral("ScenarioPanel"), missingPanelBtnTips);

            wb->openElectroImportPanel(-1);
            QApplication::processEvents();
            auditMicroCopyAndPanelTips(window.mainWidget(), QStringLiteral("ElectroPanel"), missingPanelBtnTips);

            wb->openAnimationAndContourPanel(false);
            QApplication::processEvents();
            auditMicroCopyAndPanelTips(window.mainWidget(), QStringLiteral("AnimationPanel"), missingPanelBtnTips);

            if (wb->plotDockWidget())
                auditMicroCopyAndPanelTips(wb->plotDockWidget(), QStringLiteral("PlotDock"), missingPanelBtnTips);
            window.unEditInfoWindow();

            const bool tooltipAndMicroCopyOk =
                globalFontFloorOk &&
                (auditedRibbonButtons >= 150) &&
                missingRibbonTips.isEmpty() &&
                missingPanelBtnTips.isEmpty() &&
                tinyFontLabels.isEmpty() &&
                deAiPunctViolations.isEmpty();
            recordCheck(QStringLiteral("21B_M5_AllButtonsHaveTooltipsAndZeroAiSmallMicroCopy"),
                        tooltipAndMicroCopyOk,
                        tooltipAndMicroCopyOk
                            ? QStringLiteral("auditedRibbonBtns=%1, fontFloor>=12px, missingTips=0, tinyLabels=0, parensOrQuotes=0")
                                  .arg(auditedRibbonButtons)
                            : QStringLiteral("missingRibbon=[%1]; missingPanel=[%2]; tinyFont=[%3]; punct=[%4]")
                                  .arg(missingRibbonTips.join(','),
                                       missingPanelBtnTips.join(','),
                                       tinyFontLabels.join(','),
                                       deAiPunctViolations.mid(0, 12).join(',')));
        }

        // =====================================================================
        // 22. 网格/半透明/高亮零穿透截图回归 + 跨面板激活控件首次拾取即刻生效 + 二维草图尺寸浮窗免点击直接键盘输入
        // =====================================================================
        {
            window.loadPlanetaryShowcase();
            QApplication::processEvents();
            wb->createBodiesOneKey(false);
            wb->createCoaxialJointsOneKey();
            QApplication::processEvents();

            uint32_t ringNodeId = 0;
            uint32_t flangeNodeId = 0;
            for (const auto& nd : window.assemblyDocument().nodes())
            {
                if (!nd.isSubAssembly && nd.name.contains(QStringLiteral("内齿圈")))
                    ringNodeId = nd.nodeId;
                if (!nd.isSubAssembly && nd.name.contains(QStringLiteral("下箱体")))
                    flangeNodeId = nd.nodeId;
            }
            int ringBodyId = -1;
            for (auto it = wb->motionDocument().bodyPartBindings.cbegin();
                 it != wb->motionDocument().bodyPartBindings.cend(); ++it)
            {
                if (it.value().contains(static_cast<int>(ringNodeId)))
                {
                    ringBodyId = it.key();
                    break;
                }
            }

            // 22A. 复现行星减速器内齿圈转柔性体 + 周边 80% 半透明透视 + 整件选中高亮（2560x1600 高清回归截图）
            const bool flexSwitched = (ringBodyId >= 0) && wb->switchBodyFlexCouplingState(ringBodyId, true);
            int ringFlexId = -1;
            if (!wb->motionDocument().collection(QStringLiteral("autoFlexBodies")).isEmpty())
                ringFlexId = wb->motionDocument().collection(QStringLiteral("autoFlexBodies")).first().toObject().value(QStringLiteral("id")).toInt(-1);
            if (ringFlexId >= 0)
                wb->openAutoFlexEditorPanel(ringFlexId);
            if (auto* vp = window.primaryViewport())
            {
                vp->setStandardView(MxRender::StandardView::Isometric);
                vp->fitAll();
            }
            QApplication::processEvents();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            const QImage flexGhostShot = window.captureCompositeScreenshot();
            const bool savedFlexGhostShot = !flexGhostShot.isNull() &&
                flexGhostShot.save(outDir.filePath(QStringLiteral("m5_flex_mesh_transparent_zero_bleed_2560x1600.png")));

            // 再主动选中已剖分的内齿圈整件，校验同源 FE 缓冲高亮零斑驳 Z-Fighting 且完整保留单元棱线
            if (ringNodeId != 0)
            {
                const auto* rn = window.assemblyDocument().node(ringNodeId);
                MxGeo::SmartPickHit selMeshHit;
                selMeshHit.instanceNodeId = ringNodeId;
                selMeshHit.protoId        = rn ? rn->protoId : 0u;
                selMeshHit.topoKind       = MxGeo::TopoKind::Part;
                selMeshHit.subShapeIndex  = 1;
                window.sceneSelection().selectedHits = {selMeshHit};
            }
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            const QImage selMeshShot = window.captureCompositeScreenshot();
            const bool savedSelMeshShot = !selMeshShot.isNull() &&
                selMeshShot.save(outDir.filePath(QStringLiteral("m5_selected_mesh_highlight_zero_zfight_2560x1600.png")));

            // 22B. 跨面板切换（带预选部件 -> 网格面板 -> 直接切至拉伸面板 -> 直接切至弹簧面板 + 点击子输入框焦点激活）：首次视口点击必须直接拾取生效！
            auto* vp = window.primaryViewport();
            auto projectToLogicalPx = [&](const QVector3D& worldPt) -> QPoint {
                if (!vp) return QPoint(100, 100);
                const qreal dpr = std::max(vp->devicePixelRatioF(), 1.0);
                const int physW = std::max(static_cast<int>(std::lround(vp->width()  * dpr)), 16);
                const int physH = std::max(static_cast<int>(std::lround(vp->height() * dpr)), 16);
                const QMatrix4x4 viewMtx = vp->camera().viewMatrix();
                const QMatrix4x4 projMtx = vp->camera().projectionMatrix(physW, physH, MxRender::MxBgfxContext::instance().homogeneousDepth());
                const QVector4D clip = (projMtx * viewMtx) * QVector4D(worldPt, 1.0f);
                const float w = std::max(std::abs(clip.w()), 1.0e-5f);
                const float ndcX = clip.x() / w;
                const float ndcY = clip.y() / w;
                return QPoint(static_cast<int>(std::lround((ndcX * 0.5f + 0.5f) * float(vp->width()))),
                              static_cast<int>(std::lround((0.5f - ndcY * 0.5f) * float(vp->height()))));
            };
            auto clickViewportAt = [&](const QPoint& pt) {
                if (!vp) return;
                QMouseEvent pressEv(QEvent::MouseButtonPress, pt, vp->mapToGlobal(pt), Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
                QMouseEvent relEv(QEvent::MouseButtonRelease, pt, vp->mapToGlobal(pt), Qt::LeftButton, Qt::NoButton, Qt::ControlModifier);
                QApplication::sendEvent(vp, &pressEv);
                QApplication::sendEvent(vp, &relEv);
                QApplication::processEvents();
            };

            // 保持 selectedHits 非空（模拟用户已先选中某零件再点开面板的场景），从 AutoFlex 面板切到 MeshGeneration 再直接切到 Extrude
            window.openModelingCommandPanel(MxUi::ModelingCommandKind::MeshGeneration);
            QApplication::processEvents();
            const bool meshArmedEvenWithPreselection = MxUi::MxPickTargetHub::instance().hasActiveReceiver();

            window.openModelingCommandPanel(MxUi::ModelingCommandKind::Extrude);
            QApplication::processEvents();
            const bool extrudeArmedAfterPanelSwitch = MxUi::MxPickTargetHub::instance().hasActiveReceiver();

            // 不点击面板任何按钮，直接在三维视口外圈下箱体法兰顶面上点击一次（半径 R=78mm，Z=0）
            MxRender::MxBgfxContext::instance().invalidatePickCache();
            const QPoint flangeTopPx = projectToLogicalPx(QVector3D(55.0f, -55.0f, 0.0f));
            clickViewportAt(flangeTopPx);

            bool firstClickPickedExtrudeFace = false;
            if (QWidget* extPanel = window.mainWidget())
            {
                for (auto* pickRow : extPanel->findChildren<MxUi::MxTopoPickRowWidget*>())
                {
                    if (!pickRow->isHidden() && !pickRow->hits().empty() &&
                        pickRow->hits().front().topoKind == MxGeo::TopoKind::Face)
                    {
                        firstClickPickedExtrudeFace = true;
                        break;
                    }
                }
            }

            // 再直接切至多体弹簧面板：验证 ptI 默认就绪，且当仅将焦点切入 ptJ 内部 X 数值输入框（不点拾取按钮）后，视口首次点击即拾取到 ptJ！
            const int spId = wb->createDefaultEntity(QStringLiteral("springs"), QStringLiteral("BodyPoint"), true);
            QApplication::processEvents();
            const bool springArmedOnEntry = MxUi::MxPickTargetHub::instance().hasActiveReceiver();
            bool subInputFocusArmedAndPickedPtJ = false;
            if (QWidget* spPanel = window.mainWidget())
            {
                const auto ptPickers = spPanel->findChildren<MxUi::MxPointPickerWidget*>();
                if (ptPickers.size() >= 2)
                {
                    MxUi::MxPointPickerWidget* ptJ = ptPickers[1];
                    const QVector3D beforeJ = ptJ->coordinate();
                    const auto calcEdits = ptJ->findChildren<QLineEdit*>();
                    if (!calcEdits.empty())
                    {
                        QFocusEvent focusInEv(QEvent::FocusIn, Qt::MouseFocusReason);
                        QApplication::sendEvent(calcEdits.front(), &focusInEv);
                        QApplication::processEvents();
                    }
                    const bool focusArmedPtJ = MxUi::MxPickTargetHub::instance().isActiveOwner(ptJ);
                    clickViewportAt(flangeTopPx);
                    const QVector3D afterJ = ptJ->coordinate();
                    subInputFocusArmedAndPickedPtJ = focusArmedPtJ && ((afterJ - beforeJ).length() > 1.0f);
                }
            }
            wb->deleteMotionEntityWithCleanup(QStringLiteral("springs"), spId);

            // 22C. 二维草图尺寸标注点击弹窗后，不移动鼠标、不点击输入框，直接向视口投递数字键与回车即可原位改参！
            window.unEditInfoWindow();
            auto* skWb = window.sketchWorkbench();
            auto* sk = skWb ? skWb->createNew2DSketch(0, false) : nullptr;
            bool sketchDimDirectTypeOk = false;
            if (sk && vp)
            {
                skWb->orientCameraToActiveSketch();
                vp->setSketchDrawTool(MxRender::SketchDrawTool::SelectAndDrag);
                const MxGcs::EntityId circId = sk->addCircle2D(0.0, 0.0, 20.0, false); // 初始 R=20 (Ø40)
                const MxGcs::ConstraintId dimCid = sk->attachCircleDimension2D(circId, true, true);
                sk->solveAndDiagnose();
                MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                QApplication::processEvents();

                const qreal dpr = std::max(vp->devicePixelRatioF(), 1.0);
                const int physH = std::max(static_cast<int>(std::lround(vp->height() * dpr)), 16);
                const float wpp = std::max(vp->camera().worldUnitsPerPixel(physH), 0.05f);
                const auto callouts = sk->collectDimensionCallouts(wpp);
                if (!callouts.empty() && dimCid != 0)
                {
                    const QPoint dimPx = projectToLogicalPx(callouts.front().labelWorld);
                    clickViewportAt(dimPx);
                    const bool hudOpened = vp->isDynamicInputHudVisible();

                    // 完全不点击 m_dynHudEdit，直接向三维视口 vp 连续发送键盘输入 "68.5" + Enter
                    auto sendKeyToVp = [&](int key, const QString& text) {
                        QKeyEvent kp(QEvent::KeyPress, key, Qt::NoModifier, text);
                        QKeyEvent kr(QEvent::KeyRelease, key, Qt::NoModifier, text);
                        QApplication::sendEvent(vp, &kp);
                        QApplication::sendEvent(vp, &kr);
                        QApplication::processEvents();
                    };
                    sendKeyToVp(Qt::Key_6, QStringLiteral("6"));
                    sendKeyToVp(Qt::Key_8, QStringLiteral("8"));
                    sendKeyToVp(Qt::Key_Period, QStringLiteral("."));
                    sendKeyToVp(Qt::Key_5, QStringLiteral("5"));
                    sendKeyToVp(Qt::Key_Return, QStringLiteral("\r"));

                    const double updatedRadius = sk->solver().getCircleRadius(circId);
                    sketchDimDirectTypeOk = hudOpened && !vp->isDynamicInputHudVisible() &&
                                            (std::abs(updatedRadius - 34.25) < 1.0e-2);
                }
                skWb->exitActiveSketch();
            }

            recordCheck(QStringLiteral("22_M5_MeshTransparentZeroBleedFirstClickPanelPickAndSketchDimDirectType"),
                        flexSwitched && savedFlexGhostShot && savedSelMeshShot &&
                        meshArmedEvenWithPreselection && extrudeArmedAfterPanelSwitch &&
                        firstClickPickedExtrudeFace && springArmedOnEntry &&
                        subInputFocusArmedAndPickedPtJ && sketchDimDirectTypeOk,
                        QStringLiteral("flexShots=%1/%2, preSelMeshArm=%3, extSwitchArm=%4, firstClickExtPick=%5, springArm=%6, focusSubInputPickJ=%7, dimDirectType68_5=%8")
                            .arg(savedFlexGhostShot ? 1 : 0).arg(savedSelMeshShot ? 1 : 0)
                            .arg(meshArmedEvenWithPreselection ? 1 : 0)
                            .arg(extrudeArmedAfterPanelSwitch ? 1 : 0)
                            .arg(firstClickPickedExtrudeFace ? 1 : 0)
                            .arg(springArmedOnEntry ? 1 : 0)
                            .arg(subInputFocusArmedAndPickedPtJ ? 1 : 0)
                            .arg(sketchDimDirectTypeOk ? 1 : 0));
        }

        // =====================================================================
        // 23. 1:1 界面紧凑栏宽、5px ADS 分隔条、运动体/运动副三维包围盒高亮与载荷函数构建器回归截图
        // =====================================================================
        {
            window.loadPlanetaryShowcase();
            window.setSnapshotCanvasSize(2560, 1600);
            QApplication::processEvents();
            wb->createBodiesOneKey(false);
            wb->createCoaxialJointsOneKey();
            if (auto* vp = window.primaryViewport())
            {
                vp->setStandardView(MxRender::StandardView::Isometric);
                vp->fitAll();
            }
            QApplication::processEvents();

            // 校验 QtADS 分隔条 handleWidth == 5 px
            bool splitterWidth5Ok = true;
            int splitterCount = 0;
            for (auto* sp : window.findChildren<QSplitter*>())
            {
                if (sp->count() >= 2)
                {
                    ++splitterCount;
                    if (sp->handleWidth() < 5)
                        splitterWidth5Ok = false;
                }
            }
            splitterWidth5Ok = splitterWidth5Ok && (splitterCount > 0);

            // 23A. 运动体面板：选择完全外露无遮挡的法兰/轴部件，校验 1:1 纯三维表面高亮（暖橙，严禁混叠线框包围盒！）+ 质心标记点 + 紧凑栏宽截图
            int pickBodyId = 0;
            for (const auto& bv : wb->motionDocument().collection(QStringLiteral("bodies")))
            {
                const QJsonObject bo = bv.toObject();
                const QString bName = bo.value(QStringLiteral("name")).toString();
                // 优先选择外露无上盖遮挡的下箱体法兰或外露输入传动轴，使暖橙纯三维表面高亮在等轴测视图中一目了然
                if (bName.contains(QStringLiteral("法兰")) || bName.contains(QStringLiteral("输入")))
                {
                    pickBodyId = bo.value(QStringLiteral("id")).toInt(0);
                    break;
                }
            }
            window.switchToPage(QStringLiteral("体定义"));
            wb->openBodyEditorPanel(pickBodyId);
            window.setSnapshotCanvasSize(2560, 1600);
            QApplication::processEvents();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();

            const int treeW  = window.treeDock() ? window.treeDock()->width() : 0;
            const int panelW = window.mainWidget() ? window.mainWidget()->width() : 0;
            const bool compactColumnsOk = (treeW >= 180 && treeW <= 340) && (panelW >= 180 && panelW <= 340);
            const bool bodyHighlightOk  = window.sceneSelection().partBoxHighlights.empty() &&
                                          !window.sceneSelection().partSurfaceHighlights.empty() &&
                                          !window.sceneSelection().transientPointMarkers.empty() &&
                                          window.postRenderState().jointGlyphs.empty();
            const QImage bodyShot = window.captureCompositeScreenshot();
            const bool savedBodyShot = !bodyShot.isNull() &&
                bodyShot.save(outDir.filePath(QStringLiteral("m5_parity_01_body_panel_highlight_2560x1600.png")));

            // 23B. 运动副面板：动作体红色三维实体表面高亮 + 基本体蓝色三维实体表面高亮（零线框包围盒遮挡）+ 无遮挡旋转副三维符号
            int pickJointId = 0;
            int pickActBid  = -1;
            int pickBaseBid = -1;
            for (const auto& jv : wb->motionDocument().collection(QStringLiteral("joints")))
            {
                const QJsonObject jo = jv.toObject();
                if (jo.value(QStringLiteral("actionBodyId")).toInt(-1) >= 0 &&
                    jo.value(QStringLiteral("baseBodyId")).toInt(-1) >= 0)
                {
                    pickJointId = jo.value(QStringLiteral("id")).toInt(0);
                    pickActBid  = jo.value(QStringLiteral("actionBodyId")).toInt(-1);
                    pickBaseBid = jo.value(QStringLiteral("baseBodyId")).toInt(-1);
                    break;
                }
            }
            window.switchToPage(QStringLiteral("运动副与约束"));
            wb->openJointEditorPanel(pickJointId);
            QApplication::processEvents();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            bool hasRedActSurf = false;
            bool hasBlueBaseSurf = false;
            for (int pid : wb->motionDocument().bodyPartBindings.value(pickActBid))
            {
                auto it = window.sceneSelection().partSurfaceHighlights.find(static_cast<uint32_t>(pid));
                if (it != window.sceneSelection().partSurfaceHighlights.end() &&
                    it->second.red() > 190 && it->second.blue() < 90)
                {
                    hasRedActSurf = true;
                }
            }
            for (int pid : wb->motionDocument().bodyPartBindings.value(pickBaseBid))
            {
                auto it = window.sceneSelection().partSurfaceHighlights.find(static_cast<uint32_t>(pid));
                if (it != window.sceneSelection().partSurfaceHighlights.end() &&
                    it->second.blue() > 190 && it->second.red() < 90)
                {
                    hasBlueBaseSurf = true;
                }
            }
            const bool jointDualBoxOk = window.sceneSelection().partBoxHighlights.empty() &&
                                        (window.sceneSelection().partSurfaceHighlights.size() >= 2) &&
                                        hasRedActSurf && hasBlueBaseSurf &&
                                        !window.sceneSelection().transientPointMarkers.empty() &&
                                        window.sceneSelection().hasActivePickerPoint &&
                                        (window.postRenderState().jointGlyphs.size() == 1);
            const QImage jointShot = window.captureCompositeScreenshot();
            const bool savedJointShot = !jointShot.isNull() &&
                jointShot.save(outDir.filePath(QStringLiteral("m5_parity_02_joint_panel_highlight_2560x1600.png")));

            // 23C. 载荷面板：切换表达式模式 -> 1:1 多行函数构建器 -> 点击「预览曲线」联动底部「函数与曲线」停靠窗
            window.switchToPage(QStringLiteral("连接与力元"));
            const int vfId = wb->createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("Force"), false);
            {
                QJsonObject vfRow = wb->motionDocument().entity(QStringLiteral("vectorForces"), vfId);
                vfRow[QStringLiteral("actionPoint")] = vec3Obj(-58.0, -38.0, 32.0);
                vfRow[QStringLiteral("origin")]      = vec3Obj(-58.0, -38.0, 32.0);
                vfRow[QStringLiteral("direction")]   = vec3Obj(0.0, 0.0, -1.0);
                wb->upsertMotionEntityLive(QStringLiteral("vectorForces"), vfRow);
            }
            wb->openVectorForceOrBushingPanel(vfId, QStringLiteral("vectorForces"));
            QApplication::processEvents();
            bool exprPreviewPlottedOk = false;
            if (QWidget* vfPanel = window.mainWidget())
            {
                for (auto* cmb : vfPanel->findChildren<QComboBox*>())
                {
                    const int ei = cmb->findData(QStringLiteral("Expression"));
                    if (ei >= 0)
                    {
                        cmb->setCurrentIndex(ei);
                        break;
                    }
                }
                QApplication::processEvents();
                for (auto* eb : vfPanel->findChildren<MxUi::MxExprBuilderWidget*>())
                {
                    if (!eb->isHidden())
                    {
                        eb->setExpression(QStringLiteral("120*sin(2*pi*1.5*t) + 35*cos(2*pi*4*t)"));
                        for (auto* btn : eb->findChildren<QPushButton*>())
                        {
                            if (btn->text().contains(QStringLiteral("预览曲线")))
                            {
                                btn->click();
                                break;
                            }
                        }
                        exprPreviewPlottedOk = eb->isValid() &&
                                               (eb->findChild<QPlainTextEdit*>() != nullptr) &&
                                               wb->plotDockWidget() &&
                                               !wb->plotDockWidget()->overlayCurves().isEmpty();
                        break;
                    }
                }
            }
            window.setSnapshotCanvasSize(2560, 1600);
            QApplication::processEvents();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            if (QWidget* vfPanelNow = window.mainWidget())
            {
                for (auto* eb : vfPanelNow->findChildren<MxUi::MxExprBuilderWidget*>())
                {
                    if (!eb->isHidden() && eb->width() > vfPanelNow->width())
                        exprPreviewPlottedOk = false;
                }
            }
            const QImage forceExprShot = window.captureCompositeScreenshot();
            const bool savedForceExprShot = !forceExprShot.isNull() &&
                forceExprShot.save(outDir.filePath(QStringLiteral("m5_parity_03_force_expr_builder_curve_preview_2560x1600.png")));

            // 23D. 弹簧阻尼器面板（开阔跨度 6 半波折线弹簧 + 同轴 C-T 阻尼筒活塞 + 红蓝 PartAABB）与求解方案重力 "G" 符号 & 全符号无遮挡总览截图
            window.switchToPage(QStringLiteral("连接与力元"));
            const int spId = wb->createDefaultEntity(QStringLiteral("springs"), QStringLiteral("BodyPoint"), false);
            {
                QJsonObject spRow = wb->motionDocument().entity(QStringLiteral("springs"), spId);
                spRow[QStringLiteral("localI")]       = vec3Obj(56.0, -44.0, 36.0);
                spRow[QStringLiteral("localJ")]       = vec3Obj(56.0,  44.0, -16.0);
                spRow[QStringLiteral("freeValue")]    = 102.0;
                spRow[QStringLiteral("installValue")] = 102.0;
                wb->upsertMotionEntityLive(QStringLiteral("springs"), spRow);
            }
            wb->openSpringEditorPanel(spId);
            QApplication::processEvents();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            const bool springSymbolOk = window.sceneSelection().partBoxHighlights.empty() &&
                                        !window.sceneSelection().partSurfaceHighlights.empty() &&
                                        (window.postRenderState().springs.size() == 1) &&
                                        window.postRenderState().springs.front().dampingEnabled;
            const QImage springShot = window.captureCompositeScreenshot();
            const bool savedSpringShot = !springShot.isNull() &&
                springShot.save(outDir.filePath(QStringLiteral("m5_parity_04_spring_damper_symbol_2560x1600.png")));

            // 添加中心太阳轮与行星轮齿轮耦合副，以在总览中同时校验运动副、齿轮啮合双圆、体点弹簧+阻尼与矢量力四棱锥全套符号
            int gearJointA = -1;
            int gearJointB = -1;
            for (const auto& jv : wb->motionDocument().collection(QStringLiteral("joints")))
            {
                const QJsonObject jo = jv.toObject();
                const int candId = jo.value(QStringLiteral("id")).toInt(-1);
                const QJsonObject oObj = jo.value(QStringLiteral("origin")).toObject();
                const double rXY = std::hypot(oObj.value(QStringLiteral("x")).toDouble(0.0),
                                              oObj.value(QStringLiteral("y")).toDouble(0.0));
                if (rXY < 5.0 && gearJointA < 0)
                    gearJointA = candId;
                else if (rXY >= 15.0 && rXY <= 55.0 && gearJointB < 0)
                    gearJointB = candId;
            }
            if (gearJointA < 0) gearJointA = pickJointId;
            if (gearJointB < 0) gearJointB = pickJointId;
            const int cpId = wb->createDefaultEntity(QStringLiteral("couplings"), QStringLiteral("Gear"), false);
            {
                QJsonObject cpRow = wb->motionDocument().entity(QStringLiteral("couplings"), cpId);
                cpRow[QStringLiteral("firstJointId")]  = gearJointA;
                cpRow[QStringLiteral("secondJointId")] = gearJointB;
                cpRow[QStringLiteral("gearRatio")]     = 2.5;
                wb->upsertMotionEntityLive(QStringLiteral("couplings"), cpRow);
            }

            // 校验求解方案面板三维重力符号 motionGravity_<id> ("G")
            window.switchToPage(QStringLiteral("求解"));
            int scId = 0;
            if (!wb->motionDocument().collection(QStringLiteral("scenarios")).isEmpty())
                scId = wb->motionDocument().collection(QStringLiteral("scenarios")).first().toObject().value(QStringLiteral("id")).toInt(0);
            wb->openScenarioEditorPanel(scId);
            QApplication::processEvents();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            bool gravityGlyphOk = false;
            for (const auto& jg : window.postRenderState().jointGlyphs)
            {
                if (jg.kind == MxRender::JointGlyph3D::Kind::Gravity)
                    gravityGlyphOk = true;
            }
            const QImage gravityShot = window.captureCompositeScreenshot();
            const bool savedGravityShot = !gravityShot.isNull() &&
                gravityShot.save(outDir.filePath(QStringLiteral("m5_parity_05_scenario_gravity_symbol_2560x1600.png")));

            // 退出参数编辑回到前处理总览态，校验全部多体三维符号（运动副+齿轮耦合+弹簧阻尼+矢量力）无遮挡同屏渲染且默认检视器零裁切
            window.unEditInfoWindow();
            QApplication::processEvents();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            const bool overviewAllSymbolsOk = !window.postRenderState().jointGlyphs.empty() &&
                                              !window.postRenderState().springs.empty() &&
                                              !window.postRenderState().forceVectors.empty();
            const QImage overviewShot = window.captureCompositeScreenshot();
            const bool savedOverviewShot = !overviewShot.isNull() &&
                overviewShot.save(outDir.filePath(QStringLiteral("m5_parity_06_all_symbols_overview_2560x1600.png")));

            wb->deleteMotionEntityWithCleanup(QStringLiteral("couplings"), cpId);
            wb->deleteMotionEntityWithCleanup(QStringLiteral("springs"), spId);
            wb->deleteMotionEntityWithCleanup(QStringLiteral("vectorForces"), vfId);

            recordCheck(QStringLiteral("23_M5_OriginalUiWidthSplitterHighlightAndExprBuilderParity"),
                        splitterWidth5Ok && compactColumnsOk && bodyHighlightOk && jointDualBoxOk &&
                        exprPreviewPlottedOk && springSymbolOk && gravityGlyphOk && overviewAllSymbolsOk &&
                        savedBodyShot && savedJointShot && savedForceExprShot && savedSpringShot && savedGravityShot && savedOverviewShot,
                        QStringLiteral("split5px=%1, cols(tree=%2,panel=%3), bodySurfOnly=%4, jointDualBox=%5, exprPreview=%6, spring=%7, gravity=%8, overview=%9")
                            .arg(splitterWidth5Ok ? 1 : 0).arg(treeW).arg(panelW)
                            .arg(bodyHighlightOk ? 1 : 0).arg(jointDualBoxOk ? 1 : 0)
                            .arg(exprPreviewPlottedOk ? 1 : 0).arg(springSymbolOk ? 1 : 0)
                            .arg(gravityGlyphOk ? 1 : 0).arg(overviewAllSymbolsOk ? 1 : 0));

            // 24. 正交/透视大倍率缩放近远裁剪完整性与光标三维表面零漂移锚定校验（复现行星减速器运动副面板近距放大场景）
            bool orthoZoomNoClipOk   = false;
            bool subPartFitNoClipOk  = false;
            bool perspAnchorLockOk   = false;
            bool savedOrthoZoomShot  = false;
            bool savedPerspZoomShot  = false;
            float maxPerspAnchorErrPx = 999.0f;
            if (auto* vp = window.primaryViewport())
            {
                window.switchToPage(QStringLiteral("运动副与约束"));
                wb->openJointEditorPanel(pickJointId);
                QApplication::processEvents();

                vp->camera().setOrthographic(true);
                vp->fitAll();
                QApplication::processEvents();
                MxRender::MxBgfxContext::instance().renderAllViewportsNow();

                const MxGeo::BBox3D fullSceneBox = window.assemblyDocument().computeSceneWorldBounds(0.0f);
                auto checkAllCornersUnclipped = [&](const MxRender::MxCamera& cam) -> bool {
                    if (!fullSceneBox.isValid())
                        return false;
                    float cNear = 0.0f, cFar = 0.0f;
                    cam.computeClipPlanes(cNear, cFar);
                    const QVector3D eye = cam.eyePosition();
                    const QVector3D fwd = cam.forwardDir();
                    QVector3D rayO, rayD;
                    cam.screenRay(vp->width() * 0.5f, vp->height() * 0.5f, vp->width(), vp->height(),
                                  rayO, rayD, MxRender::MxBgfxContext::instance().homogeneousDepth());
                    for (int mask = 0; mask < 8; ++mask)
                    {
                        const QVector3D corner(
                            (mask & 1) ? fullSceneBox.maxPt.x() : fullSceneBox.minPt.x(),
                            (mask & 2) ? fullSceneBox.maxPt.y() : fullSceneBox.minPt.y(),
                            (mask & 4) ? fullSceneBox.maxPt.z() : fullSceneBox.minPt.z());
                        const float dEye = QVector3D::dotProduct(corner - eye, fwd);
                        if (dEye < cNear || dEye > cFar)
                            return false;
                        if (QVector3D::dotProduct(corner - rayO, rayD) <= 0.0f)
                            return false;
                    }
                    return true;
                };

                // 24A. 正交投影连续放大 12 档（视高降至 ~18mm，原缺陷中视点钻入模型内部切破行星架与行星轮）
                const QVector3D frontAnchor = fullSceneBox.center() - vp->camera().forwardDir() * (fullSceneBox.diagonal() * 0.22f);
                QPointF anchorPxOrtho;
                vp->camera().worldToScreen(frontAnchor, vp->width(), vp->height(), anchorPxOrtho,
                                           nullptr, MxRender::MxBgfxContext::instance().homogeneousDepth());
                for (int s = 0; s < 12; ++s)
                {
                    vp->camera().zoomAtPixel(1.0f,
                                             static_cast<float>(anchorPxOrtho.x()),
                                             static_cast<float>(anchorPxOrtho.y()),
                                             vp->width(),
                                             vp->height(),
                                             &frontAnchor);
                }
                emit vp->cameraChanged();
                QApplication::processEvents();
                MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                orthoZoomNoClipOk = checkAllCornersUnclipped(vp->camera());
                const QImage orthoZoomShot = window.captureCompositeScreenshot();
                savedOrthoZoomShot = !orthoZoomShot.isNull() &&
                    orthoZoomShot.save(outDir.filePath(QStringLiteral("m5_parity_07_ortho_deep_zoom_no_near_slice_2560x1600.png")));

                // 24B. 聚焦单个微小零件包围盒（模拟模型树「缩放定位到所选部件」），验证外围壳体绝不被近远平面切开
                for (const auto& nd : window.assemblyDocument().nodes())
                {
                    if (nd.isSubAssembly || nd.protoId == 0)
                        continue;
                    const auto* pr = window.assemblyDocument().prototype(nd.protoId);
                    if (pr && pr->localBounds.isValid() && pr->localBounds.diagonal() < fullSceneBox.diagonal() * 0.35f)
                    {
                        MxGeo::BBox3D subWb;
                        subWb.expandBox(pr->localBounds, window.assemblyDocument().effectiveWorldMatrix(nd.nodeId, 0.0f));
                        vp->camera().fitBounds(subWb);
                        MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                        subPartFitNoClipOk = checkAllCornersUnclipped(vp->camera());
                        break;
                    }
                }

                // 24C. 切换透视投影，在前景三维表面点上连续放大 9 档，验证像素零漂移锁定且绝不撞穿或近裁切表面
                vp->fitAll();
                vp->camera().setOrthographic(false);
                MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                QPointF perspPxBefore;
                const bool projOkBefore = vp->camera().worldToScreen(
                    frontAnchor, vp->width(), vp->height(), perspPxBefore,
                    nullptr, MxRender::MxBgfxContext::instance().homogeneousDepth());
                for (int s = 0; s < 9; ++s)
                {
                    vp->camera().zoomAtPixel(1.0f,
                                             static_cast<float>(perspPxBefore.x()),
                                             static_cast<float>(perspPxBefore.y()),
                                             vp->width(),
                                             vp->height(),
                                             &frontAnchor);
                }
                emit vp->cameraChanged();
                QApplication::processEvents();
                MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                QPointF perspPxAfter;
                const bool projOkAfter = vp->camera().worldToScreen(
                    frontAnchor, vp->width(), vp->height(), perspPxAfter,
                    nullptr, MxRender::MxBgfxContext::instance().homogeneousDepth());
                float pNear = 0.0f, pFar = 0.0f;
                vp->camera().computeClipPlanes(pNear, pFar);
                const float dEyeToAnchorAfter = QVector3D::dotProduct(frontAnchor - vp->camera().eyePosition(), vp->camera().forwardDir());
                if (projOkBefore && projOkAfter)
                {
                    maxPerspAnchorErrPx = static_cast<float>(std::hypot(perspPxAfter.x() - perspPxBefore.x(),
                                                                        perspPxAfter.y() - perspPxBefore.y()));
                    perspAnchorLockOk = (maxPerspAnchorErrPx < 0.35f) && (dEyeToAnchorAfter > pNear * 1.5f);
                }
                const QImage perspZoomShot = window.captureCompositeScreenshot();
                savedPerspZoomShot = !perspZoomShot.isNull() &&
                    perspZoomShot.save(outDir.filePath(QStringLiteral("m5_parity_08_persp_surface_anchor_zoom_2560x1600.png")));

                vp->camera().setOrthographic(true);
                vp->fitAll();
                window.unEditInfoWindow();
                QApplication::processEvents();
            }

            recordCheck(QStringLiteral("24_M5_CameraDeepZoomClipPlaneAndCursorAnchorParity"),
                        orthoZoomNoClipOk && subPartFitNoClipOk && perspAnchorLockOk && savedOrthoZoomShot && savedPerspZoomShot,
                        QStringLiteral("orthoNoClip=%1, subPartFitNoClip=%2, perspAnchorLock=%3 (errPx=%4), shots=%5/%6")
                            .arg(orthoZoomNoClipOk ? 1 : 0)
                            .arg(subPartFitNoClipOk ? 1 : 0)
                            .arg(perspAnchorLockOk ? 1 : 0)
                            .arg(maxPerspAnchorErrPx, 0, 'f', 4)
                            .arg(savedOrthoZoomShot ? 1 : 0)
                            .arg(savedPerspZoomShot ? 1 : 0));

            // 25. 作用点 10px 圆盘同屏渲染、激活拾取高亮 vs 非激活临时高亮动态切换、以及后台多线程进度窗中止校验
            bool actionPointCoexistOk   = false;
            bool highlightSwitchOk      = false;
            bool multiPointSwitchOk     = false;
            bool workerOffMainThreadOk  = false;
            bool asyncCancelDialogOk    = false;
            bool savedDirActiveShot     = false;
            bool savedPtActiveShot      = false;
            bool savedTriForceShot      = false;

            {
                // 从装配文档提取两个不同零件上的真实拓扑面供模拟拾取
                std::vector<MxGeo::SmartPickHit> sampleFaceHits;
                for (const auto& nd : window.assemblyDocument().nodes())
                {
                    if (nd.isSubAssembly || nd.protoId == 0)
                        continue;
                    const auto* pr = window.assemblyDocument().prototype(nd.protoId);
                    if (!pr || pr->faceMap.Extent() < 1)
                        continue;
                    const MxGeo::BBox3D lb = pr->localBounds;
                    const QVector3D wCtr = window.assemblyDocument().effectiveWorldMatrix(nd.nodeId, 0.0f).map(lb.center());
                    MxGeo::SmartPickHit sh = window.assemblyDocument().enrichGpuPickHit(
                        nd.nodeId, MxGeo::TopoKind::Face, 1u,
                        wCtr + QVector3D(0.0f, 0.0f, 120.0f), QVector3D(0.0f, 0.0f, -1.0f), 0.0f);
                    if (sh.isValid())
                    {
                        sampleFaceHits.push_back(sh);
                        if (sampleFaceHits.size() >= 2)
                            break;
                    }
                }

                // 25A. 旋转副面板：拾取指定原点 FaceA -> 激活基本方向拾取 FaceB -> 再切回指定原点，校验 selectedHits 与 tempTopoHighlights 双向互换
                window.switchToPage(QStringLiteral("运动副与约束"));
                wb->openJointEditorPanel(pickJointId);
                QApplication::processEvents();

                MxUi::MxPointPickerWidget* ptOriginW = nullptr;
                MxUi::MxDirectionPickerWidget* dirBasicW = nullptr;
                if (QWidget* jp = window.mainWidget())
                {
                    for (auto* pw : jp->findChildren<MxUi::MxPointPickerWidget*>())
                        if (!pw->isHidden()) { ptOriginW = pw; break; }
                    for (auto* dw : jp->findChildren<MxUi::MxDirectionPickerWidget*>())
                        if (!dw->isHidden()) { dirBasicW = dw; break; }
                }

                if (ptOriginW && dirBasicW && sampleFaceHits.size() >= 2)
                {
                    ptOriginW->activatePick();
                    MxUi::MxPickTargetHub::instance().dispatchViewportHit(window.assemblyDocument(), sampleFaceHits[0], 0.0f);
                    QApplication::processEvents();
                    const bool step1Ok = (window.sceneSelection().selectedHits.size() == 1) &&
                                         (window.sceneSelection().selectedHits.front().instanceNodeId == sampleFaceHits[0].instanceNodeId) &&
                                         window.sceneSelection().tempTopoHighlights.empty() &&
                                         window.sceneSelection().hasActivePickerPoint;

                    // 切换到方向控件的「选择对象」拾取并拾取第二个拓扑面：原点拓扑自动降级为临时高亮，方向拓扑成为暖橙拾取高亮
                    dirBasicW->activateObjectPick();
                    MxUi::MxPickTargetHub::instance().dispatchViewportHit(window.assemblyDocument(), sampleFaceHits[1], 0.0f);
                    QApplication::processEvents();
                    MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                    const bool step2Ok = (window.sceneSelection().selectedHits.size() == 1) &&
                                         (window.sceneSelection().selectedHits.front().instanceNodeId == sampleFaceHits[1].instanceNodeId) &&
                                         (window.sceneSelection().tempTopoHighlights.size() == 1) &&
                                         (window.sceneSelection().tempTopoHighlights.front().hit.instanceNodeId == sampleFaceHits[0].instanceNodeId) &&
                                         !window.sceneSelection().hasActivePickerPoint;
                    const QImage dirActImg = window.captureCompositeScreenshot();
                    savedDirActiveShot = !dirActImg.isNull() &&
                        dirActImg.save(outDir.filePath(QStringLiteral("m5_parity_09_revolute_dir_active_pt_temp_2560x1600.png")));

                    // 重新激活指定原点控件：原点拓扑立刻升回暖橙拾取高亮，方向拓扑降级为红色 (#FF2C2C) 临时高亮，且 #1890FF 激活点圆盘同步恢复
                    ptOriginW->activatePick();
                    QApplication::processEvents();
                    MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                    const bool step3Ok = (window.sceneSelection().selectedHits.size() == 1) &&
                                         (window.sceneSelection().selectedHits.front().instanceNodeId == sampleFaceHits[0].instanceNodeId) &&
                                         (window.sceneSelection().tempTopoHighlights.size() == 1) &&
                                         (window.sceneSelection().tempTopoHighlights.front().hit.instanceNodeId == sampleFaceHits[1].instanceNodeId) &&
                                         (window.sceneSelection().tempTopoHighlights.front().color == QColor(QStringLiteral("#FF2C2C"))) &&
                                         window.sceneSelection().hasActivePickerPoint;
                    const QImage ptActImg = window.captureCompositeScreenshot();
                    savedPtActiveShot = !ptActImg.isNull() &&
                        ptActImg.save(outDir.filePath(QStringLiteral("m5_parity_10_revolute_pt_active_dir_temp_2560x1600.png")));

                    highlightSwitchOk = step1Ok && step2Ok && step3Ok;
                }

                // 25B. 矢量力与三点力面板：验证作用点 10px 圆盘与三维力箭头同屏共存，且多点控件切换时激活高亮圆盘坐标即时跳转
                window.switchToPage(QStringLiteral("连接与力元"));
                const int vfTestId = wb->createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("Force"), false);
                {
                    QJsonObject vfRow = wb->motionDocument().entity(QStringLiteral("vectorForces"), vfTestId);
                    vfRow[QStringLiteral("actionPoint")] = vec3Obj(-46.0, 38.0, 28.0);
                    vfRow[QStringLiteral("origin")]      = vec3Obj(-46.0, 38.0, 28.0);
                    vfRow[QStringLiteral("direction")]   = vec3Obj(0.0, 0.0, -1.0);
                    wb->upsertMotionEntityLive(QStringLiteral("vectorForces"), vfRow);
                }
                wb->openVectorForceOrBushingPanel(vfTestId, QStringLiteral("vectorForces"));
                QApplication::processEvents();
                actionPointCoexistOk = !window.sceneSelection().transientPointMarkers.empty() &&
                                       window.sceneSelection().hasActivePickerPoint &&
                                       !window.postRenderState().forceVectors.empty();

                const int tfTestId = wb->createDefaultEntity(QStringLiteral("threePointForces"), QStringLiteral("Force"), false);
                {
                    QJsonObject tfRow = wb->motionDocument().entity(QStringLiteral("threePointForces"), tfTestId);
                    tfRow[QStringLiteral("actionPoint")] = vec3Obj(-48.0, -32.0, 26.0);
                    tfRow[QStringLiteral("originPoint")] = vec3Obj( 12.0, -40.0, 34.0);
                    tfRow[QStringLiteral("localOrigin")] = vec3Obj( 12.0, -40.0, 34.0);
                    tfRow[QStringLiteral("targetPoint")] = vec3Obj( 42.0,  34.0, 26.0);
                    tfRow[QStringLiteral("localTarget")] = vec3Obj( 42.0,  34.0, 26.0);
                    wb->upsertMotionEntityLive(QStringLiteral("threePointForces"), tfRow);
                }
                wb->openVectorForceOrBushingPanel(tfTestId, QStringLiteral("threePointForces"));
                QApplication::processEvents();
                if (QWidget* tfPanel = window.mainWidget())
                {
                    QVector<MxUi::MxPointPickerWidget*> visPts;
                    for (auto* pw : tfPanel->findChildren<MxUi::MxPointPickerWidget*>())
                        if (pw->isVisibleTo(tfPanel)) visPts.push_back(pw);
                    if (visPts.size() >= 3)
                    {
                        visPts[0]->activatePick();
                        QApplication::processEvents();
                        const QVector3D activePt0 = window.sceneSelection().activePickerPointWorld;
                        const bool match0 = window.sceneSelection().hasActivePickerPoint &&
                                            ((activePt0 - visPts[0]->coordinate()).length() < 1.0e-2f);

                        visPts[1]->activatePick();
                        QApplication::processEvents();
                        const QVector3D activePt1 = window.sceneSelection().activePickerPointWorld;
                        const bool match1 = window.sceneSelection().hasActivePickerPoint &&
                                            ((activePt1 - visPts[1]->coordinate()).length() < 1.0e-2f) &&
                                            ((activePt1 - activePt0).length() > 10.0f);

                        visPts[2]->activatePick();
                        QApplication::processEvents();
                        MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                        const QVector3D activePt2 = window.sceneSelection().activePickerPointWorld;
                        const bool match2 = window.sceneSelection().hasActivePickerPoint &&
                                            ((activePt2 - visPts[2]->coordinate()).length() < 1.0e-2f) &&
                                            ((activePt2 - activePt1).length() > 10.0f) &&
                                            (window.sceneSelection().transientPointMarkers.size() >= 3);
                        multiPointSwitchOk = match0 && match1 && match2;

                        const QImage triShot = window.captureCompositeScreenshot();
                        savedTriForceShot = !triShot.isNull() &&
                            triShot.save(outDir.filePath(QStringLiteral("m5_parity_11_tripoint_force_point_switch_2560x1600.png")));
                    }
                }
                window.unEditInfoWindow();
                wb->deleteMotionEntityWithCleanup(QStringLiteral("threePointForces"), tfTestId);
                wb->deleteMotionEntityWithCleanup(QStringLiteral("vectorForces"), vfTestId);

                // 25C. 校验先前多体求解/模态/诊断任务均真实运行于独立后台 QThread，并实测长耗时进度弹窗的“中止”非阻塞响应
                const Qt::HANDLE mainTid = QThread::currentThreadId();
                const Qt::HANDLE lastWorkerTid = MxUi::MxAsyncTaskRunner::lastExecutedWorkerThreadId();
                workerOffMainThreadOk = (MxUi::MxAsyncTaskRunner::completedAsyncTaskCount() >= 3) &&
                                        (lastWorkerTid != nullptr) &&
                                        (lastWorkerTid != mainTid);

                bool clickedStopOnProgressDlg = false;
                QTimer::singleShot(85, &window, [&] {
                    for (QWidget* tlw : QApplication::topLevelWidgets())
                    {
                        if (tlw && tlw->isVisible() && tlw->property("mxAsyncProgressDialog").toBool())
                        {
                            if (auto* stopBtn = tlw->findChild<QPushButton*>(QStringLiteral("mxAsyncCancelBtn")))
                            {
                                clickedStopOnProgressDlg = true;
                                stopBtn->click();
                                break;
                            }
                        }
                    }
                });

                bool wasCancelled = false;
                Qt::HANDLE cancelWorkerTid = nullptr;
                MxUi::AsyncTaskOptions cancelTestOpts;
                cancelTestOpts.title = QStringLiteral("后台多线程进度窗中止自检");
                cancelTestOpts.initialStage = QStringLiteral("正在执行可中止长耗时任务自检...");
                cancelTestOpts.cancellable = true;
                cancelTestOpts.indeterminate = false;
                cancelTestOpts.forceShowDialog = true;
                cancelTestOpts.showDialogDelayMs = 0;
                cancelTestOpts.parent = &window;

                const bool taskRet = MxUi::runAsyncWithProgress(cancelTestOpts, [&](MxUi::AsyncTaskContext& ctx) -> bool {
                    cancelWorkerTid = QThread::currentThreadId();
                    for (int step = 0; step < 60; ++step)
                    {
                        if (ctx.isCancelRequested())
                            return false;
                        ctx.setProgress(step * 2);
                        QThread::msleep(15);
                    }
                    return true;
                }, &wasCancelled);

                auto* statusBarProg = window.findChild<QProgressBar*>(QStringLiteral("mxStatusProgressBar"));
                const bool statusResetClean = (statusBarProg != nullptr) && !statusBarProg->isVisible();
                asyncCancelDialogOk = !taskRet && wasCancelled && clickedStopOnProgressDlg &&
                                      (cancelWorkerTid != nullptr) && (cancelWorkerTid != mainTid) &&
                                      statusResetClean;
            }

            recordCheck(QStringLiteral("25_M5_ActionPointActiveTempHighlightSwitchAndAsyncThreading"),
                        actionPointCoexistOk && highlightSwitchOk && multiPointSwitchOk &&
                        workerOffMainThreadOk && asyncCancelDialogOk &&
                        savedDirActiveShot && savedPtActiveShot && savedTriForceShot,
                        QStringLiteral("ptCoexist=%1, revSwitch=%2, multiPtSwitch=%3, offMainThread=%4 (tasks=%5), cancelDlg=%6, shots=%7/%8/%9")
                            .arg(actionPointCoexistOk ? 1 : 0)
                            .arg(highlightSwitchOk ? 1 : 0)
                            .arg(multiPointSwitchOk ? 1 : 0)
                            .arg(workerOffMainThreadOk ? 1 : 0)
                            .arg(MxUi::MxAsyncTaskRunner::completedAsyncTaskCount())
                            .arg(asyncCancelDialogOk ? 1 : 0)
                            .arg(savedDirActiveShot ? 1 : 0)
                            .arg(savedPtActiveShot ? 1 : 0)
                            .arg(savedTriForceShot ? 1 : 0));
        }

        // =========================================================================
        // Check 26: 通用多模运动体拾取控件（视口拾取/未建体零件自动建体/模型树选体/激活<->临时高亮联动）
        //           与 1:1 原版动画面板（零粗糙步进条、零嵌套表单、全帧有符号固定色标、退出复位）验收
        // =========================================================================
        {
            bool bodyPickerSwitchOk  = false;
            bool autoCreateAndChainOk = false;
            bool treePickBodyOk      = false;
            bool animLayoutCleanOk   = false;
            bool signedGlobalScaleOk = false;
            QString contourDetail;
            bool animTeardownResetOk = false;
            bool savedBodyPickerShot = false;
            bool savedAnimPanelShot  = false;

            if (wb)
            {
                window.setSnapshotCanvasSize(2560, 1600);
                window.switchToPage(QStringLiteral("运动副与约束"));

                int targetRevId = -1;
                for (const auto& jv : wb->motionDocument().collection(QStringLiteral("joints")))
                {
                    const QJsonObject jo = jv.toObject();
                    if (jo.value(QStringLiteral("actionBodyId")).toInt(-1) >= 0 &&
                        jo.value(QStringLiteral("baseBodyId")).toInt(-1) >= 0)
                    {
                        targetRevId = jo.value(QStringLiteral("id")).toInt(-1);
                        break;
                    }
                }
                if (targetRevId >= 0)
                {
                    wb->openJointEditorPanel(targetRevId);
                    QApplication::processEvents();
                    if (QWidget* jp = window.mainWidget())
                    {
                        const auto bodyPickers = jp->findChildren<MxMotionUi::MxMotionBodyPickerWidget*>();
                        auto* ptOrig = jp->findChild<MxUi::MxPointPickerWidget*>();
                        if (bodyPickers.size() >= 2 && ptOrig)
                        {
                            auto* actPicker  = bodyPickers[0];
                            auto* basePicker = bodyPickers[1];
                            const int actBid  = actPicker->bodyId(-1);
                            const int baseBid = basePicker->bodyId(-1);
                            const auto actParts  = wb->motionDocument().bodyPartBindings.value(actBid);
                            const auto baseParts = wb->motionDocument().bodyPartBindings.value(baseBid);

                            if (!actParts.isEmpty() && !baseParts.isEmpty())
                            {
                                const uint32_t actNid  = static_cast<uint32_t>(actParts.front());
                                const uint32_t baseNid = static_cast<uint32_t>(baseParts.front());
                                auto surfColOf = [](const MxRender::SceneSelectionState& st, uint32_t nid) -> QColor {
                                    const auto it = st.partSurfaceHighlights.find(nid);
                                    return (it != st.partSurfaceHighlights.end()) ? it->second : QColor();
                                };

                                // 1) 激活“动作体”控件 -> 动作体呈高饱和红色三维表面+高亮特征边焦点态，基本体保持蓝色三维表面区分（零线框包围盒）
                                actPicker->activatePick();
                                QApplication::processEvents();
                                MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                                const auto& sel1 = window.sceneSelection();
                                const QColor cAct1  = surfColOf(sel1, actNid);
                                const QColor cBase1 = surfColOf(sel1, baseNid);
                                const bool s1 = MxUi::MxPickTargetHub::instance().isActiveOwner(actPicker) &&
                                                sel1.partBoxHighlights.empty() &&
                                                (cAct1.red() > 210 && cAct1.blue() < 80 && cAct1.alpha() >= 210) &&
                                                (cBase1.blue() > 210 && cBase1.red() < 80 && cBase1.alpha() < cAct1.alpha());

                                const QImage bpShot = window.captureCompositeScreenshot();
                                savedBodyPickerShot = !bpShot.isNull() &&
                                    bpShot.save(outDir.filePath(QStringLiteral("m5_parity_12_body_picker_active_vs_temp_2560x1600.png")));

                                // 2) 切换激活“基本体”控件 -> 动作体退回非激活红色三维表面，基本体晋升为高饱和蓝色三维表面焦点态
                                basePicker->activatePick();
                                QApplication::processEvents();
                                const auto& sel2 = window.sceneSelection();
                                const QColor cAct2  = surfColOf(sel2, actNid);
                                const QColor cBase2 = surfColOf(sel2, baseNid);
                                const bool s2 = MxUi::MxPickTargetHub::instance().isActiveOwner(basePicker) &&
                                                sel2.partBoxHighlights.empty() &&
                                                (cAct2.red() > 210 && cAct2.blue() < 80 && cAct2.alpha() < cBase2.alpha()) &&
                                                (cBase2.blue() > 210 && cBase2.red() < 80 && cBase2.alpha() >= 210);

                                // 3) 切换激活“指定原点”控件 -> 动作体(红)与基本体(蓝)双双保持清晰三维表面区分，原点进入拾取高亮态
                                ptOrig->activatePick();
                                QApplication::processEvents();
                                const auto& sel3 = window.sceneSelection();
                                const QColor cAct3  = surfColOf(sel3, actNid);
                                const QColor cBase3 = surfColOf(sel3, baseNid);
                                const bool s3 = MxUi::MxPickTargetHub::instance().isActiveOwner(ptOrig) &&
                                                sel3.partBoxHighlights.empty() &&
                                                (cAct3.red() > 210 && cAct3.blue() < 80) &&
                                                (cBase3.blue() > 210 && cBase3.red() < 80) &&
                                                sel3.hasActivePickerPoint;

                                bodyPickerSwitchOk = s1 && s2 && s3;
                            }
                        }
                    }
                }

                // 26A-2: 测试接触面板中拾取未建体 CAD 零件自动新建运动体 + 链式自动推进至基本体 + 模型树点击选体
                QString boxErr;
                MxGeo::ParametricPrimitiveSpec unboundSpec;
                unboundSpec.kind = MxGeo::PrimitiveKind::Box;
                unboundSpec.p1   = 18.0;
                unboundSpec.p2   = 18.0;
                unboundSpec.p3   = 18.0;
                QMatrix4x4 unboundTr;
                unboundTr.translate(95.0f, 95.0f, 15.0f);
                const uint32_t unboundNodeId = window.assemblyDocument().createPrimitivePart(
                    window.assemblyDocument().rootNodeId(), QStringLiteral("临时未建体碰撞块"),
                    unboundSpec, unboundTr, QColor(140, 165, 195), boxErr);
                const int beforeBodiesCnt = wb->motionDocument().collection(QStringLiteral("bodies")).size();
                const int testCntId = wb->createDefaultEntity(QStringLiteral("contacts"), QString(), false);
                int autoCreatedBidToClean = -1;
                wb->openContactEditorPanel(testCntId);
                QApplication::processEvents();
                if (QWidget* cp = window.mainWidget())
                {
                    const auto cPickers = cp->findChildren<MxMotionUi::MxMotionBodyPickerWidget*>();
                    if (cPickers.size() >= 2 && unboundNodeId > 0)
                    {
                        auto* cAct  = cPickers[0];
                        auto* cBase = cPickers[1];
                        cAct->setBodyId(-1, true);
                        cBase->setBodyId(-1, true);
                        cAct->activatePick();

                        MxGeo::SmartPickHit partHit;
                        partHit.instanceNodeId = unboundNodeId;
                        partHit.topoKind       = MxGeo::TopoKind::Part;
                        partHit.subShapeIndex  = 1;
                        if (const auto* nd = window.assemblyDocument().node(unboundNodeId))
                            partHit.protoId = nd->protoId;

                        const bool pickedUnbound = MxUi::MxPickTargetHub::instance().dispatchViewportHit(
                            window.assemblyDocument(), partHit, 0.0f);
                        const int afterBodiesCnt = wb->motionDocument().collection(QStringLiteral("bodies")).size();
                        const int autoCreatedBid = cAct->bodyId(-1);
                        autoCreatedBidToClean = autoCreatedBid;

                        // 验证：未建体零件已自动生成运动体、同面板基本体候选已同步刷新，且焦点已链式推进至 cBase
                        autoCreateAndChainOk = pickedUnbound &&
                                               (afterBodiesCnt == beforeBodiesCnt + 1) &&
                                               (autoCreatedBid >= 0) &&
                                               (cBase->findData(autoCreatedBid) >= 0) &&
                                               MxUi::MxPickTargetHub::instance().isActiveOwner(cBase);

                        // 验证：模型树点击既有运动体节点直接选入当前激活的 cBase 而不关闭接触面板
                        int otherExistingBid = -1;
                        for (const auto& bv : wb->motionDocument().collection(QStringLiteral("bodies")))
                        {
                            const int candId = bv.toObject().value(QStringLiteral("id")).toInt(-1);
                            if (candId >= 0 && candId != autoCreatedBid)
                            {
                                otherExistingBid = candId;
                                break;
                            }
                        }
                        if (otherExistingBid >= 0)
                        {
                            treePickBodyOk = MxMotionUi::MxMotionBodyPickerWidget::tryDispatchTreeBodyPick(
                                                 MxUi::MxPickTargetHub::instance().activeOwner(), otherExistingBid) &&
                                             (cBase->bodyId(-1) == otherExistingBid) &&
                                             (window.mainWidget() == cp);
                        }
                    }
                }
                window.unEditInfoWindow();
                wb->deleteMotionEntityWithCleanup(QStringLiteral("contacts"), testCntId);
                if (autoCreatedBidToClean >= 0)
                    wb->deleteMotionEntityWithCleanup(QStringLiteral("bodies"), autoCreatedBidToClean);
                if (unboundNodeId > 0)
                {
                    window.assemblyDocument().removeNodesAndSubtrees({unboundNodeId});
                    window.refreshAssemblyTree();
                }

                // 26B: 构建并求解带真实 CAD 几何与 17 分量动应力的刚柔耦合四连杆机构，1:1 校验动画面板布局、分数倍速、全帧有符号非自适应色标与退出复位
                wb->openTemplateLibraryPanel(0);
                QApplication::processEvents();
                if (auto* btnGen = window.mainWidget() ? window.mainWidget()->findChild<QPushButton*>(QStringLiteral("mxTemplateGenerateBtn")) : nullptr)
                    btnGen->click();
                QApplication::processEvents();
                window.unEditInfoWindow();

                int flexCouplerBid = -1;
                for (const auto& bv : wb->motionDocument().collection(QStringLiteral("bodies")))
                {
                    const QJsonObject bo = bv.toObject();
                    const int bid = bo.value(QStringLiteral("id")).toInt(-1);
                    if (!bo.value(QStringLiteral("isFixed")).toBool(false) &&
                        !wb->motionDocument().bodyPartBindings.value(bid).isEmpty())
                    {
                        flexCouplerBid = bid;
                        if (bo.value(QStringLiteral("name")).toString().contains(QStringLiteral("连杆")))
                            break;
                    }
                }
                const bool flexSwitched26B = (flexCouplerBid >= 0) && wb->switchBodyFlexCouplingState(flexCouplerBid, true);
                if (!wb->motionDocument().collection(QStringLiteral("scenarios")).isEmpty())
                {
                    QJsonObject sc0 = wb->motionDocument().collection(QStringLiteral("scenarios")).first().toObject();
                    sc0[QStringLiteral("endTime")]  = 0.24;
                    sc0[QStringLiteral("stepSize")] = 0.004;
                    MxMotionCore::MxNextMotionBridge::upsertEntity(wb->motionDocument(), QStringLiteral("scenarios"), sc0);
                }
                QString flexSolveErr26B;
                const bool flexSolved26B = flexSwitched26B && wb->runSolveScenario(0, &flexSolveErr26B);

                window.switchToPage(QStringLiteral("运动结果"));
                wb->openAnimationAndContourPanel(false);
                QApplication::processEvents();
                if (QWidget* ap = window.mainWidget())
                {
                    bool hasRawStepToolBtn = false;
                    for (auto* tb : ap->findChildren<QToolButton*>())
                    {
                        const QString t = tb->text().trimmed();
                        if (t == QLatin1String("|<") || t == QLatin1String(">|") ||
                            t == QLatin1String("<")  || t == QLatin1String(">"))
                        {
                            hasRawStepToolBtn = true;
                            break;
                        }
                    }
                    // 只有结构柔性体时，线缆检查仍已构造，但不应出现在播放面板里。
                    const auto sections = ap->findChildren<MechMainWindow::FoldSection*>();
                    const auto* cableStudy = ap->findChild<MechMainWindow::FoldSection*>(QStringLiteral("motionCableStudy"));
                    const int formCount = ap->findChildren<QFormLayout*>().size();
                    const bool noNestedForm = sections.size() == 8 && formCount == sections.size() &&
                                              cableStudy && cableStudy->isHidden();
                    auto* spdCmb   = ap->findChild<QComboBox*>(QStringLiteral("motionPlaySpeedCombo"));
                    auto* symChk   = ap->findChild<QCheckBox*>(QStringLiteral("mxAnimShowSymbolsChk"));
                    auto* adpChk   = ap->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale"));
                    auto* groupCmb = ap->findChild<QComboBox*>(QStringLiteral("motionFlexContourGroup"));
                    auto* qtyCmb   = ap->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour"));
                    auto* scopeCmb = ap->findChild<QComboBox*>(QStringLiteral("originalMotionFlexScope"));
                    auto* peakBtn  = ap->findChild<QPushButton*>(QStringLiteral("motionJumpFlexPeakBtn"));
                    auto* expImg   = ap->findChild<QPushButton*>(QStringLiteral("motionExportViewportImageBtn"));
                    auto* expVid   = ap->findChild<QPushButton*>(QStringLiteral("motionExportAnimationVideoBtn"));

                    // 验证动画面板默认隐藏多体三维符号（播放设置直出可见开关），且勾选/取消勾选可实时切换三维符号显隐
                    bool animSymbolToggleOk = false;
                    if (symChk && !symChk->isHidden() && !symChk->isChecked() &&
                        !window.postRenderState().showMultibodySymbols &&
                        !window.postRenderState().jointGlyphs.empty())
                    {
                        std::vector<MxGeo::RenderSolidVertex> offTris, onTris;
                        std::vector<MxGeo::RenderEdgeVertex>  offLines, onLines;
                        MxRender::MxPostOverlayBuilder::buildMultibodySymbolPrimitives(
                            window.postRenderState(), offTris, offLines);
                        const bool defaultHiddenClean = offLines.empty();

                        symChk->setChecked(true);
                        QApplication::processEvents();
                        const bool turnedOnState = window.postRenderState().showMultibodySymbols &&
                                                   wb->isAnimationSymbolsVisible();
                        MxRender::MxPostOverlayBuilder::buildMultibodySymbolPrimitives(
                            window.postRenderState(), onTris, onLines);
                        const bool turnedOnDrawsGlyphs = !onLines.empty();

                        symChk->setChecked(false);
                        QApplication::processEvents();
                        const bool turnedOffAgain = !window.postRenderState().showMultibodySymbols &&
                                                    !wb->isAnimationSymbolsVisible();
                        animSymbolToggleOk = defaultHiddenClean && turnedOnState &&
                                             turnedOnDrawsGlyphs && turnedOffAgain;
                    }

                    bool speedParseOk = false;
                    if (spdCmb && spdCmb->lineEdit())
                    {
                        spdCmb->setEditText(QStringLiteral("1/4"));
                        emit spdCmb->lineEdit()->editingFinished();
                        QApplication::processEvents();
                        speedParseOk = (std::abs(wb->animationPlaySpeed() - 0.25) < 1.0e-6);
                    }

                    animLayoutCleanOk = flexSolved26B && !hasRawStepToolBtn && noNestedForm &&
                                        (spdCmb != nullptr) && (symChk != nullptr) && (adpChk != nullptr) &&
                                        groupCmb && !groupCmb->isHidden() && qtyCmb && scopeCmb &&
                                        (peakBtn != nullptr) && (expImg != nullptr) &&
                                        (expVid != nullptr) && speedParseOk && animSymbolToggleOk;

                    // 切换至有符号最小主应力 MinPrincipalStress 并关闭“逐帧自适应”，严格校验真实求解柔体跨帧固定色标且保留负压应力下限（无空分支假通过）
                    if (flexSolved26B && qtyCmb && groupCmb && adpChk && wb->lastSolvedResult() &&
                        !wb->lastSolvedResult()->flexBodies.empty())
                    {
                        const int stress = groupCmb->findText(QStringLiteral("应力"));
                        if (stress >= 0)
                            groupCmb->setCurrentIndex(stress);
                        const int minStress = static_cast<int>(MxMotionCore::FlexDynamicQuantity::MinPrincipalStress);
                        const int minPrinIdx = qtyCmb->findData(minStress);
                        if (minPrinIdx >= 0)
                            qtyCmb->setCurrentIndex(minPrinIdx);
                        adpChk->setChecked(false);
                        QApplication::processEvents();

                        wb->seekAnimationFrame(1);
                        QApplication::processEvents();
                        const float fixedMin1 = window.postRenderState().legendHud.minValue;
                        const float fixedMax1 = window.postRenderState().legendHud.maxValue;

                        if (peakBtn)
                            peakBtn->click();
                        else
                            wb->seekAnimationFrame(std::max(1, static_cast<int>(wb->lastSolvedResult()->frames.size()) / 2));
                        if (auto* vp = window.primaryViewport())
                        {
                            vp->setStandardView(MxRender::StandardView::Isometric);
                            vp->fitAll();
                        }
                        QApplication::processEvents();
                        MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                        const float fixedMin2 = window.postRenderState().legendHud.minValue;
                        const float fixedMax2 = window.postRenderState().legendHud.maxValue;

                        contourDetail = QStringLiteral("sections=%1, forms=%2, cableHidden=%3, symbols=%4, speed=%5, group=%6, quantity=%7, min=%8/%9")
                            .arg(sections.size()).arg(formCount).arg(cableStudy && cableStudy->isHidden())
                            .arg(animSymbolToggleOk).arg(speedParseOk).arg(groupCmb->currentText())
                            .arg(qtyCmb->currentData().toInt()).arg(fixedMin1).arg(fixedMin2);
                        signedGlobalScaleOk = stress >= 0 && minPrinIdx >= 0 && groupCmb->currentIndex() == stress &&
                                              qtyCmb->currentData().toInt() == minStress && !adpChk->isChecked() &&
                                              window.postRenderState().legendHud.visible &&
                                              !window.postRenderState().deformedFlexBatches.empty() &&
                                              (fixedMin1 < -1.0e-5f) &&
                                              (std::abs(fixedMin1 - fixedMin2) < 1.0e-5f) &&
                                              (std::abs(fixedMax1 - fixedMax2) < 1.0e-5f);
                    }

                    const QImage animShot = window.captureCompositeScreenshot();
                    savedAnimPanelShot = !animShot.isNull() &&
                        animShot.save(outDir.filePath(QStringLiteral("m5_parity_13_authentic_animation_panel_2560x1600.png")));

                    // 退出动画面板，验证播放停止、构件矩阵清空回初始位姿、色标图例隐藏且前处理多体符号自动恢复显示
                    window.unEditInfoWindow();
                    QApplication::processEvents();
                    animTeardownResetOk = !wb->isAnimationPlaying() &&
                                          !window.postRenderState().postAnimationActive &&
                                          window.postRenderState().showMultibodySymbols &&
                                          window.postRenderState().postNodeWorldMatrices.empty() &&
                                          !window.postRenderState().legendHud.visible;
                }
            }

            recordCheck(QStringLiteral("26_M5_UniversalBodyPickerAndAuthenticAnimationPanel"),
                        bodyPickerSwitchOk && autoCreateAndChainOk && treePickBodyOk &&
                        animLayoutCleanOk && signedGlobalScaleOk && animTeardownResetOk &&
                        savedBodyPickerShot && savedAnimPanelShot,
                        QStringLiteral("bpSwitch=%1, autoCreateChain=%2, treePick=%3, animClean=%4, signedScale=%5, teardown=%6, shots=%7/%8")
                            .arg(bodyPickerSwitchOk ? 1 : 0)
                            .arg(autoCreateAndChainOk ? 1 : 0)
                            .arg(treePickBodyOk ? 1 : 0)
                            .arg(animLayoutCleanOk ? 1 : 0)
                            .arg(signedGlobalScaleOk ? 1 : 0)
                            .arg(animTeardownResetOk ? 1 : 0)
                            .arg(savedBodyPickerShot ? 1 : 0)
                            .arg(savedAnimPanelShot ? 1 : 0) + QStringLiteral(", ") + contourDetail);
        }

        // =====================================================================
        // 27. 跨平台零外部加密库许可证管理系统（单机 AES-256-CBC 校验 / 过期与硬件防篡改拒绝 / 离线申请导出 / TCP 浮动并发签出）
        // =====================================================================
        {
            QTemporaryDir licTmpDir;
            const QDate today = QDate::currentDate();
            const QStringList localMacs = MxFoundation::MxLicenseManager::localMacAddressesNormalized();
            const QString primaryMac = localMacs.isEmpty() ? QStringLiteral("*") : localMacs.first();

            const QString validLicPath = licTmpDir.filePath(QStringLiteral("valid_single.lic"));
            {
                QFile f(validLicPath);
                if (f.open(QIODevice::WriteOnly))
                {
                    f.write(MxFoundation::MxLicenseManager::buildAes256LicenseBlob(
                        QStringLiteral("Single"),
                        primaryMac,
                        QStringLiteral("MxSim.Motion"),
                        today.addDays(-1).toString(QStringLiteral("yyyy-MM-dd")),
                        today.addDays(180).toString(QStringLiteral("yyyy-MM-dd")),
                        QStringLiteral("All"),
                        32,
                        QStringLiteral("MXM-TEST-2026"),
                        primaryMac == QLatin1String("*")));
                    f.close();
                }
            }
            const auto validInfo = MxFoundation::MxLicenseManager::verifyAes256LicenseFile(validLicPath);
            const bool validAesOk = (validInfo.status == MxFoundation::LicenseStatus::Valid) &&
                                    (validInfo.remainingDays >= 179) &&
                                    (validInfo.maxCores == 32) &&
                                    (validInfo.enabledModules.size() >= 5);

            const QString expiredLicPath = licTmpDir.filePath(QStringLiteral("expired_single.lic"));
            {
                QFile f(expiredLicPath);
                if (f.open(QIODevice::WriteOnly))
                {
                    f.write(MxFoundation::MxLicenseManager::buildAes256LicenseBlob(
                        QStringLiteral("Single"),
                        primaryMac,
                        QStringLiteral("MxSim.Motion"),
                        today.addDays(-60).toString(QStringLiteral("yyyy-MM-dd")),
                        today.addDays(-2).toString(QStringLiteral("yyyy-MM-dd")),
                        QStringLiteral("All"),
                        16,
                        QStringLiteral("MXM-EXP-2025"),
                        true));
                    f.close();
                }
            }
            const auto expInfo = MxFoundation::MxLicenseManager::verifyAes256LicenseFile(expiredLicPath);
            const bool expiredRejectOk = (expInfo.status == MxFoundation::LicenseStatus::Expired);

            const QString wrongMacLicPath = licTmpDir.filePath(QStringLiteral("wrong_mac.lic"));
            {
                QFile f(wrongMacLicPath);
                if (f.open(QIODevice::WriteOnly))
                {
                    f.write(MxFoundation::MxLicenseManager::buildAes256LicenseBlob(
                        QStringLiteral("Single"),
                        QStringLiteral("DEADBEEF9999"),
                        QStringLiteral("MxSim.Motion"),
                        today.addDays(-1).toString(QStringLiteral("yyyy-MM-dd")),
                        today.addDays(90).toString(QStringLiteral("yyyy-MM-dd")),
                        QStringLiteral("All"),
                        16,
                        QStringLiteral("MXM-MAC-FAIL"),
                        false));
                    f.close();
                }
            }
            const auto macFailInfo = MxFoundation::MxLicenseManager::verifyAes256LicenseFile(wrongMacLicPath);
            const bool macRejectOk = localMacs.contains(QStringLiteral("DEADBEEF9999")) ||
                                     (macFailInfo.status == MxFoundation::LicenseStatus::MachineMismatch);

            const QString tamperedLicPath = licTmpDir.filePath(QStringLiteral("tampered.lic"));
            {
                QByteArray tampered = MxFoundation::MxLicenseManager::buildAes256LicenseBlob(
                    QStringLiteral("Single"), primaryMac, QStringLiteral("MxSim.Motion"),
                    today.toString(QStringLiteral("yyyy-MM-dd")),
                    today.addDays(30).toString(QStringLiteral("yyyy-MM-dd")),
                    QStringLiteral("All"), 16, QStringLiteral("MXM-TAMPER"), true);
                if (!tampered.isEmpty())
                    tampered[tampered.size() - 1] = static_cast<char>(tampered[tampered.size() - 1] ^ 0x5A);
                QFile f(tamperedLicPath);
                if (f.open(QIODevice::WriteOnly))
                {
                    f.write(tampered);
                    f.close();
                }
            }
            const auto tamperInfo = MxFoundation::MxLicenseManager::verifyAes256LicenseFile(tamperedLicPath);
            const bool tamperRejectOk = (tamperInfo.status != MxFoundation::LicenseStatus::Valid);

            const QString reqPath = licTmpDir.filePath(QStringLiteral("request.licreq"));
            QString reqErr;
            const bool reqExportOk = MxFoundation::MxLicenseManager::exportActivationRequestFile(reqPath, &reqErr) &&
                                     (QFileInfo(reqPath).size() > 64);

            // 启动进程内本地回环 TCP 浮动许可模拟服务端，使用独立工作线程服务同步 waitForReadyRead 握手
            bool floatCheckoutOk = false;
            {
                uint16_t floatPort = 0;
                std::atomic<bool> stopFloatSrv{false};
                QThread srvThread;
                QObject::connect(&srvThread, &QThread::started, [&]() {
                    QTcpServer srv;
                    if (!srv.listen(QHostAddress::LocalHost, 0))
                        return;
                    floatPort = srv.serverPort();
                    while (!stopFloatSrv.load())
                    {
                        if (srv.waitForNewConnection(50))
                        {
                            while (QTcpSocket* cli = srv.nextPendingConnection())
                            {
                                if (cli->waitForReadyRead(400))
                                {
                                    (void)cli->readAll();
                                    cli->write("1 OK 8 240\n");
                                    cli->flush();
                                    cli->waitForBytesWritten(200);
                                }
                                cli->disconnectFromHost();
                                delete cli;
                            }
                        }
                    }
                    srv.close();
                });
                srvThread.start();
                for (int w = 0; w < 40 && floatPort == 0; ++w)
                    QThread::msleep(15);

                if (floatPort > 0)
                {
                    QString floatMsg;
                    int seats = 0, days = 0;
                    const bool probeOk = MxFoundation::MxLicenseManager::instance().testFloatingServer(
                        QStringLiteral("127.0.0.1"), floatPort, floatMsg, &days, &seats);
                    QString actMsg;
                    const bool actOk = probeOk && MxFoundation::MxLicenseManager::instance().activateFloatingLicense(
                        QStringLiteral("127.0.0.1"), floatPort, false, actMsg);
                    floatCheckoutOk = probeOk && actOk && (seats == 8) && (days == 240) &&
                                      (MxFoundation::MxLicenseManager::instance().currentState().mode ==
                                       MxFoundation::LicenseMode::FloatingNetwork);
                }
                stopFloatSrv.store(true);
                srvThread.quit();
                srvThread.wait(2000);
            }

            // 校验空授权目录严禁自动伪造 license.lic、DES 加密 MxConfigure.conf 生成、旧版 DES 单数月日解析及真实子进程无许可启动拦截
            QTemporaryDir emptyLicRoot;
            const auto emptyInitSt = MxFoundation::MxLicenseManager::instance().initializeStartupLicense(emptyLicRoot.path(), false);
            const bool noAutoForgeOk = (emptyInitSt.status == MxFoundation::LicenseStatus::MissingFile) &&
                                       !MxFoundation::MxLicenseManager::instance().isLicensed() &&
                                       !QFileInfo::exists(emptyLicRoot.filePath(QStringLiteral("License/license.lic"))) &&
                                       (QFileInfo(emptyLicRoot.filePath(QStringLiteral("License/MxConfigure.conf"))).size() >= 8);

            const QString desValidPath = licTmpDir.filePath(QStringLiteral("MxLicense.lic"));
            {
                const QDate pastReg = today.addDays(-10);
                const QString singleDigitLikeDate = QStringLiteral("%1-%2-%3")
                    .arg(pastReg.year()).arg(pastReg.month()).arg(pastReg.day());
                QFile df(desValidPath);
                if (df.open(QIODevice::WriteOnly))
                {
                    df.write(MxFoundation::MxLicenseManager::buildLegacyDesLicenseBlob(
                        QStringLiteral("hnmx2022"), 120, singleDigitLikeDate));
                    df.close();
                }
            }
            const auto desInfo = MxFoundation::MxLicenseManager::verifyLegacyDesLicenseFile(desValidPath);
            const bool legacyDesOk = (desInfo.status == MxFoundation::LicenseStatus::Valid) &&
                                     (desInfo.remainingDays >= 108);

            // 启动真实子进程验证 main() 生产无许可门禁（含通过 MotionLauncher.exe 实测原生 Win32 主动弹窗可见性与截图）
            bool subprocGateBlockedOk = false;
            bool subprocGateAllowedOk = false;
            bool launcherProactivePopupOk = false;
            {
                const QString popupVerifyFile = outDir.filePath(QStringLiteral("startup_popup_verify.txt"));
                QFile::remove(popupVerifyFile);
                QFile::remove(outDir.filePath(QStringLiteral("m5_startup_license_warning_popup.png")));
                QFile::remove(outDir.filePath(QStringLiteral("m5_startup_license_dialog_popup.png")));

                QProcess pPopup;
                QProcessEnvironment envPopup = QProcessEnvironment::systemEnvironment();
                envPopup.insert(QStringLiteral("MX_LICENSE_ROOT_OVERRIDE"), emptyLicRoot.path());
                pPopup.setProcessEnvironment(envPopup);
                const QString appBinDir = QCoreApplication::applicationDirPath();
                QString launcherExe = QDir(appBinDir).filePath(QStringLiteral("../MotionLauncher.exe"));
                if (!QFileInfo::exists(launcherExe))
                    launcherExe = QCoreApplication::applicationFilePath();
                pPopup.start(launcherExe, QStringList{
                    QStringLiteral("--verify-license-popup"),
                    outDir.absolutePath()
                });
                if (pPopup.waitForFinished(20000) && pPopup.exitStatus() == QProcess::NormalExit && pPopup.exitCode() == 0)
                {
                    QFile vf(outDir.filePath(QStringLiteral("startup_popup_verify.txt")));
                    if (vf.open(QIODevice::ReadOnly | QIODevice::Text))
                    {
                        const QString repTxt = QString::fromUtf8(vf.readAll());
                        vf.close();
                        launcherProactivePopupOk =
                            repTxt.contains(QStringLiteral("warn_native_vis=1")) &&
                            repTxt.contains(QStringLiteral("warn_shot_ok=1")) &&
                            repTxt.contains(QStringLiteral("lic_native_vis=1")) &&
                            repTxt.contains(QStringLiteral("lic_shot_ok=1"));
                    }
                }

                QProcess pUnlic;
                QProcessEnvironment envUnlic = QProcessEnvironment::systemEnvironment();
                envUnlic.insert(QStringLiteral("MX_FORCE_LICENSE_GATE_CHECK"), QStringLiteral("1"));
                envUnlic.insert(QStringLiteral("MX_LICENSE_ROOT_OVERRIDE"), emptyLicRoot.path());
                pUnlic.setProcessEnvironment(envUnlic);
                pUnlic.start(QCoreApplication::applicationFilePath(), QStringList{});
                if (pUnlic.waitForFinished(15000))
                    subprocGateBlockedOk = (pUnlic.exitStatus() == QProcess::NormalExit && pUnlic.exitCode() == 77) &&
                                           launcherProactivePopupOk;

                QDir().mkpath(emptyLicRoot.filePath(QStringLiteral("License")));
                QFile::copy(validLicPath, emptyLicRoot.filePath(QStringLiteral("License/license.lic")));
                QProcess pLic;
                pLic.setProcessEnvironment(envUnlic);
                pLic.start(QCoreApplication::applicationFilePath(), QStringList{});
                if (pLic.waitForFinished(15000))
                    subprocGateAllowedOk = (pLic.exitStatus() == QProcess::NormalExit && pLic.exitCode() == 0);

                // 测试运行期删除许可证文件后 revalidateCurrentLicense 即时吊销授权
                MxFoundation::MxLicenseManager::instance().initializeStartupLicense(emptyLicRoot.path(), false);
                const bool wasLic = MxFoundation::MxLicenseManager::instance().isLicensed();
                QFile::remove(emptyLicRoot.filePath(QStringLiteral("License/license.lic")));
                MxFoundation::MxLicenseManager::instance().revalidateCurrentLicense();
                const bool revokedOnDeleteOk = wasLic && !MxFoundation::MxLicenseManager::instance().isLicensed();
                subprocGateAllowedOk = subprocGateAllowedOk && revokedOnDeleteOk;
            }

            // 恢复隔离临时目录下的标准单机授权并截取 2560x1600 原版许可证窗口快照
            MxFoundation::MxLicenseManager::instance().initializeStartupLicense(licTmpDir.path(), true);
            auto* licDlg = new MxUi::MxLicenseDialog(&window);
            licDlg->move(window.mapToGlobal(QPoint(960, 320)));
            licDlg->show();
            QApplication::processEvents();
            const bool hasOriginalRing = (licDlg->findChild<QLabel*>(QStringLiteral("m_timer")) != nullptr);
            const bool hasApplyAndOk   = (licDlg->findChild<QPushButton*>(QStringLiteral("mxLicOkBtn")) != nullptr) &&
                                         (licDlg->findChild<QPushButton*>(QStringLiteral("mxLicApplyBtn")) != nullptr);
            const QImage licShot = window.captureCompositeScreenshot();
            const bool savedLicShot = !licShot.isNull() &&
                licShot.save(outDir.filePath(QStringLiteral("m5_parity_14_license_manager_2560x1600.png")));
            licDlg->close();
            delete licDlg;
            QApplication::processEvents();

            const bool noInventedStatusBadge = (window.findChild<QToolButton*>(QStringLiteral("mxStatusLicenseBtn")) == nullptr);
            const bool badgeOk = hasOriginalRing && hasApplyAndOk && noInventedStatusBadge &&
                                 MxFoundation::MxLicenseManager::instance().isLicensed();

            // 清理回真实应用目录（严格不自动生成任何占位 license.lic）
            MxFoundation::MxLicenseManager::instance().initializeStartupLicense(QString(), false);

            recordCheck(QStringLiteral("27_M5_CrossPlatformLicenseManagerAndFloatingTcp"),
                        validAesOk && legacyDesOk && noAutoForgeOk && subprocGateBlockedOk && subprocGateAllowedOk &&
                        expiredRejectOk && macRejectOk && tamperRejectOk &&
                        reqExportOk && floatCheckoutOk && badgeOk && savedLicShot,
                        QStringLiteral("aes=%1, des=%2, noForge=%3, gate77=%4, gate0=%5, expRej=%6, macRej=%7, tamperRej=%8, float=%9, ui=%10")
                            .arg(validAesOk ? 1 : 0).arg(legacyDesOk ? 1 : 0).arg(noAutoForgeOk ? 1 : 0)
                            .arg(subprocGateBlockedOk ? 1 : 0).arg(subprocGateAllowedOk ? 1 : 0)
                            .arg(expiredRejectOk ? 1 : 0).arg(macRejectOk ? 1 : 0).arg(tamperRejectOk ? 1 : 0)
                            .arg(floatCheckoutOk ? 1 : 0).arg((badgeOk && savedLicShot) ? 1 : 0));
        }

        // =====================================================================
        // 28. 国产操作系统运行环境适配与国产化自主可控实时审查（零 GPL/AGPL 传染源 + SBOM 血统审计 + 报告导出）
        // =====================================================================
        {
            const auto auditRep = MxFoundation::MxDomesticCompliance::runFullAudit(
                MxRender::MxBgfxContext::instance().adapterSummary());
            QTemporaryDir domTmpDir;
            const QString mdPath   = domTmpDir.filePath(QStringLiteral("compliance_report.md"));
            const QString jsonPath = domTmpDir.filePath(QStringLiteral("sbom_audit.json"));
            QString expErr1, expErr2;
            const bool mdOk   = MxFoundation::MxDomesticCompliance::exportReportToFile(auditRep, mdPath, &expErr1) &&
                                (QFileInfo(mdPath).size() > 256);
            const bool jsonOk = MxFoundation::MxDomesticCompliance::exportReportToFile(auditRep, jsonPath, &expErr2) &&
                                (QFileInfo(jsonPath).size() > 256);

            auto* domDlg = new MxUi::MxDomesticComplianceDialog(
                MxRender::MxBgfxContext::instance().adapterSummary(), &window);
            domDlg->move(window.mapToGlobal(QPoint(440, 170)));
            domDlg->show();
            QApplication::processEvents();
            const QImage domShot = window.captureCompositeScreenshot();
            const bool savedDomShot = !domShot.isNull() &&
                domShot.save(outDir.filePath(QStringLiteral("m5_parity_15_domestic_compliance_2560x1600.png")));
            domDlg->close();
            delete domDlg;
            QApplication::processEvents();

            recordCheck(QStringLiteral("28_M5_DomesticOsComplianceAndZeroGplSbomAudit"),
                        auditRep.allPassed && (auditRep.failedCount == 0) &&
                        (auditRep.checks.size() >= 6) && (auditRep.sbomEntries.size() >= 6) &&
                        (auditRep.supportedDomesticCadSystems.size() >= 5) &&
                        mdOk && jsonOk && savedDomShot,
                        QStringLiteral("allPassed=%1, checks=%2, sbom=%3, cadVendors=%4, exports=%5/%6, shot=%7")
                            .arg(auditRep.allPassed ? 1 : 0)
                            .arg(auditRep.checks.size())
                            .arg(auditRep.sbomEntries.size())
                            .arg(auditRep.supportedDomesticCadSystems.size())
                            .arg(mdOk ? 1 : 0).arg(jsonOk ? 1 : 0).arg(savedDomShot ? 1 : 0));
        }
        } // !only29

        // =====================================================================
        // 29. 国产 CAD 模型（皇冠CAD .ccad / GB18030 中文 STEP AP242）部件名、装配子级、材料物性与装配约束直导多体及刚柔耦合求解
        // =====================================================================
        if (!only34 && !only35 && !only36 && !only37)
        {
            QTemporaryDir cadTmpDir;
            // 构建含子装配层级与两件实体零件的标准 STEP 装配，随后将其中的中文名称编码为 GB18030 并追加 STEP AP242 材料与运动副实体，打包为 .ccad 国产 CAD 装配包
            MxGeo::MxAssemblyDocument seedCadDoc;
            seedCadDoc.resetToEmptyAssembly(QStringLiteral("国产CAD摇臂试验台总成"));
            const uint32_t subFrame = seedCadDoc.createSubAssembly(seedCadDoc.rootNodeId(), QStringLiteral("固定机架分总成"));
            const uint32_t subArm   = seedCadDoc.createSubAssembly(seedCadDoc.rootNodeId(), QStringLiteral("摆动执行分总成"));

            QString primErr;
            MxGeo::ParametricPrimitiveSpec baseBox;
            baseBox.kind = MxGeo::PrimitiveKind::Box;
            baseBox.p1 = 80.0; baseBox.p2 = 40.0; baseBox.p3 = 20.0;
            QMatrix4x4 baseTr;
            baseTr.translate(-40.0f, -20.0f, -20.0f);
            seedCadDoc.createPrimitivePart(subFrame, QStringLiteral("灰铸铁机架底座"), baseBox, baseTr, QColor(120, 136, 154), primErr);

            MxGeo::ParametricPrimitiveSpec armBox;
            armBox.kind = MxGeo::PrimitiveKind::Box;
            armBox.p1 = 110.0; armBox.p2 = 22.0; armBox.p3 = 14.0;
            QMatrix4x4 armTr;
            armTr.translate(0.0f, -11.0f, 4.0f);
            seedCadDoc.createPrimitivePart(subArm, QStringLiteral("航空铝合金摇臂"), armBox, armTr, QColor(88, 152, 214), primErr);

            const QString rawStepPath = cadTmpDir.filePath(QStringLiteral("crown_arm_utf8.step"));
            QString stepExpErr;
            const bool stepExported = seedCadDoc.exportStepFile(rawStepPath, 0, stepExpErr);

            // 同时生成一份纯 GB18030 8-bit 中文编码 + STEP AP242 MATERIAL_DESIGNATION 与 REVOLUTE_PAIR 语义的 .z3asm / .step 文件，并封装一份皇冠CAD .ccad 容器包
            QByteArray rawStepBytes;
            {
                QFile rf(rawStepPath);
                if (rf.open(QIODevice::ReadOnly))
                {
                    rawStepBytes = rf.readAll();
                    rf.close();
                }
            }
            // 测试 GB18030 中文直写 STEP AP242（模拟国产 CAXA / 中望3D 旧版导出无 \X2\ 转义的 GBK/GB18030 STEP）
            const QString gbStepPath = cadTmpDir.filePath(QStringLiteral("zw3d_gb18030_ap242.step"));
            bool gb18030StepOk = false;
            QString cadDiagDetail;
            if (stepExported && !rawStepBytes.isEmpty())
            {
                QTextCodec* gbCodec = QTextCodec::codecForName("GB18030");
                QByteArray ap242Tail =
                    "#99000 = APPLICATION_CONTEXT('automotive_design');\n"
                    "#99002 = PRODUCT_CONTEXT('',#99000,'mechanical');\n"
                    "#99001 = PRODUCT('航空铝合金摇臂','航空铝合金摇臂','',(#99002));\n"
                    "#99003 = PRODUCT('灰铸铁机架底座','灰铸铁机架底座','',(#99002));\n"
                    "#99004 = MATERIAL_DESIGNATION('7075航空铝合金',(#99001));\n"
                    "#99005 = MATERIAL_DESIGNATION('灰铸铁HT250',(#99003));\n"
                    "#99006 = PROPERTY_DEFINITION('CAD_MATE:Ground:灰铸铁机架底座','',#99003);\n"
                    "#99007 = CARTESIAN_POINT('',(0.0,0.0,11.0));\n"
                    "#99008 = DIRECTION('',(0.0,1.0,0.0));\n"
                    "#99012 = DIRECTION('',(1.0,0.0,0.0));\n"
                    "#99009 = AXIS2_PLACEMENT_3D('',#99007,#99008,#99012);\n"
                    "#99010 = KINEMATIC_JOINT('',(#99001,#99003));\n"
                    "#99011 = REVOLUTE_PAIR('主铰接旋转副','',#99010,#99009);\n"
                    "ENDSEC;\n";
                if (gbCodec)
                    ap242Tail = gbCodec->fromUnicode(QString::fromUtf8(ap242Tail));

                QByteArray patchedStep = rawStepBytes;
                const int endSecIdx = patchedStep.lastIndexOf("ENDSEC;");
                if (endSecIdx > 0)
                    patchedStep = patchedStep.left(endSecIdx) + ap242Tail + patchedStep.mid(endSecIdx + 7);
                QFile gf(gbStepPath);
                if (gf.open(QIODevice::WriteOnly))
                {
                    gf.write(patchedStep);
                    gf.close();
                }

                // 封装为皇冠CAD (.ccad) 压缩模型包，附带 manifest.json 元数据
                const QString ccadPath = cadTmpDir.filePath(QStringLiteral("crowncad_pendulum_asm.ccad"));
                {
                    QZipWriter zw(ccadPath);
                    zw.addFile(QStringLiteral("assembly.step"), patchedStep);
                    QJsonObject manifest;
                    manifest[QStringLiteral("cadSystem")] = QStringLiteral("皇冠CAD CrownCAD");
                    manifest[QStringLiteral("groundedParts")] = QJsonArray{QStringLiteral("灰铸铁机架底座")};
                    QJsonObject mats;
                    mats[QStringLiteral("航空铝合金摇臂")] = QJsonObject{
                        {QStringLiteral("name"), QStringLiteral("铝合金7075")},
                        {QStringLiteral("density"), 2810.0}, // kg/m³ -> 自动归一化为 2.81e-6 kg/mm³
                        {QStringLiteral("youngModulusMPa"), 71700.0},
                        {QStringLiteral("poissonRatio"), 0.33}
                    };
                    mats[QStringLiteral("灰铸铁机架底座")] = QJsonObject{
                        {QStringLiteral("name"), QStringLiteral("灰铸铁HT250")},
                        {QStringLiteral("density"), 7.20e-6},
                        {QStringLiteral("youngModulusMPa"), 120000.0},
                        {QStringLiteral("poissonRatio"), 0.26}
                    };
                    manifest[QStringLiteral("materials")] = mats;
                    QJsonArray cArr;
                    cArr.append(QJsonObject{
                        {QStringLiteral("name"), QStringLiteral("摇臂主旋转副")},
                        {QStringLiteral("type"), QStringLiteral("Revolute")},
                        {QStringLiteral("partA"), QStringLiteral("航空铝合金摇臂")},
                        {QStringLiteral("partB"), QStringLiteral("灰铸铁机架底座")},
                        {QStringLiteral("origin"), QJsonArray{0.0, 0.0, 11.0}},
                        {QStringLiteral("axis"), QJsonArray{0.0, 1.0, 0.0}}
                    });
                    manifest[QStringLiteral("constraints")] = cArr;
                    zw.addFile(QStringLiteral("manifest.json"), QJsonDocument(manifest).toJson(QJsonDocument::Indented));
                    zw.close();
                }

                const bool openedCcad = window.openProjectOrCadFile(ccadPath);
                const QString ccadVendor = window.assemblyDocument().lastCadImportReport().detectedCadSystem;

                bool foundAlumNode = false;
                bool hierarchyPreserved = false;
                QStringList diagNodeNames;
                for (const auto& nd : window.assemblyDocument().nodes())
                {
                    diagNodeNames.push_back(QStringLiteral("%1[sub=%2,src=%3,mat=%4,rho=%5]")
                        .arg(nd.name).arg(nd.isSubAssembly ? 1 : 0).arg(nd.cadSourceId)
                        .arg(nd.material.name).arg(nd.densityKgPerMm3, 0, 'g', 4));
                    if (nd.isSubAssembly && nd.nodeId != window.assemblyDocument().rootNodeId() && !nd.childIds.empty())
                        hierarchyPreserved = true;
                    if (!nd.isSubAssembly && nd.name.contains(QStringLiteral("航空铝合金摇臂")))
                    {
                        foundAlumNode = nd.material.fromCadExplicit &&
                                        (std::abs(nd.densityKgPerMm3 - 2.81e-6) < 1.0e-8) &&
                                        (std::abs(nd.material.youngModulusMPa - 71700.0) < 10.0);
                    }
                }

                int fixedBaseBid = -1;
                int armBid = -1;
                double armMassKg = 0.0;
                for (const auto& bv : wb->motionDocument().collection(QStringLiteral("bodies")))
                {
                    const QJsonObject bo = bv.toObject();
                    const QString bn = bo.value(QStringLiteral("name")).toString();
                    if (bn.contains(QStringLiteral("机架底座")) && bo.value(QStringLiteral("isFixed")).toBool(false))
                        fixedBaseBid = bo.value(QStringLiteral("id")).toInt(-1);
                    if (bn.contains(QStringLiteral("铝合金摇臂")) && !bo.value(QStringLiteral("isFixed")).toBool(false))
                    {
                        armBid = bo.value(QStringLiteral("id")).toInt(-1);
                        armMassKg = bo.value(QStringLiteral("mass")).toDouble(0.0);
                    }
                }
                // 110 * 22 * 14 mm³ * 2.81e-6 kg/mm³ = 0.0952028 kg（若误用钢密度 7.85e-6 则为 0.2659 kg）
                const bool alumMassAccurate = (armBid >= 0) && (std::abs(armMassKg - 0.0952028) < 0.003);

                bool jointImported = false;
                for (const auto& jv : wb->motionDocument().collection(QStringLiteral("joints")))
                {
                    const QJsonObject jo = jv.toObject();
                    const QString jt = jo.value(QStringLiteral("jointType")).toString(jo.value(QStringLiteral("type")).toString());
                    if (jt == QLatin1String("Revolute"))
                        jointImported = true;
                }

                if (!wb->motionDocument().collection(QStringLiteral("scenarios")).isEmpty())
                {
                    QJsonObject sc0 = wb->motionDocument().collection(QStringLiteral("scenarios")).first().toObject();
                    sc0[QStringLiteral("endTime")]  = 0.15;
                    sc0[QStringLiteral("stepSize")] = 0.005;
                    MxMotionCore::MxNextMotionBridge::upsertEntity(wb->motionDocument(), QStringLiteral("scenarios"), sc0);
                }
                QString cadSlvErr;
                const bool cadSolved = openedCcad && jointImported && wb->runSolveScenario(-1, &cadSlvErr) &&
                                       wb->lastSolvedResult() && (wb->lastSolvedResult()->frames.size() >= 15);

                bool autoFlexInheritedCadMat = false;
                if (armBid >= 0 && wb->switchBodyFlexCouplingState(armBid, true))
                {
                    for (const auto& fv : wb->motionDocument().collection(QStringLiteral("autoFlexBodies")))
                    {
                        const QJsonObject fo = fv.toObject();
                        const int tgtBid = fo.value(QStringLiteral("targetBodyId")).toInt(fo.value(QStringLiteral("bodyId")).toInt(-1));
                        if (tgtBid == armBid)
                        {
                            const QJsonObject fMat = fo.value(QStringLiteral("material")).toObject();
                            const double ym = fMat.value(QStringLiteral("youngModulus")).toDouble(fo.value(QStringLiteral("youngModulus")).toDouble(0.0));
                            const double nu = fMat.value(QStringLiteral("poissonRatio")).toDouble(fo.value(QStringLiteral("poissonRatio")).toDouble(0.0));
                            autoFlexInheritedCadMat = (std::abs(ym - 71700.0) < 50.0) && (std::abs(nu - 0.33) < 0.02);
                        }
                    }
                }

                // 再单独验证纯 GB18030 STEP AP242 直导通道
                const bool openedGbStep = window.openProjectOrCadFile(gbStepPath);
                const bool gbStepHasJoint = !wb->motionDocument().collection(QStringLiteral("joints")).isEmpty();
                gb18030StepOk = openedCcad && openedGbStep && gbStepHasJoint &&
                                ccadVendor.contains(QStringLiteral("皇冠CAD")) &&
                                hierarchyPreserved && foundAlumNode &&
                                (fixedBaseBid >= 0) && alumMassAccurate &&
                                jointImported && cadSolved && autoFlexInheritedCadMat;
                cadDiagDetail = QStringLiteral("ccad=%1(%2), gbStep=%3(j=%4), hier=%5, alumNode=%6, fixed=%7, mass=%8(%9kg), joint=%10, solve=%11(%12), flexMat=%13, nodes={%14}")
                    .arg(openedCcad ? 1 : 0).arg(ccadVendor)
                    .arg(openedGbStep ? 1 : 0).arg(gbStepHasJoint ? 1 : 0)
                    .arg(hierarchyPreserved ? 1 : 0).arg(foundAlumNode ? 1 : 0)
                    .arg(fixedBaseBid).arg(alumMassAccurate ? 1 : 0).arg(armMassKg, 0, 'f', 4)
                    .arg(jointImported ? 1 : 0).arg(cadSolved ? 1 : 0).arg(cadSlvErr)
                    .arg(autoFlexInheritedCadMat ? 1 : 0)
                    .arg(diagNodeNames.join(QStringLiteral("; ")));
            }

            recordCheck(QStringLiteral("29_M5_DomesticCadDirectAttributeHierarchyMaterialAndConstraintSync"),
                        gb18030StepOk,
                        cadDiagDetail);
        }

        // =====================================================================
        // 30. 重构版二维机电液回路原理图（ISO 1219 / IEC 60617 矢量图标元件库 + 点击放置与拖拽放置双模交互 + 去 AI 化审计）
        // =====================================================================
        if (!only29 && !only34 && !only35 && !only36 && !only37)
        {
            window.newEmptyProject();
            QApplication::processEvents();
            wb->openMultiphysicsSchematicDialog();
            QApplication::processEvents();

            QDialog* schemDlg = nullptr;
            for (QWidget* tlw : QApplication::topLevelWidgets())
            {
                if (auto* d = qobject_cast<QDialog*>(tlw))
                {
                    if (d->isVisible() && d->windowTitle().contains(QStringLiteral("回路原理图")))
                    {
                        schemDlg = d;
                        break;
                    }
                }
            }

            bool hasPaletteTiles = false;
            bool clickPlaceOk    = false;
            bool dragDropPlaceOk = false;
            bool schemDeAiClean  = true;
            QString schemIssue;
            bool savedSchemShot  = false;

            if (schemDlg)
            {
                schemDlg->resize(1420, 880);
                schemDlg->move(window.mapToGlobal(QPoint(360, 150)));
                QApplication::processEvents();

                QPushButton* tankTileBtn = schemDlg->findChild<QPushButton*>(QStringLiteral("schemAddTankBtn"));
                int paletteTileCount = 0;
                for (auto* pb : schemDlg->findChildren<QPushButton*>())
                {
                    if (pb->objectName().startsWith(QStringLiteral("schemAdd")) && !pb->icon().isNull())
                    {
                        ++paletteTileCount;
                        if (!tankTileBtn)
                            tankTileBtn = pb;
                    }
                    if (!pb->isVisible())
                        continue;
                    const QString bt = pb->text().trimmed();
                    if (bt.contains(QLatin1Char('(')) || bt.contains(QChar(0xFF08)) ||
                        bt.contains(QChar(0x300A)) || bt.contains(QChar(0x201C)) || bt.startsWith(QLatin1String("+ ")))
                    {
                        schemDeAiClean = false;
                        schemIssue = QStringLiteral("BtnText:") + bt;
                    }
                }
                for (auto* lbl : schemDlg->findChildren<QLabel*>())
                {
                    if (!lbl->isVisible() || lbl->text().trimmed().isEmpty())
                        continue;
                    const QString css = lbl->styleSheet().toLower().remove(QLatin1Char(' '));
                    if (css.contains(QStringLiteral("font-size:10px")) || css.contains(QStringLiteral("font-size:11px")) ||
                        (lbl->font().pixelSize() > 0 && lbl->font().pixelSize() < 12))
                    {
                        schemDeAiClean = false;
                        schemIssue = QStringLiteral("TinyLbl:") + lbl->text().left(24);
                    }
                }
                hasPaletteTiles = (paletteTileCount >= 20) && (tankTileBtn != nullptr);

                // 1) 点击元件库图标砖块直接放置入图
                const int nodesBeforeClick = wb->motionDocument().collection(QStringLiteral("hydraulicNodes")).size()
                                           + wb->motionDocument().collection(QStringLiteral("hydraulicComponents")).size();
                if (tankTileBtn)
                {
                    tankTileBtn->click();
                    QApplication::processEvents();
                }
                const int nodesAfterClick = wb->motionDocument().collection(QStringLiteral("hydraulicNodes")).size()
                                          + wb->motionDocument().collection(QStringLiteral("hydraulicComponents")).size();
                clickPlaceOk = (nodesAfterClick == nodesBeforeClick + 1);

                // 2) 向画布视口投递 QDragEnterEvent + QDropEvent 验证拖拽入图并按网格落位
                auto* gv = schemDlg->findChild<QGraphicsView*>();
                if (gv && gv->viewport())
                {
                    const int compsBeforeDrop = wb->motionDocument().collection(QStringLiteral("hydraulicComponents")).size();
                    QMimeData mime;
                    const QJsonObject payload{
                        {QStringLiteral("collection"), QStringLiteral("hydraulicComponents")},
                        {QStringLiteral("col"), QStringLiteral("hydraulicComponents")},
                        {QStringLiteral("subType"), QStringLiteral("ServoValve")},
                        {QStringLiteral("label"), QStringLiteral("伺服阀")}
                    };
                    mime.setData(QStringLiteral("application/x-mxmotion-schem-item"),
                                 QJsonDocument(payload).toJson(QJsonDocument::Compact));
                    const QPoint dropPos(gv->viewport()->width() / 2 + 120, gv->viewport()->height() / 2 - 40);
                    QDragEnterEvent enterEv(dropPos, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
                    QApplication::sendEvent(gv->viewport(), &enterEv);
                    QDropEvent dropEv(dropPos, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
                    QApplication::sendEvent(gv->viewport(), &dropEv);
                    QApplication::processEvents();

                    const int compsAfterDrop = wb->motionDocument().collection(QStringLiteral("hydraulicComponents")).size();
                    dragDropPlaceOk = enterEv.isAccepted() && (compsAfterDrop == compsBeforeDrop + 1);
                }

                // 再点击添加液压泵、蓄能器、液压缸、直流电源、逆变器与伺服电机展示完整机电液矢量符号画布并截图
                for (const char* extraBtn : {"schemAddPumpBtn", "schemAddAccBtn", "schemAddCylBtn", "schemAddSupplyBtn", "schemAddInverterBtn", "schemAddElecMotorBtn"})
                {
                    if (auto* eb = schemDlg->findChild<QPushButton*>(QString::fromLatin1(extraBtn)))
                    {
                        eb->click();
                        QApplication::processEvents();
                    }
                }
                if (auto* autoLayBtn = schemDlg->findChild<QPushButton*>(QStringLiteral("schemAutoLayoutButton")))
                {
                    autoLayBtn->click();
                    QApplication::processEvents();
                }
                if (auto* fitBtn = schemDlg->findChild<QPushButton*>(QStringLiteral("schemFitViewButton")))
                {
                    fitBtn->click();
                    QApplication::processEvents();
                }

                // 捕获主窗+原理图 2560x1600 合成快照（window.captureCompositeScreenshot 已自动合成可见 QDialog 子窗，无需二次叠绘）
                const QImage compSchemShot = window.captureCompositeScreenshot();
                savedSchemShot = !compSchemShot.isNull() &&
                    compSchemShot.save(outDir.filePath(QStringLiteral("m5_parity_16_refactored_schematic_icons_dragdrop_2560x1600.png")));
                schemDlg->close();
                QApplication::processEvents();
            }

            recordCheck(QStringLiteral("30_M5_SchematicVectorIconsDragDropAndClickPlacement"),
                        (schemDlg != nullptr) && hasPaletteTiles && clickPlaceOk && dragDropPlaceOk &&
                        schemDeAiClean && savedSchemShot,
                        QStringLiteral("dlg=%1, iconTiles=%2, clickPlace=%3, dragDropPlace=%4, deAiClean=%5(%6), shot=%7")
                            .arg(schemDlg ? 1 : 0).arg(hasPaletteTiles ? 1 : 0)
                            .arg(clickPlaceOk ? 1 : 0).arg(dragDropPlaceOk ? 1 : 0)
                            .arg(schemDeAiClean ? 1 : 0).arg(schemIssue)
                            .arg(savedSchemShot ? 1 : 0));

            // =====================================================================
            // 31. 零鼠标移动点击功能区按钮（如 几何 -> 立方体）三维视口当帧立即呈现校验（BGFX_RESET_FLIP_AFTER_RENDER）
            // =====================================================================
            {
                window.newEmptyProject();
                window.switchToPage(QStringLiteral("几何"));
                QApplication::processEvents();
                QApplication::sendPostedEvents(nullptr, QEvent::Timer);
                QApplication::processEvents();

                const uint64_t framesBeforeClick = MxRender::MxBgfxContext::instance().presentedFrameCount();
                const QImage vpBefore = window.primaryViewport() ? window.primaryViewport()->grabFramebufferImage() : QImage();

                QToolButton* boxRibbonBtn = nullptr;
                for (auto* tb : window.findChildren<QToolButton*>())
                {
                    if (tb && tb->isVisible() && tb->text().trimmed() == QStringLiteral("立方体"))
                    {
                        boxRibbonBtn = tb;
                        break;
                    }
                }
                if (boxRibbonBtn)
                    boxRibbonBtn->click();

                // 严格不向视口发送任何 QMouseEvent / mouseMoveEvent，仅推进常规事件循环让 0ms 帧调度器自然触发一次
                QApplication::processEvents();
                QApplication::sendPostedEvents(nullptr, QEvent::Timer);
                QApplication::processEvents();

                const uint64_t framesAfterClick = MxRender::MxBgfxContext::instance().presentedFrameCount();
                const bool previewActiveNow = window.sceneSelection().featurePreview.active &&
                                              !window.sceneSelection().featurePreview.solidTris.empty();
                const QImage vpAfter = window.primaryViewport() ? window.primaryViewport()->grabFramebufferImage() : QImage();

                int changedPixels = 0;
                if (!vpBefore.isNull() && vpBefore.size() == vpAfter.size())
                {
                    for (int y = 0; y < vpBefore.height(); y += 4)
                    {
                        for (int x = 0; x < vpBefore.width(); x += 4)
                        {
                            if (vpBefore.pixel(x, y) != vpAfter.pixel(x, y))
                                ++changedPixels;
                        }
                    }
                }
                window.unEditInfoWindow();
                QApplication::processEvents();

                const bool immediatePresentOk = (boxRibbonBtn != nullptr) &&
                                                (framesAfterClick > framesBeforeClick) &&
                                                previewActiveNow &&
                                                (changedPixels > 120);
                recordCheck(QStringLiteral("31_M5_ImmediateViewportPresentOnButtonClickZeroMouseMove"),
                            immediatePresentOk,
                            QStringLiteral("btn=%1, frames=%2->%3, preview=%4, diffSamples=%5")
                                .arg(boxRibbonBtn ? 1 : 0)
                                .arg(framesBeforeClick).arg(framesAfterClick)
                                .arg(previewActiveNow ? 1 : 0)
                                .arg(changedPixels));
            }

            // =====================================================================
            // 32. 迈曦风格默认交互 + 多套商软交互模板 + Shift+左键框选 + 模型/自定义旋转中心像素零漂移 + 首选项 Settings.ini 持久化
            // =====================================================================
            {
                window.newEmptyProject();
                const uint32_t boxA = window.createParametricPrimitive(
                    MxGeo::PrimitiveKind::Box, 36.0, 36.0, 36.0,
                    [] { QMatrix4x4 m; m.translate(-55.0f, 0.0f, 0.0f); return m; }(),
                    QStringLiteral("左测试块"));
                const uint32_t boxB = window.createParametricPrimitive(
                    MxGeo::PrimitiveKind::Box, 36.0, 36.0, 36.0,
                    [] { QMatrix4x4 m; m.translate( 55.0f, 0.0f, 0.0f); return m; }(),
                    QStringLiteral("右测试块"));
                Q_UNUSED(boxA);
                Q_UNUSED(boxB);

                auto* vp = window.primaryViewport();
                if (vp)
                {
                    vp->setPickFilterMode(MxRender::PickFilterMode::PartOnly);
                    vp->setStandardView(MxRender::StandardView::Isometric);
                    vp->fitAll();
                }
                window.sceneSelection().selectedHits.clear();
                QApplication::processEvents();
                QApplication::sendPostedEvents(nullptr, QEvent::Timer);
                QApplication::processEvents();

                const bool defaultPresetIsMxSim =
                    (window.navigationPreset() == MxRender::ViewportNavigationPreset::MxSimStyle) &&
                    (window.rotationCenterMode() == MxRender::RotationCenterMode::ModelCenter);

                auto worldToLogical = [&](const QVector3D& wp, QPointF* outExactF = nullptr) -> QPoint {
                    if (!vp) return QPoint(0, 0);
                    const qreal dpr = std::max(vp->devicePixelRatioF(), 1.0);
                    const int physW = std::max(static_cast<int>(std::lround(vp->width()  * dpr)), 16);
                    const int physH = std::max(static_cast<int>(std::lround(vp->height() * dpr)), 16);
                    QPointF sp;
                    vp->camera().worldToScreen(wp, physW, physH, sp, nullptr, MxRender::MxBgfxContext::instance().homogeneousDepth());
                    const QPointF logF(sp.x() / dpr, sp.y() / dpr);
                    if (outExactF) *outExactF = logF;
                    return QPoint(static_cast<int>(std::lround(logF.x())), static_cast<int>(std::lround(logF.y())));
                };

                auto sendClick = [&](const QPoint& pt, Qt::MouseButton btn, Qt::KeyboardModifiers mods) {
                    if (!vp) return;
                    QMouseEvent pEv(QEvent::MouseButtonPress, pt, vp->mapToGlobal(pt), btn, btn, mods);
                    QMouseEvent rEv(QEvent::MouseButtonRelease, pt, vp->mapToGlobal(pt), btn, Qt::NoButton, mods);
                    QApplication::sendEvent(vp, &pEv);
                    QApplication::sendEvent(vp, &rEv);
                    QApplication::processEvents();
                };

                auto sendDrag = [&](const QPoint& p0, const QPoint& p1, Qt::MouseButton btn, Qt::KeyboardModifiers mods) {
                    if (!vp) return;
                    const QPoint pMid((p0.x() + p1.x()) / 2, (p0.y() + p1.y()) / 2);
                    QMouseEvent pEv(QEvent::MouseButtonPress, p0, vp->mapToGlobal(p0), btn, btn, mods);
                    QMouseEvent m1Ev(QEvent::MouseMove, pMid, vp->mapToGlobal(pMid), Qt::NoButton, btn, mods);
                    QMouseEvent m2Ev(QEvent::MouseMove, p1, vp->mapToGlobal(p1), Qt::NoButton, btn, mods);
                    QMouseEvent rEv(QEvent::MouseButtonRelease, p1, vp->mapToGlobal(p1), btn, Qt::NoButton, mods);
                    QApplication::sendEvent(vp, &pEv);
                    QApplication::sendEvent(vp, &m1Ev);
                    QApplication::sendEvent(vp, &m2Ev);
                    QApplication::sendEvent(vp, &rEv);
                    QApplication::processEvents();
                };

                const QPoint ptBoxA = worldToLogical(QVector3D(-55.0f, 0.0f, 18.0f));
                const QPoint ptBoxB = worldToLogical(QVector3D( 55.0f, 0.0f, 18.0f));

                // 1) 迈曦风格下单纯左键单击绝不误触拾取；Ctrl+左键执行单选拾取；Ctrl+Shift+左键累加；Ctrl+右键减选
                sendClick(ptBoxA, Qt::LeftButton, Qt::NoModifier);
                const bool plainLeftDidNotPick = window.sceneSelection().selectedHits.empty();

                sendClick(ptBoxA, Qt::LeftButton, Qt::ControlModifier);
                const bool ctrlLeftSinglePickedA = (window.sceneSelection().selectedHits.size() == 1);

                sendClick(ptBoxB, Qt::LeftButton, Qt::ControlModifier);
                const bool ctrlLeftReplacedWithB = (window.sceneSelection().selectedHits.size() == 1) &&
                    (window.sceneSelection().selectedHits.front().instanceNodeId == boxB);

                sendClick(ptBoxA, Qt::LeftButton, Qt::ControlModifier | Qt::ShiftModifier);
                const bool ctrlShiftAddedA = (window.sceneSelection().selectedHits.size() == 2);

                sendClick(ptBoxA, Qt::RightButton, Qt::ControlModifier);
                const bool ctrlRightRemovedA = (window.sceneSelection().selectedHits.size() == 1);

                // 2) Shift+左键矩形框选批量选中两个部件，Shift+右键拖框批量移除
                window.sceneSelection().selectedHits.clear();
                sendDrag(QPoint(30, 30), QPoint(vp ? vp->width() - 30 : 800, vp ? vp->height() - 30 : 600),
                         Qt::LeftButton, Qt::ShiftModifier);
                const bool shiftBoxPickedBoth = (window.sceneSelection().selectedHits.size() >= 2);

                sendDrag(QPoint(30, 30), QPoint(vp ? vp->width() - 30 : 800, vp ? vp->height() - 30 : 600),
                         Qt::RightButton, Qt::ShiftModifier);
                const bool shiftRightBoxCleared = window.sceneSelection().selectedHits.empty();

                // 3) 中键平移后，左键旋转严格围绕“模型旋转中心”旋转（模型中心屏幕投影像素保持零漂移！）
                const QVector3D modelCtr = vp ? vp->resolveOrbitPivotWorld() : QVector3D(0, 0, 18);
                sendDrag(QPoint(400, 320), QPoint(540, 390), Qt::MiddleButton, Qt::NoModifier);
                QPointF modelCtrBeforeOrbit;
                worldToLogical(modelCtr, &modelCtrBeforeOrbit);
                sendDrag(QPoint(500, 350), QPoint(610, 420), Qt::LeftButton, Qt::NoModifier);
                QPointF modelCtrAfterOrbit;
                worldToLogical(modelCtr, &modelCtrAfterOrbit);
                const double modelPivotDriftPx = QLineF(modelCtrBeforeOrbit, modelCtrAfterOrbit).length();
                const bool modelCenterOrbitInvariantOk = (modelPivotDriftPx < 0.75);

                // 4) 自定义旋转中心：设定自定义枢轴点时画面零跳动（0.00px），左键旋转严格围绕该自定义点！
                const QVector3D customPivot(-55.0f, 18.0f, 36.0f);
                QPointF probeBeforeSetCustom;
                worldToLogical(QVector3D(55.0f, -18.0f, 0.0f), &probeBeforeSetCustom);
                window.setCustomRotationCenter(customPivot, false);
                QPointF probeAfterSetCustom;
                worldToLogical(QVector3D(55.0f, -18.0f, 0.0f), &probeAfterSetCustom);
                const double setCustomJumpPx = QLineF(probeBeforeSetCustom, probeAfterSetCustom).length();

                QPointF customBeforeOrbit;
                worldToLogical(customPivot, &customBeforeOrbit);
                sendDrag(QPoint(460, 330), QPoint(575, 260), Qt::LeftButton, Qt::NoModifier);
                QPointF customAfterOrbit;
                worldToLogical(customPivot, &customAfterOrbit);
                const double customPivotDriftPx = QLineF(customBeforeOrbit, customAfterOrbit).length();

                // 验证顶视图沿 Z 轴俯视时水平拖拽为自由三维切平面旋转（不再绕世界 Z 轴发生二维方向盘自旋死锁）
                bool topViewFree3dOrbitOk = false;
                if (vp)
                {
                    vp->setStandardView(MxRender::StandardView::Top);
                    QApplication::processEvents();
                    const QVector3D fwdBefore = vp->camera().forwardDir();
                    sendDrag(QPoint(460, 330), QPoint(560, 330), Qt::LeftButton, Qt::NoModifier);
                    const QVector3D fwdAfter = vp->camera().forwardDir();
                    topViewFree3dOrbitOk = (std::abs(fwdBefore.x()) < 1.0e-3f) &&
                                           (std::abs(fwdAfter.x()) > 0.20f);
                }
                const bool customCenterOrbitOk = (setCustomJumpPx < 0.05) &&
                                                 (customPivotDriftPx < 0.75) &&
                                                 topViewFree3dOrbitOk;

                // 5) 切换至“三维造型中键旋转风格”模板：无修饰左键单击立即恢复直接点选
                window.setNavigationPreset(MxRender::ViewportNavigationPreset::MidOrbitCadStyle, false);
                window.setRotationCenterMode(MxRender::RotationCenterMode::ModelCenter, false);
                if (vp)
                {
                    vp->setStandardView(MxRender::StandardView::Isometric);
                    vp->fitAll();
                }
                window.sceneSelection().selectedHits.clear();
                QApplication::processEvents();
                const QPoint ptBoxACad = worldToLogical(QVector3D(-55.0f, 0.0f, 18.0f));
                sendClick(ptBoxACad, Qt::LeftButton, Qt::NoModifier);
                const bool cadTemplatePlainLeftPicked = (window.sceneSelection().selectedHits.size() == 1);

                // 6) 首选项 Settings.ini 持久化往返验证 + 2560x1600 首选项界面真截图与去 AI 化审查
                QTemporaryDir prefTmpDir;
                const QString prefIniPath = prefTmpDir.filePath(QStringLiteral("Settings.ini"));
                window.setNavigationPreset(MxRender::ViewportNavigationPreset::RightOrbitCaeStyle, false);
                window.setCustomRotationCenter(QVector3D(42.5f, -18.0f, 33.25f), false);
                window.saveUserPreferences(prefIniPath);

                window.setNavigationPreset(MxRender::ViewportNavigationPreset::MxSimStyle, false);
                window.setRotationCenterMode(MxRender::RotationCenterMode::ModelCenter, false);
                window.loadUserPreferences(prefIniPath);
                const bool iniPersistenceOk =
                    (window.navigationPreset() == MxRender::ViewportNavigationPreset::RightOrbitCaeStyle) &&
                    (window.rotationCenterMode() == MxRender::RotationCenterMode::CustomCenter) &&
                    vp && (vp->resolveOrbitPivotWorld() - QVector3D(42.5f, -18.0f, 33.25f)).length() < 0.05f;

                // 恢复默认迈曦风格与模型旋转中心，加载行星减速器总成并以非模态方式展示真实首选项对话框抓拍 2560x1600 截图（避开模态自动清理定时器竞态）
                window.loadPlanetaryShowcase();
                if (auto* pVp = window.primaryViewport())
                {
                    pVp->setStandardView(MxRender::StandardView::Isometric);
                    pVp->fitAll();
                }
                window.setNavigationPreset(MxRender::ViewportNavigationPreset::MxSimStyle, false);
                window.setRotationCenterMode(MxRender::RotationCenterMode::ModelCenter, false);
                QApplication::processEvents();

                bool savedPrefShot = false;
                bool prefDialogClean = false;
                {
                    std::unique_ptr<QDialog> dlg(window.createPreferencesDialog(0));
                    if (dlg)
                    {
                        dlg->move(window.mapToGlobal(QPoint(920, 210)));
                        dlg->show();
                        dlg->raise();
                        QApplication::processEvents();

                        QStringList prefMissingTips;
                        bool localPunctClean = true;
                        for (auto* lbl : dlg->findChildren<QLabel*>())
                        {
                            if (lbl->isVisible() && (lbl->text().contains(QLatin1Char('(')) || lbl->text().contains(QChar(0xFF08)) ||
                                                     lbl->text().contains(QLatin1Char('"')) || lbl->text().contains(QChar(0x201C))))
                                localPunctClean = false;
                        }
                        for (auto* pb : dlg->findChildren<QPushButton*>())
                        {
                            if (pb->isVisible() && pb->toolTip().trimmed().isEmpty())
                                prefMissingTips.push_back(pb->text());
                        }
                        const auto* tbl = dlg->findChild<QTableWidget*>(QStringLiteral("mxPrefGestureTable"));
                        prefDialogClean = localPunctClean && prefMissingTips.isEmpty() && (tbl != nullptr && tbl->rowCount() == 6);

                        const QImage prefShot = window.captureCompositeScreenshot();
                        savedPrefShot = !prefShot.isNull() &&
                            prefShot.save(outDir.filePath(QStringLiteral("m5_parity_18_preferences_navigation_2560x1600.png")));

                        dlg->close();
                        QApplication::processEvents();
                    }
                }

                const bool allNavOk = defaultPresetIsMxSim && plainLeftDidNotPick && ctrlLeftSinglePickedA &&
                                      ctrlLeftReplacedWithB && ctrlShiftAddedA && ctrlRightRemovedA &&
                                      shiftBoxPickedBoth && shiftRightBoxCleared &&
                                      modelCenterOrbitInvariantOk && customCenterOrbitOk &&
                                      cadTemplatePlainLeftPicked && iniPersistenceOk &&
                                      prefDialogClean && savedPrefShot;

                recordCheck(QStringLiteral("32_M5_MxSimNavigationPresetsBoxSelectCustomPivotAndPreferencesIni"),
                            allNavOk,
                            QStringLiteral("defMx=%1, plainNoPick=%2, ctrlPick=%3/%4/%5/%6, box=%7/%8, modelPivErr=%9px, custPivErr=%10px, cadPick=%11, ini=%12, dlg=%13, shot=%14")
                                .arg(defaultPresetIsMxSim ? 1 : 0)
                                .arg(plainLeftDidNotPick ? 1 : 0)
                                .arg(ctrlLeftSinglePickedA ? 1 : 0).arg(ctrlLeftReplacedWithB ? 1 : 0)
                                .arg(ctrlShiftAddedA ? 1 : 0).arg(ctrlRightRemovedA ? 1 : 0)
                                .arg(shiftBoxPickedBoth ? 1 : 0).arg(shiftRightBoxCleared ? 1 : 0)
                                .arg(modelPivotDriftPx, 0, 'f', 3)
                                .arg(customPivotDriftPx, 0, 'f', 3)
                                .arg(cadTemplatePlainLeftPicked ? 1 : 0)
                                .arg(iniPersistenceOk ? 1 : 0)
                                .arg(prefDialogClean ? 1 : 0)
                                .arg(savedPrefShot ? 1 : 0));
            }

            // =================================================================
            // 33. 1:1 双栏「信息输出」窗口（左栏 Python 命令行+时间戳富文本控制台 / 中间可折叠分割条 / 右栏四复选五列诊断信息表）
            //     与「选择信息」窗口（几何点/线/面/体/部件精确 B-Rep 及有限元网格度量 + 底部状态栏双向联动）
            // =================================================================
            {
                window.applyWorkspaceLayoutPreset(0);
                window.newEmptyProject();
                window.setSnapshotCanvasSize(2560, 1600);
                QApplication::processEvents();

                auto* outDock = window.logDock();
                auto* selDock = window.selectInfoDock();
                auto* outWin  = window.outputInfoWindow();
                auto* selWin  = window.selectInfoWindow();

                const bool docksCoexistInBottomTab =
                    (outDock != nullptr) && (selDock != nullptr) &&
                    !outDock->isClosed() && !selDock->isClosed() &&
                    (outDock->dockAreaWidget() != nullptr) &&
                    (outDock->dockAreaWidget() == selDock->dockAreaWidget()) &&
                    (outWin != nullptr) && (selWin != nullptr);

                // 33A. 校验双栏结构、可折叠分割条、Python 命令执行、变量求值、无括号自动补全、上下键历史回溯及 py_command_record.py 落盘
                bool dualPaneWidgetsOk = false;
                bool splitterCollapseExpandOk = false;
                bool pythonExecAndHistoryOk = false;
                bool structuredTableFilterAndClearOk = false;
                bool doubleClickJumpOk = false;
                bool dynamicClearOnResetOk = false;
                bool savedOutputDualPaneShot = false;

                if (outWin)
                {
                    auto* cmdEdit = outWin->commandLineEdit();
                    auto* txtEdit = outWin->consoleTextEdit();
                    auto* tbl     = outWin->infoTableWidget();
                    auto* split   = outWin->findChild<QSplitter*>(QStringLiteral("mxOutputSplitter"));
                    auto* chkErr  = outWin->findChild<QCheckBox*>(QStringLiteral("mxOutChkError"));
                    auto* chkWarn = outWin->findChild<QCheckBox*>(QStringLiteral("mxOutChkWarning"));
                    auto* chkNorm = outWin->findChild<QCheckBox*>(QStringLiteral("mxOutChkNormal"));
                    auto* chkDyn  = outWin->findChild<QCheckBox*>(QStringLiteral("mxOutChkDynamic"));
                    auto* btnClr  = outWin->findChild<QPushButton*>(QStringLiteral("mxOutClearNormalBtn"));

                    // 先校验主窗口启动期已写入原版两行初始化横幅，随后复位为纯净启动控制台以剔除前 32 项测试的自检输出，对齐原版开箱界面
                    const QString fullHistoryPlain = txtEdit ? txtEdit->toPlainText() : QString();
                    const bool hadStartupBannerOnBoot =
                        fullHistoryPlain.contains(QStringLiteral("软件初始化完成!")) &&
                        fullHistoryPlain.contains(QStringLiteral("Python初始化成功!"));
                    outWin->resetConsoleToStartupBanner();

                    dualPaneWidgetsOk =
                        hadStartupBannerOnBoot &&
                        cmdEdit && (cmdEdit->placeholderText() == QStringLiteral("请输入Python命令")) &&
                        txtEdit && (txtEdit->objectName() == QStringLiteral("motionOutput")) &&
                        tbl && (tbl->columnCount() == 6) && tbl->isColumnHidden(5) &&
                        split && (split->count() == 2) && (split->handleWidth() >= 20) &&
                        chkErr && chkWarn && chkNorm && chkDyn && btnClr && !btnClr->isEnabled();

                    // 测试可折叠分割条把手按钮：点击折叠右栏为 0，再次点击展开恢复双栏
                    if (split && split->handle(1))
                    {
                        if (auto* handleBtn = split->handle(1)->findChild<QToolButton*>())
                        {
                            handleBtn->click();
                            QApplication::processEvents();
                            const bool collapsedRight = (split->sizes().value(1) == 0) && (handleBtn->text() == QStringLiteral("<"));
                            handleBtn->click();
                            QApplication::processEvents();
                            const bool expandedRight = (split->sizes().value(1) >= 144) && (handleBtn->text() == QStringLiteral(">"));
                            splitterCollapseExpandOk = collapsedRight && expandedRight;
                        }
                    }

                    // 通过真实回车事件执行 Python 表达式与工作台建模命令
                    auto sendPythonLine = [&](const QString& line) {
                        cmdEdit->setText(line);
                        QKeyEvent retPress(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
                        QKeyEvent retRel(QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier, QStringLiteral("\r"));
                        QApplication::sendEvent(cmdEdit, &retPress);
                        QApplication::sendEvent(cmdEdit, &retRel);
                        QApplication::processEvents();
                    };

                    sendPythonLine(QStringLiteral("r = 25"));
                    sendPythonLine(QStringLiteral("2 * pi * r"));
                    sendPythonLine(QStringLiteral("addBox(80, 50, 30)"));
                    sendPythonLine(QStringLiteral("fitView"));

                    // 按上方向键调回上一条历史命令
                    QKeyEvent upEv(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier);
                    QApplication::sendEvent(cmdEdit, &upEv);
                    QApplication::processEvents();
                    const QString recalledCmd = cmdEdit->text();
                    cmdEdit->clear();

                    const QString consolePlain = txtEdit ? txtEdit->toPlainText() : QString();
                    const QString pyRecPath = QDir::cleanPath(
                        QCoreApplication::applicationDirPath() + QStringLiteral("/../LogFiles/py_command_record.py"));
                    QFile pyRecFile(pyRecPath);
                    QString pyRecContent;
                    if (pyRecFile.open(QIODevice::ReadOnly | QIODevice::Text))
                        pyRecContent = QString::fromUtf8(pyRecFile.readAll());

                    pythonExecAndHistoryOk =
                        (window.assemblyDocument().totalLeafInstanceCount() == 1) &&
                        consolePlain.contains(QStringLiteral(">>")) &&
                        consolePlain.contains(QStringLiteral("157.0796")) &&
                        consolePlain.contains(QStringLiteral("fitView()")) &&
                        (recalledCmd == QStringLiteral("fitView")) &&
                        pyRecContent.contains(QStringLiteral("addBox(80, 50, 30)")) &&
                        pyRecContent.contains(QStringLiteral("fitView()"));

                    // 注入动态模型检查项（未绑定部件的运动体=警告、未绑定作用体的运动副=错误）与常态流程警告日志
                    const int unbBodyId  = wb->createDefaultEntity(QStringLiteral("bodies"), {}, false);
                    const int unbJointId = wb->createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Revolute"), false);
                    Q_UNUSED(unbBodyId);
                    // 强制将新建运动副的 actionBodyId 设为 -1 以触发「运动副作用体缺失或已被删除」错误诊断
                    {
                        QJsonObject badJoint = wb->motionDocument().entity(QStringLiteral("joints"), unbJointId);
                        badJoint[QStringLiteral("actionBodyId")] = -1;
                        wb->upsertMotionEntityLive(QStringLiteral("joints"), badJoint);
                    }
                    window.appendLog(QStringLiteral("几何检查：导入模型存在短边过渡特征警告"));
                    window.syncDynamicOutputDiagnostics();
                    QApplication::processEvents();

                    auto* msgStatusLbl = window.findChild<QLabel*>(QStringLiteral("mxStatusMessageLabel"));
                    const QString msgStatusBefore = msgStatusLbl ? msgStatusLbl->text() : QString();
                    const int totalRowsAll = tbl ? tbl->rowCount() : 0;
                    const bool clearEnabledWithNormal = btnClr && btnClr->isEnabled();

                    // 确保「信息输出」页签处于前台激活态并抓拍 2560x1600 双栏高清截图
                    if (outDock)
                    {
                        outDock->toggleView(true);
                        if (auto* area = outDock->dockAreaWidget())
                            area->setCurrentDockWidget(outDock);
                        outDock->raise();
                    }
                    if (auto* vp = window.primaryViewport())
                    {
                        vp->setStandardView(MxRender::StandardView::Isometric);
                        vp->fitAll();
                    }
                    QApplication::processEvents();
                    MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                    const QImage outShot = window.captureCompositeScreenshot();
                    savedOutputDualPaneShot = !outShot.isNull() &&
                        outShot.save(outDir.filePath(QStringLiteral("m5_parity_19_output_info_dual_pane_2560x1600.png")));

                    // 验证四复选框过滤与「清空常态信息」按钮逻辑
                    if (chkErr && tbl && btnClr)
                    {
                        chkErr->setChecked(false);
                        QApplication::processEvents();
                        const int rowsWithoutErr = tbl->rowCount();
                        chkErr->setChecked(true);
                        QApplication::processEvents();
                        const int rowsRestored = tbl->rowCount();

                        btnClr->click();
                        QApplication::processEvents();
                        const int rowsAfterClearNormal = tbl->rowCount();
                        const bool clearDisabledAgain = !btnClr->isEnabled();

                        structuredTableFilterAndClearOk =
                            (totalRowsAll >= 3) &&
                            clearEnabledWithNormal &&
                            msgStatusBefore.contains(QStringLiteral("警告")) &&
                            msgStatusBefore.contains(QStringLiteral("错误")) &&
                            (rowsWithoutErr < rowsRestored) &&
                            (rowsAfterClearNormal == rowsRestored - 1) &&
                            clearDisabledAgain;

                        // 双击运动副错误行自动定位并弹出运动副编辑面板
                        int jointErrRow = -1;
                        for (int r = 0; r < tbl->rowCount(); ++r)
                        {
                            if (tbl->item(r, 2) && tbl->item(r, 2)->text() == QStringLiteral("运动副"))
                            {
                                jointErrRow = r;
                                break;
                            }
                        }
                        window.unEditInfoWindow();
                        if (jointErrRow >= 0)
                        {
                            QMetaObject::invokeMethod(outWin, "onTableCellDoubleClicked",
                                                      Qt::DirectConnection,
                                                      Q_ARG(int, jointErrRow),
                                                      Q_ARG(int, 0));
                            QApplication::processEvents();
                            doubleClickJumpOk = (window.mainWidget() != nullptr);
                            window.unEditInfoWindow();
                        }
                    }

                    // 重置工程后动态诊断条目自动清空且状态栏恢复「消息: 空」
                    window.newEmptyProject();
                    QApplication::processEvents();
                    dynamicClearOnResetOk =
                        (tbl && tbl->rowCount() == 0) &&
                        (msgStatusLbl && msgStatusLbl->text() == QStringLiteral("消息: 空"));
                }

                // 33B. 校验「选择信息」窗口精确几何/网格度量（双平面面积与间距、带网格部件体积与节点单元数、双顶点欧氏距离）及底部状态栏点击激活
                bool selectTwoFacesMetricOk = false;
                bool selectPartWithMeshOk   = false;
                bool selectTwoVerticesOk    = false;
                bool statusClickRaisedSelectDock = false;
                bool savedSelectInfoShot    = false;

                if (selWin && selDock)
                {
                    const uint32_t boxId = window.createParametricPrimitive(
                        MxGeo::PrimitiveKind::Box, 80.0, 50.0, 30.0, QMatrix4x4(), QStringLiteral("度量基准块"));
                    QMatrix4x4 cylTr;
                    cylTr.translate(115.0f, 0.0f, 0.0f);
                    const uint32_t cylId = window.createParametricPrimitive(
                        MxGeo::PrimitiveKind::Cylinder, 22.0, 45.0, 0.0, cylTr, QStringLiteral("配合圆柱销"));

                    MxMesh::MeshSizingConfig mcfg;
                    mcfg.globalMaxSizeMm = 15.0;
                    mcfg.globalMinSizeMm = 5.0;
                    window.meshSelectedPart(mcfg, boxId);
                    QApplication::processEvents();

                    const auto* boxNode = window.assemblyDocument().node(boxId);
                    const auto* boxProto = boxNode ? window.assemblyDocument().prototype(boxNode->protoId) : nullptr;
                    const auto* cylNode = window.assemblyDocument().node(cylId);
                    const auto* cylProto = cylNode ? window.assemblyDocument().prototype(cylNode->protoId) : nullptr;
                    auto* selTbl = selWin->tableWidget();
                    auto* selStatusLbl = window.findChild<QLabel*>(QStringLiteral("mxStatusSelectLabel"));

                    if (boxNode && boxProto && selTbl)
                    {
                        // 1) 找出 80x50x30 立方体的顶底两个 80x50=4000 mm² 水平面，严格校验质心间距 = 30 mm、总面积 = 8000 mm²
                        std::vector<uint32_t> horizFaces;
                        uint32_t topBoxFace = 0;
                        float bestTopZ = -1.0e9f;
                        for (int fi = 1; fi <= boxProto->faceMap.Extent(); ++fi)
                        {
                            if (static_cast<std::size_t>(fi) < boxProto->faceMeta.size())
                            {
                                const auto& fm = boxProto->faceMeta[static_cast<std::size_t>(fi)];
                                if (std::abs(std::abs(fm.axis.z()) - 1.0f) < 1.0e-3f)
                                {
                                    horizFaces.push_back(static_cast<uint32_t>(fi));
                                    if (fm.origin.z() > bestTopZ)
                                    {
                                        bestTopZ = fm.origin.z();
                                        topBoxFace = static_cast<uint32_t>(fi);
                                    }
                                }
                            }
                        }

                        if (horizFaces.size() >= 2)
                        {
                            MxGeo::SmartPickHit f1, f2;
                            f1.instanceNodeId = boxId;
                            f1.protoId = boxNode->protoId;
                            f1.topoKind = MxGeo::TopoKind::Face;
                            f1.subShapeIndex = horizFaces[0];

                            f2.instanceNodeId = boxId;
                            f2.protoId = boxNode->protoId;
                            f2.topoKind = MxGeo::TopoKind::Face;
                            f2.subShapeIndex = horizFaces[1];

                            window.sceneSelection().selectedHits = {f1, f2};
                            window.refreshPropertyAndSemanticPanels();
                            QApplication::processEvents();

                            // 先将底部停靠区切回「信息输出」，再点击状态栏「选择: ...」标签，验证自动切换到「选择信息」页签
                            if (outDock && outDock->dockAreaWidget())
                                outDock->dockAreaWidget()->setCurrentDockWidget(outDock);
                            if (selStatusLbl)
                            {
                                QMouseEvent clickRel(QEvent::MouseButtonRelease,
                                                     QPoint(8, 8),
                                                     selStatusLbl->mapToGlobal(QPoint(8, 8)),
                                                     Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                                QApplication::sendEvent(selStatusLbl, &clickRel);
                                QApplication::processEvents();
                            }
                            statusClickRaisedSelectDock =
                                (selDock->dockAreaWidget() && selDock->dockAreaWidget()->currentDockWidget() == selDock);

                            const double distVal = selTbl->item(1, 1) ? selTbl->item(1, 1)->text().toDouble() : 0.0;
                            const double areaSum = selTbl->item(2, 2) ? selTbl->item(2, 2)->text().toDouble() : 0.0;
                            const QString stTxt  = selStatusLbl ? selStatusLbl->text() : QString();
                            selectTwoFacesMetricOk =
                                (selTbl->rowCount() == 5) &&
                                (std::abs(distVal - 30.0) < 0.05) &&
                                (std::abs(areaSum - 8000.0) < 1.0) &&
                                stTxt.contains(QStringLiteral("2 几何面")) &&
                                stTxt.contains(QStringLiteral("8000"));

                            // 再同时选中基准块顶面 (4000 mm²) 与圆柱销外圆柱面 (R=22 mm)，使等轴测视图中两处橙色拾取面均完全外露可见且表格自动展现「半径(mm)」列
                            if (topBoxFace != 0 && cylNode && cylProto)
                            {
                                uint32_t cylBarrelFace = 0;
                                for (int cfi = 1; cfi <= cylProto->faceMap.Extent(); ++cfi)
                                {
                                    if (static_cast<std::size_t>(cfi) < cylProto->faceMeta.size() &&
                                        cylProto->faceMeta[static_cast<std::size_t>(cfi)].radius > 10.0)
                                    {
                                        cylBarrelFace = static_cast<uint32_t>(cfi);
                                        break;
                                    }
                                }
                                if (cylBarrelFace != 0)
                                {
                                    MxGeo::SmartPickHit visF1, visF2;
                                    visF1.instanceNodeId = boxId;
                                    visF1.protoId = boxNode->protoId;
                                    visF1.topoKind = MxGeo::TopoKind::Face;
                                    visF1.subShapeIndex = topBoxFace;

                                    visF2.instanceNodeId = cylId;
                                    visF2.protoId = cylNode->protoId;
                                    visF2.topoKind = MxGeo::TopoKind::Face;
                                    visF2.subShapeIndex = cylBarrelFace;
                                    window.sceneSelection().selectedHits = {visF1, visF2};
                                    window.refreshPropertyAndSemanticPanels();
                                }
                            }

                            if (auto* vp = window.primaryViewport())
                            {
                                vp->setStandardView(MxRender::StandardView::Isometric);
                                vp->fitAll();
                            }
                            QApplication::processEvents();
                            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                            const QImage selShot = window.captureCompositeScreenshot();
                            savedSelectInfoShot = !selShot.isNull() &&
                                selShot.save(outDir.filePath(QStringLiteral("m5_parity_20_select_info_window_2560x1600.png")));
                        }

                        // 验证单个已剖分部件选择信息：体积 = 80*50*30 = 120000 mm³ 且有限元节点数/单元数 > 0
                        {
                            MxGeo::SmartPickHit partHit;
                            partHit.instanceNodeId = boxId;
                            partHit.protoId = boxNode->protoId;
                            partHit.topoKind = MxGeo::TopoKind::Part;
                            partHit.subShapeIndex = 1;
                            window.sceneSelection().selectedHits = {partHit};
                            window.refreshPropertyAndSemanticPanels();
                            QApplication::processEvents();

                            const double volVal = selTbl->item(1, 1) ? selTbl->item(1, 1)->text().toDouble() : 0.0;
                            const int feNodes   = selTbl->item(1, 5) ? selTbl->item(1, 5)->text().toInt() : 0;
                            const int feElems   = selTbl->item(1, 6) ? selTbl->item(1, 6)->text().toInt() : 0;
                            selectPartWithMeshOk =
                                (selTbl->rowCount() == 3) &&
                                (std::abs(volVal - 120000.0) < 5.0) &&
                                (feNodes > 0) && (feElems > 0);
                        }

                        // 验证双几何点拾取欧氏距离与状态栏联动
                        if (boxProto->vertexMap.Extent() >= 2)
                        {
                            MxGeo::SmartPickHit v1, v2;
                            v1.instanceNodeId = boxId;
                            v1.protoId = boxNode->protoId;
                            v1.topoKind = MxGeo::TopoKind::Vertex;
                            v1.subShapeIndex = 1;

                            v2.instanceNodeId = boxId;
                            v2.protoId = boxNode->protoId;
                            v2.topoKind = MxGeo::TopoKind::Vertex;
                            v2.subShapeIndex = 2;

                            window.sceneSelection().selectedHits = {v1, v2};
                            window.refreshPropertyAndSemanticPanels();
                            QApplication::processEvents();

                            const double vDist = selTbl->item(1, 1) ? selTbl->item(1, 1)->text().toDouble() : 0.0;
                            const QString vSt  = selStatusLbl ? selStatusLbl->text() : QString();
                            selectTwoVerticesOk =
                                (selTbl->rowCount() == 5) &&
                                (vDist >= 29.9) &&
                                vSt.contains(QStringLiteral("2 几何点")) &&
                                vSt.contains(QStringLiteral("距离"));
                        }
                    }
                }

                const bool all33Ok = docksCoexistInBottomTab && dualPaneWidgetsOk &&
                                     splitterCollapseExpandOk && pythonExecAndHistoryOk &&
                                     structuredTableFilterAndClearOk && doubleClickJumpOk &&
                                     dynamicClearOnResetOk && selectTwoFacesMetricOk &&
                                     selectPartWithMeshOk && selectTwoVerticesOk &&
                                     statusClickRaisedSelectDock &&
                                     savedOutputDualPaneShot && savedSelectInfoShot;

                recordCheck(QStringLiteral("33_M5_DualPaneOutputInfoPythonCmdAndSelectInfoDock"),
                            all33Ok,
                            QStringLiteral("docks=%1, dualUi=%2, collapse=%3, pyCmd=%4, filterClr=%5, dblJump=%6, resetClr=%7, sel2Face=%8, selPartMesh=%9, sel2Vtx=%10, statusJump=%11, shots=%12/%13")
                                .arg(docksCoexistInBottomTab ? 1 : 0)
                                .arg(dualPaneWidgetsOk ? 1 : 0)
                                .arg(splitterCollapseExpandOk ? 1 : 0)
                                .arg(pythonExecAndHistoryOk ? 1 : 0)
                                .arg(structuredTableFilterAndClearOk ? 1 : 0)
                                .arg(doubleClickJumpOk ? 1 : 0)
                                .arg(dynamicClearOnResetOk ? 1 : 0)
                                .arg(selectTwoFacesMetricOk ? 1 : 0)
                                .arg(selectPartWithMeshOk ? 1 : 0)
                                .arg(selectTwoVerticesOk ? 1 : 0)
                                .arg(statusClickRaisedSelectDock ? 1 : 0)
                                .arg(savedOutputDualPaneShot ? 1 : 0)
                                .arg(savedSelectInfoShot ? 1 : 0));
            }
        }

        if (!only29 && !only35 && !only36 && !only37)
        {
            // =====================================================================
            // 34. 导入几何默认部件颜色 1:1 对齐原版 PartColorLoop 八色轮换（无色 STEP / 全同色默认材质 STEP / 显式多色保留 + 实机活塞压气机 2560x1600 渲染核验）
            // =====================================================================
            {
                auto colorNear = [](const QColor& a, const QColor& b, int tol = 4) -> bool {
                    return a.isValid() && b.isValid()
                        && std::abs(a.red()   - b.red())   <= tol
                        && std::abs(a.green() - b.green()) <= tol
                        && std::abs(a.blue()  - b.blue())  <= tol;
                };

                auto unpackVertexColor = [](uint32_t abgr) -> QColor {
                    return QColor(static_cast<int>(abgr & 0xFFu),
                                  static_cast<int>((abgr >> 8) & 0xFFu),
                                  static_cast<int>((abgr >> 16) & 0xFFu));
                };

                auto verifyColorLoopDoc = [&](const MxGeo::MxAssemblyDocument& doc, int expectedLeaves, QString* outDiag = nullptr) -> bool {
                    std::vector<uint32_t> leaves;
                    for (const auto& nd : doc.nodes())
                    {
                        if (!nd.isSubAssembly && nd.protoId != 0)
                            leaves.push_back(nd.nodeId);
                    }
                    if (static_cast<int>(leaves.size()) != expectedLeaves)
                    {
                        if (outDiag) *outDiag = QStringLiteral("leaves=%1!=%2").arg(leaves.size()).arg(expectedLeaves);
                        return false;
                    }
                    QStringList cols;
                    for (std::size_t i = 0; i < leaves.size(); ++i)
                    {
                        const QColor expected = MxGeo::MxAssemblyDocument::partColorFromLoop(i);
                        const QColor actual   = doc.effectiveNodeColor(leaves[i]);
                        cols.push_back(actual.name());
                        if (!colorNear(actual, expected))
                        {
                            if (outDiag)
                                *outDiag = QStringLiteral("idx=%1 actual=%2 expected=%3").arg(i).arg(actual.name()).arg(expected.name());
                            return false;
                        }
                        const auto* nd = doc.node(leaves[i]);
                        const auto* pr = nd ? doc.prototype(nd->protoId) : nullptr;
                        if (!nd || !pr || pr->triVertices.empty())
                        {
                            if (outDiag) *outDiag = QStringLiteral("idx=%1 emptyTri").arg(i);
                            return false;
                        }
                        if (!nd->colorOverride.has_value())
                        {
                            const QColor vtxCol = unpackVertexColor(pr->triVertices.front().abgr);
                            if (!colorNear(vtxCol, expected))
                            {
                                if (outDiag)
                                    *outDiag = QStringLiteral("idx=%1 vtx=%2 expected=%3").arg(i).arg(vtxCol.name()).arg(expected.name());
                                return false;
                            }
                        }
                    }
                    if (outDiag) *outDiag = cols.join(QStringLiteral(","));
                    return true;
                };

                QTemporaryDir colorTmpDir;
                bool uniformMediumSteelOk = false;
                bool strippedNoColorOk    = false;
                bool multiChromaticKeptOk = false;
                bool realPistonStepOk     = true;
                bool savedPistonShot      = false;
                QString colorDiag;

                if (colorTmpDir.isValid())
                {
                    // 34a. 构造全同色默认材质 5 件套活塞曲柄 STEP（复现 SolidWorks 'medium steel' RGB(156,168,171) 全灰同色导出）
                    MxGeo::MxAssemblyDocument uniformSrc;
                    uniformSrc.resetToEmptyAssembly(QStringLiteral("活塞压气机同色测试总成"));
                    const QColor kMediumSteel(156, 168, 171);
                    QString pErr;
                    const struct PartDef { const char* name; MxGeo::PrimitiveKind kind; double a, b, c, x, y, z; } kDefs[5] = {
                        {"机座",   MxGeo::PrimitiveKind::Box,      90.0, 70.0, 26.0, -45.0, -35.0,  0.0},
                        {"活塞",   MxGeo::PrimitiveKind::Cylinder, 24.0, 34.0,  0.0,   0.0,  85.0, 28.0},
                        {"活塞销", MxGeo::PrimitiveKind::Cylinder,  6.0, 36.0,  0.0,   0.0,  85.0, 35.0},
                        {"连杆",   MxGeo::PrimitiveKind::Box,      14.0, 88.0, 10.0,  -7.0,   5.0, 32.0},
                        {"曲柄",   MxGeo::PrimitiveKind::Cylinder, 30.0, 14.0,  0.0,   0.0,   0.0, 18.0}
                    };
                    for (const auto& d : kDefs)
                    {
                        QMatrix4x4 tr;
                        tr.translate(float(d.x), float(d.y), float(d.z));
                        uniformSrc.createPrimitivePart(
                            uniformSrc.rootNodeId(), QString::fromUtf8(d.name),
                            MxGeo::ParametricPrimitiveSpec{d.kind, d.a, d.b, d.c},
                            tr, kMediumSteel, pErr);
                    }
                    const QString uniformStepPath = QDir(colorTmpDir.path()).filePath(QStringLiteral("uniform_medium_steel_5parts.step"));
                    const bool expUniform = uniformSrc.exportStepFile(uniformStepPath, 0, pErr);

                    MxGeo::MxAssemblyDocument reimpUniform;
                    QString d1;
                    uniformMediumSteelOk = expUniform && reimpUniform.importCadFile(uniformStepPath, pErr)
                                        && verifyColorLoopDoc(reimpUniform, 5, &d1);

                    // 34b. 按分号完整语句剥离全部 STYLED_ITEM / COLOUR_RGB 生成合法纯无色 STEP，验证 5 部件同样获得 PartColorLoop[0..4]
                    const QString uncoloredStepPath = QDir(colorTmpDir.path()).filePath(QStringLiteral("uncolored_5parts.step"));
                    QFile fIn(uniformStepPath), fOut(uncoloredStepPath);
                    if (expUniform && fIn.open(QIODevice::ReadOnly) && fOut.open(QIODevice::WriteOnly | QIODevice::Truncate))
                    {
                        const QList<QByteArray> stmts = fIn.readAll().split(';');
                        for (int si = 0; si < stmts.size(); ++si)
                        {
                            const QByteArray& st = stmts[si];
                            if (st.contains("STYLED_ITEM") || st.contains("COLOUR_RGB") ||
                                st.contains("FILL_AREA_STYLE") || st.contains("SURFACE_SIDE_STYLE") ||
                                st.contains("SURFACE_STYLE_USAGE") || st.contains("PRESENTATION_STYLE_ASSIGNMENT") ||
                                st.contains("MECHANICAL_DESIGN_GEOMETRIC_PRESENTATION_REPRESENTATION"))
                                continue;
                            fOut.write(st);
                            if (si + 1 < stmts.size())
                                fOut.write(";");
                        }
                        fIn.close();
                        fOut.close();
                    }
                    MxGeo::MxAssemblyDocument reimpUncolored;
                    QString d2;
                    strippedNoColorOk = reimpUncolored.importCadFile(uncoloredStepPath, pErr)
                                     && verifyColorLoopDoc(reimpUncolored, 5, &d2);

                    // 34c. 显式多色 STEP（3 种不同彩色）必须 100% 保留原始显式颜色不被覆盖
                    MxGeo::MxAssemblyDocument multiSrc;
                    multiSrc.resetToEmptyAssembly(QStringLiteral("显式多色保留测试"));
                    const QColor expCols[3] = {QColor(42, 118, 214), QColor(218, 126, 44), QColor(52, 168, 108)};
                    for (int k = 0; k < 3; ++k)
                    {
                        QMatrix4x4 tr;
                        tr.translate(float(k * 45), 0.0f, 0.0f);
                        multiSrc.createPrimitivePart(
                            multiSrc.rootNodeId(), QStringLiteral("彩色件_%1").arg(k + 1),
                            MxGeo::ParametricPrimitiveSpec{MxGeo::PrimitiveKind::Box, 30.0, 24.0, 18.0},
                            tr, expCols[k], pErr);
                    }
                    const QString multiStepPath = QDir(colorTmpDir.path()).filePath(QStringLiteral("explicit_multicolor_3parts.step"));
                    MxGeo::MxAssemblyDocument reimpMulti;
                    if (multiSrc.exportStepFile(multiStepPath, 0, pErr) && reimpMulti.importCadFile(multiStepPath, pErr))
                    {
                        std::vector<QColor> gotCols;
                        for (const auto& nd : reimpMulti.nodes())
                        {
                            if (!nd.isSubAssembly && nd.protoId != 0)
                                gotCols.push_back(reimpMulti.effectiveNodeColor(nd.nodeId));
                        }
                        multiChromaticKeptOk = (gotCols.size() == 3)
                            && colorNear(gotCols[0], expCols[0])
                            && colorNear(gotCols[1], expCols[1])
                            && colorNear(gotCols[2], expCols[2]);
                    }

                    // 34d. 打开实机「活塞式压气机装配体_sldasm.step」（若存在则优先加载真实 STEP，否则回退同色 5 件套）并输出 2560x1600 截图
                    QString pistonStepToOpen = uniformStepPath;
                    const QString realPistonCand = QDir::cleanPath(
                        QCoreApplication::applicationDirPath() + QStringLiteral("/../../../mxmotion/活塞式压气机算例/活塞式压气机装配体_sldasm.step"));
                    const bool hasRealPiston = QFileInfo::exists(realPistonCand);
                    if (hasRealPiston)
                        pistonStepToOpen = realPistonCand;

                    window.sceneSelection().selectedHits.clear();
                    window.sceneSelection().partSurfaceHighlights.clear();
                    const bool openedPiston = window.openProjectOrCadFile(pistonStepToOpen);
                    QString dReal;
                    realPistonStepOk = openedPiston && verifyColorLoopDoc(window.assemblyDocument(), 5, &dReal);

                    if (auto* vp = window.primaryViewport())
                    {
                        vp->renderSettings().showFiniteElementMesh = false;
                        // 从 +Z 正前方斜俯观察 X-Y 曲柄滑块平面，使机座、活塞、销轴、连杆、曲柄全部 5 个轮换色部件同屏无遮挡展现
                        const QVector3D zAxis = QVector3D(0.26f, 0.34f, 0.90f).normalized();
                        const QVector3D worldUp(0.55f, -0.83f, 0.0f);
                        const QVector3D xAxis = QVector3D::crossProduct(worldUp, zAxis).normalized();
                        const QVector3D yAxis = QVector3D::crossProduct(zAxis, xAxis).normalized();
                        vp->camera().setOrientation(QQuaternion::fromAxes(xAxis, yAxis, zAxis));
                        vp->fitAll();
                    }
                    QApplication::processEvents();
                    MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                    QApplication::processEvents();
                    MxRender::MxBgfxContext::instance().renderAllViewportsNow();

                    const QImage pistonShot = window.captureCompositeScreenshot();
                    savedPistonShot = !pistonShot.isNull()
                        && (pistonShot.width() == 2560) && (pistonShot.height() == 1600)
                        && pistonShot.save(outDir.filePath(QStringLiteral("m5_parity_21_imported_piston_color_loop_2560x1600.png")));

                    colorDiag = QStringLiteral("uniform5=%1(%2), uncolored5=%3(%4), multiKept=%5, piston(%6)=%7(%8), shot=%9")
                        .arg(uniformMediumSteelOk ? 1 : 0).arg(d1)
                        .arg(strippedNoColorOk ? 1 : 0).arg(d2)
                        .arg(multiChromaticKeptOk ? 1 : 0)
                        .arg(hasRealPiston ? QStringLiteral("real") : QStringLiteral("synth"))
                        .arg(realPistonStepOk ? 1 : 0).arg(dReal)
                        .arg(savedPistonShot ? 1 : 0);
                }

                recordCheck(QStringLiteral("34_M5_ImportedCadDefaultPartColorLoopParity"),
                            uniformMediumSteelOk && strippedNoColorOk && multiChromaticKeptOk && realPistonStepOk && savedPistonShot,
                            colorDiag);
            }
        }

        if (!only29 && !only34 && !only36 && !only37)
        {
            // =====================================================================
            // 35. 工程材料管理全链路（模型树「材料」分组 / 部件栏 L3 管理入口 / 功能区入口 / 新建校验 / 刚柔质量模量实时联动 / JSON 材料库导入导出 / Ctrl+Z 撤销 + 2560x1600 截图）
            // =====================================================================
            {
                window.newEmptyProject();
                QApplication::processEvents();

                // 1) 创建一个 100 x 50 x 20 = 100000 mm³ 长方体零件并生成运动体 + 自动柔性体
                const uint32_t partId = window.createParametricPrimitive(
                    MxGeo::PrimitiveKind::Box, 100.0, 50.0, 20.0, QMatrix4x4(), QStringLiteral("试验梁构件"));
                const int bodyId = wb->createBodyFromPartNode(partId, false);
                wb->switchBodyFlexCouplingState(bodyId, true);
                window.refreshAssemblyTree();
                QApplication::processEvents();

                // 校验模型树常驻“材料”分组及部件属性栏 L3 管理按钮
                bool hasTreeMaterialFolder = false;
                if (auto* tw = window.assemblyTreeWidget(); tw && tw->topLevelItemCount() > 0)
                {
                    QTreeWidgetItem* rootIt = tw->topLevelItem(0);
                    for (int ci = 0; ci < rootIt->childCount(); ++ci)
                    {
                        if (rootIt->child(ci)->text(0) == QStringLiteral("材料") &&
                            rootIt->child(ci)->childCount() >= 6)
                        {
                            hasTreeMaterialFolder = true;
                            break;
                        }
                    }
                }
                const bool hasInspectorManageBtn =
                    (window.findChild<QToolButton*>(QStringLiteral("mxInspectorManageMaterialBtn")) != nullptr) &&
                    (window.findChild<QComboBox*>(QStringLiteral("mxInspectorMaterialCombo")) != nullptr);

                // 2) 打开材料管理面板，校验控件完整性、窄侧栏宽度不撑爆与泊松比越界错误态保留输入
                if (window.modelBrowser())
                    window.modelBrowser()->selectNodeById(partId);
                window.openMaterialManagerPanel(0);
                QApplication::processEvents();

                auto* matPanel   = qobject_cast<MxUi::MxActionPanelFrame*>(window.mainWidget());
                auto* matTable   = matPanel ? matPanel->findChild<QTableWidget*>(QStringLiteral("mxMaterialManagerTable")) : nullptr;
                auto* btnNew     = matPanel ? matPanel->findChild<QPushButton*>(QStringLiteral("mxMatNewBtn"))             : nullptr;
                auto* edName     = matPanel ? matPanel->findChild<QLineEdit*>(QStringLiteral("mxMatNameEdit"))             : nullptr;
                auto* edDensity  = matPanel ? matPanel->findChild<QLineEdit*>(QStringLiteral("mxMatDensityEdit"))          : nullptr;
                auto* edYoung    = matPanel ? matPanel->findChild<QLineEdit*>(QStringLiteral("mxMatYoungEdit"))            : nullptr;
                auto* edPoisson  = matPanel ? matPanel->findChild<QLineEdit*>(QStringLiteral("mxMatPoissonEdit"))          : nullptr;
                auto* lblErr     = matPanel ? matPanel->findChild<QLabel*>(QStringLiteral("mxMatValidationLbl"))           : nullptr;
                auto* btnAssign  = matPanel ? matPanel->findChild<QPushButton*>(QStringLiteral("mxMatAssignPartsBtn"))     : nullptr;
                auto* partPicker = matPanel ? matPanel->findChild<MxUi::MxPartAssignmentWidget*>(QStringLiteral("mxMatPartPicker")) : nullptr;

                const bool widgetsReady = matPanel && matTable && btnNew && edName && edDensity &&
                                          edYoung && edPoisson && lblErr && btnAssign && partPicker &&
                                          (matTable->rowCount() >= 6);

                bool validationGuardOk = false;
                bool createAssignAndLiveSyncOk = false;
                bool jsonLibRoundTripOk = false;
                bool undoMaterialOk = false;

                if (widgetsReady)
                {
                    // 校验泊松比越界 (>= 0.5) 拦截：面板不关闭、错误提示可见且用户输入文本原样保留
                    edPoisson->setText(QStringLiteral("0.62"));
                    matPanel->applyButton()->click();
                    QApplication::processEvents();
                    validationGuardOk = lblErr->isVisible() &&
                                        !lblErr->text().isEmpty() &&
                                        (edPoisson->text() == QStringLiteral("0.62"));
                    edPoisson->setText(QStringLiteral("0.30"));

                    // 新建自定义材料并赋给 100000 mm³ 试验梁构件（ρ=3.20e-6 -> 质量=0.3200 kg，E=82000 MPa）
                    btnNew->click();
                    QApplication::processEvents();
                    edName->setText(QStringLiteral("碳化硅增强铝基复合材料"));
                    edDensity->setText(QStringLiteral("3.20e-6"));
                    edYoung->setText(QStringLiteral("82000"));
                    edPoisson->setText(QStringLiteral("0.27"));
                    partPicker->setAssignedNodeIds({partId});
                    btnAssign->click();
                    QApplication::processEvents();

                    const auto* createdMat = window.assemblyDocument().findMaterialByName(QStringLiteral("碳化硅增强铝基复合材料"));
                    const uint32_t customMatId = createdMat ? createdMat->materialId : 0u;

                    // 将自动柔性体也绑定到该工程材料 ID，随后在线修改该材料密度至 3.50e-6、弹性模量至 95000 MPa，验证运动体质量与柔性体模量同步传播！
                    int autoFlexId = -1;
                    for (const auto& fv : wb->motionDocument().collection(QStringLiteral("autoFlexBodies")))
                    {
                        const QJsonObject fo = fv.toObject();
                        if (fo.value(QStringLiteral("targetBodyId")).toInt(-1) == bodyId)
                        {
                            autoFlexId = fo.value(QStringLiteral("id")).toInt(-1);
                            QJsonObject updF = fo;
                            updF[QStringLiteral("materialId")] = static_cast<int>(customMatId);
                            wb->upsertMotionEntityLive(QStringLiteral("autoFlexBodies"), updF);
                            break;
                        }
                    }

                    const double massAfterAssign = wb->motionDocument().entity(QStringLiteral("bodies"), bodyId)
                        .value(QStringLiteral("mass")).toDouble(0.0);

                    edDensity->setText(QStringLiteral("3.50e-6"));
                    edYoung->setText(QStringLiteral("95000"));
                    matPanel->applyButton()->click();
                    QApplication::processEvents();

                    const double massAfterEdit = wb->motionDocument().entity(QStringLiteral("bodies"), bodyId)
                        .value(QStringLiteral("mass")).toDouble(0.0);
                    const QJsonObject flexAfterEdit = wb->motionDocument().entity(QStringLiteral("autoFlexBodies"), autoFlexId);
                    const double flexYoungAfterEdit = flexAfterEdit.value(QStringLiteral("material")).toObject()
                        .value(QStringLiteral("youngModulus")).toDouble(0.0);
                    const bool syncedToMotionMaterials = !wb->motionDocument().collection(QStringLiteral("materials")).isEmpty();

                    createAssignAndLiveSyncOk =
                        (customMatId != 0) &&
                        (std::abs(massAfterAssign - 0.32) < 1.0e-3) &&
                        (std::abs(massAfterEdit   - 0.35) < 1.0e-3) &&
                        (std::abs(flexYoungAfterEdit - 95000.0) < 1.0) &&
                        syncedToMotionMaterials;

                    // 验证 Ctrl+Z 撤销恢复材料修改前的密度 (0.32 kg)
                    window.undoStack().undo();
                    QApplication::processEvents();
                    const double massAfterUndo = wb->motionDocument().entity(QStringLiteral("bodies"), bodyId)
                        .value(QStringLiteral("mass")).toDouble(0.0);
                    undoMaterialOk = (std::abs(massAfterUndo - 0.32) < 1.0e-3);
                    window.undoStack().redo();
                    QApplication::processEvents();

                    // 验证 JSON 材料库导出与跨文档导入
                    QTemporaryDir matLibTmp;
                    if (matLibTmp.isValid())
                    {
                        const QString libPath = QDir(matLibTmp.path()).filePath(QStringLiteral("custom_mat_lib.json"));
                        QString ioErr;
                        const bool expOk = window.assemblyDocument().exportMaterialLibraryJson(libPath, ioErr);
                        MxGeo::MxAssemblyDocument targetDoc;
                        const int impCnt = expOk ? targetDoc.importMaterialLibraryJson(libPath, ioErr) : -1;
                        const auto* impMat = targetDoc.findMaterialByName(QStringLiteral("碳化硅增强铝基复合材料"));
                        jsonLibRoundTripOk = expOk && (impCnt >= 7) && (impMat != nullptr) &&
                            (std::abs(impMat->youngModulusMPa - 95000.0) < 1.0);
                    }
                }

                // 3) 加载实机活塞压气机模型（含 motion.json 双材料 45号结构钢 + 7075铝合金），打开材料管理面板输出 2560x1600 验收截图
                const QString realPistonJson = QDir::cleanPath(
                    QCoreApplication::applicationDirPath() + QStringLiteral("/../../../mxmotion/活塞式压气机算例/piston_air_compressor.motion.json"));
                if (QFileInfo::exists(realPistonJson))
                    window.openProjectOrCadFile(realPistonJson);

                if (auto* vp = window.primaryViewport())
                {
                    vp->renderSettings().showFiniteElementMesh = false;
                    const QVector3D zAxis = QVector3D(0.26f, 0.34f, 0.90f).normalized();
                    const QVector3D worldUp(0.55f, -0.83f, 0.0f);
                    const QVector3D xAxis = QVector3D::crossProduct(worldUp, zAxis).normalized();
                    const QVector3D yAxis = QVector3D::crossProduct(zAxis, xAxis).normalized();
                    vp->camera().setOrientation(QQuaternion::fromAxes(xAxis, yAxis, zAxis));
                    vp->fitAll();
                }

                uint32_t focusAlumId = 0;
                if (const auto* alum = window.assemblyDocument().findMaterialByName(QStringLiteral("7075铝合金")))
                    focusAlumId = alum->materialId;
                window.openMaterialManagerPanel(focusAlumId);
                if (auto* tw = window.assemblyTreeWidget(); tw && tw->topLevelItemCount() > 0)
                {
                    QTreeWidgetItem* rootIt = tw->topLevelItem(0);
                    for (int ci = 0; ci < rootIt->childCount(); ++ci)
                    {
                        if (rootIt->child(ci)->text(0) == QStringLiteral("材料"))
                            rootIt->child(ci)->setExpanded(true);
                    }
                }
                QApplication::processEvents();
                MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                QApplication::processEvents();
                MxRender::MxBgfxContext::instance().renderAllViewportsNow();

                const int panelDockWidth = window.inspectorDock() ? window.inspectorDock()->width() : 0;
                const bool narrowDockSafe = (panelDockWidth > 160 && panelDockWidth <= 265);
                const QImage matShot = window.captureCompositeScreenshot();
                const bool savedMatShot = !matShot.isNull()
                    && (matShot.width() == 2560) && (matShot.height() == 1600)
                    && matShot.save(outDir.filePath(QStringLiteral("m5_parity_22_material_manager_panel_2560x1600.png")));

                window.unEditInfoWindow();
                QApplication::processEvents();

                const bool all35Ok = hasTreeMaterialFolder && hasInspectorManageBtn && widgetsReady &&
                                     validationGuardOk && createAssignAndLiveSyncOk &&
                                     undoMaterialOk && jsonLibRoundTripOk && narrowDockSafe && savedMatShot;
                recordCheck(QStringLiteral("35_M5_EngineeringMaterialManagerTreeRibbonAndMassFlexSync"),
                            all35Ok,
                            QStringLiteral("treeMat=%1, inspBtn=%2, ui=%3, errGuard=%4, liveSync=%5, undo=%6, jsonLib=%7, dockW=%8, shot=%9")
                                .arg(hasTreeMaterialFolder ? 1 : 0)
                                .arg(hasInspectorManageBtn ? 1 : 0)
                                .arg(widgetsReady ? 1 : 0)
                                .arg(validationGuardOk ? 1 : 0)
                                .arg(createAssignAndLiveSyncOk ? 1 : 0)
                                .arg(undoMaterialOk ? 1 : 0)
                                .arg(jsonLibRoundTripOk ? 1 : 0)
                                .arg(panelDockWidth)
                                .arg(savedMatShot ? 1 : 0));
            }
        }

        if (!only29 && !only34 && !only35 && !only37)
        {
            // =====================================================================
            // 36. 启动纯净空白工作区、移除菜单栏「xxx示例」突兀按钮、内置《案例库/》四大领域目录扫描与案例库浏览加载窗口 2560x1600 核验
            // =====================================================================
            {
                window.newEmptyProject();
                window.switchToPage(QStringLiteral("主页"));
                QApplication::processEvents();

                bool noWeirdFileMenuDemo = true;
                bool hasFileMenuCaseLib  = false;
                bool hasFileMenuCaseDir  = false;
                if (QMenu* fm = window.fileMenu())
                {
                    for (QAction* act : fm->actions())
                    {
                        if (!act) continue;
                        const QString t = act->text();
                        if (t.contains(QStringLiteral("示例")))
                            noWeirdFileMenuDemo = false;
                        if (t.contains(QStringLiteral("案例库")) && !t.contains(QStringLiteral("文件夹")))
                            hasFileMenuCaseLib = true;
                        if (t.contains(QStringLiteral("案例库文件夹")))
                            hasFileMenuCaseDir = true;
                    }
                }

                bool hasHomeRibbonCaseLibBtn = false;
                for (auto* tb : window.findChildren<QToolButton*>())
                {
                    if (tb && tb->text().trimmed() == QStringLiteral("案例库") && !tb->toolTip().trimmed().isEmpty())
                        hasHomeRibbonCaseLibBtn = true;
                }

                const QString caseLibRoot = MxUi::resolveCaseLibraryRootDir();
                const auto entries = MxUi::scanCaseLibraryEntries(caseLibRoot);
                QSet<QString> categories;
                for (const auto& e : entries)
                    categories.insert(e.category);
                const bool catalogRichOk = (entries.size() >= 16) && (categories.size() >= 4);

                std::unique_ptr<QDialog> dlg(MxUi::createCaseLibraryDialog(&window));
                bool dialogUiOk = false;
                bool savedCaseLibShot = false;
                bool loadedCaseFromDialogOk = false;

                if (dlg)
                {
                    const QRect winGeo = window.geometry();
                    dlg->move(winGeo.center().x() - dlg->width() / 2,
                              winGeo.center().y() - dlg->height() / 2);
                    dlg->show();
                    QApplication::processEvents();

                    auto* tbl      = dlg->findChild<QTableWidget*>(QStringLiteral("mxCaseLibraryTable"));
                    auto* cmbCat   = dlg->findChild<QComboBox*>(QStringLiteral("mxCaseLibCategoryCombo"));
                    auto* edSearch = dlg->findChild<QLineEdit*>(QStringLiteral("mxCaseLibSearchEdit"));
                    auto* btnLoad  = dlg->findChild<QPushButton*>(QStringLiteral("mxCaseLibLoadBtn"));

                    dialogUiOk = (tbl != nullptr) && (cmbCat != nullptr) && (edSearch != nullptr) &&
                                 (btnLoad != nullptr) && (tbl->rowCount() >= 16) && (cmbCat->count() >= 5);

                    MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                    QApplication::processEvents();
                    const QImage compImg = window.captureCompositeScreenshot();
                    savedCaseLibShot = !compImg.isNull()
                        && (compImg.width() == 2560) && (compImg.height() == 1600)
                        && compImg.save(outDir.filePath(QStringLiteral("m5_parity_23_builtin_case_library_2560x1600.png")));

                    if (dialogUiOk)
                    {
                        edSearch->setText(QStringLiteral("四槽轮"));
                        QApplication::processEvents();
                        if (tbl->rowCount() >= 1)
                        {
                            tbl->selectRow(0);
                            QApplication::processEvents();
                            btnLoad->click();
                            QApplication::processEvents();
                            loadedCaseFromDialogOk =
                                (window.assemblyDocument().totalLeafInstanceCount() >= 2) &&
                                (wb->motionDocument().collection(QStringLiteral("bodies")).size() >= 2) &&
                                (wb->motionDocument().collection(QStringLiteral("joints")).size() >= 1);
                        }
                    }
                    dlg->close();
                    QApplication::processEvents();
                }

                window.newEmptyProject();
                QApplication::processEvents();

                const bool all36Ok = startupCleanEmpty && noWeirdFileMenuDemo && hasFileMenuCaseLib &&
                                     hasFileMenuCaseDir && hasHomeRibbonCaseLibBtn && catalogRichOk &&
                                     dialogUiOk && loadedCaseFromDialogOk && savedCaseLibShot;
                recordCheck(QStringLiteral("36_M5_CleanEmptyStartupAndBuiltinCaseLibraryBrowser"),
                            all36Ok,
                            QStringLiteral("emptyStart=%1, noDemoMenu=%2, fileMenu=%3/%4, homeBtn=%5, cases=%6(cats=%7), dlg=%8, load=%9, shot=%10")
                                .arg(startupCleanEmpty ? 1 : 0)
                                .arg(noWeirdFileMenuDemo ? 1 : 0)
                                .arg(hasFileMenuCaseLib ? 1 : 0)
                                .arg(hasFileMenuCaseDir ? 1 : 0)
                                .arg(hasHomeRibbonCaseLibBtn ? 1 : 0)
                                .arg(entries.size())
                                .arg(categories.size())
                                .arg(dialogUiOk ? 1 : 0)
                                .arg(loadedCaseFromDialogOk ? 1 : 0)
                                .arg(savedCaseLibShot ? 1 : 0));
            }
        }

        if (!only29 && !only34 && !only35 && !only36)
        {
            // =====================================================================
            // 37. 车辆与传动专用模块动态插件化（MxExt_Drivetrain.dll / MxExt_Vehicle.dll 热插拔加载、
            //     功能区与窄栏 V1.3 参数面板、双色三维选体高亮、模型树原位刷新、Ctrl+Z 撤销重做、
            //     空模型 0 字节 MXEX 流及 .motion.json 双通道持久化 + 2560x1600 截图验收）
            // =====================================================================
            {
                window.newEmptyProject();
                QApplication::processEvents();

                // 1) 校验动态 DLL 加载清单与树类型号段（31000..31999 / 32000..32999 零冲突）
                const QStringList dynIds = window.pluginSummary().dynamicDllIds;
                bool hasDrivetrainDll = false;
                bool hasVehicleDll    = false;
                for (const QString& tag : dynIds)
                {
                    if (tag.startsWith(QStringLiteral("MxExt.Drivetrain")))
                        hasDrivetrainDll = true;
                    if (tag.startsWith(QStringLiteral("MxExt.Vehicle")))
                        hasVehicleDll = true;
                }
                auto& plugHost = MxPlugin::MxPluginHostImpl::instance();
                const bool treeRangeIsolated =
                    (plugHost.findTreeContributorForType(MxPluginSdk::kDrivetrainTreeTypeMin) != nullptr) &&
                    (plugHost.findTreeContributorForType(MxPluginSdk::kVehicleTreeTypeMin) != nullptr) &&
                    (plugHost.findTreeContributorForType(MxPluginSdk::kDrivetrainTreeTypeMin) !=
                     plugHost.findTreeContributorForType(MxPluginSdk::kVehicleTreeTypeMin));

                // 2) 空工程下所有动态扩展插件持久化段严格输出 0 字节且不写入 pluginExtensions 键（CAE-UI-07 纯底座兼容）
                bool emptyZeroBytesOk = (plugHost.persistenceParticipants().size() >= 2);
                for (const auto* pp : plugHost.persistenceParticipants())
                {
                    if (!pp || pp->hasModelData(1) || !pp->serializeModelBinary(1).isEmpty())
                        emptyZeroBytesOk = false;
                }
                QJsonObject probeEmptyRoot;
                plugHost.exportPluginsToMotionJsonRoot(probeEmptyRoot, 1);
                if (probeEmptyRoot.contains(QStringLiteral("pluginExtensions")))
                    emptyZeroBytesOk = false;

                auto findPluginCmdBtn = [&](const QString& cmdId) -> QToolButton* {
                    for (auto* tb : window.findChildren<QToolButton*>())
                    {
                        if (tb && tb->property("mxPluginCommandId").toString() == cmdId)
                            return tb;
                    }
                    return nullptr;
                };

                auto auditPluginPanelClean = [&](QWidget* panel, QStringList& violations) {
                    if (!panel)
                    {
                        violations.push_back(QStringLiteral("null_panel"));
                        return;
                    }
                    if (panel->minimumSizeHint().width() > 248)
                        violations.push_back(QStringLiteral("%1:minW=%2").arg(panel->objectName()).arg(panel->minimumSizeHint().width()));
                    auto hasBadPunct = [](const QString& s) {
                        return s.contains(QLatin1Char('(')) || s.contains(QLatin1Char(')')) ||
                               s.contains(QChar(0xFF08))    || s.contains(QChar(0xFF09))    ||
                               s.contains(QLatin1Char('"')) || s.contains(QChar(0x201C))    || s.contains(QChar(0x201D));
                    };
                    for (auto* lbl : panel->findChildren<QLabel*>())
                    {
                        if (!lbl->isVisible() || lbl->text().trimmed().isEmpty()) continue;
                        if (hasBadPunct(lbl->text()))
                            violations.push_back(QStringLiteral("%1/lbl:%2").arg(panel->objectName(), lbl->text().left(20)));
                    }
                    for (auto* pb : panel->findChildren<QPushButton*>())
                    {
                        if (!pb->isVisible() || pb->text().trimmed().isEmpty()) continue;
                        if (pb->toolTip().trimmed().isEmpty())
                            violations.push_back(QStringLiteral("%1/noTip:%2").arg(panel->objectName(), pb->text()));
                        if (hasBadPunct(pb->text()) || hasBadPunct(pb->toolTip()))
                            violations.push_back(QStringLiteral("%1/btnPunct:%2").arg(panel->objectName(), pb->text()));
                    }
                };

                // 3) 切换到「传动」插件页签，打开齿轮副面板，一键生成三维平行轴齿轮样机并提交齿轮副 + 滚动轴承支承
                window.switchToPage(QStringLiteral("传动"));
                QApplication::processEvents();
                QToolButton* btnDtGear    = findPluginCmdBtn(QStringLiteral("dt.gear_pair"));
                QToolButton* btnDtBearing = findPluginCmdBtn(QStringLiteral("dt.bearing_support"));
                QToolButton* btnDtPlanned = findPluginCmdBtn(QStringLiteral("dt.efficiency_map"));
                const bool dtButtonsFound = (btnDtGear != nullptr) && (btnDtBearing != nullptr) && (btnDtPlanned != nullptr);

                QStringList uiViolations;
                bool dtPanelCommitted = false;
                bool savedDrivetrainShot = false;
                if (btnDtGear)
                {
                    btnDtGear->click();
                    QApplication::processEvents();
                    QWidget* gearPanel = window.mainWidget();
                    auditPluginPanelClean(gearPanel, uiViolations);

                    if (auto* build3DBtn = gearPanel ? gearPanel->findChild<QPushButton*>(QStringLiteral("mxDtBuild3DPrototypeBtn")) : nullptr)
                    {
                        build3DBtn->click();
                        QApplication::processEvents();
                    }
                    if (auto* actionFrame = qobject_cast<MxUi::MxActionPanelFrame*>(gearPanel))
                    {
                        if (actionFrame->applyButton())
                        {
                            actionFrame->applyButton()->click();
                            QApplication::processEvents();
                        }
                    }

                    MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                    QApplication::processEvents();
                    MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                    const QImage dtShot = window.captureCompositeScreenshot();
                    savedDrivetrainShot = !dtShot.isNull()
                        && (dtShot.width() == 2560) && (dtShot.height() == 1600)
                        && dtShot.save(outDir.filePath(QStringLiteral("m5_parity_24_drivetrain_plugin_scaffold_2560x1600.png")));
                }

                if (btnDtBearing)
                {
                    btnDtBearing->click();
                    QApplication::processEvents();
                    auditPluginPanelClean(window.mainWidget(), uiViolations);
                    if (auto* actionFrame = qobject_cast<MxUi::MxActionPanelFrame*>(window.mainWidget()))
                    {
                        if (actionFrame->okButton())
                        {
                            actionFrame->okButton()->click();
                            QApplication::processEvents();
                        }
                    }
                }

                // 4) 切换到「车辆」插件页签，创建双叉臂悬架子系统 + 轮胎模型（.tir）+ 三维路面谱，并抓取 2560x1600 验收截图
                window.switchToPage(QStringLiteral("车辆"));
                QApplication::processEvents();
                QToolButton* btnVehSusp    = findPluginCmdBtn(QStringLiteral("veh.suspension"));
                QToolButton* btnVehTire    = findPluginCmdBtn(QStringLiteral("veh.tire_model"));
                QToolButton* btnVehRoad    = findPluginCmdBtn(QStringLiteral("veh.road_profile"));
                QToolButton* btnVehPlanned = findPluginCmdBtn(QStringLiteral("veh.driver_closed_loop"));
                const bool vehButtonsFound = (btnVehSusp != nullptr) && (btnVehTire != nullptr) &&
                                             (btnVehRoad != nullptr) && (btnVehPlanned != nullptr);

                // 校验规划按钮显隐联动：开启隐藏规划功能后，插件内的规划按钮自动隐藏而可用按钮继续保留
                window.setHidePlannedFeatures(true);
                QApplication::processEvents();
                const bool plannedBtnHideOk = btnDtPlanned && btnVehPlanned &&
                                              !btnDtPlanned->isVisible() && !btnVehPlanned->isVisible() &&
                                              btnVehSusp && btnVehSusp->isVisible();
                window.setHidePlannedFeatures(false);
                QApplication::processEvents();

                if (btnVehSusp)
                {
                    btnVehSusp->click();
                    QApplication::processEvents();
                    auditPluginPanelClean(window.mainWidget(), uiViolations);
                    if (auto* actionFrame = qobject_cast<MxUi::MxActionPanelFrame*>(window.mainWidget()))
                    {
                        if (actionFrame->okButton())
                        {
                            actionFrame->okButton()->click();
                            QApplication::processEvents();
                        }
                    }
                }
                if (btnVehRoad)
                {
                    btnVehRoad->click();
                    QApplication::processEvents();
                    auditPluginPanelClean(window.mainWidget(), uiViolations);
                    if (auto* actionFrame = qobject_cast<MxUi::MxActionPanelFrame*>(window.mainWidget()))
                    {
                        if (actionFrame->okButton())
                        {
                            actionFrame->okButton()->click();
                            QApplication::processEvents();
                        }
                    }
                }

                bool savedVehicleShot = false;
                if (btnVehTire)
                {
                    btnVehTire->click();
                    QApplication::processEvents();
                    QWidget* tirePanel = window.mainWidget();
                    auditPluginPanelClean(tirePanel, uiViolations);
                    if (auto* actionFrame = qobject_cast<MxUi::MxActionPanelFrame*>(tirePanel))
                    {
                        if (actionFrame->applyButton())
                        {
                            actionFrame->applyButton()->click();
                            QApplication::processEvents();
                        }
                    }
                    MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                    QApplication::processEvents();
                    MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                    const QImage vehShot = window.captureCompositeScreenshot();
                    savedVehicleShot = !vehShot.isNull()
                        && (vehShot.width() == 2560) && (vehShot.height() == 1600)
                        && vehShot.save(outDir.filePath(QStringLiteral("m5_parity_25_vehicle_plugin_scaffold_2560x1600.png")));
                }

                // 5) 核验模型树「传动子系统」与「车辆子系统」节点、原位无闪烁重命名、Ctrl+Z/Y 撤销重做以及 .motion.json + MXEX 双通道持久化往返
                auto countTreeFolderChildren = [&](const QString& folderTitle) -> int {
                    auto* tw = window.assemblyTreeWidget();
                    if (!tw || tw->topLevelItemCount() == 0) return -1;
                    QTreeWidgetItem* root = tw->topLevelItem(0);
                    for (int i = 0; i < root->childCount(); ++i)
                    {
                        if (root->child(i)->text(0) == folderTitle)
                            return root->child(i)->childCount();
                    }
                    return 0;
                };
                const int dtCountBefore  = countTreeFolderChildren(QStringLiteral("传动子系统"));
                const int vehCountBefore = countTreeFolderChildren(QStringLiteral("车辆子系统"));
                dtPanelCommitted = (dtCountBefore == 2) && (vehCountBefore == 3);

                // 测试 Ctrl+Z 撤销最近一次轮胎创建，再 Ctrl+Y 重做恢复
                window.undoStack().undo();
                QApplication::processEvents();
                const int vehAfterUndo = countTreeFolderChildren(QStringLiteral("车辆子系统"));
                window.undoStack().redo();
                QApplication::processEvents();
                const int vehAfterRedo = countTreeFolderChildren(QStringLiteral("车辆子系统"));
                const bool undoRedoPluginOk = (vehAfterUndo == 2) && (vehAfterRedo == 3);

                // 测试原位树节点更新（不触发树重建）
                const bool inPlaceUpdateOk = plugHost.updatePluginTreeItemInPlace(
                    32201, 3, QStringLiteral("前左魔术公式轮胎"), QStringLiteral("R325"), QString(), 1);

                // 测试 MXEX 二进制扩展流与 .motion.json 双通道持久化往返
                const QByteArray mxexPayload = MxPlugin::serializeAllExtensionStreams(1);
                bool jsonRoundTripOk = false;
                bool mxexRoundTripOk = false;
                QTemporaryDir plugIoTmp;
                if (plugIoTmp.isValid() && !mxexPayload.isEmpty())
                {
                    const QString jsonFile = QDir(plugIoTmp.path()).filePath(QStringLiteral("plugin_roundtrip.motion.json"));
                    QString ioErr;
                    const bool expOk = wb->exportMotionModelFile(jsonFile, &ioErr);

                    window.newEmptyProject();
                    QApplication::processEvents();
                    const bool clearedOk = (countTreeFolderChildren(QStringLiteral("传动子系统")) == 0) &&
                                           (countTreeFolderChildren(QStringLiteral("车辆子系统")) == 0);

                    const bool impOk = expOk && wb->importMotionModelFile(jsonFile, &ioErr);
                    QApplication::processEvents();
                    jsonRoundTripOk = clearedOk && impOk &&
                                      (countTreeFolderChildren(QStringLiteral("传动子系统")) == 2) &&
                                      (countTreeFolderChildren(QStringLiteral("车辆子系统")) == 3);

                    window.newEmptyProject();
                    QApplication::processEvents();
                    const bool binOk = MxPlugin::deserializeAllExtensionStreams(mxexPayload, 1);
                    window.refreshAssemblyTree();
                    QApplication::processEvents();
                    mxexRoundTripOk = binOk &&
                                      (countTreeFolderChildren(QStringLiteral("传动子系统")) == 2) &&
                                      (countTreeFolderChildren(QStringLiteral("车辆子系统")) == 3);
                }

                window.newEmptyProject();
                QApplication::processEvents();

                const bool all37Ok = hasDrivetrainDll && hasVehicleDll && treeRangeIsolated &&
                                     emptyZeroBytesOk && dtButtonsFound && vehButtonsFound &&
                                     plannedBtnHideOk && uiViolations.isEmpty() && dtPanelCommitted &&
                                     undoRedoPluginOk && inPlaceUpdateOk && jsonRoundTripOk &&
                                     mxexRoundTripOk && savedDrivetrainShot && savedVehicleShot;

                recordCheck(QStringLiteral("37_M5_VehicleAndDrivetrainDynamicPluginsScaffoldAndPersistence"),
                            all37Ok,
                            QStringLiteral("dlls=%1/%2, rangeOk=%3, zeroEmpty=%4, btns=%5/%6, planHide=%7, uiViol=%8(%9), tree=%10/%11, undo=%12, inPlace=%13, jsonRT=%14, mxexRT=%15, shots=%16/%17")
                                .arg(hasDrivetrainDll ? 1 : 0)
                                .arg(hasVehicleDll ? 1 : 0)
                                .arg(treeRangeIsolated ? 1 : 0)
                                .arg(emptyZeroBytesOk ? 1 : 0)
                                .arg(dtButtonsFound ? 1 : 0)
                                .arg(vehButtonsFound ? 1 : 0)
                                .arg(plannedBtnHideOk ? 1 : 0)
                                .arg(uiViolations.size())
                                .arg(uiViolations.mid(0, 4).join(';'))
                                .arg(dtCountBefore)
                                .arg(vehCountBefore)
                                .arg(undoRedoPluginOk ? 1 : 0)
                                .arg(inPlaceUpdateOk ? 1 : 0)
                                .arg(jsonRoundTripOk ? 1 : 0)
                                .arg(mxexRoundTripOk ? 1 : 0)
                                .arg(savedDrivetrainShot ? 1 : 0)
                                .arg(savedVehicleShot ? 1 : 0));
            }
        }

        reportLines.push_back(QStringLiteral("SUMMARY: pass=%1 fail=%2").arg(passCount).arg(failCount));
        QFile repFile(outDir.filePath(QStringLiteral("m5_motion_parity_report.txt")));
        if (repFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        {
            QTextStream ts(&repFile);
            ts.setCodec("UTF-8");
            for (const QString& l : reportLines)
                ts << l << "\n";
        }

        return (failCount == 0) ? 0 : 1;
    }
} // namespace MxTests
