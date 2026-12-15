#include "UiShell/MxMaterialManagerPanel.h"

#include "MotionWorkbench/MxMotionWorkbench.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "UiShell/MxDefaultInspectorPanel.h"
#include "UiShell/MxMainWindow.h"
#include "UiShell/MxModelBrowserDock.h"
#include "UiShell/MxParamWidgets.h"

#include "UiMetrics.h"
#include "UiPalette.h"
#include "mFoldSection.h"
#include "mFramelessDialog.h"
#include "mFramelessMessageBox.h"
#include "mPanelHostProvider.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include <cmath>
#include <memory>

using MechMainWindow::FoldSection;
using MxFunctions::UiMetrics;
using MxFunctions::UiPalette;

namespace MxUi
{
    namespace
    {
        QWidget* makeUnitFieldRow(QLineEdit* edit, const QString& unitText, QWidget* parent)
        {
            if (unitText.isEmpty())
                return edit;
            auto* row = new QWidget(parent);
            row->setMinimumWidth(0);
            row->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            auto* lay = new QHBoxLayout(row);
            lay->setContentsMargins(0, 0, 0, 0);
            lay->setSpacing(UiMetrics::baseG() - 2);
            lay->addWidget(edit, 1);

            auto* unitLbl = new QLabel(unitText, row);
            unitLbl->setStyleSheet(QStringLiteral("font-size:%1px; color:%2;")
                .arg(UiMetrics::bodyFontSize())
                .arg(UiPalette::mutedHex()));
            lay->addWidget(unitLbl, 0);
            return row;
        }

        void applyFieldErrorState(QLineEdit* edit, bool hasError)
        {
            if (!edit)
                return;
            if (hasError)
            {
                edit->setStyleSheet(QStringLiteral(
                    "QLineEdit { border:1px solid %1; background:%2; color:%3; font-size:%4px; }")
                    .arg(UiPalette::errorHex(), UiPalette::surfaceHex(), UiPalette::textHex())
                    .arg(UiMetrics::bodyFontSize()));
            }
            else
            {
                edit->setStyleSheet(QString());
            }
        }

        void notifyAllMaterialConsumers(MxMainWindow* hostWindow)
        {
            if (!hostWindow)
                return;
            if (auto* motionWb = hostWindow->motionWorkbench())
                motionWb->syncMaterialsFromAssemblyAndPropagate();
            hostWindow->refreshAssemblyTree();
            hostWindow->refreshPropertyAndSemanticPanels();
            MxRender::MxBgfxContext::instance().requestFrame();
        }
    } // namespace

