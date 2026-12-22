#pragma once
#include "MxWorkbenchPluginSdk.h"
#include "MxVehicleScene.h"
namespace MxPluginSdk {
// 可选工作台入口。插件只依赖公开的控件句柄，控件、拾取会话和模型提交均由工作台持有。
class IVehicleWorkbench {
public:
    virtual ~IVehicleWorkbench()=default;
    virtual IMxFoldSectionHandle* section(const QString&,QWidget*,bool)=0;
    virtual IMxPointPickerHandle* point(const QString&,QWidget*)=0;
    virtual IMxDirectionPickerHandle* direction(const QString&,QWidget*)=0;
    virtual const VehicleScene* scene()const=0;
    virtual bool commit(const QJsonObject&,QString&)=0;
    virtual void cancel()=0;
};
}
