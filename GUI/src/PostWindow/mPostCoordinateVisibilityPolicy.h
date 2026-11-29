#pragma once
#pragma execution_character_set("utf-8")

//后处理坐标系显隐的共享口径（树菜单/树勾选/hub 状态仓三处共用的纯函数）：
//仅依赖 Qt 容器与 mPostTreeModel.h 的 phyID 常量，无窗口/渲染依赖，供无头回归
//（tests/PostWindow/tst_mPostCoordinateVisibilityPolicy.cpp）。
//
//语义（2026-11-26 用户定案，参考部件显隐）：
//· 三轴符号显隐=显隐态驱动（显示=常显），选中节点不再自动显隐符号；定义点标记
//  保持选中驱动（mPostCoordinatePoints/面板现有口径，不在此列）；
//· 默认态：全局坐标系显（基础参照，对齐前处理观感）、文件坐标系隐（结果文件带来
//  的求解器坐标系数量不定，按需显）、用户坐标系显（新建默认）；
//· 覆盖值会话级存 mPostInfoHub（不持久化），"无覆盖值"回落本口径默认；
//· 三轴符号键空间 coordinate_<id> 三类共用（全局 -1 / 文件系 ≤-1001 / 用户系 ≥1，
//  编号区间互不重叠）。

#include <QString>
#include <QList>
#include <QSet>
#include "mPostTreeModel.h"   // PostGlobalCoordinatePhyID / isFileCoordinatePhyId

namespace PostWindow
{
    namespace mCoordinateVisibilityPolicy
    {
        //三轴符号键（与面板 symbolKeyOf、树全局符号同键空间；point 标记键是其延伸）
        inline QString coordinateSymbolKey(int phyId)
        {
            return QString("coordinate_%1").arg(phyId);
        }

        //无覆盖值时的默认显隐：文件坐标系隐，其余（全局/用户系）显
        inline bool defaultCoordinateVisible(int phyId)
        {
            return !isFileCoordinatePhyId(phyId);
        }

        //"隐藏其他"的目标集合：全部坐标系去掉选中集合，剩余隐藏（选中集合本身显示）
        inline QList<int> hideOtherCoordinateTargets(const QList<int>& allIds, const QList<int>& selectedIds)
        {
            QSet<int> selected;
            for (int id : selectedIds)
                selected.insert(id);
            QList<int> hide;
            for (int id : allIds)
            {
                if (!selected.contains(id))
                    hide.append(id);
            }
            return hide;
        }
    }
}