    uint32_t openStandardMaterialLibraryDialog(MxMainWindow* hostWindow)
    {
        if (!hostWindow)
            return 0;

        MechMainWindow::mFramelessDialog dlg(hostWindow);
        dlg.setWindowTitle(QStringLiteral("标准工程材料库"));
        dlg.setObjectName(QStringLiteral("mxStandardMaterialLibraryDialog"));
        dlg.resize(760, 480);

        auto* content = new QWidget(&dlg);
        auto* rootLay = new QVBoxLayout(content);
        const int g = UiMetrics::baseG();
        const int h = UiMetrics::controlHeight();
        rootLay->setContentsMargins(2 * g, 2 * g, 2 * g, 2 * g);
        rootLay->setSpacing(g);

        auto* filterRow = new QHBoxLayout();
        filterRow->setContentsMargins(0, 0, 0, 0);
        filterRow->setSpacing(g);

        auto* lblCat = new QLabel(QStringLiteral("材料类别:"), content);
        auto* cmbCat = new QComboBox(content);
        cmbCat->setObjectName(QStringLiteral("mxStdMatCategoryCombo"));
        cmbCat->setFixedHeight(h);
        cmbCat->addItems({
            QStringLiteral("全部类别"),
            QStringLiteral("钢铁材料"),
            QStringLiteral("铸铁材料"),
            QStringLiteral("轻合金"),
            QStringLiteral("有色金属"),
            QStringLiteral("高分子与弹性体")
        });

        auto* lblSearch = new QLabel(QStringLiteral("检索:"), content);
        auto* edSearch  = new QLineEdit(content);
        edSearch->setObjectName(QStringLiteral("mxStdMatSearchEdit"));
        edSearch->setFixedHeight(h);
        edSearch->setClearButtonEnabled(true);
        edSearch->setPlaceholderText(QStringLiteral("输入材料牌号或用途筛选"));

        filterRow->addWidget(lblCat, 0);
        filterRow->addWidget(cmbCat, 0);
        filterRow->addSpacing(g);
        filterRow->addWidget(lblSearch, 0);
        filterRow->addWidget(edSearch, 1);
        rootLay->addLayout(filterRow);

        auto* table = new QTableWidget(content);
        table->setObjectName(QStringLiteral("mxStandardMaterialTable"));
        table->setColumnCount(6);
        table->setHorizontalHeaderLabels({
            QStringLiteral("材料名称"),
            QStringLiteral("类别"),
            QStringLiteral("密度 kg/mm³"),
            QStringLiteral("弹性模量 MPa"),
            QStringLiteral("泊松比"),
            QStringLiteral("屈服强度 MPa")
        });
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->verticalHeader()->setVisible(false);
        table->verticalHeader()->setDefaultSectionSize(h);
        table->horizontalHeader()->setFixedHeight(h);
        table->horizontalHeader()->setStretchLastSection(true);
        table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        table->setStyleSheet(QStringLiteral(
            "QTableWidget { border:1px solid %1; border-radius:0px; background:%2; color:%3; gridline-color:%1; font-size:%4px; }"
            "QHeaderView::section { background:%5; color:%3; border:none; border-right:1px solid %1; border-bottom:1px solid %1; padding:0 6px; font-size:%4px; }")
            .arg(UiPalette::borderHex(), UiPalette::surfaceHex(), UiPalette::textHex())
            .arg(UiMetrics::bodyFontSize())
            .arg(UiPalette::headerHex()));
        rootLay->addWidget(table, 1);

        auto* descLbl = new QLabel(content);
        descLbl->setWordWrap(true);
        descLbl->setStyleSheet(QStringLiteral("font-size:%1px; color:%2;")
            .arg(UiMetrics::bodyFontSize())
            .arg(UiPalette::mutedHex()));
        rootLay->addWidget(descLbl, 0);

        auto* btnRow = new QHBoxLayout();
        btnRow->setContentsMargins(0, 0, 0, 0);
        btnRow->setSpacing(g);
        btnRow->addStretch(1);

        auto makeStdDlgBtn = [&](const QString& text, const QString& objName, int minW, const QString& tip) {
            auto* b = new QPushButton(text, content);
            if (!objName.isEmpty())
                b->setObjectName(objName);
            b->setProperty("mxBtnNoMinCap", true);
            b->setProperty("mxBtnNoTheme", true);
            b->setFixedHeight(h);
            b->setMinimumWidth(minW);
            b->setStyleSheet(QStringLiteral(
                "QPushButton { font-family:'%9'; font-size:%11px; color:%1;"
                " background:%2; border:1px solid %3; border-radius:%10px;"
                " width:auto; min-width:%12px; padding:0 12px; }"
                "QPushButton:hover { background:%4; }"
                "QPushButton:pressed, QPushButton:checked { background:%5; color:%6; }"
                "QPushButton:disabled { color:%7; background:%8; }")
                .arg(UiPalette::textHex(),
                     UiPalette::surfaceHex(),
                     UiPalette::borderHex(),
                     UiPalette::hoverHex(),
                     UiPalette::selectedHex(),
                     UiPalette::selectedTextHex(),
                     UiPalette::disabledHex(),
                     UiPalette::panelHex(),
                     UiMetrics::uiFontFamily())
                .arg(UiMetrics::zoneRadius())
                .arg(UiMetrics::bodyFontSize())
                .arg(minW));
            b->setToolTip(tip);
            return b;
        };
        auto* btnImport = makeStdDlgBtn(
            QStringLiteral("载入所选材料"),
            QStringLiteral("mxStdMatLoadBtn"),
            112,
            QStringLiteral("将所选标准材料载入当前工程材料目录"));
        auto* btnCancel = makeStdDlgBtn(
            QStringLiteral("取消"),
            QString(),
            72,
            QStringLiteral("关闭标准工程材料库窗口"));

        btnRow->addWidget(btnImport);
        btnRow->addWidget(btnCancel);
        rootLay->addLayout(btnRow);

        dlg.setContentWidget(content);

        const auto& stdLib = MxGeo::MxAssemblyDocument::standardMaterialLibrary();
        auto populateStdTable = [&] {
            const QString catFilter = cmbCat->currentText();
            const QString kw = edSearch->text().trimmed();
            table->setRowCount(0);

            for (std::size_t idx = 0; idx < stdLib.size(); ++idx)
            {
                const auto& m = stdLib[idx];
                if (cmbCat->currentIndex() > 0 && m.category != catFilter)
                    continue;
                if (!kw.isEmpty() &&
                    !m.name.contains(kw, Qt::CaseInsensitive) &&
                    !m.category.contains(kw, Qt::CaseInsensitive) &&
                    !m.description.contains(kw, Qt::CaseInsensitive))
                {
                    continue;
                }

                const int r = table->rowCount();
                table->insertRow(r);
                auto* c0 = new QTableWidgetItem(m.name);
                c0->setData(Qt::UserRole, static_cast<int>(idx));
                c0->setToolTip(m.description);
                table->setItem(r, 0, c0);
                table->setItem(r, 1, new QTableWidgetItem(m.category));
                table->setItem(r, 2, new QTableWidgetItem(QString::number(m.densityKgPerMm3, 'e', 2)));
                table->setItem(r, 3, new QTableWidgetItem(QString::number(m.youngModulusMPa, 'f', 0)));
                table->setItem(r, 4, new QTableWidgetItem(QString::number(m.poissonRatio, 'f', 3)));
                table->setItem(r, 5, new QTableWidgetItem(QString::number(m.yieldStrengthMPa, 'f', 0)));
            }
            if (table->rowCount() > 0)
                table->selectRow(0);
            btnImport->setEnabled(table->rowCount() > 0);
        };

        QObject::connect(table, &QTableWidget::itemSelectionChanged, &dlg, [&] {
            const int r = table->currentRow();
            if (r < 0 || !table->item(r, 0))
            {
                descLbl->clear();
                return;
            }
            const int libIdx = table->item(r, 0)->data(Qt::UserRole).toInt();
            if (libIdx >= 0 && libIdx < static_cast<int>(stdLib.size()))
                descLbl->setText(stdLib[static_cast<std::size_t>(libIdx)].description);
        });
        QObject::connect(cmbCat, qOverload<int>(&QComboBox::currentIndexChanged), &dlg, [&] { populateStdTable(); });
        QObject::connect(edSearch, &QLineEdit::textChanged, &dlg, [&] { populateStdTable(); });

        uint32_t importedMatId = 0;
        auto acceptSelected = [&] {
            const int r = table->currentRow();
            if (r < 0 || !table->item(r, 0))
                return;
            const int libIdx = table->item(r, 0)->data(Qt::UserRole).toInt();
            if (libIdx < 0 || libIdx >= static_cast<int>(stdLib.size()))
                return;

            auto& doc = hostWindow->assemblyDocument();
            MxGeo::CadMaterialInfo picked = stdLib[static_cast<std::size_t>(libIdx)];
            if (const auto* existing = doc.findMaterialByName(picked.name))
            {
                importedMatId = existing->materialId;
            }
            else
            {
                const auto beforeSnap = doc.captureSnapshot();
                picked.materialId = 0;
                const uint32_t newId = doc.upsertProjectMaterial(picked);
                if (newId != 0)
                {
                    importedMatId = newId;
                    const auto afterSnap = doc.captureSnapshot();
                    hostWindow->undoStack().push(
                        QStringLiteral("载入标准材料: %1").arg(picked.name),
                        [hostWindow, afterSnap] {
                            hostWindow->assemblyDocument().restoreSnapshot(afterSnap);
                            notifyAllMaterialConsumers(hostWindow);
                        },
                        [hostWindow, beforeSnap] {
                            hostWindow->assemblyDocument().restoreSnapshot(beforeSnap);
                            notifyAllMaterialConsumers(hostWindow);
                        });
                    notifyAllMaterialConsumers(hostWindow);
                }
            }
            dlg.accept();
        };

        QObject::connect(btnImport, &QPushButton::clicked, &dlg, acceptSelected);
        QObject::connect(table, &QTableWidget::cellDoubleClicked, &dlg, [&](int, int) { acceptSelected(); });
        QObject::connect(btnCancel, &QPushButton::clicked, &dlg, &QDialog::reject);

        populateStdTable();
        dlg.exec();
        return importedMatId;
    }

