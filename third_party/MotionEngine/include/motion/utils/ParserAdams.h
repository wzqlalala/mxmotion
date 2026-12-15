#ifndef MOTION_PARSER_ADAMS_H
#define MOTION_PARSER_ADAMS_H

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <sstream>
#include <unordered_map>

#include "motion/core/ApiCE.h"
#include "motion/physics/BodyAuxRef.h"
#include "motion/physics/System.h"
#include "motion/physics/FlexBodyAuxRef.h"

#define DEGTORAD (std::acos(-1.) / 180)
enum TokenType
{
    // 基础Token
    MARKER,
    LABEL,
    VALUE,
    COMMA,
    GRAPHICS,
    PAREN_O,
    PAREN_C,
    NEWLINE,
    EQUALS,
    COMMENT,
    NEGATE,
    ADAMS,
    UNITS,
    PART,
    JOINT,
    REQUEST,
    COLON,
    BACKSLASH,
    ACCGRAV,
    OUTPUT,
    END,

    // 一级对象分隔符
    DELIMITER,

    // Motion扩展对象
    MOTION,
    FORCE,
    TORQUE,
    SPRING,

    // 后续扩展
    DAMPER,
    BUSHING,
    CONTACT,
    SCALAR_FORCE,
    SCALAR_TORQUE,
};
// marker点的主轴方向
enum class MarkerAxisType { X_AXIS, Y_AXIS, Z_AXIS };

namespace motion
{

namespace utils
{
	class MotionParserAdams;

