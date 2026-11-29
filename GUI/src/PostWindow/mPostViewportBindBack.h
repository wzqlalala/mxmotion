#pragma once
#pragma execution_character_set("utf-8")

//后处理视口激活绑回判据（mPostTreeView::slot_viewportActivated 派生视口绑回分支的
//唯一口径）：纯函数，仅依赖 Qt 容器与条目枚举，无窗口/单例依赖，供无头回归
//（tests/PostWindow/tst_mPostViewportBindBack.cpp）。
//
//绑回语义：激活的视口在树上没有可反查的节点时，按视口名反查到的条目类型里若有
//"挂在这个视口上的派生结果"，就打开它的参数面板并切到对应菜单页。只有存量会话的
//派生视口符合——其条目登记在派生视口自身名下。下面两类按名命中也不代表激活的是
//它们的视口，不绑回：
//  · 视口绑定类（曲线/报告/路径，2026-11-04 起）：条目 viewName 就是云图视口自身名
//    （数据键=激活云图视口名），且没有独立视口（Post2D 视口在激活槽开头已早退）；
//  · 裸初始视口（导入即建、无云图节点承载）：它就是云图视口本体，不是派生视口。
//违反时的症状：视图页双击云图视口后菜单栏跳"分析报告"、参数栏换成报告面板。

#include "mPostItemInfo.h"   //PostData::ItemType

#include <QString>
#include <QVector>

namespace PostWindow
{
    namespace mViewportBindBack
    {
        //绑回目标；menuName 为空表示不绑回
        struct Target
        {
            PostData::ItemType type = PostData::CloudItem;
            QString menuName;
        };

        //条目类型 → 绑回菜单页名；不参与绑回的类型（云图、视口绑定类、注释标记等）
        //返回空串
        inline QString menuNameOfType(PostData::ItemType type)
        {
            switch (type)
            {
            case PostData::AnimationItem:       return QStringLiteral("动画");
            case PostData::LinearItem:          return QStringLiteral("线性叠加");
            case PostData::ScalarOperationItem: return QStringLiteral("标量运算");
            case PostData::SectionItem:         return QStringLiteral("切面图");
            case PostData::IsosurfaceItem:      return QStringLiteral("等值面图");
            case PostData::VectorItem:          return QStringLiteral("矢量图");
            case PostData::StreamLineItem:      return QStringLiteral("流线图");
            case PostData::SetItem:             return QStringLiteral("后处理-集合");
            default:                            return QString();
            }
        }

        //激活视口的绑回目标：bareInitialViewport 为真（裸初始视口）恒不绑回；否则按
        //hitTypes（findItemTypesByViewName 的反查顺序）取首个参与绑回的条目类型
        inline Target resolve(bool bareInitialViewport, const QVector<PostData::ItemType>& hitTypes)
        {
            if (bareInitialViewport)
            {
                return Target{};
            }
            for (PostData::ItemType type : hitTypes)
            {
                const QString menuName = menuNameOfType(type);
                if (!menuName.isEmpty())
                {
                    return Target{ type, menuName };
                }
            }
            return Target{};
        }
    }
}
