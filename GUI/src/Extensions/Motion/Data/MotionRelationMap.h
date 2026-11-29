#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "mPhysicalFieldEnum.h"
#include "mMapRelationEnum.h"
#include "mMapRelationManager.h"

#include <QDataStream>
#include <QList>
#include <map>
#include <set>
#include <tuple>
#include <type_traits>

namespace MxMotionExt
{
    inline bool isMotionPhysicalType(MxFunctions::PhysicalFieldType type)
    {
        using namespace MxFunctions;
        switch (type) {
        case Physical_MotionBody:
        case Physical_MotionJoint:
        case Physical_MotionDrive:
        case Physical_MotionScenario:
        case Physical_MotionMarker:
        case Physical_MotionVectorForce:
        case Physical_MotionSpring:
        case Physical_MotionContact:
        case Physical_MotionControlInput:
        case Physical_MotionElectroImport:
        case Physical_MotionElectroExport:
        case Physical_MotionHydraulic:
        case Physical_MotionRL:
        case Physical_MotionSensor:
        case Physical_MotionAutoFlex:
        case Physical_MotionCoupling:
        case Physical_MotionController:
            return true;
        default:
            return false;
        }
    }

    class MotionRelationMap
    {
    public:
        using Type = MxFunctions::PhysicalFieldType;
        using Role = MxFunctions::MapRelationType;
        using Key = std::tuple<Type, int, Type, Role>;

        void appendMapRelation(std::pair<Type, int> from, std::pair<Type, int> to,
                               Role role = MxFunctions::MapRelation_None, double = 1.0)
        {
            if (from.second < 0 || to.second < 0)
                return;
            m_references[{from.first, from.second, to.first, role}].insert(to.second);
        }

        void clearMotionRole(Type from, int id, Type to, Role role)
        {
            m_references.erase({from, id, to, role});
        }

        std::set<int> getSet(Type from, int id, Type to, Role role = MxFunctions::MapRelation_None) const
        {
            return getMapRelation<std::set<int>>({from, id}, to, role);
        }

        template<class T>
        T getMapRelation(std::pair<Type, int> from, Type to,
                         Role role = MxFunctions::MapRelation_None) const
        {
            const auto it = m_references.find({from.first, from.second, to, role});
            if constexpr (std::is_same_v<T, int>) {
                return (it == m_references.end() || it->second.empty()) ? -1 : *it->second.begin();
            } else if constexpr (std::is_same_v<T, std::set<int>>) {
                return it == m_references.end() ? std::set<int>{} : it->second;
            } else if constexpr (std::is_same_v<T, QList<int>>) {
                QList<int> list;
                if (it != m_references.end()) {
                    for (int v : it->second)
                        list.append(v);
                }
                return list;
            } else {
                static_assert(sizeof(T) == 0, "Unsupported MotionRelationMap result type");
            }
        }

        void deleteMapRelation(std::pair<Type, int> object)
        {
            for (auto it = m_references.begin(); it != m_references.end();) {
                if (std::get<0>(it->first) == object.first && std::get<1>(it->first) == object.second) {
                    it = m_references.erase(it);
                } else {
                    if (std::get<2>(it->first) == object.first) {
                        it->second.erase(object.second);
                    }
                    if (it->second.empty())
                        it = m_references.erase(it);
                    else
                        ++it;
                }
            }
        }

        void deleteMapRelation(std::pair<Type, int> from, std::pair<Type, int> to)
        {
            for (auto it = m_references.begin(); it != m_references.end();) {
                if (std::get<0>(it->first) == from.first &&
                    std::get<1>(it->first) == from.second &&
                    std::get<2>(it->first) == to.first) {
                    it->second.erase(to.second);
                    if (it->second.empty()) {
                        it = m_references.erase(it);
                        continue;
                    }
                }
                ++it;
            }
        }

        void copyMapRelation(Type type, int oldId, int newId, int = -1)
        {
            const auto snapshot = m_references;
            for (const auto& [key, ids] : snapshot) {
                if (std::get<0>(key) == type && std::get<1>(key) == oldId) {
                    m_references[{type, newId, std::get<2>(key), std::get<3>(key)}] = ids;
                }
            }
        }

        bool isEmpty() const { return m_references.empty(); }
        void clear() { m_references.clear(); }

        const std::map<Key, std::set<int>>& rawMap() const { return m_references; }