	static MotionQuaternion<> Q_from_313_angles(double q1, double q2, double q3)
{
    return MotionQuaternion<>(Q_from_AngZ(q1) * Q_from_AngX(q2) * Q_from_AngZ(q3));
}

static MotionQuaternion<> BuildQuaternionFromDirection(const MotionVector<>& target_dir, MarkerAxisType axis_type)
{
    MotionVector<> target = target_dir;

    if (target.Length() < 1e-12)
        return QUNIT;

    target.Normalize();
    // 基准轴
    MotionVector<> base_axis;
    switch (axis_type) {
        case MarkerAxisType::X_AXIS:
            base_axis = MotionVector<>(1, 0, 0);
            break;
        case MarkerAxisType::Y_AXIS:
            base_axis = MotionVector<>(0, 1, 0);
            break;
        default:
            base_axis = MotionVector<>(0, 0, 1);
            break;
    }

    double dot = base_axis.Dot(target);

    dot = std::max(-1.0, std::min(1.0, dot));

    double angle = std::acos(dot);

    if (angle < 1e-12)
        return QUNIT;

    MotionVector<> rot_axis;

    if (std::abs(angle - MOTION_PI) < 1e-12) 
    {
        switch (axis_type) {
            case MarkerAxisType::X_AXIS:
                rot_axis = MotionVector<>(0, 1, 0);
                break;
            case MarkerAxisType::Y_AXIS:
                rot_axis = MotionVector<>(0, 0, 1);
                break;
            default:
                rot_axis = MotionVector<>(1, 0, 0);
                break;
        }
    }
    else 
    {
        rot_axis = base_axis.Cross(target);

        rot_axis.Normalize();
    }

    MotionQuaternion<> q;

    q.Q_from_AngAxis(angle, rot_axis);

    return q;
}

// 从欧拉角度计算欧拉参数
static MotionQuaternion<> BuildQuaternionFromDirection_modify(const MotionVector<>& target_dir,
                                                              MarkerAxisType axis_type) {
    MotionVector<> target = target_dir;
    double alpha = target.x();  // 欧拉进动角
    double beta = target.y();   // 欧拉章动角
    double gama = target.z();   // 欧拉自转角
    MotionQuaternion<> q;
    q.e0() = cos((alpha + gama) / 2) * cos(beta / 2);  // 欧拉参数lambda0
    q.e1() = cos((alpha - gama) / 2) * sin(beta / 2);  // 欧拉参数lambda1
    q.e2() = sin((alpha - gama) / 2) * sin(beta / 2);  // 欧拉参数lambda2
    q.e3() = sin((alpha + gama) / 2) * cos(beta / 2);  // 欧拉参数lambda3
    return q;
}


static MarkerAxisType DetermineMarkerAxisType(const std::string& marker_id, const MotionSystem& sys)
{
    // 注意：不要根据 motions_map 把平移驱动引用的 marker 改成 X=轴构造——
    // 该 marker 与运动副共用，而所有 Lock 类副（REVOLUTE/PRISMATIC/...）的自由轴
    // 都是 marker 局部 Z：改成 X=轴会把移动副的滑移轴转到横向（实测 axis=(0,-1,0)
    // 时移动副自由轴变成世界 Z、锁死 Y，滑移体被驱动约束矛盾加速打飞）。
    // 马达的 X 轴约定由 ParserAdams 驱动分支里的 MotorFrameX 单独适配。

    for (const auto& joint_pair : sys.joints_map) 
    {
        if (!joint_pair.second)
            continue;

        const auto& joint = *joint_pair.second;

        bool contains = (joint.marker_I == marker_id || joint.marker_J == marker_id);

        if (!contains) 
        {
            continue;
        }

        // 万向节约定：I Marker 的 REULER 是 I 侧十字销（X轴），
        // J Marker 的 REULER 是 J 侧十字销（Y轴）。
        if (joint.type == "HOOKE" || joint.type == "UNIVERSAL")
        {
            if (joint.marker_I == marker_id)
                return MarkerAxisType::X_AXIS;
            if (joint.marker_J == marker_id)
                return MarkerAxisType::Y_AXIS;
        }

        // X轴类
        if (joint.type == "POINTLINE") 
        {
            return MarkerAxisType::X_AXIS;
        }
        return MarkerAxisType::Z_AXIS;
    }
    return MarkerAxisType::Z_AXIS;
}

static MotionQuaternion<> BuildMarkerQuaternion(const std::string& marker_id,
                                            const adams_marker_struct& marker,
                                            const MotionSystem& sys)
{
    if (marker.orientation_type == adams_marker_struct::OrientationType::EULER_313)
        return Q_from_313_angles(marker.rot[0], marker.rot[1], marker.rot[2]);

    MarkerAxisType axis_type = DetermineMarkerAxisType(marker_id, sys);

    MotionVector<> dir(marker.rot[0], marker.rot[1], marker.rot[2]);

    return BuildQuaternionFromDirection(dir, axis_type);
}

// 读取adams Marker的欧拉角度转换为四元数欧拉参数
static MotionQuaternion<> BuildMarkerQuaternion_Modify(const std::string& marker_id,
                                                       const adams_marker_struct& marker,
                                                       const MotionSystem& sys) {
    MarkerAxisType axis_type = DetermineMarkerAxisType(marker_id, sys);

    MotionVector<> dir(marker.rot[0], marker.rot[1], marker.rot[2]);
    return BuildQuaternionFromDirection_modify(dir, axis_type);
}



static MotionQuaternion<> Q_from_vector(double q1, double q2, double q3, bool use_x_axis)
{
    return BuildQuaternionFromDirection(MotionVector<>(q1, q2, q3),
                                        use_x_axis ? MarkerAxisType::X_AXIS : MarkerAxisType::Z_AXIS);
}

// 从欧拉角计算方向余弦矩阵
static MotionQuaternion<> Q_from_EULER(double q1, double q2, double q3, bool use_x_axis) {
    return BuildQuaternionFromDirection_modify(MotionVector<>(q1, q2, q3),
                                               use_x_axis ? MarkerAxisType::X_AXIS : MarkerAxisType::Z_AXIS);
}

//读取adams文件结构体
struct Attribute
{
    char szatt[256] = {0};  // name of attribute
    char szval[256] = {0};  // value of attribute
};

//关键字对比
bool szicmp(const char* sz1, const char* sz2);

//拆分“=”关键字
void struct_parser(char* szline, Attribute& pa);

//获得ID
std::string getID(char* szline);
//获取值
void getValue(char* szline, std::vector<double>& value);
//获取编号
void getSerial(char* szline, std::vector<std::string>& value);
    /// @addtogroup motion_utils
/// @{

/// 直接对运动体施加的运动类型。
enum class BodyDriveMode { LINEAR_POSITION, LINEAR_SPEED, ROTATION_ANGLE, ROTATION_SPEED, POSE };

struct BodyDrive {
    std::string id;
    std::string body_id;
    std::string reference_body_id;  ///< 留空表示地面；也可指定移动参考体
    BodyDriveMode mode = BodyDriveMode::LINEAR_POSITION;
    bool guide = true;  ///< 单轴时是否约束另外五个自由度
    MotionFrame<> frame_abs;  ///< 初始装配时的共用世界坐标系，线性沿 X、转动绕 Z
    // 单轴使用第 0 通道。POSE 为 XYZ 位移和内禀 RXYZ 角度（弧度）。
    // 各通道使用常数、表达式或时间表；目标值相对于共用初始帧。
    std::array<adams_motion_struct, 6> channels{};
};

/// ADAMS input file parser
class MotionApi MotionParserAdams
{
  public:
    // Use the vis assets loaded from ADAMS or not
    // could also be modified to add a different visualization technique
    enum VisType { LOADED, NONE };

