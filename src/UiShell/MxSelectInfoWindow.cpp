#include "UiShell/MxSelectInfoWindow.h"

#include "GeoKernel/MxAssemblyDocument.h"
#include "MeshKernel/MxMeshTypes.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "UiShell/MxMainWindow.h"
#include "UiShell/MxWorkspaceSession.h"

#include "ThemeManager.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mUiMenu.h"

#include <BRepGProp.hxx>
#include <BRep_Tool.hxx>
#include <GProp_GProps.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Vertex.hxx>
#include <gp_Pnt.hxx>

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMatrix4x4>
#include <QScrollArea>
#include <QSet>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>
#include <cmath>

using MxFunctions::UiMetrics;
using MxFunctions::UiPalette;

namespace MxUi
{
    namespace
    {
        QString fmtNum(double val)
        {
            if (!std::isfinite(val))
                return QStringLiteral("0");
            if (std::abs(val) < 1e-12)
                val = 0.0;
            return QString::number(val, 'g', 6);
        }

        double matrixUniformScale(const QMatrix4x4& m)
        {
            const QVector3D c0(m(0, 0), m(1, 0), m(2, 0));
            const QVector3D c1(m(0, 1), m(1, 1), m(2, 1));
            const QVector3D c2(m(0, 2), m(1, 2), m(2, 2));
            const double s = (double(c0.length()) + double(c1.length()) + double(c2.length())) / 3.0;
            return (s > 1e-9 && std::isfinite(s)) ? s : 1.0;
        }
    } // namespace

    MxSelectInfoWindow::MxSelectInfoWindow(MxWorkspaceSession& session,
                                           MxMainWindow* hostWindow,
                                           QWidget* parent)
        : QWidget(parent)
        , m_session(session)
        , m_hostWindow(hostWindow)
    {
        setObjectName(QStringLiteral("SelectInfoDock"));

        auto* mainLayout = new QVBoxLayout(this);
        mainLayout->setContentsMargins(5, 5, 5, 5);
        mainLayout->setSpacing(6);

        // 1:1 原版后处理列显隐控制复选框栏（前处理态自动隐藏，后处理云图态自动显示）
        m_controlsWidget = new QWidget(this);
        m_controlsWidget->setObjectName(QStringLiteral("mxSelectPostControls"));
        auto* controlsLayout = new QHBoxLayout(m_controlsWidget);
        controlsLayout->setContentsMargins(0, 0, 0, 0);
        controlsLayout->setSpacing(10);

        const QStringList postColTitles = {
            QStringLiteral("序号"),
            QStringLiteral("ID"),
            QStringLiteral("节点坐标"),
            QStringLiteral("单元包含的节点"),
            QStringLiteral("结果值"),
            QStringLiteral("部件名称"),
            QStringLiteral("工况名称")
        };
        for (int col = 0; col < postColTitles.size(); ++col)
        {
            auto* chk = new QCheckBox(postColTitles[col], m_controlsWidget);
            chk->setChecked(true);
            chk->setToolTip(QStringLiteral("显示或隐藏后处理选择信息表中的%1列").arg(postColTitles[col]));
            controlsLayout->addWidget(chk);
            m_postColChecks.push_back(chk);
            m_postCheckedState.insert(col, true);

            connect(chk, &QCheckBox::toggled, this, [this, col](bool checked) {
                m_postCheckedState[col] = checked;
                if (m_table && col < m_table->columnCount())
                    m_table->setColumnHidden(col, !checked);
            });
        }
        controlsLayout->addStretch(1);
        m_controlsWidget->setHidden(true);

        // 1:1 原版滚动容器 + 居中委托表格
        m_scrollArea = new QScrollArea(this);
        m_scrollArea->setWidgetResizable(true);
        m_scrollArea->setFrameShape(QFrame::NoFrame);
        m_scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        m_scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

        m_table = new QTableWidget(m_scrollArea);
        m_table->setObjectName(QStringLiteral("mxSelectInfoTable"));
        m_table->setItemDelegate(new MxSelectCenterAlignDelegate(m_table));
        m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_table->setSelectionBehavior(QAbstractItemView::SelectItems);
        m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_table->horizontalHeader()->setVisible(false);
        m_table->verticalHeader()->setVisible(false);
        m_table->setAlternatingRowColors(true);
        m_table->setContextMenuPolicy(Qt::CustomContextMenu);
        m_scrollArea->setWidget(m_table);

        m_copyAction     = new QAction(QStringLiteral("复制"), this);
        m_refreshAction  = new QAction(QStringLiteral("刷新"), this);
        m_reselectAction = new QAction(QStringLiteral("重新选择"), this);

        mainLayout->addWidget(m_controlsWidget);
        mainLayout->addWidget(m_scrollArea, 1);

        connect(m_table, &QTableWidget::customContextMenuRequested,
                this, &MxSelectInfoWindow::onTableContextMenuRequested);

        connect(&m_session, &MxWorkspaceSession::inspectorRefreshRequested,
                this, [this]() { refreshFromCurrentSelection(false); });
        connect(&m_session, &MxWorkspaceSession::treeRefreshRequested,
                this, [this]() { refreshFromCurrentSelection(false); });

        applyTheme();
        resetEmptyTable(QStringLiteral("无"));
    }

    void MxSelectInfoWindow::setLengthUnit(const QString& lengthUnitSymbol, double scaleFromMm)
    {
        if (!lengthUnitSymbol.trimmed().isEmpty())
            m_lengthUnit = lengthUnitSymbol.trimmed();
        if (std::isfinite(scaleFromMm) && scaleFromMm > 0.0)
            m_scale = scaleFromMm;
        refreshFromCurrentSelection(true);
    }

    void MxSelectInfoWindow::resetEmptyTable(const QString& statusText)
    {
        if (m_controlsWidget)
            m_controlsWidget->setHidden(true);
        if (m_table)
        {
            m_table->clear();
            m_table->setColumnCount(1);
            m_table->setRowCount(1);
        }
        m_lastStatusSummary = statusText.isEmpty() ? QStringLiteral("无") : statusText;
        emit updateStatusBarSelectInfo(m_lastStatusSummary);
    }