    void openMaterialManagerPanel(MxMainWindow* hostWindow, uint32_t focusMaterialId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!hostWindow || !panelHost)
            return;

        // 在 unEditInfoWindow 清理之前抓取当前模型树或视口中预选的部件，以便一键指派材料
        std::vector<uint32_t> preselectedNodes;
        if (auto* browser = hostWindow->modelBrowser())
            preselectedNodes = browser->selectedAssemblyNodeIds();
        if (preselectedNodes.empty())
        {
            for (const auto& hit : hostWindow->sceneSelection().selectedHits)
            {
                if (hit.instanceNodeId != 0 &&
                    std::find(preselectedNodes.begin(), preselectedNodes.end(), hit.instanceNodeId) == preselectedNodes.end())
                {
                    preselectedNodes.push_back(hit.instanceNodeId);
                }
            }
        }

        auto& doc = hostWindow->assemblyDocument();
        if (doc.materials().empty())
            doc.initDefaultProjectMaterials();

        if (focusMaterialId == 0 && !preselectedNodes.empty())
        {
            if (const auto* nd = doc.node(preselectedNodes.front()))
            {
                if (doc.findMaterialById(nd->material.materialId))
                    focusMaterialId = nd->material.materialId;
                else if (const auto* byName = doc.findMaterialByName(nd->material.name))
                    focusMaterialId = byName->materialId;
            }
        }
        if (focusMaterialId == 0 && !doc.materials().empty())
            focusMaterialId = doc.materials().front().materialId;

        panelHost->unEditInfoWindow();

        auto* panel = new MxActionPanelFrame(QStringLiteral("材料管理"), true);
        panel->setObjectName(QStringLiteral("mxMaterialManagerPanel"));
        if (panel->okButton())
            panel->okButton()->setToolTip(QStringLiteral("保存当前材料参数修改并退出材料管理面板"));
        if (panel->applyButton())
            panel->applyButton()->setToolTip(QStringLiteral("保存当前材料参数修改并保持面板开启"));
        if (panel->cancelButton())
            panel->cancelButton()->setToolTip(QStringLiteral("关闭材料管理面板"));

        const int ctrlH = UiMetrics::controlHeight();
        const int gap   = UiMetrics::baseG();

        struct PanelState
        {
            uint32_t currentMatId = 0;
            bool syncingUi = false;
        };
        auto st = std::make_shared<PanelState>();
        st->currentMatId = focusMaterialId;

        // ================= 1. 工程材料目录列表 =================
        auto* foldList = new FoldSection(QStringLiteral("工程材料"), panel->bodyWidget());
        auto* barRowWidget = new QWidget(foldList);
        barRowWidget->setMinimumWidth(0);
        barRowWidget->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* barLay = new QHBoxLayout(barRowWidget);
        barLay->setContentsMargins(0, 0, 0, 0);
        barLay->setSpacing(gap - 2);