    MotionParserAdams() : m_visType(VisType::LOADED), m_verbose(false) {}
    ~MotionParserAdams() {}

    /// Report containing information about objects parsed from file
    class MotionApi Report {
      public:
        /// Information about a joint read in from ADAMS.
        struct JointInfo {
            std::string type;               ///< joint type as shown in adm file
            std::shared_ptr<MotionLink> joint;  ///< Motion link (joint)
        };

        std::unordered_map<std::string, std::shared_ptr<MotionBodyAuxRef>> bodies;  ///< list of body information
        std::unordered_map<std::string, JointInfo> joints;                      ///< list of joint information

        /// Print information on all 模型ing elements parsed from adm file.
        void Print() const;

        /// 获取一个 handle to the body with specified name.
        /// If none exists, an empty shared pointer is returned.
        /// Note that all bodies created by the parser are of type MotionBodyAuxRef
        /// (i.e., using a non-centroidal reference frame).
        std::shared_ptr<MotionBodyAuxRef> GetBody(const std::string& name) const;

        /// 获取一个 handle to the joint with specified name.
        /// If none exists, an empty shared pointer is returned.
        /// The caller may need to downcast to the appropriate type.
        std::shared_ptr<MotionLink> GetJoint(const std::string& name) const;
    };

    /// Set body visualization type (default: NONE).
    void SetVisualizationType(VisType val) { m_visType = val; }

    /// Enable/disable verbose parsing output (default: false).
    void SetVerbose(bool val) { m_verbose = val; }

    /// Parse the specified Adams input file and create the 模型 in the given system.
    void Parse(MotionSystem& sys,               ///< [in] containing Motion system
               const std::string& filename  ///< [in] Adams input file name
    );

    //解析amd文件
    bool ParseAdm(MotionSystem* sys, const std::string& filepath);

    //读取行信息（无任何字符开头的关键字）
    bool readLine();

    //读取前方带逗号“,”关键字
    bool readSubline();

    void read_untis(MotionSystem* sys, char* szline, FILE* fp);
    //读取part
    void read_part(MotionSystem* sys, char* szline);
    //读取柔性体
    void read_flex(MotionSystem* sys, char* szline);
	//读取坐标系
    void read_marker(MotionSystem* sys, char* szline);
    //读取连接点
    void read_joint(MotionSystem* sys, char* szline);
    //读取柔性体矩阵
    void read_matrix(MotionSystem* sys, char* szline);
    //读取力
    void read_SForce(MotionSystem* sys, char* szline);
    //读取力元
    void read_Field(MotionSystem* sys, char* szline);

    double NormalizeAngleSafe(double theta)
    {
        const double pi = MOTION_PI;
        const double eps = 0.05;

        // 1. 将角度规范到 [-π, π] 范围
        theta = std::fmod(theta + pi, 2 * pi);

        if (theta < 0) 
        {
            theta += 2 * pi;
        }

        theta -= pi;

        // 2. 限制安全边界
        if (theta > pi - eps) 
        {
            theta = pi - eps;
        }

        if (theta < -pi + eps) 
        {
            theta = -pi + eps;
        }

        return theta;
    }

