#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

#include "mPointPickerWidget.h"
#include "mDirectionSelectorWidget.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mModelData.h"
#include "mMeshData.h"
#include "mGeoEngineData.h"
#include "mGeoEngineServices.h"

#include <QList>
#include <QVariant>
#include <cmath>
#include <functional>

namespace MechMainWindow
{
    /// 运动副原点拾取计算模式（暂不含坐标系，仅提供圆心/回转轴心与几何中心）
    enum class MotionOriginPickMode
    {
        GeometricCenter = 0,  ///< 几何形心平均值（边/面/体/网格形心）
        ArcOrAxisCenter = 1   ///< 圆弧/椭圆弧取圆心，圆柱/圆锥取回转轴心，球面取球心，其余回退几何中心
    };

    inline QVector3D computeMotionPickerCoordinate(
        const std::unordered_map<MxFunctions::PickDataType, std::vector<RenderPickResultData>>& picks,
        MotionOriginPickMode mode)
    {
        if (picks.empty())
            return QVector3D();
        auto* cvm = getCVM;
        if (!cvm || !cvm->getModelData())
            return QVector3D();
        auto* meshData = cvm->getModelData()->getMeshData();
        auto* geoMgr = cvm->getModelData()->getGeoEngineDataMgr();

        QVector3D sum(0, 0, 0);
        int count = 0;
        const auto isFiniteVec = [](const QVector3D& p) {
            return std::isfinite(p.x()) && std::isfinite(p.y()) && std::isfinite(p.z());
        };
        const auto accumulate = [&](const QVector3D& p) {
            if (isFiniteVec(p))
            {
                sum += p;
                ++count;
            }
        };

        for (const auto& pair : picks)
        {
            const MxFunctions::PickDataType type = pair.first;
            const auto& data = pair.second;
            if (data.empty())
                continue;

            try
            {
                if (type == MxFunctions::PickDataType::Node && meshData)
                {
                    for (const auto& d : data)
                    {
                        const QVector3D pos = meshData->getVectorById(d.result_id);
                        if (!pos.isNull()) accumulate(pos);
                    }
                    continue;
                }
                if (type == MxFunctions::PickDataType::Element && meshData)
                {
                    for (const auto& d : data)
                    {
                        const QVector3D pos = meshData->getCentroid(d);
                        if (!pos.isNull()) accumulate(pos);
                    }
                    continue;
                }
                if (type == MxFunctions::PickDataType::ElementEdge && meshData)
                {
                    for (const auto& d : data)
                    {
                        const QVector3D pos1 = meshData->getVectorById(d.result_id);
                        const QVector3D pos2 = meshData->getVectorById(d.result_id2);
                        if (!pos1.isNull()) accumulate(pos1);
                        if (!pos2.isNull()) accumulate(pos2);
                    }
                    continue;
                }
                if (type == MxFunctions::PickDataType::ElementFace && meshData)
                {
                    for (const auto& d : data)
                    {
                        QVector3D outVec, pos;
                        meshData->GetOutVectorByMeshFaceID(d, outVec, pos);
                        if (!pos.isNull()) accumulate(pos);
                    }
                    continue;
                }

                if (!geoMgr)
                    continue;

                std::vector<int> ids;
                ids.reserve(data.size());
                for (const auto& d : data)
                    if (d.result_id > 0) ids.push_back(d.result_id);
                if (ids.empty())
                    continue;

                auto& geo = geoMgr->engine();
                auto calc = geo.geoCalculate();
                if (type == MxFunctions::PickDataType::GeoPoint)
                {
                    for (const auto& attr : calc.CalculateVertexAttr(ids))
                        accumulate(attr.m_coor);
                }
                else if (type == MxFunctions::PickDataType::GeoEdge)
                {
                    for (const auto& attr : calc.CalculateEdgeAttr(ids))
                    {
                        if (mode == MotionOriginPickMode::ArcOrAxisCenter)
                        {
                            const bool hasArcCenter =
                                (attr.m_curveType == GeoNeutralData::GeoCurveType::Circle
                                 || attr.m_curveType == GeoNeutralData::GeoCurveType::Ellipse
                                 || attr.m_radius > 1e-9)
                                && isFiniteVec(attr.m_center);
                            accumulate(hasArcCenter ? attr.m_center : attr.m_coor);
                        }
                        else
                        {
                            accumulate(attr.m_coor);
                        }
                    }
                }
                else if (type == MxFunctions::PickDataType::GeoFace)
                {
                    if (mode == MotionOriginPickMode::ArcOrAxisCenter)
                    {
                        for (int fid : ids)
                        {
                            QVector3D faceCentroid(0.0f, 0.0f, 0.0f);
                            bool hasCentroid = false;
                            try
                            {
                                const auto faceAttrs = calc.CalculateFaceAttr({ fid });
                                if (!faceAttrs.empty() && isFiniteVec(faceAttrs.front().m_coor))
                                {
                                    faceCentroid = faceAttrs.front().m_coor;
                                    hasCentroid = true;
                                }
                            }
                            catch (...)
                            {
                            }

                            bool handledRevoluteSurface = false;
                            try
                            {
                                const EventDispatcher::mGeoObjectRef faceRef(GeoNeutralData::GN_ShapeType::Face, fid);
                                const auto st = geo.surfaceType(faceRef);
                                auto projectCentroidToAxis = [&](const GeoNeutralData::GN_Point& locPt,
                                                                 const GeoNeutralData::GN_Vector& dirVec) -> QVector3D {
                                    QVector3D ax(static_cast<float>(dirVec.dx()),
                                                 static_cast<float>(dirVec.dy()),
                                                 static_cast<float>(dirVec.dz()));
                                    QVector3D axisLoc(static_cast<float>(locPt.x()),
                                                      static_cast<float>(locPt.y()),
                                                      static_cast<float>(locPt.z()));
                                    if (ax.lengthSquared() > 1e-12f && hasCentroid)
                                    {
                                        ax.normalize();
                                        axisLoc = axisLoc + ax * QVector3D::dotProduct(faceCentroid - axisLoc, ax);
                                    }
                                    return axisLoc;
                                };

                                if (st == EventDispatcher::mGeoSurfaceType::Cylinder)
                                {
                                    const auto cyl = geo.cylinderParams(faceRef);
                                    if (cyl.ok)
                                    {
                                        accumulate(projectCentroidToAxis(cyl.axisLocation, cyl.axisDirection));
                                        handledRevoluteSurface = true;
                                    }
                                }
                                else if (st == EventDispatcher::mGeoSurfaceType::Cone)
                                {
                                    const auto cone = geo.coneParams(faceRef);
                                    if (cone.ok)
                                    {
                                        accumulate(projectCentroidToAxis(cone.axisLocation, cone.axisDirection));
                                        handledRevoluteSurface = true;
                                    }
                                }
                                else if (st == EventDispatcher::mGeoSurfaceType::Sphere)
                                {
                                    const auto sph = geo.sphereParams(faceRef);
                                    if (sph.ok)
                                    {
                                        accumulate(QVector3D(static_cast<float>(sph.center.x()),
                                                             static_cast<float>(sph.center.y()),
                                                             static_cast<float>(sph.center.z())));
                                        handledRevoluteSurface = true;
                                    }
                                }
                            }
                            catch (...)
                            {
                            }

                            if (!handledRevoluteSurface && hasCentroid)
                                accumulate(faceCentroid);
                        }
                    }
                    else
                    {
                        for (const auto& attr : calc.CalculateFaceAttr(ids))
                            accumulate(attr.m_coor);
                    }
                }
                else if (type == MxFunctions::PickDataType::GeoSolid)
                {
                    for (const auto& attr : calc.CalculateSolidAttr(ids))
                        accumulate(attr.m_coor);
                }
                else if (type == MxFunctions::PickDataType::Part)
                {
                    for (int id : ids)
                    {
                        if (meshData)
                        {
                            const QString partName = meshData->getPartNameByPartId(id);
                            if (!partName.isEmpty() && meshData->returnPartType(partName) == 2)
                            {
                                const QVector3D pos = meshData->getMeshPartCenter(partName);
                                if (!pos.isNull())
                                {
                                    accumulate(pos);
                                    continue;
                                }
                            }
                        }
                        const GeoNeutralData::GeoSolidMass massProps = calc.CalculatePartMass({ id }, 7.85e-6);
                        if (massProps.mass > 1e-12)
                        {
                            accumulate(massProps.centroid);
                        }
                        else
                        {
                            const QVector3D c = calc.getCentroid(id);
                            if (!c.isNull()) accumulate(c);
                        }
                    }
                }
            }
            catch (...)
            {
            }
        }
        return count > 0 ? (sum / static_cast<float>(count)) : QVector3D();
    }

