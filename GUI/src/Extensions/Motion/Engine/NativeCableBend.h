#pragma once

#include "motion/fea/CableCenterline.h"
#include <QJsonObject>

namespace MotionOcc {
using NativeCableBend = motion::fea::CableBend;
using motion::fea::measureCableBend;
namespace CableBendDetail = motion::fea::CableBendDetail;
NativeCableBend initialCableBend(const QJsonObject& definition);
} // namespace MotionOcc
