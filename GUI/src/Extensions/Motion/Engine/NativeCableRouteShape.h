#pragma once
#pragma execution_character_set("utf-8")
#include "NativeCableBend.h"
#include "motion/fea/CablePath.h"

namespace MotionOcc {
motion::fea::CablePath cablePathDefinition(const QJsonObject& definition);
// 由原生安装采样器和截面随动标架同时给出弦端位置及切向，供曲率与避障复核共用。
NativeCableBend installationCurve(const QJsonObject& definition,
    std::vector<motion::MotionVector<>>& nodes,std::vector<motion::MotionVector<>>& tangents);
}
