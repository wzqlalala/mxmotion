#pragma once
class QWidget;
namespace MotionOcc {struct NativeMotionDocument;}
namespace MxMotionExt::Migration {
enum class ElementChoice {Cancel,Apply,Design};
ElementChoice editElementParameters(QWidget* parent,MotionOcc::NativeMotionDocument& data,bool hasVariables,int firstTable=-1);
}
