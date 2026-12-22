#pragma once
#include "TrialAssembly.h"
#include "MxMateJointRules.h"

namespace MxMotionExt::Trial {
inline QString assemblyCaption(const QString& text){return MxMateJoints::cleanLabel(text,{});}
inline QString assemblyPartTitle(const QString& text,const QString& fallback="零件"){
    const auto name=MxMateJoints::cleanLabel(text,fallback);
    return name.startsWith("Open CASCADE STEP translator ",Qt::CaseInsensitive)?fallback:name;
}
inline QMap<int,QString> assemblyNames(const MxGeo::MxAssemblyDocument& model){
    QMap<int,QString> names;
    for(const auto& entry:model.instances)
        names.insert(int(entry.first),assemblyPartTitle(entry.second.name));
    return MxMateJoints::distinctLabels(names);
}
}
