#include "IPickPersistenceStrategy.h"

#include "mMapRelationManager.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"

namespace MechMainWindow
{
    void deleteInternalSetById(int setId)
    {
        getCVM->getModelData()->deleteByPhysicalType(MxFunctions::Physical_Set, setId);
    }

    void clearOldSetMapRelation(MxFunctions::PhysicalFieldType fieldType, int id, MxFunctions::MapRelationType mapType)
    {

    }

    void MapRelationPersistenceStrategy::save(
        const std::unordered_map<MxFunctions::PickDataType, std::vector<RenderPickResultData>>& data)
    {

    }

    void MapRelationPersistenceStrategy::saveSingleSet(const QString& setName)
    {

    }
}