        auto makeActionBtn = [&](const QString& text, const QString& objName, const QString& tip) {
            auto* b = new QPushButton(text, barRowWidget);
            b->setObjectName(objName);
            b->setProperty("mxBtnNoMinCap", true);
            b->setFixedHeight(ctrlH);
            b->setMinimumWidth(0);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            b->setStyleSheet(QStringLiteral("QPushButton { width:auto; min-width:0px; padding:0 2px; }"));
            b->setToolTip(tip);
            return b;
        };
        auto* btnNew    = makeActionBtn(QStringLiteral("新建"),   QStringLiteral("mxMatNewBtn"),    QStringLiteral("在当前工程中新增自定义材料"));
        auto* btnStdLib = makeActionBtn(QStringLiteral("标准库"), QStringLiteral("mxMatStdLibBtn"), QStringLiteral("从内置标准工程材料库挑选并载入材料"));
        auto* btnClone  = makeActionBtn(QStringLiteral("复制"),   QStringLiteral("mxMatCloneBtn"),  QStringLiteral("基于当前所选材料创建副本"));
        auto* btnDelete = makeActionBtn(QStringLiteral("删除"),   QStringLiteral("mxMatDeleteBtn"), QStringLiteral("从工程材料目录中删除当前材料"));
        barLay->addWidget(btnNew, 2);
        barLay->addWidget(btnStdLib, 3);
        barLay->addWidget(btnClone, 2);
        barLay->addWidget(btnDelete, 2);
        foldList->addRow(barRowWidget);

        auto* matTable = new QTableWidget(foldList);
        matTable->setObjectName(QStringLiteral("mxMaterialManagerTable"));
        matTable->setColumnCount(3);
        matTable->setHorizontalHeaderLabels({
            QStringLiteral("名称"),
            QStringLiteral("密度"),
            QStringLiteral("部件")
        });
        matTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        matTable->setSelectionMode(QAbstractItemView::SingleSelection);
        matTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        matTable->verticalHeader()->setVisible(false);
        matTable->verticalHeader()->setDefaultSectionSize(ctrlH);
        matTable->horizontalHeader()->setFixedHeight(ctrlH);
        matTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        matTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
        matTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
        matTable->setColumnWidth(1, 68);
        matTable->setColumnWidth(2, 40);
        matTable->setMinimumHeight(ctrlH * 5 + 4);
        matTable->setMaximumHeight(ctrlH * 7 + 4);
        matTable->setMinimumWidth(0);
        matTable->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        matTable->setStyleSheet(QStringLiteral(
            "QTableWidget { border:1px solid %1; border-radius:0px; background:%2; color:%3; gridline-color:%1; font-size:%4px; }"
            "QHeaderView::section { background:%5; color:%3; border:none; border-right:1px solid %1; border-bottom:1px solid %1; padding:0 4px; font-size:%4px; }")
            .arg(UiPalette::borderHex(), UiPalette::surfaceHex(), UiPalette::textHex())
            .arg(UiMetrics::bodyFontSize())
            .arg(UiPalette::headerHex()));
        foldList->addRow(matTable);

        auto* ioRowWidget = new QWidget(foldList);
        ioRowWidget->setMinimumWidth(0);
        ioRowWidget->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto* ioLay = new QHBoxLayout(ioRowWidget);
        ioLay->setContentsMargins(0, 0, 0, 0);
        ioLay->setSpacing(gap);
        auto* btnImportJson = makeActionBtn(QStringLiteral("导入材料库"), QStringLiteral("mxMatImportLibBtn"), QStringLiteral("从外部 JSON 材料库文件批量导入材料"));
        auto* btnExportJson = makeActionBtn(QStringLiteral("导出材料库"), QStringLiteral("mxMatExportLibBtn"), QStringLiteral("将当前工程材料目录导出保存为 JSON 材料库文件"));
        ioLay->addWidget(btnImportJson);
        ioLay->addWidget(btnExportJson);
        foldList->addRow(ioRowWidget);
        panel->addSection(foldList);

        // ================= 2. 材料定义（遵循材料专用约定默认展开） =================
        auto* foldDef = new FoldSection(QStringLiteral("材料定义"), panel->bodyWidget());
        auto makeFieldEdit = [&](const QString& objName, QWidget* p) {
            auto* le = new QLineEdit(p);
            le->setObjectName(objName);
            le->setFixedHeight(ctrlH);
            le->setMinimumWidth(36);
            le->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            return le;
        };
        auto* edName = makeFieldEdit(QStringLiteral("mxMatNameEdit"), foldDef);
        auto* cmbCategory = new QComboBox(foldDef);
        cmbCategory->setObjectName(QStringLiteral("mxMatCategoryCombo"));
        cmbCategory->setFixedHeight(ctrlH);
        cmbCategory->setMinimumWidth(36);
        cmbCategory->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        cmbCategory->addItems({
            QStringLiteral("钢铁材料"),
            QStringLiteral("轻合金"),
            QStringLiteral("铸铁材料"),
            QStringLiteral("有色金属"),
            QStringLiteral("高分子与弹性体"),
            QStringLiteral("自定义材料")
        });
        auto* edDesc = makeFieldEdit(QStringLiteral("mxMatDescEdit"), foldDef);
        edDesc->setPlaceholderText(QStringLiteral("选填牌号或工况说明"));

        foldDef->addRow(QStringLiteral("材料名称:"), edName);
        foldDef->addRow(QStringLiteral("材料类别:"), cmbCategory);
        foldDef->addRow(QStringLiteral("备注说明:"), edDesc);
        panel->addSection(foldDef);