    void MxSelectInfoWindow::setTableHorizontalHeaderRow(const QStringList& headers)
    {
        if (!m_table)
            return;
        const QColor hdrBg = UiPalette::header();
        const QColor hdrFg = UiPalette::text();
        for (int i = 0; i < headers.size() && i < m_table->columnCount(); ++i)
        {
            QString plain = headers[i];
            plain.replace(QStringLiteral("<html>"), QString())
                 .replace(QStringLiteral("</html>"), QString())
                 .replace(QStringLiteral("<sup>2</sup>"), QStringLiteral("²"))
                 .replace(QStringLiteral("<sup>3</sup>"), QStringLiteral("³"));
            auto* backing = new QTableWidgetItem(plain);
            backing->setBackground(hdrBg);
            backing->setForeground(hdrFg);
            backing->setTextAlignment(Qt::AlignCenter);
            m_table->setItem(0, i, backing);
        }
    }

    void MxSelectInfoWindow::setTableVerticalEntityColumn(const QStringList& labels,
                                                          const std::vector<int>& hitIndices)
    {
        if (!m_table)
            return;
        const int summaryCount = static_cast<int>(labels.size()) - static_cast<int>(hitIndices.size());
        for (int i = 0; i < labels.size() && (i + 1) < m_table->rowCount(); ++i)
        {
            auto* item = new QTableWidgetItem(labels[i]);
            item->setTextAlignment(Qt::AlignCenter);
            const int hitOffset = i - std::max(0, summaryCount);
            if (hitOffset >= 0 && hitOffset < static_cast<int>(hitIndices.size()))
                item->setData(Qt::UserRole, hitIndices[static_cast<std::size_t>(hitOffset)]);
            else
                item->setData(Qt::UserRole, -1);
            m_table->setItem(i + 1, 0, item);
        }
    }

    void MxSelectInfoWindow::setTableRowVector3D(int row, int startCol, const QVector3D& vec)
    {
        if (!m_table)
            return;
        for (int i = 0; i < 3; ++i)
        {
            if (startCol + i < m_table->columnCount())
            {
                auto* it = new QTableWidgetItem(fmtNum(double(vec[i])));
                it->setTextAlignment(Qt::AlignCenter);
                m_table->setItem(row, startCol + i, it);
            }
        }
    }

    void MxSelectInfoWindow::populatePostContourSelection()
    {
        const auto& post = m_session.postRenderState;
        m_controlsWidget->setVisible(true);

        m_table->clear();
        m_table->setColumnCount(7);
        m_table->setRowCount(1);
        const QStringList headers = {
            QStringLiteral("序号"),
            QStringLiteral("ID"),
            QStringLiteral("节点坐标"),
            QStringLiteral("单元包含的节点ID"),
            QStringLiteral("结果值"),
            QStringLiteral("部件名称"),
            QStringLiteral("工况名称")
        };
        setTableHorizontalHeaderRow(headers);

        QString caseName = QStringLiteral("默认动力学工况");
        if (!post.legendHud.timeStepBanner.isEmpty())
            caseName = post.legendHud.timeStepBanner;
        const QString unitStr = post.legendHud.unitText.isEmpty() ? QString() : (QLatin1Char(' ') + post.legendHud.unitText);

        int emittedRows = 0;
        constexpr int kMaxPostRows = 200;
        for (std::size_t bi = 0; bi < post.deformedFlexBatches.size() && emittedRows < kMaxPostRows; ++bi)
        {
            const auto& batch = post.deformedFlexBatches[bi];
            const QString bodyLabel = (batch.bodyId >= 0)
                ? QStringLiteral("柔性体_%1").arg(batch.bodyId)
                : QStringLiteral("柔性体部件");

            const std::size_t vCount = batch.solidTris.size();
            const std::size_t step = std::max<std::size_t>(1, vCount / 24);
            for (std::size_t vi = 0; vi < vCount && emittedRows < kMaxPostRows; vi += step)
            {
                const auto& vtx = batch.solidTris[vi];
                const int row = m_table->rowCount();
                m_table->insertRow(row);

                const QString coordText = QStringLiteral("(%1, %2, %3)")
                    .arg(fmtNum(vtx.px * m_scale), fmtNum(vtx.py * m_scale), fmtNum(vtx.pz * m_scale));
                const double norm01 = std::clamp(double(vtx.u), 0.0, 1.0);
                const double approxVal = double(post.legendHud.minValue)
                    + norm01 * double(post.legendHud.maxValue - post.legendHud.minValue);
                const QString valText = fmtNum(approxVal) + unitStr;

                const QStringList cols = {
                    QString::number(emittedRows + 1),
                    QString::number(int(vi + 1)),
                    coordText,
                    QStringLiteral("-"),
                    valText,
                    bodyLabel,
                    caseName
                };
                for (int c = 0; c < cols.size(); ++c)
                {
                    auto* it = new QTableWidgetItem(cols[c]);
                    it->setTextAlignment(Qt::AlignCenter);
                    m_table->setItem(row, c, it);
                }
                ++emittedRows;
            }
        }

        for (auto it = m_postCheckedState.constBegin(); it != m_postCheckedState.constEnd(); ++it)
        {
            if (it.key() >= 0 && it.key() < m_table->columnCount())
                m_table->setColumnHidden(it.key(), !it.value());
        }

        m_table->resizeColumnsToContents();
        for (int col = 0; col < m_table->columnCount(); ++col)
            m_table->setColumnWidth(col, std::clamp(m_table->columnWidth(col), 88, 240));

        m_lastStatusSummary = (emittedRows > 0)
            ? QStringLiteral("%1 节点").arg(emittedRows)
            : QStringLiteral("无");
        emit updateStatusBarSelectInfo(m_lastStatusSummary);
    }

