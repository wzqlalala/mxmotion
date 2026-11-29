#ifndef MOTION_VEHICLE_OUTPUT_HDF5_H
#define MOTION_VEHICLE_OUTPUT_HDF5_H

#include <string>
#include <fstream>

#include "motion/vehicle/VehicleOutput.h"

#include "H5Cpp.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle
/// @{

/// HDF5 vehicle output database.
class MOTION_VEHICLE_API MotionVehicleOutputHDF5 : public MotionVehicleOutput {
  public:
    MotionVehicleOutputHDF5(const std::string& filename);
    ~MotionVehicleOutputHDF5();

  private:
    virtual void WriteTime(int frame, double time) override;
    virtual void WriteSection(const std::string& name) override;

    virtual void WriteBodies(const std::vector<std::shared_ptr<MotionBody>>& bodies) override;
    virtual void WriteAuxRefBodies(const std::vector<std::shared_ptr<MotionBodyAuxRef>>& bodies) override;
    virtual void WriteMarkers(const std::vector<std::shared_ptr<MotionMarker>>& markers) override;
    virtual void WriteShafts(const std::vector<std::shared_ptr<MotionShaft>>& shafts) override;
    virtual void WriteJoints(const std::vector<std::shared_ptr<MotionLink>>& joints) override;
    virtual void WriteCouples(const std::vector<std::shared_ptr<MotionShaftsCouple>>& couples) override;
    virtual void WriteLinSprings(const std::vector<std::shared_ptr<MotionLinkTSDA>>& springs) override;
    virtual void WriteRotSprings(const std::vector<std::shared_ptr<MotionLinkRSDA>>& springs) override;
    virtual void WriteBodyLoads(const std::vector<std::shared_ptr<MotionLoadBodyBody>>& loads) override;

    H5::H5File* m_fileHDF5;
    H5::Group* m_frame_group;
    H5::Group* m_section_group;

    static H5::CompType* m_body_type;
    static H5::CompType* m_bodyaux_type;
    static H5::CompType* m_shaft_type;
    static H5::CompType* m_marker_type;
    static H5::CompType* m_joint_type;
    static H5::CompType* m_couple_type;
    static H5::CompType* m_linspring_type;
    static H5::CompType* m_rotspring_type;
    static H5::CompType* m_bodyload_type;

    static const H5::CompType& getBodyType();
    static const H5::CompType& getBodyAuxType();
    static const H5::CompType& getShaftType();
    static const H5::CompType& getMarkerType();
    static const H5::CompType& getJointType();
    static const H5::CompType& getCoupleType();
    static const H5::CompType& getLinSpringType();
    static const H5::CompType& getRotSpringType();
    static const H5::CompType& getBodyLoadType();
};

/// @} vehicle

}  // end namespace vehicle
}  // end namespace motion

#endif