        // ================= 3. 力学参数（遵循材料专用约定默认展开） =================
        auto* foldMech = new FoldSection(QStringLiteral("力学参数"), panel->bodyWidget());
        auto* edDensity = makeFieldEdit(QStringLiteral("mxMatDensityEdit"), foldMech);
        auto* edYoung   = makeFieldEdit(QStringLiteral("mxMatYoungEdit"),   foldMech);
        auto* edPoisson = makeFieldEdit(QStringLiteral("mxMatPoissonEdit"), foldMech);
        auto* edYield   = makeFieldEdit(QStringLiteral("mxMatYieldEdit"),   foldMech);
        auto* edDamping = makeFieldEdit(QStringLiteral("mxMatDampingEdit"), foldMech);

        auto* lblValidation = new QLabel(foldMech);
        lblValidation->setObjectName(QStringLiteral("mxMatValidationLbl"));
        lblValidation->setWordWrap(true);
        lblValidation->setVisible(false);
        lblValidation->setStyleSheet(QStringLiteral("font-size:%1px; color:%2;")
            .arg(UiMetrics::bodyFontSize())
            .arg(UiPalette::errorHex()));

        foldMech->addRow(QStringLiteral("密度:"),     makeUnitFieldRow(edDensity, QStringLiteral("kg/mm³"), foldMech));
        foldMech->addRow(QStringLiteral("弹性模量:"), makeUnitFieldRow(edYoung,   QStringLiteral("MPa"),    foldMech));
        foldMech->addRow(QStringLiteral("泊松比:"),   edPoisson);
        foldMech->addRow(QStringLiteral("屈服强度:"), makeUnitFieldRow(edYield,   QStringLiteral("MPa"),    foldMech));
        foldMech->addRow(QStringLiteral("材料阻尼:"), edDamping);
        foldMech->addRow(lblValidation);
        panel->addSection(foldMech);

        // ================= 4. 部件指派（三维视口互斥拾取 + 一键指派） =================
        auto* foldAssign = new FoldSection(QStringLiteral("指派给部件"), panel->bodyWidget());
        auto* partPicker = new MxPartAssignmentWidget(&doc, &hostWindow->sceneSelection(), foldAssign);
        partPicker->setObjectName(QStringLiteral("mxMatPartPicker"));
        if (!preselectedNodes.empty())
            partPicker->setAssignedNodeIds(preselectedNodes);

        auto* btnAssignParts = new QPushButton(QStringLiteral("赋给已选部件"), foldAssign);
        btnAssignParts->setObjectName(QStringLiteral("mxMatAssignPartsBtn"));
        btnAssignParts->setProperty("mxBtnNoMinCap", true);
        btnAssignParts->setFixedHeight(ctrlH);
        btnAssignParts->setMinimumWidth(0);
        btnAssignParts->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btnAssignParts->setStyleSheet(QStringLiteral("QPushButton { width:auto; min-width:0px; padding:0 6px; }"));
        btnAssignParts->setToolTip(QStringLiteral("将当前材料赋给上方列表中已选中的几何部件并同步更新质量惯量"));

        foldAssign->addRow(partPicker);
        foldAssign->addRow(btnAssignParts);
        panel->addSection(foldAssign);

        auto clearValidationErrors = [=] {
            applyFieldErrorState(edName, false);
            applyFieldErrorState(edDensity, false);
            applyFieldErrorState(edYoung, false);
            applyFieldErrorState(edPoisson, false);
            applyFieldErrorState(edYield, false);
            applyFieldErrorState(edDamping, false);
            lblValidation->clear();
            lblValidation->setVisible(false);
        };

        auto highlightPartsUsingCurrentMat = [=] {
            if (partPicker && !partPicker->assignedNodeIds().empty())
            {
                partPicker->refreshSurfaceHighlights();
                return;
            }
            auto& sel = hostWindow->sceneSelection();
            sel.partSurfaceHighlights.clear();
            for (uint32_t nid : hostWindow->assemblyDocument().leafNodesUsingMaterial(st->currentMatId))
                sel.partSurfaceHighlights[nid] = QColor(24, 144, 255, 168);
            MxRender::MxBgfxContext::instance().requestFrame();
        };

        auto loadFieldsFromCurrentMaterial = [=] {
            st->syncingUi = true;
            clearValidationErrors();
            const auto* mat = hostWindow->assemblyDocument().findMaterialById(st->currentMatId);
            if (mat)
            {
                edName->setText(mat->name);
                int catIdx = cmbCategory->findText(mat->category, Qt::MatchFixedString);
                if (catIdx < 0)
                {
                    cmbCategory->addItem(mat->category);
                    catIdx = cmbCategory->count() - 1;
                }
                cmbCategory->setCurrentIndex(catIdx);
                edDesc->setText(mat->description);
                edDensity->setText(QString::number(mat->densityKgPerMm3, 'g', 6));
                edYoung->setText(QString::number(mat->youngModulusMPa, 'g', 7));
                edPoisson->setText(QString::number(mat->poissonRatio, 'g', 5));
                edYield->setText(QString::number(mat->yieldStrengthMPa, 'g', 6));
                edDamping->setText(QString::number(mat->materialDamping, 'g', 5));
            }
            btnDelete->setEnabled(hostWindow->assemblyDocument().materials().size() > 1);
            st->syncingUi = false;
            highlightPartsUsingCurrentMat();
        };