    void MxSelectInfoWindow::refreshFromCurrentSelection(bool force)
    {
        if (!m_table)
            return;

        // 计算拾取状态指纹：过滤鼠标悬停移动时的无变化刷新，避免冲掉表格单元格选中态并节省几何积分计算
        uint64_t fp = 14695981039346656037ULL;
        auto mixHash = [&fp](uint64_t v) {
            fp ^= v;
            fp *= 1099511628211ULL;
        };
        mixHash(uint64_t(m_session.selectionState.selectedHits.size()));
        for (const auto& h : m_session.selectionState.selectedHits)
        {
            mixHash(uint64_t(h.instanceNodeId));
            mixHash(uint64_t(h.protoId));
            mixHash(uint64_t(h.topoKind));
            mixHash(uint64_t(h.subShapeIndex));
        }
        mixHash(uint64_t(m_session.selectedTreeNodeId()));
        mixHash(uint64_t(m_session.postRenderState.postAnimationActive ? 1 : 0));
        mixHash(uint64_t(m_session.postRenderState.deformedFlexBatches.size()));
        mixHash(uint64_t(std::lround(m_session.currentExplosionFactor() * 1000.0f)));
        mixHash(uint64_t(m_session.instanceMeshes.size()));
        mixHash(uint64_t(m_session.prototypeMeshes.size()));
        mixHash(uint64_t(m_session.protoMeshExcludedNodes.size()));
        mixHash(uint64_t(std::lround(m_scale * 1000000.0)));
        if (!force && m_hasFingerprint && fp == m_lastSelectionFingerprint)
            return;
        m_hasFingerprint = true;
        m_lastSelectionFingerprint = fp;

        // 后处理云图激活且存在柔性体云图批次时，若有拾取或云图查询则展示后处理结果表
        if (m_session.postRenderState.postAnimationActive &&
            !m_session.postRenderState.deformedFlexBatches.empty() &&
            !m_session.selectionState.selectedHits.empty())
        {
            populatePostContourSelection();
            return;
        }

        if (m_controlsWidget)
            m_controlsWidget->setHidden(true);

        std::vector<MxGeo::SmartPickHit> hits = m_session.selectionState.selectedHits;
        // 若三维视口子拓扑拾取为空但模型树中选中了有效叶子部件/子装配，则按「部件」展示选择信息
        if (hits.empty())
        {
            const uint32_t treeNodeId = m_session.selectedTreeNodeId();
            if (treeNodeId != 0 && treeNodeId != m_session.document.rootNodeId())
            {
                if (const auto* nd = m_session.document.node(treeNodeId))
                {
                    MxGeo::SmartPickHit synthetic;
                    synthetic.instanceNodeId = nd->nodeId;
                    synthetic.protoId = nd->protoId;
                    synthetic.topoKind = MxGeo::TopoKind::Part;
                    synthetic.subShapeIndex = 1;
                    hits.push_back(synthetic);
                }
            }
        }

        if (hits.empty())
        {
            resetEmptyTable(QStringLiteral("无"));
            return;
        }

        // 以首项或主导拓扑类别对齐原版 mSelectInfoWindow 分派口径（几何点 / 几何线 / 几何面 / 几何体 / 部件）
        const MxGeo::TopoKind primaryKind = hits.front().topoKind;
        std::vector<int> filteredIndices;
        for (int i = 0; i < static_cast<int>(hits.size()); ++i)
        {
            const auto k = hits[static_cast<std::size_t>(i)].topoKind;
            const bool sameBucket = (k == primaryKind) ||
                ((primaryKind == MxGeo::TopoKind::Part || primaryKind == MxGeo::TopoKind::Solid) &&
                 (k == MxGeo::TopoKind::Part || k == MxGeo::TopoKind::Solid));
            if (sameBucket)
                filteredIndices.push_back(i);
        }
        if (filteredIndices.empty())
        {
            resetEmptyTable(QStringLiteral("无"));
            return;
        }

        const float explode = m_session.currentExplosionFactor();
        const QString m = m_lengthUnit;
        const QString m2Html = QStringLiteral("<html>%1<sup>2</sup></html>").arg(m);
        const QString m3Html = QStringLiteral("<html>%1<sup>3</sup></html>").arg(m);
        const QString m2Plain = m + QStringLiteral("²");
        const QString m3Plain = m + QStringLiteral("³");

        m_table->clear();
        for (int c = 0; c < m_table->columnCount(); ++c)
            m_table->setColumnHidden(c, false);

        const int num = static_cast<int>(filteredIndices.size());
        QStringList verticalLabels;
        QString statusInfo = QStringLiteral("无");

        // ==================== 1. 几何点 (TopoKind::Vertex) ====================
        if (primaryKind == MxGeo::TopoKind::Vertex)
        {
            QVector<QVector3D> points;
            points.reserve(num);
            for (int idx : filteredIndices)
            {
                const auto& h = hits[static_cast<std::size_t>(idx)];
                QVector3D worldPt = h.worldHitPoint;
                const auto* proto = m_session.document.prototype(h.protoId);
                if (proto && h.subShapeIndex >= 1)
                {
                    const QMatrix4x4 worldMat = m_session.document.effectiveWorldMatrix(h.instanceNodeId, explode);
                    if (h.subShapeIndex < proto->topoVertexPoints.size())
                    {
                        worldPt = worldMat.map(proto->topoVertexPoints[h.subShapeIndex]);
                    }
                    else if (static_cast<int>(h.subShapeIndex) <= proto->vertexMap.Extent())
                    {
                        const gp_Pnt p = BRep_Tool::Pnt(TopoDS::Vertex(proto->vertexMap(static_cast<int>(h.subShapeIndex))));
                        worldPt = worldMat.map(QVector3D(float(p.X()), float(p.Y()), float(p.Z())));
                    }
                }
                points.push_back(worldPt);
            }

            statusInfo = QStringLiteral("%1 几何点").arg(num);
            if (num == 2)
            {
                verticalLabels = QStringList{QStringLiteral("距离(%1)").arg(m), QStringLiteral("%1, 概要").arg(statusInfo)};
                m_table->setRowCount(5);
                m_table->setColumnCount(5);
                setTableHorizontalHeaderRow({
                    QStringLiteral("实体"),
                    QStringLiteral("距离(%1)").arg(m),
                    QStringLiteral("X(%1)").arg(m),
                    QStringLiteral("Y(%1)").arg(m),
                    QStringLiteral("Z(%1)").arg(m)
                });
                const QVector3D disVec = points[1] - points[0];
                const QVector3D center = (points[0] + points[1]) * 0.5f;
                const double dist = double(disVec.length()) * m_scale;
                m_table->setItem(1, 1, new QTableWidgetItem(fmtNum(dist)));
                setTableRowVector3D(1, 2, disVec * float(m_scale));
                setTableRowVector3D(2, 2, center * float(m_scale));
                setTableRowVector3D(3, 2, points[0] * float(m_scale));
                setTableRowVector3D(4, 2, points[1] * float(m_scale));
                statusInfo += QStringLiteral(": 距离 = %1 %2").arg(fmtNum(dist), m);
            }
            else
            {
                verticalLabels = QStringList{QStringLiteral("%1, 概要").arg(statusInfo)};
                m_table->setRowCount(num + 2);
                m_table->setColumnCount(4);
                setTableHorizontalHeaderRow({
                    QStringLiteral("实体"),
                    QStringLiteral("X(%1)").arg(m),
                    QStringLiteral("Y(%1)").arg(m),
                    QStringLiteral("Z(%1)").arg(m)
                });
                if (num == 1)
                {
                    statusInfo += QStringLiteral(": 位置 = (%1, %2, %3) %4")
                        .arg(fmtNum(points[0].x() * m_scale),
                             fmtNum(points[0].y() * m_scale),
                             fmtNum(points[0].z() * m_scale),
                             m);
                }
                else if (num == 3)
                {
                    const QVector3D ba = points[0] - points[1];
                    const QVector3D bc = points[2] - points[1];
                    if (ba.lengthSquared() > 1e-12f && bc.lengthSquared() > 1e-12f)
                    {
                        const double cs = std::clamp(double(QVector3D::dotProduct(ba.normalized(), bc.normalized())), -1.0, 1.0);
                        const double angleDeg = qRadiansToDegrees(std::acos(cs));
                        statusInfo += QStringLiteral(": 角度 = %1°").arg(fmtNum(angleDeg));
                    }
                }
                QVector3D centroid(0.0f, 0.0f, 0.0f);
                for (int i = 0; i < num; ++i)
                {
                    centroid += points[i];
                    setTableRowVector3D(i + 2, 1, points[i] * float(m_scale));
                }
                setTableRowVector3D(1, 1, (centroid / float(num)) * float(m_scale));
            }
            for (int i = 0; i < num; ++i)
                verticalLabels.append(QStringLiteral("几何点%1").arg(i + 1));
        }
        // ==================== 2. 几何线 (TopoKind::Edge) ====================
        else if (primaryKind == MxGeo::TopoKind::Edge)
        {
            struct EdgeMetric
            {
                double lengthMm = 0.0;
                double radiusMm = 0.0;
                QVector3D centroidWorld{0.0f, 0.0f, 0.0f};
                QVector3D dirWorld{0.0f, 0.0f, 1.0f};
            };
            std::vector<EdgeMetric> lines;
            lines.reserve(filteredIndices.size());
            bool anyRadius = false;

            for (int idx : filteredIndices)
            {
                const auto& h = hits[static_cast<std::size_t>(idx)];
                EdgeMetric em;
                em.centroidWorld = h.worldHitPoint;
                const auto* proto = m_session.document.prototype(h.protoId);
                const QMatrix4x4 worldMat = m_session.document.effectiveWorldMatrix(h.instanceNodeId, explode);
                const double linScale = matrixUniformScale(worldMat);

                if (proto && h.subShapeIndex >= 1 && static_cast<int>(h.subShapeIndex) <= proto->edgeMap.Extent())
                {
                    GProp_GProps props;
                    BRepGProp::LinearProperties(proto->edgeMap(static_cast<int>(h.subShapeIndex)), props);
                    em.lengthMm = std::max(0.0, props.Mass() * linScale);
                    const gp_Pnt c = props.CentreOfMass();
                    em.centroidWorld = worldMat.map(QVector3D(float(c.X()), float(c.Y()), float(c.Z())));
                    if (h.subShapeIndex < proto->edgeMeta.size())
                    {
                        const auto& meta = proto->edgeMeta[h.subShapeIndex];
                        if (meta.radius > 1e-4)
                        {
                            em.radiusMm = meta.radius * linScale;
                            anyRadius = true;
                        }
                        if (meta.axis.lengthSquared() > 1e-8f)
                            em.dirWorld = worldMat.mapVector(meta.axis).normalized();
                    }
                }
                else if (h.hasAnalyticInference && h.worldFeature.radius > 1e-4)
                {
                    em.radiusMm = h.worldFeature.radius;
                    anyRadius = true;
                    if (h.worldFeature.axis.lengthSquared() > 1e-8f)
                        em.dirWorld = h.worldFeature.axis.normalized();
                }
                lines.push_back(em);
            }

            statusInfo = QStringLiteral("%1 几何线").arg(num);
            if (num == 2)
            {
                verticalLabels = QStringList{QStringLiteral("距离(%1)").arg(m), QStringLiteral("%1, 概要").arg(statusInfo)};
                QStringList headers = {
                    QStringLiteral("实体"),
                    QStringLiteral("质心之间的距离(%1)").arg(m),
                    QStringLiteral("长度(%1)").arg(m),
                    QStringLiteral("质心X(%1)").arg(m),
                    QStringLiteral("质心Y(%1)").arg(m),
                    QStringLiteral("质心Z(%1)").arg(m)
                };
                if (anyRadius)
                    headers.append(QStringLiteral("半径(%1)").arg(m));
                m_table->setRowCount(5);
                m_table->setColumnCount(headers.size());
                setTableHorizontalHeaderRow(headers);

                const QVector3D disVec = lines[1].centroidWorld - lines[0].centroidWorld;
                const QVector3D mid    = (lines[0].centroidWorld + lines[1].centroidWorld) * 0.5f;
                const double centroidDist = double(disVec.length()) * m_scale;
                const double len1 = lines[0].lengthMm * m_scale;
                const double len2 = lines[1].lengthMm * m_scale;

                double angleDeg = 0.0;
                if (lines[0].dirWorld.lengthSquared() > 1e-8f && lines[1].dirWorld.lengthSquared() > 1e-8f)
                {
                    const double cs = std::clamp(double(QVector3D::dotProduct(
                        lines[0].dirWorld.normalized(), lines[1].dirWorld.normalized())), -1.0, 1.0);
                    angleDeg = qRadiansToDegrees(std::acos(std::abs(cs)));
                }

                m_table->setItem(1, 1, new QTableWidgetItem(fmtNum(centroidDist)));
                m_table->setItem(2, 2, new QTableWidgetItem(fmtNum(len1 + len2)));
                m_table->setItem(3, 2, new QTableWidgetItem(fmtNum(len1)));
                m_table->setItem(4, 2, new QTableWidgetItem(fmtNum(len2)));
                setTableRowVector3D(1, 3, disVec * float(m_scale));
                setTableRowVector3D(2, 3, mid * float(m_scale));
                setTableRowVector3D(3, 3, lines[0].centroidWorld * float(m_scale));
                setTableRowVector3D(4, 3, lines[1].centroidWorld * float(m_scale));
                if (anyRadius)
                {
                    if (lines[0].radiusMm > 0.0)
                        m_table->setItem(3, 6, new QTableWidgetItem(fmtNum(lines[0].radiusMm * m_scale)));
                    if (lines[1].radiusMm > 0.0)
                        m_table->setItem(4, 6, new QTableWidgetItem(fmtNum(lines[1].radiusMm * m_scale)));
                }
                statusInfo += QStringLiteral(": 角度 = %1°, 长度 = %2 %3").arg(fmtNum(angleDeg), fmtNum(len1 + len2), m);
            }
            else
            {
                verticalLabels = QStringList{QStringLiteral("%1, 概要").arg(statusInfo)};
                QStringList headers = {
                    QStringLiteral("实体"),
                    QStringLiteral("长度(%1)").arg(m),
                    QStringLiteral("质心X(%1)").arg(m),
                    QStringLiteral("质心Y(%1)").arg(m),
                    QStringLiteral("质心Z(%1)").arg(m)
                };
                if (anyRadius)
                    headers.append(QStringLiteral("半径(%1)").arg(m));
                m_table->setRowCount(num + 2);
                m_table->setColumnCount(headers.size());
                setTableHorizontalHeaderRow(headers);

                double totalLenMm = 0.0;
                QVector3D weightedC(0.0f, 0.0f, 0.0f);
                QVector3D sumC(0.0f, 0.0f, 0.0f);
                for (int i = 0; i < num; ++i)
                {
                    const auto& ln = lines[static_cast<std::size_t>(i)];
                    if (std::isfinite(ln.lengthMm) && ln.lengthMm > 0.0)
                    {
                        totalLenMm += ln.lengthMm;
                        weightedC += ln.centroidWorld * float(ln.lengthMm);
                    }
                    sumC += ln.centroidWorld;
                    m_table->setItem(i + 2, 1, new QTableWidgetItem(fmtNum(ln.lengthMm * m_scale)));
                    setTableRowVector3D(i + 2, 2, ln.centroidWorld * float(m_scale));
                    if (anyRadius && ln.radiusMm > 0.0)
                        m_table->setItem(i + 2, 5, new QTableWidgetItem(fmtNum(ln.radiusMm * m_scale)));
                }
                const QVector3D overallC = (totalLenMm > 0.0) ? (weightedC / float(totalLenMm)) : (sumC / float(num));
                m_table->setItem(1, 1, new QTableWidgetItem(fmtNum(totalLenMm * m_scale)));
                setTableRowVector3D(1, 2, overallC * float(m_scale));
                statusInfo += QStringLiteral(": 长度 = %1 %2").arg(fmtNum(totalLenMm * m_scale), m);
            }
            for (int i = 0; i < num; ++i)
                verticalLabels.append(QStringLiteral("几何线%1").arg(i + 1));
        }
        // ==================== 3. 几何面 (TopoKind::Face) ====================
        else if (primaryKind == MxGeo::TopoKind::Face)
        {
            struct FaceMetric
            {
                double areaMm2 = 0.0;
                double radiusMm = 0.0;
                QVector3D centroidWorld{0.0f, 0.0f, 0.0f};
                QVector3D normalOrAxis{0.0f, 0.0f, 1.0f};
            };
            std::vector<FaceMetric> faces;
            faces.reserve(filteredIndices.size());
            bool anyRadius = false;

            for (int idx : filteredIndices)
            {
                const auto& h = hits[static_cast<std::size_t>(idx)];
                FaceMetric fm;
                fm.centroidWorld = h.worldHitPoint;
                const auto* proto = m_session.document.prototype(h.protoId);
                const QMatrix4x4 worldMat = m_session.document.effectiveWorldMatrix(h.instanceNodeId, explode);
                const double linScale = matrixUniformScale(worldMat);

                if (proto && h.subShapeIndex >= 1 && static_cast<int>(h.subShapeIndex) <= proto->faceMap.Extent())
                {
                    GProp_GProps props;
                    BRepGProp::SurfaceProperties(proto->faceMap(static_cast<int>(h.subShapeIndex)), props);
                    fm.areaMm2 = std::max(0.0, props.Mass() * linScale * linScale);
                    const gp_Pnt c = props.CentreOfMass();
                    fm.centroidWorld = worldMat.map(QVector3D(float(c.X()), float(c.Y()), float(c.Z())));
                    if (h.subShapeIndex < proto->faceMeta.size())
                    {
                        const auto& meta = proto->faceMeta[h.subShapeIndex];
                        if (meta.radius > 1e-4)
                        {
                            fm.radiusMm = meta.radius * linScale;
                            anyRadius = true;
                        }
                        if (meta.axis.lengthSquared() > 1e-8f)
                            fm.normalOrAxis = worldMat.mapVector(meta.axis).normalized();
                    }
                }
                faces.push_back(fm);
            }

            statusInfo = QStringLiteral("%1 几何面").arg(num);
            if (num == 2)
            {
                verticalLabels = QStringList{QStringLiteral("距离(%1)").arg(m), QStringLiteral("%1, 概要").arg(statusInfo)};
                QStringList headers = {
                    QStringLiteral("实体"),
                    QStringLiteral("质心之间的距离(%1)").arg(m),
                    QStringLiteral("表面积(%1)").arg(m2Html),
                    QStringLiteral("质心X(%1)").arg(m),
                    QStringLiteral("质心Y(%1)").arg(m),
                    QStringLiteral("质心Z(%1)").arg(m)
                };
                if (anyRadius)
                    headers.append(QStringLiteral("半径(%1)").arg(m));
                m_table->setRowCount(5);
                m_table->setColumnCount(headers.size());
                setTableHorizontalHeaderRow(headers);

                const QVector3D disVec = faces[1].centroidWorld - faces[0].centroidWorld;
                const double centroidDist = double(disVec.length()) * m_scale;
                const double a1 = faces[0].areaMm2 * m_scale * m_scale;
                const double a2 = faces[1].areaMm2 * m_scale * m_scale;
                const double totalArea = a1 + a2;
                const QVector3D overallC = (faces[0].areaMm2 + faces[1].areaMm2 > 0.0)
                    ? ((faces[0].centroidWorld * float(faces[0].areaMm2) + faces[1].centroidWorld * float(faces[1].areaMm2))
                       / float(faces[0].areaMm2 + faces[1].areaMm2))
                    : ((faces[0].centroidWorld + faces[1].centroidWorld) * 0.5f);

                double angleDeg = 0.0;
                if (faces[0].normalOrAxis.lengthSquared() > 1e-8f && faces[1].normalOrAxis.lengthSquared() > 1e-8f)
                {
                    const double cs = std::clamp(double(QVector3D::dotProduct(
                        faces[0].normalOrAxis.normalized(), faces[1].normalOrAxis.normalized())), -1.0, 1.0);
                    angleDeg = qRadiansToDegrees(std::acos(cs));
                }

                m_table->setItem(1, 1, new QTableWidgetItem(fmtNum(centroidDist)));
                setTableRowVector3D(1, 3, disVec * float(m_scale));
                m_table->setItem(2, 2, new QTableWidgetItem(fmtNum(totalArea)));
                setTableRowVector3D(2, 3, overallC * float(m_scale));
                m_table->setItem(3, 2, new QTableWidgetItem(fmtNum(a1)));
                setTableRowVector3D(3, 3, faces[0].centroidWorld * float(m_scale));
                m_table->setItem(4, 2, new QTableWidgetItem(fmtNum(a2)));
                setTableRowVector3D(4, 3, faces[1].centroidWorld * float(m_scale));
                if (anyRadius)
                {
                    if (faces[0].radiusMm > 0.0)
                        m_table->setItem(3, 6, new QTableWidgetItem(fmtNum(faces[0].radiusMm * m_scale)));
                    if (faces[1].radiusMm > 0.0)
                        m_table->setItem(4, 6, new QTableWidgetItem(fmtNum(faces[1].radiusMm * m_scale)));
                }
                statusInfo += QStringLiteral(": 角度 = %1°, 面积 = %2 %3").arg(fmtNum(angleDeg), fmtNum(totalArea), m2Plain);
            }
            else
            {
                verticalLabels = QStringList{QStringLiteral("%1, 概要").arg(statusInfo)};
                QStringList headers = {
                    QStringLiteral("实体"),
                    QStringLiteral("表面积(%1)").arg(m2Html),
                    QStringLiteral("质心X(%1)").arg(m),
                    QStringLiteral("质心Y(%1)").arg(m),
                    QStringLiteral("质心Z(%1)").arg(m)
                };
                if (anyRadius)
                    headers.append(QStringLiteral("半径(%1)").arg(m));
                m_table->setRowCount(num + 2);
                m_table->setColumnCount(headers.size());
                setTableHorizontalHeaderRow(headers);

                double totalAreaMm2 = 0.0;
                QVector3D weightedC(0.0f, 0.0f, 0.0f);
                QVector3D sumC(0.0f, 0.0f, 0.0f);
                for (int i = 0; i < num; ++i)
                {
                    const auto& fc = faces[static_cast<std::size_t>(i)];
                    if (std::isfinite(fc.areaMm2) && fc.areaMm2 > 0.0)
                    {
                        totalAreaMm2 += fc.areaMm2;
                        weightedC += fc.centroidWorld * float(fc.areaMm2);
                    }
                    sumC += fc.centroidWorld;
                    m_table->setItem(i + 2, 1, new QTableWidgetItem(fmtNum(fc.areaMm2 * m_scale * m_scale)));
                    setTableRowVector3D(i + 2, 2, fc.centroidWorld * float(m_scale));
                    if (anyRadius && fc.radiusMm > 0.0)
                        m_table->setItem(i + 2, 5, new QTableWidgetItem(fmtNum(fc.radiusMm * m_scale)));
                }
                const QVector3D overallC = (totalAreaMm2 > 0.0) ? (weightedC / float(totalAreaMm2)) : (sumC / float(num));
                const double scaledArea = totalAreaMm2 * m_scale * m_scale;
                m_table->setItem(1, 1, new QTableWidgetItem(fmtNum(scaledArea)));
                setTableRowVector3D(1, 2, overallC * float(m_scale));
                statusInfo += QStringLiteral(": 面积 = %1 %2").arg(fmtNum(scaledArea), m2Plain);
            }
            for (int i = 0; i < num; ++i)
                verticalLabels.append(QStringLiteral("几何面%1").arg(i + 1));
        }
        // ==================== 4. 几何体 / 部件 (TopoKind::Solid / Part) ====================
        else
        {
            const bool isPartMode = (primaryKind == MxGeo::TopoKind::Part);
            const QString kindWord = isPartMode ? QStringLiteral("部件") : QStringLiteral("几何体");

            struct BodyMetric
            {
                QString displayName;
                double volumeMm3 = 0.0;
                QVector3D centroidWorld{0.0f, 0.0f, 0.0f};
                int nodeCount = 0;
                int elemCount = 0;
            };
            std::vector<BodyMetric> bodies;
            bodies.reserve(filteredIndices.size());

            // 递归累加节点子树关联的有限元网格节点数与单元数
            std::function<void(uint32_t, int&, int&)> accumMeshCounts = [&](uint32_t nid, int& outNodes, int& outElems) {
                const auto* nd = m_session.document.node(nid);
                if (!nd)
                    return;
                if (!nd->isSubAssembly && nd->protoId != 0)
                {
                    if (const auto* pm = m_session.resolveNodeMesh(nd->nodeId))
                    {
                        outNodes += static_cast<int>(pm->nodes.size());
                        outElems += static_cast<int>(
                            pm->tets.size() + pm->tris.size() +
                            pm->quads.size() + pm->bars.size());
                    }
                }
                for (uint32_t cid : nd->childIds)
                    accumMeshCounts(cid, outNodes, outElems);
            };

            for (int i = 0; i < num; ++i)
            {
                const auto& h = hits[static_cast<std::size_t>(filteredIndices[static_cast<std::size_t>(i)])];
                BodyMetric bm;
                const auto* nd = m_session.document.node(h.instanceNodeId);
                bm.displayName = (nd && !nd->name.isEmpty())
                    ? nd->name
                    : QStringLiteral("%1%2").arg(kindWord).arg(i + 1);

                const auto mp = m_session.document.computeSubtreeRigidMassProperties(h.instanceNodeId, explode);
                bm.volumeMm3 = std::max(0.0, mp.volumeMm3);
                bm.centroidWorld = mp.centroidMm;
                accumMeshCounts(h.instanceNodeId, bm.nodeCount, bm.elemCount);
                bodies.push_back(bm);
            }

            statusInfo = QStringLiteral("%1 %2").arg(num).arg(kindWord);
            QStringList commonCols = {
                isPartMode ? QStringLiteral("部件") : QStringLiteral("实体"),
                QStringLiteral("体积(%1)").arg(m3Html),
                QStringLiteral("质心X(%1)").arg(m),
                QStringLiteral("质心Y(%1)").arg(m),
                QStringLiteral("质心Z(%1)").arg(m),
                QStringLiteral("节点数"),
                QStringLiteral("单元数")
            };

            if (num == 2)
            {
                verticalLabels = QStringList{
                    QStringLiteral("距离(%1)").arg(m),
                    QStringLiteral("%1, 概要").arg(statusInfo),
                    bodies[0].displayName,
                    bodies[1].displayName
                };
                QStringList headers = commonCols;
                headers.insert(1, QStringLiteral("质心之间的距离(%1)").arg(m));
                m_table->setRowCount(5);
                m_table->setColumnCount(headers.size());
                setTableHorizontalHeaderRow(headers);

                const QVector3D disVec = bodies[1].centroidWorld - bodies[0].centroidWorld;
                const double centroidDist = double(disVec.length()) * m_scale;
                const double v0 = bodies[0].volumeMm3 * m_scale * m_scale * m_scale;
                const double v1 = bodies[1].volumeMm3 * m_scale * m_scale * m_scale;
                const double totalVol = v0 + v1;
                const QVector3D overallC = (bodies[0].volumeMm3 + bodies[1].volumeMm3 > 0.0)
                    ? ((bodies[0].centroidWorld * float(bodies[0].volumeMm3) +
                        bodies[1].centroidWorld * float(bodies[1].volumeMm3)) /
                       float(bodies[0].volumeMm3 + bodies[1].volumeMm3))
                    : ((bodies[0].centroidWorld + bodies[1].centroidWorld) * 0.5f);

                m_table->setItem(1, 1, new QTableWidgetItem(fmtNum(centroidDist)));
                setTableRowVector3D(1, 3, disVec * float(m_scale));

                m_table->setItem(2, 2, new QTableWidgetItem(fmtNum(totalVol)));
                setTableRowVector3D(2, 3, overallC * float(m_scale));
                m_table->setItem(2, 6, new QTableWidgetItem(QString::number(bodies[0].nodeCount + bodies[1].nodeCount)));
                m_table->setItem(2, 7, new QTableWidgetItem(QString::number(bodies[0].elemCount + bodies[1].elemCount)));

                m_table->setItem(3, 2, new QTableWidgetItem(fmtNum(v0)));
                setTableRowVector3D(3, 3, bodies[0].centroidWorld * float(m_scale));
                m_table->setItem(3, 6, new QTableWidgetItem(QString::number(bodies[0].nodeCount)));
                m_table->setItem(3, 7, new QTableWidgetItem(QString::number(bodies[0].elemCount)));

                m_table->setItem(4, 2, new QTableWidgetItem(fmtNum(v1)));
                setTableRowVector3D(4, 3, bodies[1].centroidWorld * float(m_scale));
                m_table->setItem(4, 6, new QTableWidgetItem(QString::number(bodies[1].nodeCount)));
                m_table->setItem(4, 7, new QTableWidgetItem(QString::number(bodies[1].elemCount)));

                statusInfo += QStringLiteral(": 体积 = %1 %2").arg(fmtNum(totalVol), m3Plain);
            }
            else
            {
                verticalLabels = QStringList{QStringLiteral("%1, 概要").arg(statusInfo)};
                for (int i = 0; i < num; ++i)
                    verticalLabels.append(bodies[static_cast<std::size_t>(i)].displayName);

                m_table->setRowCount(num + 2);
                m_table->setColumnCount(commonCols.size());
                setTableHorizontalHeaderRow(commonCols);

                double totalVolMm3 = 0.0;
                QVector3D weightedC(0.0f, 0.0f, 0.0f);
                QVector3D sumC(0.0f, 0.0f, 0.0f);
                int totalNodes = 0;
                int totalElems = 0;

                for (int i = 0; i < num; ++i)
                {
                    const auto& bd = bodies[static_cast<std::size_t>(i)];
                    if (std::isfinite(bd.volumeMm3) && bd.volumeMm3 > 0.0)
                    {
                        totalVolMm3 += bd.volumeMm3;
                        weightedC += bd.centroidWorld * float(bd.volumeMm3);
                    }
                    sumC += bd.centroidWorld;
                    totalNodes += bd.nodeCount;
                    totalElems += bd.elemCount;

                    m_table->setItem(i + 2, 1, new QTableWidgetItem(fmtNum(bd.volumeMm3 * m_scale * m_scale * m_scale)));
                    setTableRowVector3D(i + 2, 2, bd.centroidWorld * float(m_scale));
                    m_table->setItem(i + 2, 5, new QTableWidgetItem(QString::number(bd.nodeCount)));
                    m_table->setItem(i + 2, 6, new QTableWidgetItem(QString::number(bd.elemCount)));
                }

                const QVector3D overallC = (totalVolMm3 > 0.0) ? (weightedC / float(totalVolMm3)) : (sumC / float(num));
                const double scaledVol = totalVolMm3 * m_scale * m_scale * m_scale;
                m_table->setItem(1, 1, new QTableWidgetItem(fmtNum(scaledVol)));
                setTableRowVector3D(1, 2, overallC * float(m_scale));
                m_table->setItem(1, 5, new QTableWidgetItem(QString::number(totalNodes)));
                m_table->setItem(1, 6, new QTableWidgetItem(QString::number(totalElems)));

                statusInfo += QStringLiteral(": 体积 = %1 %2").arg(fmtNum(scaledVol), m3Plain);
            }
        }

        setTableVerticalEntityColumn(verticalLabels, filteredIndices);
        m_table->resizeColumnsToContents();
        for (int col = 0; col < m_table->columnCount(); ++col)
            m_table->setColumnWidth(col, std::max(96, m_table->columnWidth(col) + 16));

        m_lastStatusSummary = statusInfo;
        emit updateStatusBarSelectInfo(statusInfo);
    }

