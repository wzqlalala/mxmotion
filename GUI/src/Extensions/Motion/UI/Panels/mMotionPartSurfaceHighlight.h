#pragma once
#pragma execution_character_set("utf-8")

#include "mxr/view/CCSMRendWidget.h"
#include "mxr/view/HighlightController.h"
#include "mxr/view/mPreGeoHighLightRender.h"
#include "mxr/view/mPreMeshFaceHighlightRender.h"
#include "mxr/view/CCSMMeshHighLightRender.h"
#include "mxr/data/SelectDataStruct.h"

#include "mMeshData.h"
#include <mGeoPartManager.h>

#include <QColor>
#include <algorithm>
#include <set>
#include <string>
#include <vector>

namespace MxMotionExt
{
    namespace detail
    {
        inline void collectPartSurfacePrimitives(
            mxr::CCSMRendWidget* widget,
            const std::vector<int>& partIds,
            std::vector<int>& outFaceIds,
            std::vector<int>& outFallbackEdgeIds,
            std::vector<mxr::MeshSelectInfoData>& outMeshElemInfos,
            std::vector<mxr::MeshSelectInfoData>& outFallbackMeshParts)
        {
            outFaceIds.clear();
            outFallbackEdgeIds.clear();
            outMeshElemInfos.clear();
            outFallbackMeshParts.clear();
            if (!widget || partIds.empty())
                return;

            auto modeldata = widget->getModelData();
            auto* partMgr = modeldata.getGeoPartMgr();
            auto* meshData = mxr::refData<mMeshData>(modeldata._meshData);

            outFaceIds.reserve(partIds.size() * 16);
            for (int partId : partIds)
            {
                if (partId < 0)
                    continue;

                bool hasGeoSurface = false;
                if (partMgr)
                {
                    if (const GeoNeutralData::GN_Part* part = partMgr->getPartPtrById(partId))
                    {
                        const auto& disc = part->getGeoDiscreteData();
                        for (const auto& kv : disc.facePoints)
                        {
                            if (kv.first > 0 && !kv.second.empty())
                            {
                                outFaceIds.push_back(kv.first);
                                hasGeoSurface = true;
                            }
                        }
                        for (const auto& kv : disc.isolatedFaces)
                        {
                            if (kv.first > 0 && !kv.second.empty())
                            {
                                outFaceIds.push_back(kv.first);
                                hasGeoSurface = true;
                            }
                        }
                    }
                }

                bool hasMeshSurface = false;
                if (!hasGeoSurface && meshData)
                {
                    const QString partName = meshData->getPartNameByPartId(partId);
                    if (!partName.isEmpty() && meshData->havePart(partName))
                    {
                        const std::set<int> elemIds = meshData->getAllShowMeshElementIDs({ partName });
                        if (!elemIds.empty())
                        {
                            outMeshElemInfos.reserve(outMeshElemInfos.size() + elemIds.size());
                            for (int elemId : elemIds)
                            {
                                mxr::MeshSelectInfoData info;
                                info.part_id = partId;
                                info.data_id.element_id = elemId;
                                outMeshElemInfos.push_back(info);
                            }
                            hasMeshSurface = true;
                        }
                        else
                        {
                            mxr::MeshSelectInfoData info;
                            info.part_id = partId;
                            outFallbackMeshParts.push_back(info);
                            hasMeshSurface = true;
                        }
                    }
                }

                if (!hasGeoSurface && !hasMeshSurface && partMgr)
                {
                    if (const GeoNeutralData::GN_Part* part = partMgr->getPartPtrById(partId))
                    {
                        const auto& disc = part->getGeoDiscreteData();
                        for (const auto& kv : disc.edgePoints)
                        {
                            if (kv.first > 0 && !kv.second.empty())
                                outFallbackEdgeIds.push_back(kv.first);
                        }
                    }
                }
            }

            if (outFaceIds.size() > 1)
            {
                std::sort(outFaceIds.begin(), outFaceIds.end());
                outFaceIds.erase(std::unique(outFaceIds.begin(), outFaceIds.end()), outFaceIds.end());
            }
            if (outFallbackEdgeIds.size() > 1)
            {
                std::sort(outFallbackEdgeIds.begin(), outFallbackEdgeIds.end());
                outFallbackEdgeIds.erase(std::unique(outFallbackEdgeIds.begin(), outFallbackEdgeIds.end()), outFallbackEdgeIds.end());
            }
        }
    } // namespace detail

