#ifndef MOTION_PARSER_MNF_H
#define MOTION_PARSER_MNF_H

#include <array>
#include <map>
#include <string>
#include <vector>

#include "motion/core/ApiCE.h"
#include "motion/physics/FlexBodyAuxRef.h"

namespace motion {
namespace utils {

struct MnfParseOptions {
    // 保留旧调用接口的兼容字段，独立解析器忽略该值。
    std::string sdk_directory;
    // 显式节点号优先于自动选择和全节点选项，节点号与模态号均保留传入顺序。
    // 自定义 marker 的附着节点可在此指定，节点选择独立于 Full/Partial 惯性耦合。
    std::vector<int> node_ids;
    std::vector<int> mode_ids;
    // 未指定模态号时，根据前六阶与第七阶的频率关系排除刚体模态。
    bool include_rigid_modes = false;
    // 默认返回 INVAR5、INVAR9，优先读取存储值，缺失时从完整柔体数据补算。
    bool include_quadratic_invariants = true;
    // 节点号为空时，默认输出接口节点、参考位置最近节点及未变形质心最近节点。
    // 需要全场结果时可显式开启此选项。
    bool include_all_nodes = false;
    // 参考位置采用 MNF 局部坐标及原始长度单位，默认假定 PSMAR 原位置对应 MNF 原点。
    // CAD 局部导入或位姿变换后的模型，应提供相应 marker 在 MNF 坐标系中的位置。
    std::array<double, 3> reference_position{{0.0, 0.0, 0.0}};
    // 在上述总开关开启时，分别控制 INVAR5、INVAR9 的恢复及输出。
    bool include_invar5 = true;
    bool include_invar9 = true;
    // 自动选点时添加 INVAR2 / INVAR1 得到的未变形质心最近节点。
    // 自定义原刚体质心 marker 的附着位置仍需通过 node_ids 指定。
    bool include_center_of_mass_node = true;
    // 读取 MNF 中支持的三角形显示拓扑。全场预览时配合 include_all_nodes 使用。
    bool include_surface_topology = false;
};

struct MnfUnits {
    // 一个文件单位分别对应的 kg、m、s、N 数值。
    double si_mass = 1.0;
    double si_length = 1.0;
    double si_time = 1.0;
    double si_force = 1.0;
    double ucf = 1.0;
};

struct MnfData {
    // 数值采用 MNF/MTX 原始单位。构建求解对象时对惯性量执行一次 UCF 换算。
    // T_MODE、R_MODE 均为 3 行，每个节点依次占用 n 个模态列。
    // INVAR5 为 3n×n，行号为 3*模态索引+轴索引。
    // INVAR9 为 3n²×3，每个模态对的 3×3 张量占连续三行，与 Adams MTX 一致。
    // INVAR5、INVAR9 中原始单位下绝对值小于 1e-10 的元素按 MTX 输出规则归零。
    std::map<std::string, FlexMatrix> matrices;
    MnfUnits units;
    int version = 0;
    int total_nodes = 0;
    int total_modes = 0;
    int rigid_modes = 0;
    // 每三个值为一个外表面三角形，索引为返回的 SELNOD 行号，从 0 开始。
    // 只返回三个节点均被选中的三角形。缺少或不支持的显示拓扑返回空向量。
    std::vector<int> surface_triangles;
};

class MotionApi MotionParserMnf {
  public:
    // 直接读取 MNF 二进制文件并恢复 MTX 对应矩阵，运行时无需 Adams 库。
    // 文件名接受 UTF-8。Windows 上无法按 UTF-8 解码时兼容本地代码页。
    // 文件、单位或选择无效时抛出异常。有广义阻尼时返回 (6+n) 阶 GENDAMP。
    // 每次解析返回独立结果。
    MnfData Parse(const std::string& filename, const MnfParseOptions& options = MnfParseOptions()) const;
};

}
}

#endif
