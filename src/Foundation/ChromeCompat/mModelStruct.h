#pragma once

struct mItemKey
{
    int _modelID = 0;
    int _treeType = 0;
    int _phyID = 0;
    int _caseID = 0;

    bool operator==(const mItemKey& other) const noexcept
    {
        return _modelID == other._modelID
            && _treeType == other._treeType
            && _phyID == other._phyID
            && _caseID == other._caseID;
    }

    bool operator!=(const mItemKey& other) const noexcept
    {
        return !(*this == other);
    }
};
