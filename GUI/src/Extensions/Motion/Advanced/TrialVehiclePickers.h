#pragma once
#include "MxPluginSdk/MxVehicleWorkbench.h"
namespace MxMotionExt::Trial {
class VehiclePickers:public MxPluginSdk::IVehicleWorkbench {
public:
    MxPluginSdk::IMxFoldSectionHandle* section(const QString&,QWidget*,bool)override;
    MxPluginSdk::IMxPointPickerHandle* point(const QString&,QWidget*)override;
    MxPluginSdk::IMxDirectionPickerHandle* direction(const QString&,QWidget*)override;
    static void endPicking(QWidget* root);
};
}
