#include "GeometryWorkbench/MxGeometryWorkbench.h"

#include "UiShell/MxMainWindow.h"
#include "UiShell/MxParamWidgets.h"

#include "UiPalette.h"
#include "mFoldSection.h"
#include "mFramelessMessageBox.h"

#include <QColor>
#include <QLabel>
#include <QListWidget>
#include <QMatrix4x4>
#include <QPushButton>

#include <algorithm>
#include <cmath>

using namespace MxFunctions;

namespace MxUi
{
    void MxGeometryWorkbench::openSpatialMeasurementPanel()
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        panelHost->unEditInfoWindow();
        m_session.selectionState.featurePreview.clear();
        auto* panel = new MxActionPanelFrame(QStringLiteral("空间几何测量"), false);
        panel->setTeardownCallback([this] {
            MxPickTargetHub::instance().clearActiveReceiver();
            m_session.selectionState.activeMeasurement = MxGeo::MinDistanceMeasurement{};
            MxRender::MxBgfxContext::instance().requestFrame();
        });

        auto* pickSec = new MechMainWindow::FoldSection(QStringLiteral("测量目标拾取"), panel);
        auto* pickA = new MxTopoPickRowWidget(MxRender::PickFilterMode::SmartAll, false, false, false, pickSec);
        auto* pickB = new MxTopoPickRowWidget(MxRender::PickFilterMode::SmartAll, false, false, false, pickSec);
        pickA->setPromptText(QStringLiteral("拾取对象 A · 点 / 边 / 面 / 部件"));
        pickB->setPromptText(QStringLiteral("拾取对象 B · 点 / 边 / 面 / 部件"));

        if (!m_session.selectionState.selectedHits.empty())
            pickA->setHits({m_session.selectionState.selectedHits[0]}, &m_session.document, false);
        if (m_session.selectionState.selectedHits.size() >= 2)
            pickB->setHits({m_session.selectionState.selectedHits[1]}, &m_session.document, false);

        pickSec->addRow(QStringLiteral("对象 A:"), pickA);
        pickSec->addRow(QStringLiteral("对象 B:"), pickB);
        panel->addSection(pickSec);

        auto* resSec = new MechMainWindow::FoldSection(QStringLiteral("精确 B-Rep 测量结果"), panel);
        auto* distLbl  = new QLabel(QStringLiteral("待拾取两个几何对象"), resSec);
        auto* deltaLbl = new QLabel(QStringLiteral("ΔX = --,  ΔY = --,  ΔZ = --"), resSec);
        auto* angleLbl = new QLabel(QStringLiteral("法向 / 轴向夹角：--"), resSec);
        auto* propLbl  = new QLabel(QStringLiteral("单对象特征属性：--"), resSec);
        distLbl->setStyleSheet(QStringLiteral("font-weight:700; font-size:12px; color:%1;").arg(UiPalette::primaryHex()));
        deltaLbl->setWordWrap(true);
        angleLbl->setWordWrap(true);
        propLbl->setWordWrap(true);

        resSec->addRow(QStringLiteral("最小间距:"), distLbl);
        resSec->addRow(QStringLiteral("坐标分量:"), deltaLbl);
        resSec->addRow(QStringLiteral("空间夹角:"), angleLbl);
        resSec->addRow(QStringLiteral("对象属性:"), propLbl);
        panel->addSection(resSec);