        auto refreshMaterialTableInPlace = [=] {
            const QSignalBlocker block(matTable);
            const auto& mats = hostWindow->assemblyDocument().materials();
            matTable->setRowCount(static_cast<int>(mats.size()));
            int rowToSelect = -1;
            for (int r = 0; r < static_cast<int>(mats.size()); ++r)
            {
                const auto& m = mats[static_cast<std::size_t>(r)];
                const int usedCnt = hostWindow->assemblyDocument().countLeafPartsUsingMaterial(m.materialId);
                const QString tip = QStringLiteral("%1 · 类别 %2 · 密度 %3 kg/mm³ · 弹性模量 %4 MPa · 泊松比 %5")
                    .arg(m.name, m.category)
                    .arg(m.densityKgPerMm3, 0, 'e', 2)
                    .arg(m.youngModulusMPa, 0, 'f', 0)
                    .arg(m.poissonRatio, 0, 'f', 3);

                auto* itName = matTable->item(r, 0);
                if (!itName)
                {
                    itName = new QTableWidgetItem();
                    matTable->setItem(r, 0, itName);
                }
                itName->setText(m.name);
                itName->setData(Qt::UserRole, m.materialId);
                itName->setToolTip(tip);

                auto* itRho = matTable->item(r, 1);
                if (!itRho)
                {
                    itRho = new QTableWidgetItem();
                    matTable->setItem(r, 1, itRho);
                }
                itRho->setText(QString::number(m.densityKgPerMm3, 'e', 2));
                itRho->setToolTip(tip);

                auto* itCnt = matTable->item(r, 2);
                if (!itCnt)
                {
                    itCnt = new QTableWidgetItem();
                    itCnt->setTextAlignment(Qt::AlignCenter);
                    matTable->setItem(r, 2, itCnt);
                }
                itCnt->setText(QString::number(usedCnt));
                itCnt->setToolTip(QStringLiteral("当前共有 %1 个几何部件使用此材料").arg(usedCnt));

                if (m.materialId == st->currentMatId)
                    rowToSelect = r;
            }
            if (rowToSelect < 0 && !mats.empty())
            {
                rowToSelect = 0;
                st->currentMatId = mats.front().materialId;
            }
            if (rowToSelect >= 0)
                matTable->selectRow(rowToSelect);
            btnDelete->setEnabled(mats.size() > 1);
        };

        auto validateAndSaveCurrentMaterial = [=](bool assignPickedParts, bool requireNonEmptyParts) -> bool {
            clearValidationErrors();

            if (requireNonEmptyParts && partPicker->assignedNodeIds().empty())
            {
                lblValidation->setText(QStringLiteral("请先在上方部件列表或三维视口中拾取至少一个部件"));
                lblValidation->setVisible(true);
                return false;
            }

            const QString cleanName = edName->text().trimmed();
            if (cleanName.isEmpty())
            {
                applyFieldErrorState(edName, true);
                lblValidation->setText(QStringLiteral("材料名称不能为空"));
                lblValidation->setVisible(true);
                return false;
            }

            bool okRho = false, okE = false, okNu = false, okYield = false, okDamp = false;
            const double rho   = edDensity->text().trimmed().toDouble(&okRho);
            const double ym    = edYoung->text().trimmed().toDouble(&okE);
            const double nu    = edPoisson->text().trimmed().toDouble(&okNu);
            const double yld   = edYield->text().trimmed().isEmpty()   ? 0.0 : edYield->text().trimmed().toDouble(&okYield);
            const double damp  = edDamping->text().trimmed().isEmpty() ? 0.0 : edDamping->text().trimmed().toDouble(&okDamp);
            if (edYield->text().trimmed().isEmpty())   okYield = true;
            if (edDamping->text().trimmed().isEmpty()) okDamp  = true;

            if (!okRho || !std::isfinite(rho) || rho <= 0.0)
            {
                applyFieldErrorState(edDensity, true);
                lblValidation->setText(QStringLiteral("材料密度必须为大于零的有效数值"));
                lblValidation->setVisible(true);
                return false;
            }
            if (!okE || !std::isfinite(ym) || ym <= 0.0)
            {
                applyFieldErrorState(edYoung, true);
                lblValidation->setText(QStringLiteral("弹性模量必须为大于零的有效数值"));
                lblValidation->setVisible(true);
                return false;
            }
            if (!okNu || !std::isfinite(nu) || nu <= -1.0 || nu >= 0.5)
            {
                applyFieldErrorState(edPoisson, true);
                lblValidation->setText(QStringLiteral("泊松比必须处于 -1.0 与 0.5 之间"));
                lblValidation->setVisible(true);
                return false;
            }
            if (!okYield || !std::isfinite(yld) || yld < 0.0)
            {
                applyFieldErrorState(edYield, true);
                lblValidation->setText(QStringLiteral("屈服强度不能为负数"));
                lblValidation->setVisible(true);
                return false;
            }
            if (!okDamp || !std::isfinite(damp) || damp < 0.0)
            {
                applyFieldErrorState(edDamping, true);
                lblValidation->setText(QStringLiteral("材料阻尼系数不能为负数"));
                lblValidation->setVisible(true);
                return false;
            }

            auto& mDoc = hostWindow->assemblyDocument();
            const auto beforeSnap = mDoc.captureSnapshot();

            MxGeo::CadMaterialInfo draft;
            draft.materialId       = st->currentMatId;
            draft.name             = cleanName;
            draft.category         = cmbCategory->currentText().trimmed();
            draft.description      = edDesc->text().trimmed();
            draft.densityKgPerMm3  = rho;
            draft.youngModulusMPa  = ym;
            draft.poissonRatio     = nu;
            draft.yieldStrengthMPa = yld;
            draft.materialDamping  = damp;
            draft.fromCadExplicit  = true;

            QString upErr;
            const uint32_t savedId = mDoc.upsertProjectMaterial(draft, &upErr);
            if (savedId == 0)
            {
                applyFieldErrorState(edName, true);
                lblValidation->setText(upErr);
                lblValidation->setVisible(true);
                return false;
            }

            st->currentMatId = savedId;
            int assignedCnt = 0;
            if (assignPickedParts && !partPicker->assignedNodeIds().empty())
                assignedCnt = mDoc.assignMaterialToNodes(st->currentMatId, partPicker->assignedNodeIds());

            const auto afterSnap = mDoc.captureSnapshot();
            const QString undoTitle = (assignedCnt > 0)
                ? QStringLiteral("更新并指派材料 %1 至 %2 个部件").arg(cleanName).arg(assignedCnt)
                : QStringLiteral("更新工程材料: %1").arg(cleanName);
            hostWindow->undoStack().push(
                undoTitle,
                [hostWindow, afterSnap] {
                    hostWindow->assemblyDocument().restoreSnapshot(afterSnap);
                    notifyAllMaterialConsumers(hostWindow);
                },
                [hostWindow, beforeSnap] {
                    hostWindow->assemblyDocument().restoreSnapshot(beforeSnap);
                    notifyAllMaterialConsumers(hostWindow);
                });

            notifyAllMaterialConsumers(hostWindow);
            refreshMaterialTableInPlace();
            highlightPartsUsingCurrentMat();
            if (assignedCnt > 0 && requireNonEmptyParts)
                hostWindow->appendLog(QStringLiteral("已将材料 %1 指派给 %2 个几何部件，并同步重算质量惯量").arg(cleanName).arg(assignedCnt));
            return true;
        };