    /// 保留 SelectionDataContainer 中的 GeoPart/MeshPart 选择集供视口部件拾取（左键增/右键减/框选）使用，
    /// 仅清空 HighlightController 默认绘制的 PartAABB 线框包围盒渲染缓存。
    inline void suppressDefaultPartBoxHighlight(mxr::CCSMRendWidget* widget)
    {
        if (!widget)
            return;
        if (auto* hc = widget->getHighlightController())
        {
            mxr::mGeoSelectData emptyGeo;
            for (mxr::SelectionInfoType t : {
                     mxr::SelectionInfoType::GeoPoint,
                     mxr::SelectionInfoType::GeoEdge,
                     mxr::SelectionInfoType::GeoFace,
                     mxr::SelectionInfoType::GeoSolid,
                     mxr::SelectionInfoType::GeoPart })
            {
                emptyGeo.UpdatePickData(mxr::SelectionOperate::CLEAR, t, {});
            }
            hc->updateHighlightGeoModel(&emptyGeo);
            hc->clearHighlightGeoModel();

            mxr::MeshSelectMemoryData emptyMesh;
            for (mxr::SelectionInfoType t : {
                     mxr::SelectionInfoType::MeshNode,
                     mxr::SelectionInfoType::MeshElement,
                     mxr::SelectionInfoType::MeshFace,
                     mxr::SelectionInfoType::MeshLine,
                     mxr::SelectionInfoType::MeshPart })
            {
                emptyMesh.UpdateSelectDataByType(mxr::SelectionOperate::CLEAR, t, {});
            }
            hc->updateHighlightMeshData(&emptyMesh);
            hc->clearHighlightMesh();
        }
    }

    /// 直接走引擎原生拾取高亮通道（HighlightController::updateHighlightGeoModel / updateHighlightMeshData）
    /// 将给定部件集合渲染为面高亮：
    /// 1) 颜色、三维光照、边线透出与正常的面/实体拾取高亮 100% 一致；
    /// 2) 直接覆盖 HighlightController 主高亮缓冲，彻底消除默认 PartAABB 线框包围盒；
    /// 3) 不改动 SelectionDataContainer，视口左键点选/框选增件、右键减件仍按整部件工作。
    inline void renderNativePickedPartSurfaces(
        mxr::CCSMRendWidget* widget,
        const std::vector<int>& partIds)
    {
        if (!widget)
            return;
        auto* hc = widget->getHighlightController();
        if (!hc)
            return;

        if (partIds.empty())
        {
            suppressDefaultPartBoxHighlight(widget);
            return;
        }

        std::vector<int> faceIds;
        std::vector<int> fallbackEdgeIds;
        std::vector<mxr::MeshSelectInfoData> meshElemInfos;
        std::vector<mxr::MeshSelectInfoData> fallbackMeshParts;
        detail::collectPartSurfacePrimitives(
            widget, partIds, faceIds, fallbackEdgeIds, meshElemInfos, fallbackMeshParts);

        mxr::mGeoSelectData nativeGeoData;
        if (!faceIds.empty())
        {
            nativeGeoData.UpdatePickData(
                mxr::SelectionOperate::ADD,
                mxr::SelectionInfoType::GeoFace,
                faceIds);
        }
        if (!fallbackEdgeIds.empty())
        {
            nativeGeoData.UpdatePickData(
                mxr::SelectionOperate::ADD,
                mxr::SelectionInfoType::GeoEdge,
                fallbackEdgeIds);
        }
        hc->updateHighlightGeoModel(&nativeGeoData);
        if (faceIds.empty() && fallbackEdgeIds.empty())
            hc->clearHighlightGeoModel();

        mxr::MeshSelectMemoryData nativeMeshData;
        if (!meshElemInfos.empty())
        {
            nativeMeshData.UpdateSelectDataByType(
                mxr::SelectionOperate::ADD,
                mxr::SelectionInfoType::MeshElement,
                meshElemInfos);
            hc->updateHighlightMeshData(&nativeMeshData);
        }
        else if (!fallbackMeshParts.empty())
        {
            nativeMeshData.UpdateSelectDataByType(
                mxr::SelectionOperate::ADD,
                mxr::SelectionInfoType::MeshPart,
                fallbackMeshParts);
            hc->updateHighlightMeshData(&nativeMeshData, mxr::HighStyle::PartALLFeatures);
        }
        else
        {
            hc->updateHighlightMeshData(&nativeMeshData);
            hc->clearHighlightMesh();
        }
    }