        friend QDataStream& operator<<(QDataStream& out, const MotionRelationMap& map)
        {
            out << static_cast<quint32>(map.m_references.size());
            for (const auto& [key, ids] : map.m_references) {
                out << static_cast<qint32>(std::get<0>(key))
                    << static_cast<qint32>(std::get<1>(key))
                    << static_cast<qint32>(std::get<2>(key))
                    << static_cast<qint32>(std::get<3>(key));
                out << static_cast<quint32>(ids.size());
                for (int id : ids)
                    out << static_cast<qint32>(id);
            }
            return out;
        }

        friend QDataStream& operator>>(QDataStream& in, MotionRelationMap& map)
        {
            map.clear();
            quint32 count = 0;
            in >> count;
            for (quint32 i = 0; i < count && in.status() == QDataStream::Ok; ++i) {
                qint32 srcType = 0, srcId = 0, dstType = 0, role = 0;
                quint32 idCount = 0;
                in >> srcType >> srcId >> dstType >> role >> idCount;
                std::set<int> ids;
                for (quint32 k = 0; k < idCount && in.status() == QDataStream::Ok; ++k) {
                    qint32 v = -1;
                    in >> v;
                    if (v >= 0)
                        ids.insert(v);
                }
                if (!ids.empty()) {
                    map.m_references[{static_cast<Type>(srcType), srcId,
                                      static_cast<Type>(dstType), static_cast<Role>(role)}] = std::move(ids);
                }
            }
            return in;
        }

    private:
        std::map<Key, std::set<int>> m_references;
    };

    // 组合底座 mMapRelationManager 与多体扩展 MotionRelationMap 的统一代理视图
    class MotionHybridMapRelation
    {
    public:
        MotionHybridMapRelation(mMapRelationManager* baseMap = nullptr, MotionRelationMap* motionMap = nullptr)
            : m_base(baseMap), m_motion(motionMap) {}

        void setBase(mMapRelationManager* baseMap) { m_base = baseMap; }
        void setMotion(MotionRelationMap* motionMap) { m_motion = motionMap; }

        void clearMotionRole(MxFunctions::PhysicalFieldType srcType, int srcID,
                             MxFunctions::PhysicalFieldType dstType, MxFunctions::MapRelationType role)
        {
            if (m_motion)
                m_motion->clearMotionRole(srcType, srcID, dstType, role);
        }

        void appendMapRelation(std::pair<MxFunctions::PhysicalFieldType, int> id1,
                               std::pair<MxFunctions::PhysicalFieldType, int> id2,
                               MxFunctions::MapRelationType type = MxFunctions::MapRelation_None)
        {
            if (isMotionPhysicalType(id1.first) || isMotionPhysicalType(id2.first)) {
                if (m_motion)
                    m_motion->appendMapRelation(id1, id2, type);
            } else if (m_base) {
                m_base->appendMapRelation(id1, id2, type);
            }
        }

        void deleteMapRelation(std::pair<MxFunctions::PhysicalFieldType, int> id)
        {
            if (m_motion)
                m_motion->deleteMapRelation(id);
            if (m_base && !isMotionPhysicalType(id.first))
                m_base->deleteMapRelation(id);
        }

        void deleteMapRelation(std::pair<MxFunctions::PhysicalFieldType, int> id1,
                               std::pair<MxFunctions::PhysicalFieldType, int> id2)
        {
            if (isMotionPhysicalType(id1.first) || isMotionPhysicalType(id2.first)) {
                if (m_motion)
                    m_motion->deleteMapRelation(id1, id2);
            } else if (m_base) {
                m_base->deleteMapRelation(id1, id2);
            }
        }

        void copyMapRelation(MxFunctions::PhysicalFieldType type, int oldID, int copyID, int caseID = -1)
        {
            if (isMotionPhysicalType(type) && m_motion)
                m_motion->copyMapRelation(type, oldID, copyID, caseID);
        }

        template<typename T>
        T getMapRelation(std::pair<MxFunctions::PhysicalFieldType, int> id,
                         MxFunctions::PhysicalFieldType phyType,
                         MxFunctions::MapRelationType type = MxFunctions::MapRelation_None) const
        {
            if (isMotionPhysicalType(id.first) || isMotionPhysicalType(phyType)) {
                return m_motion ? m_motion->getMapRelation<T>(id, phyType, type) : T{};
            }
            if constexpr (std::is_same_v<T, int> || std::is_same_v<T, QList<int>>) {
                if (m_base)
                    return m_base->getMapRelation<T>(id, phyType, type);
            }
            return T{};
        }

    private:
        mMapRelationManager* m_base = nullptr;
        MotionRelationMap* m_motion = nullptr;
    };
}
