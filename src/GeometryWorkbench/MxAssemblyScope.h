#pragma once

#include "GeoKernel/MxAssemblyDocument.h"

namespace MxUi::AssemblyScope {
inline bool contains(const MxGeo::MxAssemblyDocument& doc,uint32_t scope,uint32_t node) {
    if(!scope || scope==doc.rootNodeId())return true;
    for(auto* n=doc.node(node);n;n=n->parentNodeId?doc.node(n->parentNodeId):nullptr)
        if(n->nodeId==scope)return true;
    return false;
}
inline uint32_t fixation(const MxGeo::MxAssemblyDocument& doc,uint32_t node) {
    for(const auto& m:doc.assemblyMates())
        if(!m.suppressed && m.kind==MxGeo::AssemblyMateKind::FixComponent && m.movingNodeId==node)
            return m.mateId;
    return 0;
}
}