    /// 为 mPointPickerWidget 注入零异常、支持 Part 质心与 GeoEngine 统一计算的坐标求解器，
    /// 规避底座默认计算器把 Part ID 误传 CalculateVertexAttr 或未捕获几何引擎异常导致崩溃。
    inline void installSafePointPickerCalculator(mPointPickerWidget* picker)
    {
        if (!picker || picker->property("mxSafeCoordCalcInstalled").toBool())
            return;
        picker->setProperty("mxSafeCoordCalcInstalled", true);
        picker->setCoordinateCalculator(
            [](const std::unordered_map<MxFunctions::PickDataType, std::vector<RenderPickResultData>>& picks) -> QVector3D {
                return computeMotionPickerCoordinate(picks, MotionOriginPickMode::GeometricCenter);
            });
    }

    /// 为运动副原点拾取器安装可切换"圆心/回转轴心"与"几何中心"的坐标计算器
    inline void installMotionOriginPickerCalculator(
        mPointPickerWidget* picker,
        std::function<MotionOriginPickMode()> modeGetter)
    {
        if (!picker)
            return;
        picker->setProperty("mxSafeCoordCalcInstalled", true);
        picker->setCoordinateCalculator(
            [modeGetter = std::move(modeGetter)](
                const std::unordered_map<MxFunctions::PickDataType, std::vector<RenderPickResultData>>& picks) -> QVector3D {
                const MotionOriginPickMode mode = modeGetter ? modeGetter() : MotionOriginPickMode::ArcOrAxisCenter;
                return computeMotionPickerCoordinate(picks, mode);
            });
    }
    // 注意：Motion面板内严禁调用 mViewportModel::clearPick() 或
    // UpdatePreWidgetHighlight ——后者会 emit ReadyToReadContainer，
    /// 若在拾取信号(coordinateChanged/directionChanged)处理链内触发，
    /// 激活中的拾取控件会重新捕获并无条件 dataChanged，形成
    /// "信号→面板刷新→再发信号" 的无限递归（栈溢出崩溃）。
    /// 拾取会话完全交由控件内部的 mPickWidgetController 管理。

