#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"

#include <QString>
#include <QVector>
#include <QMap>
#include <QVector3D>

namespace MechMainWindow
{
    /**
     * @brief 多体载荷 → 隐式静力工况生成器（无 UI 内核）
     * @details
     * 输入各铰点参考坐标、六分量载荷和承载面。先验证全部承载节点，
     * 再为每个铰点建立一个分布耦合。各工况对同一参考点施加力、力矩。
     * 供多体载荷导入面板（JSON 流程）与载荷导出面板（免导入直生成）共用。
     *
     * 输入载荷必须是分析体初始姿态系（bodyInitial）下的最终值——导出侧已完成
     * R(t)^T 反变换与端别符号处理；本内核在固定几何模型上按全局系直接施加。
     * 生成依赖隐式网格已剖分（几何面需有节点/单元），否则报错返回。
     */
    class MX_EXT_MOTION_EXPORT mMotionLoadCaseGenerator
    {
    public:
        /// 参与生成的运动副元数据（内核只用 id/name/actionPoint）
        struct GenJoint {
            int jointId = -1;
            QString name;
            QVector3D actionPoint;   ///< 副初始原点（固定模型上的世界坐标）
        };
        /// 一条载荷：某副在某工况下的力/力矩矢量（分析体初始姿态系最终值）
        struct GenLoad {
            int jointId = -1;
            QVector3D force;
            QVector3D torque;
        };
        /// 一个工况：特征时刻 + 该时刻的载荷集合
        struct GenCase {
            QString name;             ///< 导出侧工况名（LC_i，仅溯源用，不用于命名隐式工况）
            double timeSeconds = 0.0;
            QVector<GenLoad> loads;
        };

        /**
         * 执行生成（面绑定与网格前置校验，通过后才创建任何对象，不留半成品）
         * @param joints        参与生成的运动副
         * @param cases         工况列表（载荷为最终值）
         * @param faceBindings  jointId -> 用户拾取的几何面 id 集合（必须每副非空）
         * @param error         失败原因
         * @param nCases/nLoads/nRbe3 生成统计出参（可传 nullptr）
         */
        static bool generate(const QVector<GenJoint>& joints,
                             const QVector<GenCase>& cases,
                             const QMap<int, QVector<int>>& faceBindings,
                             QString& error,
                             int* nCases = nullptr,
                             int* nLoads = nullptr,
                             int* nRbe3 = nullptr);

        /// 已有网格节点编号时直接建立分布耦合。每组至少需三个不共线的节点。
        static bool generateForNodes(const QVector<GenJoint>& joints,const QVector<GenCase>& cases,
                                     const QMap<int,QVector<int>>& nodeIds,QString& error,
                                     int* nCases=nullptr,int* nLoads=nullptr,int* nRbe3=nullptr);

    private:
        mMotionLoadCaseGenerator() = delete;
    };
}
