#ifndef MOTION_SPARSITYPATTERNLEARNER_H
#define MOTION_SPARSITYPATTERNLEARNER_H

#include <algorithm>
#include <vector>

#include "motion/core/Matrix.h"

namespace motion {

/// @addtogroup motion_linalg
/// @{

/// Utility class for extracting sparsity patter from a sparse matrix.
/// Derived from MotionSparseMatrix, MotionSparsityPatternLearner does not allocate values, but only element indices.
/// The sparsity pattern can then be applied to a given sparse matrix.
class MotionSparsityPatternLearner : public Eigen::SparseMatrix<double, Eigen::RowMajor, int> {
  public:
    MotionSparsityPatternLearner(int nrows, int ncols) : MotionSparseMatrix(nrows, ncols), processed(false) {
        // RowMajor: outerSize == nrows
        // ColMajor: outerSize == ncols
        innerVectors.resize(outerSize());
        const size_t reserve_per_vec = static_cast<size_t>(std::min(ncols, 16));
        for (auto& vec : innerVectors)
            vec.reserve(reserve_per_vec);
    }

    ~MotionSparsityPatternLearner() {}

    virtual void SetElement(int row, int col, double val, bool overwrite = true) override {
        const Index outer = IsRowMajor ? row : col;
        const Index inner = IsRowMajor ? col : row;
        innerVectors[outer].push_back((int)inner);
    }

    void Apply(MotionSparseMatrix& mat) {
        if (!processed)
            process();

        // Resize the matrix and reserve space for non-zero elements in each inner vector
        mat.resize(rows(), cols());
        mat.reserve(innerVectors_size);

        int col_el = 0;
        for (auto outer = 0; outer < innerVectors.size(); ++outer) {
            for (auto inner = innerVectors[outer].begin(); inner != innerVectors[outer].end(); ++inner) {
                mat.innerIndexPtr()[col_el] = *inner;
                col_el++;
            }
        }
    }

  private:
    void process() {
        // Find the unique indices of non-zero elements in each inner vector
        for (auto& vec : innerVectors) {
            std::sort(vec.begin(), vec.end());
            vec.erase(std::unique(vec.begin(), vec.end()), vec.end());
        }

        // Cache the number of non-zero elements in each inner vector
        // (in each row if RowMajor, in each column if ColMajor)
        innerVectors_size.resize(innerVectors.size());
        for (auto i = 0; i < innerVectors.size(); ++i) {
            innerVectors_size[i] = static_cast<int>(innerVectors[i].size());
        }

        processed = true;
    }

    // RowMajor:  innerVectors[i] contains the column indices of non-zero elements in row i
    // ColMajor:  innerVectors[i] contains the row indices of non-zero elements in column i
    std::vector<std::vector<int>> innerVectors;

    // RowMajor: innerVectors_size[i] contains the number of non-zero elements in row i
    // ColMajor: innerVectors_size[i] contains the number of non-zero elements in column i
    std::vector<int> innerVectors_size;

    bool processed;
};

/// @} motion_linalg

};  // end namespace motion

#endif
