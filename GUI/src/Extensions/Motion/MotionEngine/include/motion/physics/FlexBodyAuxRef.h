#pragma once
#include "motion/physics/BodyAuxRef.h"
#include "motion/solver/VariablesGeneric.h"
#include "motion/solver/KblockGeneric.h"
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace motion {
struct FlexMatrix {
    std::string name;
    Eigen::Matrix<double, Eigen::Dynamic, Eigen::Dynamic> data;
};

class MotionApi MotionFlexBodyAuxRef : public MotionBodyAuxRef 
{
public:
    MotionFlexBodyAuxRef(
        collision::MotionCollisionSystemType collision_type = collision::MotionCollisionSystemType::BULLET);
    MotionFlexBodyAuxRef(std::shared_ptr<collision::MotionCollisionModel> new_coll_model);
    ~MotionFlexBodyAuxRef();

    void set_matrix(const std::string& ID, const FlexMatrix& mat);
    // 统一控制计算时读取 INVAR5、INVAR9 的完整值或零矩阵，完整数据始终存储在 matrix 中。
    void SetQuadraticInvariantsEnabled(bool enabled);
    // 模态阶数改变时，将模态幅值、速度和加速度重新初始化为零。
    void setLevel(int level);
    int GetDOC_q() override { return mode_level; }
    int GetDOF() override { return 7 + mode_level; }
    int GetDOF_w() override { return 6 + mode_level; }

    // 收集整体刚体状态，并在其后追加模态幅值和模态速度。
    void IntStateGather(const unsigned int off_x, MotionState& x,
                        const unsigned int off_v, MotionStateDelta& v, double& T) override;

    // 从系统状态向量读取整体运动、模态幅值和模态速度，再统一更新。
    void IntStateScatter(const unsigned int off_x, const MotionState& x,
                         const unsigned int off_v, const MotionStateDelta& v,
                         const double T, bool full_update) override;

    // 整体运动采用基类的四元数增量，模态幅值按 q_new = q + Dq 更新。
    void IntStateIncrement(const unsigned int off_x, MotionState& x_new, const MotionState& x,
                           const unsigned int off_v, const MotionStateDelta& Dv) override;
    void IntStateGetIncrement(const unsigned int off_x, const MotionState& x_new, const MotionState& x,
                              const unsigned int off_v, MotionStateDelta& Dv) override;

    // 载荷数值雅可比的局部状态采用整体运动的 7/6 维布局。
    void LoadableStateIncrement(const unsigned int off_x, MotionState& x_new, const MotionState& x,
                                const unsigned int off_v, const MotionStateDelta& Dv) override;

    // 装配整体运动及模态广义力，模态分量从 off + 6 开始。
    void IntLoadResidual_F(const unsigned int off, MotionVectorDynamic<>& R, const double c) override;

    // w 使用整体平移、COG 局部旋转、模态三段布局，装配完整 M(q)w。
    void IntLoadResidual_Mv(const unsigned int off, MotionVectorDynamic<>& R,
                            const MotionVectorDynamic<>& w, const double c) override;
    void IntStateGatherAcceleration(const unsigned int off_a, MotionStateDelta& a) override;
    void IntStateScatterAcceleration(const unsigned int off_a, const MotionStateDelta& a) override;

    // 整体变量与独立模态变量共同进入描述器，耦合质量通过 Kblock 装配。
    void IntToDescriptor(const unsigned int off_v, const MotionStateDelta& v,
                          const MotionVectorDynamic<>& R, const unsigned int off_L,
                          const MotionVectorDynamic<>& L, const MotionVectorDynamic<>& Qc) override;
    void IntFromDescriptor(const unsigned int off_v, MotionStateDelta& v,
                            const unsigned int off_L, MotionVectorDynamic<>& L) override;
    void InjectVariables(MotionSystemDescriptor& descriptor) override;
    void InjectKRMmatrices(MotionSystemDescriptor& descriptor) override;
    void KRMmatricesLoad(double Kfactor, double Rfactor, double Mfactor) override;
    void VariablesFbReset() override;
    void VariablesFbLoadForces(double factor = 1) override;
    void VariablesFbIncrementMq() override;
    void VariablesQbLoadSpeed() override;
    void VariablesQbSetSpeed(double step = 0) override;
    void VariablesQbIncrementPosition(double step) override;

    // CRATIO 为各阶阻尼比；未指定时按 Adams 的频率分段默认值计算。
    void SetModalDampingRatio(double ratio);
    // 弹性坐标的瑞利阻尼 C = alpha*M + beta*K，系数分别使用模型时间的倒数和模型时间。
    void SetModalRayleighDamping(double alpha, double beta);
    // time_unit_seconds 表示一个模型时间单位对应的秒数，默认阻尼阈值按 Hz 判断。
    void UseAdamsDefaultModalDamping(double time_unit_seconds = 1.0);

    // 将集中力或力矩绑定到柔性 marker，作用点随 marker 更新。
    void BindModalForce(const std::shared_ptr<MotionForce>& force,
                        const std::shared_ptr<MotionMarker>& marker);
    // 力和纯力矩以全局坐标表达，均作用于 marker 原点。
    void AddModalMarkerForceResidual(const MotionMarker* marker, const MotionVector<>& force_abs,
                                     const MotionVector<>& torque_abs, MotionVectorDynamic<>& R,
                                     double c, unsigned int rigid_off) const;

    // 模态幅值是模态基底上的标量，不是运动坐标架。
    // 由求解器或调用方传入当前试算状态；Update 只恢复运动学，不进行时间积分。
    void SetModalState(const Eigen::VectorXd& q, const Eigen::VectorXd& q_dt,
                       const Eigen::VectorXd& q_dtdt);
    const Eigen::VectorXd& GetModalAmplitudes() const { return modal_q; }
    const Eigen::VectorXd& GetModalVelocities() const { return modal_q_dt; }
    const Eigen::VectorXd& GetModalAccelerations() const { return modal_q_dtdt; }

    // Update 更新节点结果。节点顺序与 SELNOD 一致；每个节点占据
    // 已解码 T_MODE/R_MODE 矩阵的连续 m 列，矩阵尺寸为 3 ×（节点数 × 模态数）。
    const MotionFrameMoving<>& GetNodeFrameRef(int node_id) const;
    const MotionFrameMoving<>& GetNodeFrameAbs(int node_id) const;
    // 在未变形状态绑定 marker，并保留其初始节点偏置和坐标轴方向。
    void BindModalMarker(int node_id, const std::shared_ptr<MotionMarker>& marker);
    MotionVariablesGeneric& ModalVariables() { return modal_variables; }
    // 返回 marker 全局位置及无穷小转角对模态幅值的导数；未绑定时返回 false 和 3×0 矩阵。
    bool GetModalMarkerJacobian(const MotionMarker* marker, Eigen::MatrixXd& position_abs,
                                Eigen::MatrixXd& rotation_abs) const;
    void Update(bool update_assets = true) override;

private:
    // 接触计算的临时状态采用整体运动的 7/6 维布局。
    void ContactableIncrementState(const MotionState& x, const MotionStateDelta& dw,
                                    MotionState& x_new) override;

    struct ModalNode {
        MotionVector<> rest_position;
        Eigen::MatrixXd translation_modes;
        Eigen::MatrixXd rotation_modes;
        MotionFrameMoving<> frame_ref; //节点局部坐标系相对于柔性体REF坐标系的当前姿态
        MotionFrameMoving<> frame_abs;
    };
    struct ModalMarker {
        int node_id;
        std::weak_ptr<MotionMarker> marker;
        MotionFrameMoving<> marker_to_node;
        //GetPos()从节点原点指向marker原点的向量，以节点坐标系表示
        //GetRot()marker坐标系相对于节点坐标系的姿态四元素
        //GetA()将marker坐标份量转换到节点坐标系的旋转矩阵
    };
    struct ModalForce {
        std::weak_ptr<MotionForce> force;
        std::weak_ptr<MotionMarker> marker;
    };
    Eigen::MatrixXd ReadModalMatrix(const std::string& name, Eigen::Index rows,
                                     Eigen::Index cols, bool required) const;
    // 质量和速度惯性项共用当前 REF 系惯性数据，保证坐标变换与模态导数一致。
    struct ModalInertiaData {
        Eigen::MatrixXd reference_mass;      //质量矩阵
        Eigen::MatrixXd velocity_transform;  //COG->REF的转换矩阵-用于质量矩阵转换
        Eigen::Matrix3d reference_to_abs;    //REF->ABS的转换矩阵 3*3，坐标系转换
        Eigen::Vector3d first_moment;        //变形后的一阶质量矩
        Eigen::MatrixXd translation;         //P ：平移-模态质量积分
        std::vector<Eigen::Matrix3d> inertia_derivatives;  //J对qj的偏导
        std::vector<Eigen::MatrixXd> rotation_derivatives; //H对qj的偏导
    };
    //计算REF坐标系下的质量矩阵，并计算速度由COG->REF的转换矩阵
    ModalInertiaData BuildModalInertia() const;
    //计算COG坐标系下的质量矩阵
    Eigen::MatrixXd BuildModalMassMatrix();
    void UpdateModalSolverMass(const Eigen::MatrixXd& mass);
    
    void BuildModalNodes();
    //刚度矩阵和阻尼矩阵计算
    void BuildModalForceMatrices();
    Eigen::VectorXd ProjectModalMarkerForce(const MotionMarker* marker, const MotionVector<>& force_abs,
                                            const MotionVector<>& torque_abs) const;
    void UpdateModalMarkerLocal(const ModalMarker& binding);


    MotionVariablesGeneric modal_variables{0};
    MotionKblockGeneric modal_mass_block;
    std::map<std::string, FlexMatrix> matrix;
    // 统一控制 INVAR5、INVAR9，ADM 第 5、9 项同时为 T 时启用。
    bool use_quadratic_invariants = true;
    int mode_level = 0;
    Eigen::VectorXd modal_q;        // 模态幅值，长度为 mode_level
    Eigen::VectorXd modal_q_dt;     // 模态幅值对时间的一阶导数
    Eigen::VectorXd modal_q_dtdt;   // 模态幅值对时间的二阶导数
    bool modal_nodes_dirty = true;
    std::map<int, ModalNode> modal_nodes;
    std::vector<ModalMarker> modal_markers;
    std::vector<ModalForce> modal_forces;
    bool modal_force_matrices_dirty = true;
    bool use_adams_default_damping = true;
    double modal_damping_ratio = 0.0;       //阻尼比
    double modal_time_unit_seconds = 1.0;  // 一个模型时间单位对应的秒数
    Eigen::MatrixXd modal_stiffness;        //模态刚度矩阵
    Eigen::MatrixXd modal_damping;          //模态阻尼矩阵
};
}  // 命名空间 motion
