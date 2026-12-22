#pragma once
#include "Engine/NativeMotionDocument.h"
class QWidget;
namespace MxMotionUi {
struct HostWorkspaceBindings;
bool editFlexInterfaces(QWidget* parent,const HostWorkspaceBindings& host,
                        const MotionOcc::NativeMotionDocument& model, QJsonObject& definition);
}
