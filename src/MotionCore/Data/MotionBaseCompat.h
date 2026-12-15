#pragma once
// 解决中文乱码
#pragma execution_character_set("utf-8")

#include <QtCore/qglobal.h>

#if defined(MX_EXT_MOTION_LIB)
#  define MX_EXT_MOTION_EXPORT Q_DECL_EXPORT
#else
#  define MX_EXT_MOTION_EXPORT Q_DECL_IMPORT
#endif

// 兼容原多体模块对 RebuildModelData 子命名空间的前缀引用（20261127 底座已去 Mech 前缀）
namespace ModelData {}
namespace MaterialData {}
namespace SetData {}
namespace CoordinateData {}
namespace PropertyData {}
namespace FunctionData {}
namespace CaseData {}
namespace ConnectorData {}
namespace ContactData {}
namespace SectionShapeData {}
namespace ElementData {}

namespace MechModelData = ModelData;
namespace MechMaterialData = MaterialData;
namespace MechSetData = SetData;
namespace MechCoordinateData = CoordinateData;
namespace MechPropertyData = PropertyData;
namespace MechFunctionData = FunctionData;
namespace MechCaseData = CaseData;
namespace MechConnectorData = ConnectorData;
namespace MechContactData = ContactData;
namespace MechSectionShapeData = SectionShapeData;
namespace MechElementData = ElementData;
