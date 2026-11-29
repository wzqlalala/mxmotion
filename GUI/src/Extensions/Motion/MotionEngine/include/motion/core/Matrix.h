#ifndef MOTION_MATRIX_H
#define MOTION_MATRIX_H
// 必须在 MotionMatrixEigenExtensions 之前包含
#include "motion/serialization/Archive.h"
#include "motion/serialization/ArchiveAsciiDump.h"
namespace motion {
class MotionMatrix_dense_version_tag {};
MOTION_CLASS_VERSION(MotionMatrix_dense_version_tag, 1)
}
namespace Eigen { static const bool should_raise_an_assert = false; static bool no_more_assert = false;
struct eigen_assert_exception { eigen_assert_exception(void) {} ~eigen_assert_exception() { Eigen::no_more_assert = false; } };
struct eigen_static_assert_exception { eigen_static_assert_exception(void) {} ~eigen_static_assert_exception() { Eigen::no_more_assert = false; } }; }
#define EIGEN_MATRIXBASE_PLUGIN "motion/core/MatrixEigenExtensions.h"
#define EIGEN_SPARSEMATRIX_PLUGIN "motion/core/SparseMatrixEigenExtensions.h"
#include "Eigen/Dense"
#include "Eigen/Sparse"
#include "motion/Config.h"
#include "motion/core/Types.h"
namespace motion {
/// @addtogroup motion_linalg
/// @{
/// 动态大小的行主序稠密矩阵
template <typename T = double>
using MotionMatrixDynamic = Eigen::Matrix<T, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>;
/// 固定大小的行主序稠密矩阵
template <typename T, int M, int N>
using MotionMatrixNM = Eigen::Matrix<T, M, N, Eigen::RowMajor>;
/// 动态大小的列主序稠密矩阵
template <typename T = double>
using MotionMatrixDynamic_col = Eigen::Matrix<T, Eigen::Dynamic, Eigen::Dynamic, Eigen::ColMajor>;
/// 固定大小的列主序稠密矩阵
template <typename T, int M, int N>
using MotionMatrixNM_col = Eigen::Matrix<T, M, N, Eigen::ColMajor>;
/// 动态大小列向量
template <typename T = double>
using MotionVectorDynamic = Eigen::Matrix<T, Eigen::Dynamic, 1, Eigen::ColMajor>;
/// 动态大小行向量
template <typename T = double>
using MotionRowVectorDynamic = Eigen::Matrix<T, 1, Eigen::Dynamic, Eigen::RowMajor>;
/// 固定大小列向量
template <typename T, int N>
using MotionVectorN = Eigen::Matrix<T, N, 1>;
/// 固定大小行向量
template <typename T, int N>
using MotionRowVectorN = Eigen::Matrix<T, 1, N, Eigen::RowMajor>;
/// 动态大小列数组
template <typename T = double>
using MotionArray = Eigen::Array<T, Eigen::Dynamic, 1, Eigen::ColMajor>;
/// 固定大小列数组
template <typename T, int N>
using MotionArrayN = Eigen::Array<T, N, 1>;
/// 稠密矩阵引用
using MotionMatrixRef = Eigen::Ref<Eigen::Matrix<double, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>>;
/// 稠密矩阵常量引用
using MotionMatrixConstRef = const Eigen::Ref<const Eigen::Matrix<double, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>>&;
/// 列向量引用
using MotionVectorRef = Eigen::Ref<Eigen::Matrix<double, Eigen::Dynamic, 1, Eigen::ColMajor>>;
/// 列向量常量引用
using MotionVectorConstRef = const Eigen::Ref<const Eigen::Matrix<double, Eigen::Dynamic, 1, Eigen::ColMajor>>&;
/// 行向量引用
using MotionRowVectorRef = Eigen::Ref<Eigen::Matrix<double, 1, Eigen::Dynamic, Eigen::RowMajor>>;
/// 行向量常量引用
using MotionRowVectorConstRef = const Eigen::Ref<const Eigen::Matrix<double, 1, Eigen::Dynamic, Eigen::RowMajor>>&;
/// 数组引用
template <typename T = double>
using MotionArrayRef = Eigen::Ref<Eigen::Array<T, Eigen::Dynamic, Eigen::ColMajor>>&;
/// 数组常量引用
template <typename T = double>
using MotionArrayConstRef = const Eigen::Ref<const Eigen::Array<T, Eigen::Dynamic, 1, Eigen::ColMajor>>&;
/// 稀疏矩阵
using MotionSparseMatrix = Eigen::SparseMatrix<double, Eigen::RowMajor, int>;
/// 稠密矩阵→ASCII（Matlab 格式）
inline void StreamOUTdenseMatlabFormat(MotionMatrixConstRef A, MotionStreamOutAscii& stream) {
    for (int ii = 0; ii < A.rows(); ii++) {
        for (int jj = 0; jj < A.cols(); jj++) { stream << A(ii, jj); if (jj < A.cols() - 1) stream << " "; }
        stream << "\n";
    }
}
/// 粘贴矩阵到稀疏矩阵
inline void PasteMatrix(MotionSparseMatrix& matrTo, MotionMatrixConstRef matrFrom, int insrow, int inscol, bool overwrite = true) {
    if (overwrite) { for (auto i = 0; i < matrFrom.rows(); i++) for (auto j = 0; j < matrFrom.cols(); j++) matrTo.SetElement(insrow+i, inscol+j, matrFrom(i,j), true); }
    else { for (auto i = 0; i < matrFrom.rows(); i++) for (auto j = 0; j < matrFrom.cols(); j++) matrTo.SetElement(insrow+i, inscol+j, matrFrom(i,j), false); }
}
/// 稀疏矩阵→ASCII（Matlab 格式，索引从1开始）
inline void StreamOUTsparseMatlabFormat(MotionSparseMatrix& matr, MotionStreamOutAscii& mstream) {
    for (int ii = 0; ii < matr.rows(); ii++) for (int jj = 0; jj < matr.cols(); jj++) {
        double elVal = matr.coeff(ii, jj);
        if (elVal || (ii == matr.rows()-1 && jj == matr.cols()-1)) mstream << ii+1 << " " << jj+1 << " " << elVal << "\n";
    }
}
/// 调试输出（仅左上角 8x8）
inline void StreamOUT(MotionSparseMatrix& matr, MotionStreamOutAscii& stream) {
    int mrows = static_cast<int>(matr.rows()), mcols = static_cast<int>(matr.cols());
    stream << "\nMatrix " << mrows << " rows, " << mcols << " columns.\n";
    for (int i = 0; i < std::min(mrows, 8); i++) { for (int j = 0; j < std::min(mcols, 8); j++) stream << static_cast<double>(matr.coeff(i,j)) << "  "; if (matr.cols() > 8) stream << "..."; stream << "\n"; }
    if (matr.rows() > 8) stream << "... \n\n";
}
/// 向量切片
template <typename T = double>
MotionVectorDynamic<T> SliceVector(MotionVectorConstRef v, MotionArrayConstRef<int> indices) {
#if EIGEN_VERSION_AT_LEAST(3,4,0)
    return v(indices);
#else
    return indices.unaryExpr(v);
#endif
}
/// @} motion_linalg
}
#endif