        auto recompute = [=] {
            m_session.selectionState.activeMeasurement = MxGeo::MinDistanceMeasurement{};
            if (!pickA->hits().empty())
            {
                const auto& hA = pickA->hits().front();
                const auto mp = m_session.document.computeSubtreeRigidMassProperties(
                    hA.instanceNodeId, m_session.currentExplosionFactor());
                QString info = QStringLiteral("体积 %1 mm³ | 质量 %2 kg")
                    .arg(mp.volumeMm3, 0, 'f', 1).arg(mp.massKg, 0, 'f', 4);
                if (hA.hasAnalyticInference && hA.worldFeature.radius > 0.05)
                    info = QStringLiteral("直径 Ø%1 mm · 半径 R=%2 mm | ").arg(hA.worldFeature.radius * 2.0, 0, 'f', 2).arg(hA.worldFeature.radius, 0, 'f', 2) + info;
                propLbl->setText(info);
            }

            if (!pickA->hits().empty() && !pickB->hits().empty())
            {
                const auto& hA = pickA->hits().front();
                const auto& hB = pickB->hits().front();
                const auto res = m_session.document.measureMinimumDistance(
                    hA, hB, m_session.currentExplosionFactor());
                m_session.selectionState.activeMeasurement = res;
                if (res.valid)
                {
                    const QVector3D d = res.worldPointB - res.worldPointA;
                    distLbl->setText(QStringLiteral("%1 mm").arg(res.distanceMm, 0, 'f', 4));
                    deltaLbl->setText(QStringLiteral("|ΔX| = %1 mm\n|ΔY| = %2 mm\n|ΔZ| = %3 mm")
                        .arg(std::abs(d.x()), 0, 'f', 3)
                        .arg(std::abs(d.y()), 0, 'f', 3)
                        .arg(std::abs(d.z()), 0, 'f', 3));

                    if (hA.hasAnalyticInference && hB.hasAnalyticInference &&
                        hA.worldFeature.axis.lengthSquared() > 1e-6f &&
                        hB.worldFeature.axis.lengthSquared() > 1e-6f)
                    {
                        const double cs = std::clamp(double(QVector3D::dotProduct(
                            hA.worldFeature.axis.normalized(), hB.worldFeature.axis.normalized())), -1.0, 1.0);
                        const double deg = std::acos(std::abs(cs)) * 180.0 / 3.14159265358979323846;
                        angleLbl->setText(QStringLiteral("%1° · 锐角 / 法线夹角").arg(deg, 0, 'f', 2));
                    }
                    else
                    {
                        angleLbl->setText(QStringLiteral("所选拓扑无解析轴线/法线"));
                    }
                    m_session.setStatus(QStringLiteral("空间最小距离：%1 mm").arg(res.distanceMm, 0, 'f', 3));
                }
            }
            MxRender::MxBgfxContext::instance().requestFrame();
        };

        connect(pickA, &MxTopoPickRowWidget::hitsChanged, panel, [=] {
            recompute();
            if (!pickA->hits().empty() && pickB->hits().empty())
                pickB->activatePick();
        });
        connect(pickB, &MxTopoPickRowWidget::hitsChanged, panel, recompute);