        QObject::connect(matTable, &QTableWidget::itemSelectionChanged, panel, [=] {
            if (st->syncingUi)
                return;
            const int r = matTable->currentRow();
            if (r < 0 || !matTable->item(r, 0))
                return;
            const uint32_t pickedId = matTable->item(r, 0)->data(Qt::UserRole).toUInt();
            if (pickedId != 0 && pickedId != st->currentMatId)
            {
                st->currentMatId = pickedId;
                loadFieldsFromCurrentMaterial();
            }
        });

        QObject::connect(btnNew, &QPushButton::clicked, panel, [=] {
            auto& mDoc = hostWindow->assemblyDocument();
            const auto beforeSnap = mDoc.captureSnapshot();
            int seq = static_cast<int>(mDoc.materials().size()) + 1;
            QString candName = QStringLiteral("自定义材料_%1").arg(seq);
            while (mDoc.findMaterialByName(candName) != nullptr)
                candName = QStringLiteral("自定义材料_%1").arg(++seq);

            MxGeo::CadMaterialInfo fresh;
            fresh.materialId       = 0;
            fresh.name             = candName;
            fresh.category         = QStringLiteral("自定义材料");
            fresh.densityKgPerMm3  = 7.85e-6;
            fresh.youngModulusMPa  = 206000.0;
            fresh.poissonRatio     = 0.30;
            fresh.yieldStrengthMPa = 355.0;
            fresh.materialDamping  = 0.02;
            fresh.fromCadExplicit  = true;

            const uint32_t newId = mDoc.upsertProjectMaterial(fresh);
            if (newId != 0)
            {
                st->currentMatId = newId;
                const auto afterSnap = mDoc.captureSnapshot();
                hostWindow->undoStack().push(
                    QStringLiteral("新建工程材料: %1").arg(candName),
                    [hostWindow, afterSnap] {
                        hostWindow->assemblyDocument().restoreSnapshot(afterSnap);
                        notifyAllMaterialConsumers(hostWindow);
                    },
                    [hostWindow, beforeSnap] {
                        hostWindow->assemblyDocument().restoreSnapshot(beforeSnap);
                        notifyAllMaterialConsumers(hostWindow);
                    });
                notifyAllMaterialConsumers(hostWindow);
                refreshMaterialTableInPlace();
                loadFieldsFromCurrentMaterial();
                edName->setFocus();
                edName->selectAll();
            }
        });

        QObject::connect(btnStdLib, &QPushButton::clicked, panel, [=] {
            const uint32_t loadedId = openStandardMaterialLibraryDialog(hostWindow);
            if (loadedId != 0)
            {
                st->currentMatId = loadedId;
                refreshMaterialTableInPlace();
                loadFieldsFromCurrentMaterial();
            }
        });