    // ===== 方向控件拾取会话状态（存数据类，照集中力/重力载荷 dirPickState_ 模式）=====
    // 面板是单例而会话属于数据对象：状态随对象保存/恢复，新建对象无记录自动回"向量"。

    /// 从方向控件抓取当前拾取会话状态写入数据成员（directionChanged 时调用）
    inline void saveDirPickState(mDirectionSelectorWidget* selector, DirectionPickState& state)
    {
        if (!selector)
            return;
        const auto mode = selector->directionMode();
        state.mode = static_cast<int>(mode);
        state.reversed = selector->isReversed();
        state.startPoint = QVariant();
        state.endPoint = QVariant();
        state.selectedObject = { MxFunctions::PickDataType::None, RenderPickResultData() };
        state.directInputDir = QVector3D();
        if (mode == mDirectionSelectorWidget::CustomCoordinate) {
            state.startPoint = QVariant::fromValue(selector->startPoint());
            state.endPoint = QVariant::fromValue(selector->endPoint());
        }
        else if (mode == mDirectionSelectorWidget::SelectObject) {
            auto* c = selector->objectPickController();
            if (c) {
                const auto& picked = c->getAllData().pickedData;
                const auto it = picked.begin();
                if (it != picked.end() && !it->second.empty())
                    state.selectedObject = { it->first, it->second.front() };
            }
        }
        else if (mode == mDirectionSelectorWidget::DirectInput) {
            QVariant dv = selector->getDirection();
            if (dv.isValid() && !dv.isNull())
                state.directInputDir = dv.value<QVector3D>();
        }
    }

