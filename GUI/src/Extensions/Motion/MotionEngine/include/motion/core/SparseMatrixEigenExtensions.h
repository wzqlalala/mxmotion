#ifndef MOTION_SPARSEMATRIXEIGENEXTENSIONS_H
#define MOTION_SPARSEMATRIXEIGENEXTENSIONS_H

virtual void SetElement(int row, int col, double el, bool overwrite = true) {
    overwrite ? coeffRef(row, col) = el : coeffRef(row, col) += el;
}

void setZeroValues() {
    for (int k = 0; k < outerSize(); ++k) {
        for (InnerIterator it(*this, k); it; ++it) {
            it.valueRef() = 0.0;
        }
    }
}

#endif