        QObject::connect(btnClone, &QPushButton::clicked, panel, [=] {
            auto& mDoc = hostWindow->assemblyDocument();
            const auto* cur = mDoc.findMaterialById(st->currentMatId);
            if (!cur)
                return;
            const auto beforeSnap = mDoc.captureSnapshot();
            int seq = 1;
            QString cloneName = QStringLiteral("%1_副本").arg(cur->name);
            while (mDoc.findMaterialByName(cloneName) != nullptr)
                cloneName = QStringLiteral("%1_副本%2").arg(cur->name).arg(++seq);

            MxGeo::CadMaterialInfo copy = *cur;
            copy.materialId = 0;
            copy.name = cloneName;
            const uint32_t newId = mDoc.upsertProjectMaterial(copy);
            if (newId != 0)
            {
                st->currentMatId = newId;
                const auto afterSnap = mDoc.captureSnapshot();
                hostWindow->undoStack().push(
                    QStringLiteral("复制工程材料: %1").arg(cloneName),
                    [hostWindow, afterSnap] {
                        hostWindow->assemblyDocument().restoreSnapshot(afterSnap);
                        notifyAllMaterialConsumers(hostWindow);
                    },
                    [hostWindow, beforeSnap] {
                        hostWindow->assemblyDocument().restoreSnapshot(beforeSnap);
                        notifyAllMaterialConsumers(hostWindow);
                    });
                notifyAllMaterialConsumers(hostWindow);
                refreshMaterialTableInPlace();
                loadFieldsFromCurrentMaterial();
            }
        });

        QObject::connect(btnDelete, &QPushButton::clicked, panel, [=] {
            auto& mDoc = hostWindow->assemblyDocument();
            const auto* cur = mDoc.findMaterialById(st->currentMatId);
            if (!cur)
                return;
            const QString delName = cur->name;
            const auto beforeSnap = mDoc.captureSnapshot();
            QString delErr;
            if (!mDoc.removeProjectMaterial(st->currentMatId, &delErr))
            {
                lblValidation->setText(delErr);
                lblValidation->setVisible(true);
                return;
            }
            st->currentMatId = mDoc.materials().empty() ? 0 : mDoc.materials().front().materialId;
            const auto afterSnap = mDoc.captureSnapshot();
            hostWindow->undoStack().push(
                QStringLiteral("删除工程材料: %1").arg(delName),
                [hostWindow, afterSnap] {
                    hostWindow->assemblyDocument().restoreSnapshot(afterSnap);
                    notifyAllMaterialConsumers(hostWindow);
                },
                [hostWindow, beforeSnap] {
                    hostWindow->assemblyDocument().restoreSnapshot(beforeSnap);
                    notifyAllMaterialConsumers(hostWindow);
                });
            notifyAllMaterialConsumers(hostWindow);
            refreshMaterialTableInPlace();
            loadFieldsFromCurrentMaterial();
        });

        QObject::connect(btnImportJson, &QPushButton::clicked, panel, [=] {
            const QString path = QFileDialog::getOpenFileName(
                hostWindow, QStringLiteral("导入工程材料库"), QString(),
                QStringLiteral("JSON 材料库 (*.json)"));
            if (path.isEmpty())
                return;
            auto& mDoc = hostWindow->assemblyDocument();
            const auto beforeSnap = mDoc.captureSnapshot();
            QString err;
            const int cnt = mDoc.importMaterialLibraryJson(path, err);
            if (cnt < 0)
            {
                MechMainWindow::mFramelessMessageBox::warning(hostWindow, QStringLiteral("导入材料库失败"), err);
                return;
            }
            if (cnt > 0)
            {
                const auto afterSnap = mDoc.captureSnapshot();
                hostWindow->undoStack().push(
                    QStringLiteral("导入材料库 %1 项").arg(cnt),
                    [hostWindow, afterSnap] {
                        hostWindow->assemblyDocument().restoreSnapshot(afterSnap);
                        notifyAllMaterialConsumers(hostWindow);
                    },
                    [hostWindow, beforeSnap] {
                        hostWindow->assemblyDocument().restoreSnapshot(beforeSnap);
                        notifyAllMaterialConsumers(hostWindow);
                    });
                notifyAllMaterialConsumers(hostWindow);
                refreshMaterialTableInPlace();
                loadFieldsFromCurrentMaterial();
                hostWindow->appendLog(QStringLiteral("材料库导入完成：新增或更新 %1 种工程材料").arg(cnt));
            }
        });

        QObject::connect(btnExportJson, &QPushButton::clicked, panel, [=] {
            const QString path = QFileDialog::getSaveFileName(
                hostWindow, QStringLiteral("导出工程材料库"), QStringLiteral("engineering_materials.json"),
                QStringLiteral("JSON 材料库 (*.json)"));
            if (path.isEmpty())
                return;
            QString err;
            if (!hostWindow->assemblyDocument().exportMaterialLibraryJson(path, err))
                MechMainWindow::mFramelessMessageBox::warning(hostWindow, QStringLiteral("导出材料库失败"), err);
            else
                hostWindow->appendLog(QStringLiteral("工程材料库已导出至：%1").arg(path));
        });

        QObject::connect(btnAssignParts, &QPushButton::clicked, panel, [=] {
            validateAndSaveCurrentMaterial(true, true);
        });

        panel->setCommitCallbacks(
            [=](bool /*isOkClose*/) -> bool {
                return validateAndSaveCurrentMaterial(true, false);
            });

        panel->setTeardownCallback([hostWindow, partPicker] {
            if (partPicker)
            {
                partPicker->deactivatePickSession();
                partPicker->clearSurfaceHighlights();
            }
            if (hostWindow)
            {
                hostWindow->sceneSelection().partSurfaceHighlights.clear();
                MxRender::MxBgfxContext::instance().requestFrame();
            }
        });

        QObject::connect(partPicker, &MxPartAssignmentWidget::assignedPartsChanged, panel, highlightPartsUsingCurrentMat);

        partPicker->activatePickSession();
        refreshMaterialTableInPlace();
        loadFieldsFromCurrentMaterial();

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }
} // namespace MxUi