    void MxSelectInfoWindow::onTableContextMenuRequested(const QPoint& pos)
    {
        if (!m_table)
            return;

        MechMainWindow::mUiMenu menu(m_table);
        MechMainWindow::ThemeManager::applyMenuStyle(&menu);
        menu.addActions({m_copyAction, m_refreshAction, m_reselectAction});

        m_copyAction->setEnabled(!m_table->selectedItems().isEmpty());
        m_reselectAction->setEnabled(!m_session.selectionState.selectedHits.empty() && !m_table->selectedItems().isEmpty());

        QAction* picked = menu.exec(m_table->viewport()->mapToGlobal(pos));
        if (picked == m_copyAction)
        {
            const QList<QTableWidgetItem*> items = m_table->selectedItems();
            if (!items.isEmpty())
            {
                QMap<int, QMap<int, QString>> grid;
                for (QTableWidgetItem* it : items)
                {
                    if (it)
                        grid[it->row()][it->column()] = it->text();
                }
                QStringList lines;
                for (auto rIt = grid.constBegin(); rIt != grid.constEnd(); ++rIt)
                    lines << QStringList(rIt.value().values()).join(QLatin1Char(' '));
                QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
            }
        }
        else if (picked == m_refreshAction)
        {
            m_table->clearSelection();
            refreshFromCurrentSelection(true);
        }
        else if (picked == m_reselectAction)
        {
            // 根据用户在表格中选中的实体行过滤更新三维视口高亮拾取集
            QSet<int> keepHitIndices;
            for (QTableWidgetItem* it : m_table->selectedItems())
            {
                if (!it)
                    continue;
                if (QTableWidgetItem* col0 = m_table->item(it->row(), 0))
                {
                    const int hitIdx = col0->data(Qt::UserRole).toInt();
                    if (hitIdx >= 0 && hitIdx < static_cast<int>(m_session.selectionState.selectedHits.size()))
                        keepHitIndices.insert(hitIdx);
                }
            }
            if (!keepHitIndices.isEmpty())
            {
                QList<int> sorted = keepHitIndices.values();
                std::sort(sorted.begin(), sorted.end());
                std::vector<MxGeo::SmartPickHit> nextHits;
                nextHits.reserve(static_cast<std::size_t>(sorted.size()));
                for (int idx : sorted)
                    nextHits.push_back(m_session.selectionState.selectedHits[static_cast<std::size_t>(idx)]);
                m_session.selectionState.selectedHits = std::move(nextHits);
                refreshFromCurrentSelection(true);
                if (m_hostWindow)
                    m_hostWindow->refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            }
        }
    }