    /// 按数据成员里的会话状态反显方向控件（无记录时回"向量"并写入数据矢量值）
    inline void restoreDirPickState(mDirectionSelectorWidget* selector, const DirectionPickState& state,
        const QVector3D& fallbackDir)
    {
        if (!selector)
            return;
        //记录恢复前的激活归属：setDirectionMode 会经内部 onModeChanged 激活拾取控件，
        //而本函数在 updateUIFromData（点拾取/下拉框信号链内高频触发）中被调用，
        //若放任恢复路径抢激活，会把用户正在使用的拾取控件顶掉导致无法连续拾取。
        //进入编辑时的会话激活由 restorePickSessionsOnEntry 延迟统一处理。
        const bool wasStartActive = selector->startPickController() && selector->startPickController()->isPickActive();
        const bool wasEndActive = selector->endPickController() && selector->endPickController()->isPickActive();
        const bool wasObjectActive = selector->objectPickController() && selector->objectPickController()->isPickActive();

        const bool blocked = selector->blockSignals(true);
        if (state.mode > 0) {
            const auto mode = static_cast<mDirectionSelectorWidget::DirectionMode>(state.mode);
            selector->setDirectionMode(mode);
            selector->setReversed(state.reversed);
            if (mode == mDirectionSelectorWidget::CustomCoordinate
                && state.startPoint.isValid() && !state.startPoint.isNull()
                && state.endPoint.isValid() && !state.endPoint.isNull())
            {
                selector->setCustomCoordinatePoints(
                    state.startPoint.value<QVector3D>(), state.endPoint.value<QVector3D>());
            }
            else if (mode == mDirectionSelectorWidget::SelectObject) {
                PickWidgetData data;
                if (state.selectedObject.second.result_id > 0)
                    data.pickedData[state.selectedObject.first].push_back(state.selectedObject.second);
                if (selector->objectPickController())
                    selector->objectPickController()->displayData(data);
            }
            else if (mode == mDirectionSelectorWidget::DirectInput && !state.directInputDir.isNull()) {
                selector->setDirection(state.directInputDir);
            }
        }
        else {
            //无状态记录（新建对象/历史数据）：清掉继承来的旧拾取会话回"向量"
            selector->setDirectionMode(mDirectionSelectorWidget::DirectInput);
            selector->setDirection(fallbackDir);
        }
        // 统一清空未使用的拾取控制器数据，防止上一个对象的拾取残留在控件内
        // （新建对象切"选择对象"时残留面会被当作新拾取错误地高亮并写入新对象）
        const auto finalMode = selector->directionMode();
        if (finalMode != mDirectionSelectorWidget::SelectObject) {
            if (auto* c = selector->objectPickController()) c->displayData(PickWidgetData());
        }
        if (finalMode != mDirectionSelectorWidget::CustomCoordinate) {
            if (auto* c = selector->startPickController()) c->displayData(PickWidgetData());
            if (auto* c = selector->endPickController()) c->displayData(PickWidgetData());
        }
        //还原激活归属：恢复过程若意外激活了原本未激活的拾取控件（onModeChanged 副作用），
        //立即失活归还（保留临时高亮），确保反显不干扰用户当前的拾取对象
        if (!wasStartActive && selector->startPickController() && selector->startPickController()->isPickActive())
            selector->startPickController()->setPickActive(false);
        if (!wasEndActive && selector->endPickController() && selector->endPickController()->isPickActive())
            selector->endPickController()->setPickActive(false);
        if (!wasObjectActive && selector->objectPickController() && selector->objectPickController()->isPickActive())
            selector->objectPickController()->setPickActive(false);
        selector->blockSignals(blocked);
    }