    // 直接解析 System 输入容器。CABLE/CABLECOUPLER 的
    // adams_cable_joint_struct::joint_1/joint_2 引用本次创建的基本移动副 ID；
    // 两阶段建模，不依赖 joints_map 的排序，也不将运动副 ID 当成 marker ID。
    void Parse(MotionSystem& sys);

    /// 解析原有容器，然后建立直接运动体驱动；不会改写原有运动副或 Marker。
    void Parse(MotionSystem& sys, const std::vector<BodyDrive>& body_drives);

    // 本引擎 ADM 扩展（非标准 Adams 线缆语法）：
    // JOINT/1,CABLE,JOINT1=20,JOINT2=30,RATIO=2,REVERSE=0
    // CABLECOUPLER 是类型别名；FIRSTJOINT/SECONDJOINT 是字段别名。

    /// Parse the specified Adams input file and create the 模型 in a new system.
    /// Note that the created system is not deleted in the parser's destructor;
    /// rather, ownership is transferred to the caller.
    MotionSystem* Parse(const std::string& filename,                           ///< [in] Adams input file name
                    MotionContactMethod contact_method = MotionContactMethod::NSC  ///< [in] contact method
    );

    /// Get the list of bodies in the 模型.
    const std::vector<std::shared_ptr<MotionBodyAuxRef>>& GetBodyList() const { return m_bodyList; }

    /// Get the list of joints in the 模型.
    const std::vector<std::shared_ptr<MotionLink>>& GetJointList() const { return m_jointList; }

    // Generated by the FLEX stuff, this is an external function that tokenizes things
    int yylex();
    // Holds a list of tokens created by yylex()
    // This should be public so flex can get to it maybe?
    std::vector<std::pair<int, std::string>> m_tokens;

    /// 获取 report for this parser.
    /// This contains the lists of bodies, joints, and forces that were created from the input osim file.
    const Report& GetReport() const { return m_report; }

    /// Print the parser's report.
    void PrintReport() const { m_report.Print(); }

  private:
    Report m_report;

    // 获取一个n STL vector of tokens from a file, used to make the xml parsing cleaner
    void tokenize(const std::string& filename);

    template <typename T>
    static inline std::vector<T> strToSTLVector(const char* string) {
        std::istringstream buf(string);
        std::istream_iterator<T> beg(buf), end;
        return std::vector<T>(beg, end);
    }

    bool m_verbose;     ///< verbose output
    VisType m_visType;  ///< Body visualization type

    // No contact in ADAMS parser so far
    // bool m_collide;     ///< Do bodies have collision shapes?
    // int m_family_1;     ///< First collision family
    // int m_family_2;     ///< Second collision family

    // float m_friction;       ///< contact coefficient of friction
    // float m_restitution;    ///< contact coefficient of restitution
    // float m_young_modulus;  ///< contact material Young modulus
    // float m_poisson_ratio;  ///< contact material Poisson ratio
    // float m_kn;             ///< normal contact stiffness
    // float m_gn;             ///< normal contact damping
    // float m_kt;             ///< tangential contact stiffness
    // float m_gt;             ///< tangential contact damping

    std::vector<std::shared_ptr<MotionBodyAuxRef>> m_bodyList;  ///< List of bodies in 模型
    std::vector<std::shared_ptr<MotionFlexBodyAuxRef>> m_flexList;  ///< 模型中的柔性体
    std::vector<std::shared_ptr<MotionLink>> m_jointList;       ///< List of joints in 模型

    public:
    FILE* fp;
	int m_nline;         // 文件当前行数
	char matfile[1024];  // mat文件位置
	char szline[1024];   // 当前行
    std::string m_admDirectory;  ///< Directory for relative MATRIX file paths.
};

// Capture yylex for our use
#define YY_DECL int motion::utils::MotionParserAdams::yylex()

/// @} motion_utils

}  // end namespace utils
}  // end namespace motion

#endif