    void MxSelectInfoWindow::applyTheme()
    {
        const QString fontFam = UiMetrics::uiFontFamily();
        const int bodyPx = std::max(12, UiMetrics::bodyFontSize());
        const bool isDark = (UiPalette::theme() == UiPalette::Theme::Dark);
        const QString altRowHex = isDark ? QStringLiteral("#202938") : QStringLiteral("#F6FAFF");

        setStyleSheet(QStringLiteral(
            "QWidget#SelectInfoDock { background-color:%1; color:%2; }")
            .arg(UiPalette::surfaceHex(), UiPalette::textHex()));

        const QString chkQss = QStringLiteral(
            "QCheckBox { font-family:'%1'; font-size:%2px; color:%3; border:none; background:transparent; spacing:5px; }"
            "QCheckBox::indicator { width:14px; height:14px; }")
            .arg(fontFam)
            .arg(bodyPx)
            .arg(UiPalette::textHex());
        for (QCheckBox* cb : m_postColChecks)
        {
            if (cb)
                cb->setStyleSheet(chkQss);
        }

        if (m_scrollArea)
        {
            m_scrollArea->setStyleSheet(QStringLiteral(
                "QScrollArea { background:%1; border:none; }")
                .arg(UiPalette::surfaceHex()));
        }

        if (m_table)
        {
            m_table->verticalHeader()->setDefaultSectionSize(std::max(26, bodyPx + 12));
            m_table->setStyleSheet(QStringLiteral(
                "QTableWidget#mxSelectInfoTable {"
                "  font-family:'%1'; font-size:%2px; background:%3; alternate-background-color:%4;"
                "  color:%5; gridline-color:%6; border:1px solid %6;"
                "}"
                "QTableWidget#mxSelectInfoTable::item:selected {"
                "  background:%7; color:%8;"
                "}")
                .arg(fontFam)
                .arg(bodyPx)
                .arg(UiPalette::surfaceHex(), altRowHex, UiPalette::textHex(), UiPalette::borderHex(),
                     UiPalette::selectedHex(), UiPalette::selectedTextHex()));
        }
    }
} // namespace MxUi
