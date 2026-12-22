#pragma once

#include "NativeMotionGeometry.h"

namespace MotionOcc {

// 四面体实体验算模型。所有接口点的三个平动自由度均固定，对应固定接口模态检查。
struct FlexDeckSummary {
    int nodes=0, cells=0, fixed=0, ports=0, modes=0;
    double massKg=0, upperHz=0;
    QString description() const;
};

bool inspectFlexModalDeck(const NativeFlexGeometry& prepared,FlexDeckSummary& summary,QString& error);
bool exportFlexModalDeck(const NativeFlexGeometry& prepared,const QString& path,
                         FlexDeckSummary& summary,QString& error);

}