    inline void clearPartSurfaceHighlightLayer(mxr::CCSMRendWidget* widget, const std::string& layerKey)
    {
        if (!widget)
            return;
        if (auto* hc = widget->getHighlightController())
        {
            hc->deleteExtraPreGeoHighLightRender({ layerKey });
            hc->deleteExtraPreMeshFaceHighLightRender({ layerKey });
            hc->deleteExtraPreMeshHighLightRender({ layerKey });
        }
    }

    /// 在独立额外高亮层绘制部件面高亮（用于列表中选中项的异色高亮，或质心拾取激活期间的挂起背景层）。
    /// 对齐 mPickWidgetHighlightService：不启用纯色遮罩覆盖（setHighLightCover），保留原生三维明暗着色与边线质感。
    inline void renderPartSurfaceHighlightLayer(
        mxr::CCSMRendWidget* widget,
        const std::string& layerKey,
        const std::vector<int>& partIds,
        const QColor& color,
        float depthBias = -2.0f)
    {
        if (!widget)
            return;
        if (partIds.empty())
        {
            clearPartSurfaceHighlightLayer(widget, layerKey);
            return;
        }
        auto* hc = widget->getHighlightController();
        if (!hc)
            return;

        std::vector<int> faceIds;
        std::vector<int> fallbackEdgeIds;
        std::vector<mxr::MeshSelectInfoData> meshElemInfos;
        std::vector<mxr::MeshSelectInfoData> fallbackMeshParts;
        detail::collectPartSurfacePrimitives(
            widget, partIds, faceIds, fallbackEdgeIds, meshElemInfos, fallbackMeshParts);

        if (!faceIds.empty() || !fallbackEdgeIds.empty())
        {
            if (auto* geoRender = hc->getExtraPreGeoHighLightRender(layerKey, true, depthBias))
            {
                geoRender->setHighLightColor(color.red(), color.green(), color.blue());
                mxr::mGeoSelectData geoData;
                if (!faceIds.empty())
                {
                    geoData.UpdatePickData(
                        mxr::SelectionOperate::ADD,
                        mxr::SelectionInfoType::GeoFace,
                        faceIds);
                }
                if (!fallbackEdgeIds.empty())
                {
                    geoData.UpdatePickData(
                        mxr::SelectionOperate::ADD,
                        mxr::SelectionInfoType::GeoEdge,
                        fallbackEdgeIds);
                }
                geoRender->updateHighLightRender(&geoData);
            }
        }
        else
        {
            hc->deleteExtraPreGeoHighLightRender({ layerKey });
        }

        if (!meshElemInfos.empty())
        {
            if (auto* meshFaceRender = hc->getExtraPreMeshFaceHighLightRender(layerKey, true, depthBias))
            {
                meshFaceRender->setColor(color.red(), color.green(), color.blue());
                mxr::PreMeshFaceHighlightData meshFaceData;
                meshFaceData.meshIDs = std::move(meshElemInfos);
                meshFaceRender->updateHighLightRender(meshFaceData);
            }
        }
        else
        {
            hc->deleteExtraPreMeshFaceHighLightRender({ layerKey });
        }

        if (!fallbackMeshParts.empty())
        {
            if (auto* meshLineRender = hc->getExtraPreMeshHighLightRender(layerKey, true, depthBias))
            {
                meshLineRender->setHighLightColor(color.red(), color.green(), color.blue());
                mxr::MeshSelectMemoryData meshSel;
                meshSel.UpdateSelectDataByType(
                    mxr::SelectionOperate::ADD,
                    mxr::SelectionInfoType::MeshPart,
                    fallbackMeshParts);
                meshLineRender->updateHighLightRender(&meshSel, mxr::HighStyle::PartALLFeatures);
            }
        }
        else
        {
            hc->deleteExtraPreMeshHighLightRender({ layerKey });
        }
    }
}
