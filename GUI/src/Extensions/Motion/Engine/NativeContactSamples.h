#pragma once
#include "RigidMotion.h"
#include <limits>

namespace MotionOcc {

// 表面分离时作用点不存在。二进制归档保留有限值和同帧有效点数，回放、曲线与 CSV 恢复空段。
inline const ResultChannel* contactPointMask(const ResultChannel& c,const std::vector<ResultChannel>& channels) {
    if (c.sourceType!="contacts" || (c.variable!="ContactPoint" && c.variable!="ContactNormal" &&
        c.variable!="ContactDisplacementA" && c.variable!="ContactDisplacementB" && c.variable!="SlipSpeed"))
        return nullptr;
    for (const auto& mask:channels)
        if (mask.sourceType==c.sourceType && mask.sourceId==c.sourceId && mask.variable=="ActivePoints" &&
            mask.components==1 && c.components>0 && mask.values.size()*size_t(c.components)==c.values.size())
            return &mask;
    return nullptr;
}

inline void setInactiveContactValues(std::vector<double>& values,int components,
                                     const ResultChannel& mask,double missing) {
    for (size_t i=0;i<mask.values.size();++i) if (mask.values[i]==0.)
        for (int j=0;j<components;++j) values[i*components+j]=missing;
}

inline void restoreContactSamples(std::vector<ResultChannel>& channels) {
    for (auto& c:channels)
        if (const auto* mask=contactPointMask(c,channels))
            setInactiveContactValues(c.values,c.components,*mask,std::numeric_limits<double>::quiet_NaN());
}

} // namespace MotionOcc