        panel->okButton()->setText(QStringLiteral("关闭"));
        panel->setCommitCallbacks([](bool) -> bool { return true; });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
        recompute();
        if (pickA->hits().empty())
            pickA->activatePick();
        else
            pickB->activatePick();
    }

    void MxGeometryWorkbench::openInterferenceCheckPanel()
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        panelHost->unEditInfoWindow();
        m_session.selectionState.featurePreview.clear();
        m_session.selectionState.partSurfaceHighlights.clear();

        auto* panel = new MxActionPanelFrame(QStringLiteral("装配静态干涉检查"), false);
        panel->setTeardownCallback([this] {
            m_session.selectionState.partSurfaceHighlights.clear();
            MxRender::MxBgfxContext::instance().requestFrame();
        });

        auto* sec = new MechMainWindow::FoldSection(QStringLiteral("全装配实体体积重叠检测"), panel);
        auto* summaryLbl = new QLabel(sec);
        summaryLbl->setWordWrap(true);
        auto* pairList = new QListWidget(sec);
        pairList->setFixedHeight(190);
        pairList->setToolTip(QStringLiteral("点击列表项可在三维视口双色高亮定位发生干涉的零件对"));
        auto* btnRerun = new QPushButton(QStringLiteral("重新扫描全装配干涉"), sec);
        btnRerun->setToolTip(QStringLiteral("重新对装配体全部可见零件对执行布尔体积求交干涉检测"));

        auto runScan = [=] {
            pairList->clear();
            m_session.selectionState.partSurfaceHighlights.clear();
            const auto pairs = executeAssemblyInterferenceCheck();
            if (pairs.empty())
            {
                summaryLbl->setText(QStringLiteral("检查通过：零体积干涉"));
                summaryLbl->setStyleSheet(QStringLiteral("color:%1; font-weight:600;").arg(MxFunctions::UiPalette::successHex()));
            }
            else
            {
                summaryLbl->setText(QStringLiteral("检测到 %1 组实体体积干涉").arg(pairs.size()));
                summaryLbl->setStyleSheet(QStringLiteral("color:%1; font-weight:600;").arg(MxFunctions::UiPalette::errorHex()));
                for (std::size_t i = 0; i < pairs.size(); ++i)
                {
                    auto* it = new QListWidgetItem(
                        QStringLiteral("#%1  %2  <->  %3\n     重叠体积 = %4 mm³")
                            .arg(i + 1)
                            .arg(pairs[i].partNameA, pairs[i].partNameB)
                            .arg(pairs[i].overlapVolumeMm3, 0, 'f', 2),
                        pairList);
                    it->setData(Qt::UserRole,     uint(pairs[i].nodeA));
                    it->setData(Qt::UserRole + 1, uint(pairs[i].nodeB));
                }
            }
            MxRender::MxBgfxContext::instance().requestFrame();
        };

        connect(pairList, &QListWidget::currentItemChanged, panel, [this](QListWidgetItem* cur, QListWidgetItem*) {
            m_session.selectionState.partSurfaceHighlights.clear();
            if (!cur)
            {
                MxRender::MxBgfxContext::instance().requestFrame();
                return;
            }
            const uint32_t nA = cur->data(Qt::UserRole).toUInt();
            const uint32_t nB = cur->data(Qt::UserRole + 1).toUInt();
            if (nA != 0) m_session.selectionState.partSurfaceHighlights[nA] = QColor(239, 68, 68);
            if (nB != 0) m_session.selectionState.partSurfaceHighlights[nB] = QColor(14, 165, 233);
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        connect(btnRerun, &QPushButton::clicked, panel, runScan);

        sec->addRow(summaryLbl);
        sec->addRow(pairList);
        sec->addRow(btnRerun);
        panel->addSection(sec);

        panel->okButton()->setText(QStringLiteral("关闭"));
        panel->setCommitCallbacks([](bool) -> bool { return true; });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
        runScan();
    }

    void MxGeometryWorkbench::openHealAndSewPanel()
    {
        auto* panelHost = MechCommon::panelHostRef();
        if (!panelHost)
            return;

        panelHost->unEditInfoWindow();
        auto* panel = new MxActionPanelFrame(QStringLiteral("几何拓扑缝合与修复"), true);
        panel->setTeardownCallback([] { MxPickTargetHub::instance().clearActiveReceiver(); });

        auto* sec = new MechMainWindow::FoldSection(QStringLiteral("目标部件与缝合公差"), panel);
        auto* partPick = new MxTopoPickRowWidget(MxRender::PickFilterMode::PartOnly, false, false, false, sec);
        if (!m_session.selectionState.selectedHits.empty())
        {
            MxGeo::SmartPickHit ph = m_session.selectionState.selectedHits.back();
            ph.topoKind = MxGeo::TopoKind::Part;
            ph.subShapeIndex = 1;
            partPick->setHits({ph}, &m_session.document, false);
        }
        auto* tolEdit = new mCalcLineEdit(QStringLiteral("0.01"), sec);
        tolEdit->setUnit(QStringLiteral("mm"));

        sec->addRow(QStringLiteral("目标部件:"), partPick);
        sec->addRow(QStringLiteral("缝合公差:"), tolEdit);
        panel->addSection(sec);

        partPick->activatePick();

        panel->setCommitCallbacks([=](bool isOkClose) -> bool {
            const uint32_t nid = partPick->primaryNodeId();
            if (nid == 0)
            {
                MechMainWindow::mFramelessMessageBox::warning(
                    m_hostWindow, QStringLiteral("缝合修复"), QStringLiteral("请先拾取待修复的零件。"));
                return false;
            }
            m_session.selectTreeNode(nid);
            if (!executeHealAndSewOnSelectedNode(std::max(1.0e-4, tolEdit->value())))
                return false;
            if (!isOkClose)
            {
                partPick->clearHits(false);
                partPick->activatePick();
            }
            return true;
        });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }

    void MxGeometryWorkbench::openEditPrimitivePanel(uint32_t nodeId)
    {
        auto* panelHost = MechCommon::panelHostRef();
        const MxGeo::AssemblyNode* n = m_session.document.node(nodeId);
        if (!panelHost || !n || n->isSubAssembly)
            return;
        const MxGeo::PartPrototype* proto = m_session.document.prototype(n->protoId);
        if (!proto || proto->primitiveSpec.kind == MxGeo::PrimitiveKind::None)
            return;

        const MxGeo::ParametricPrimitiveSpec initSpec = proto->primitiveSpec;
        const uint32_t targetNodeId = nodeId;
        const int origTransparency  = n->transparencyPercent;

        QString title = QStringLiteral("编辑参数化尺寸");
        QString l1 = QStringLiteral("长度 X:"), l2 = QStringLiteral("宽度 Y:"), l3 = QStringLiteral("高度 Z:");
        int paramCount = 3;
        if (initSpec.kind == MxGeo::PrimitiveKind::Cylinder)
        {
            title = QStringLiteral("编辑圆柱体尺寸"); l1 = QStringLiteral("半径 R:"); l2 = QStringLiteral("高度 H:"); paramCount = 2;
        }
        else if (initSpec.kind == MxGeo::PrimitiveKind::Cone)
        {
            title = QStringLiteral("编辑圆锥体尺寸"); l1 = QStringLiteral("底面半径 R1:"); l2 = QStringLiteral("顶面半径 R2:"); l3 = QStringLiteral("高度 H:"); paramCount = 3;
        }
        else if (initSpec.kind == MxGeo::PrimitiveKind::Sphere)
        {
            title = QStringLiteral("编辑球体尺寸"); l1 = QStringLiteral("球半径 R:"); paramCount = 1;
        }
        else if (initSpec.kind == MxGeo::PrimitiveKind::Torus)
        {
            title = QStringLiteral("编辑圆环体尺寸"); l1 = QStringLiteral("主环半径 R:"); l2 = QStringLiteral("管截面半径 r:"); paramCount = 2;
        }

        auto* panel = new MxActionPanelFrame(title, false);
        panel->setTeardownCallback([this, targetNodeId, origTransparency] {
            if (auto* mn = m_session.document.mutableNode(targetNodeId))
                mn->transparencyPercent = origTransparency;
            m_session.selectionState.featurePreview.clear();
            MxRender::MxBgfxContext::instance().requestFrame();
        });

        auto* sec = new MechMainWindow::FoldSection(
            QStringLiteral("部件 %1 · %2 处享元实例同步").arg(n->name).arg(m_session.document.prototypeInstanceCount(proto->protoId)),
            panel);
        auto* e1 = new mCalcLineEdit(QString::number(initSpec.p1, 'g', 6), sec); e1->setUnit(QStringLiteral("mm"));
        auto* e2 = new mCalcLineEdit(QString::number(initSpec.p2, 'g', 6), sec); e2->setUnit(QStringLiteral("mm"));
        auto* e3 = new mCalcLineEdit(QString::number(initSpec.p3, 'g', 6), sec); e3->setUnit(QStringLiteral("mm"));
        sec->addRow(l1, e1);
        if (paramCount >= 2) sec->addRow(l2, e2); else e2->hide();
        if (paramCount >= 3) sec->addRow(l3, e3); else e3->hide();
        panel->addSection(sec);

        mCalcLineEdit* arrowEdit = (paramCount == 3) ? e3 : ((paramCount == 2) ? e2 : e1);

        auto refreshPreview = std::make_shared<std::function<void()>>();
        *refreshPreview = [=] {
            auto& s = m_session.selectionState;
            s.featurePreview.clear();
            const auto* curN = m_session.document.node(targetNodeId);
            if (!curN) return;
            if (auto* mn = m_session.document.mutableNode(targetNodeId))
                mn->transparencyPercent = std::max(origTransparency, 72);

            const MxGeo::ParametricPrimitiveSpec ps{initSpec.kind, e1->value(), e2->value(), e3->value()};
            QString err;
            const QMatrix4x4 wm = m_session.document.effectiveWorldMatrix(targetNodeId, 0.0f);
            const QVector3D origW = wm.map(QVector3D(0, 0, 0));
            const QVector3D axisW = wm.mapVector(QVector3D(0, 0, 1)).normalized();
            const TopoDS_Shape sh = MxGeo::MxAssemblyDocument::buildPositionedPrimitiveWorldShape(ps, origW, axisW, err);
            if (!sh.IsNull())
            {
                MxGeo::MxAssemblyDocument::tessellatePreviewShape(sh, s.featurePreview.solidTris, s.featurePreview.edgeLines, 0.40);
                s.featurePreview.active = !s.featurePreview.solidTris.empty();
                s.featurePreview.booleanPreviewStyle = 0;
                s.featurePreview.showDirectionArrow = true;
                s.featurePreview.arrowOrigin = origW + axisW * float(std::max(0.0, arrowEdit->value()));
                s.featurePreview.arrowDirection = axisW;
                s.featurePreview.arrowPositiveAxis = axisW;
                s.featurePreview.arrowBaseValueMm = arrowEdit->value();
                s.featurePreview.arrowLengthMm = 34.0f;
                s.featurePreview.onArrowDragged = [=](double nv, bool) {
                    arrowEdit->setValue(std::max(0.5, std::abs(nv)));
                    (*refreshPreview)();
                };
            }
            MxRender::MxBgfxContext::instance().requestFrame();
        };

        for (auto* ed : {e1, e2, e3})
            connect(ed, &QLineEdit::editingFinished, panel, [=] { (*refreshPreview)(); });
        (*refreshPreview)();

        panel->setCommitCallbacks([=](bool) -> bool {
            if (auto* mn = m_session.document.mutableNode(targetNodeId))
                mn->transparencyPercent = origTransparency;
            m_session.selectTreeNode(targetNodeId);
            return updateSelectedPrimitiveParameters(e1->value(), e2->value(), e3->value());
        });

        panelHost->setMainWidget(panel);
        panelHost->activatePanelDock();
    }
} // namespace MxUi
