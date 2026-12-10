#include "NativeReducedAutoFlex.h"

#include <QJsonObject>
#include <stdexcept>

namespace MotionOcc
{
    // 新一代全内存模态缩减桥接：
    // 旧架构在 Independent 多接口模式下需落盘临时 .mx 并拉起外部进程 MxSim.exe 生成 .mnf；
    // 新架构直接交由 NativeMotionFlex.cpp 内置的 MotionEngine_modal::FlexBodyBuilder 在内存中完成
    // 固定界面 Craig-Bampton 主模态 + 静力残余矢量增广缩减，零子进程、零磁盘临时文件开销。

    QJsonObject autoFlexJointBindings(const NativeFlexGeometry& flex, const std::vector<int>& masterIds)
    {
        QJsonObject bindings;
        const std::size_t n = std::min(masterIds.size(), flex.interfaceJointGroups.size());
        for (std::size_t i = 0; i < n; ++i)
        {
            for (const int jointId : flex.interfaceJointGroups[i])
                bindings.insert(QString::number(jointId), masterIds[i]);
        }
        return bindings;
    }

    bool usesIndependentReduction(const NativeFlexGeometry& /*flex*/)
    {
        // 统一走内存级 MotionEngine_modal 模态缩减管线，无需外部进程桥接
        return false;
    }

    bool prepareReducedAutoFlexInput(const NativeMotionInput& /*source*/,
                                     NativeMotionInput& /*prepared*/,
                                     const SolverCallbacks& /*callbacks*/)
    {
        return true;
    }
}