    /// 进入编辑时恢复拾取会话的可视状态（在 activateFirstVisiblePointPicker 之后调用）：
    /// - 方向控件处于"选择对象"模式且持有拾取数据：重新激活其拾取控件——
    ///   进面板即可继续拾取编辑（全局互斥下最后激活者成为当前拾取控件，
    ///   被顶下的控件按失活态保留临时高亮）；
    /// - 未被激活但持有拾取数据的点控件：按失活态重绘临时高亮，呈现已有拾取。
    inline void restorePickSessionsOnEntry(const QList<mPointPickerWidget*>& pickers,
        const QList<mDirectionSelectorWidget*>& selectors = {})
    {
        for (auto* selector : selectors)
        {
            if (!selector || !selector->isVisible() || !selector->isEnabled())
                continue;
            auto* objectController = selector->objectPickController();
            if (!objectController)
                continue;
            if (selector->directionMode() != mDirectionSelectorWidget::SelectObject)
                continue;
            if (objectController->getAllData().isEmpty())
                continue;
            objectController->setPickActive(true);
        }
        for (auto* picker : pickers)
        {
            installSafePointPickerCalculator(picker);
            if (!picker || !picker->pickController())
                continue;
            if (picker->pickController()->isPickActive())
                continue;
            if (picker->pickController()->getAllData().isEmpty())
                continue;
            //同数据反显并按激活态重绘高亮（失活态即临时高亮）
            picker->setPickData(picker->pickData());
        }
    }

    /// 统一激活管理（参照 mCoordinatePanel::activateFirstVisiblePicker）：
    /// - 失活所有不可见/不可用的点拾取控件（避免隐藏控件占用拾取状态）；
    /// - 按顺序激活第一个可见且可用的点拾取控件（控件内部全局互斥，激活新的自动失活其他）；
    /// - 方向控件不可见/不可用时同步失活其内部拾取（激活由方向控件按模式自管理，此处只兜底）。
    /// 注意：仅在进入编辑/类型或页面切换等可见性变化处调用，
    /// 不要放进 updateUIFromData 这类拾取信号会反复进入的函数，避免顶掉用户正在使用的方向拾取。
    inline void activateFirstVisiblePointPicker(const QList<mPointPickerWidget*>& pickers,
        const QList<mDirectionSelectorWidget*>& selectors = {})
    {
        for (auto* picker : pickers)
        {
            installSafePointPickerCalculator(picker);
            if (!picker || !picker->pickController())
                continue;
            if (!picker->isVisible() || !picker->isEnabled())
            {
                picker->pickController()->setPickActive(false);
                picker->clearAllHighlight();
            }
        }

        for (auto* selector : selectors)
        {
            if (!selector || (selector->isVisible() && selector->isEnabled()))
                continue;
            const QList<mPickWidgetController*> controllers = {
                selector->startPickController(), selector->endPickController(), selector->objectPickController() };
            for (auto* controller : controllers)
            {
                if (controller)
                {
                    controller->setPickActive(false);
                    controller->clearAllHighlight();
                }
            }
        }

        for (auto* picker : pickers)
        {
            if (!picker || !picker->pickController())
                continue;
            if (picker->isVisible() && picker->isEnabled())
            {
                picker->pickController()->setPickActive(true);
                break;
            }
        }
    }
}
