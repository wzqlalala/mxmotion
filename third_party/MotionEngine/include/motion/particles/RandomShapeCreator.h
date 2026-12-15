#ifndef MOTION_RANDOMSHAPECREATOR_H
#define MOTION_RANDOMSHAPECREATOR_H

#include <memory>

#include "motion/core/Mathematics.h"
#include "motion/core/Vector.h"
#include "motion/core/Matrix.h"
#include "motion/core/Distribution.h"
#include "motion/geometry/Sphere.h"
#include "motion/geometry/Box.h"
#include "motion/geometry/Cylinder.h"
#include "motion/physics/BodyEasy.h"
#include "motion/physics/MaterialSurfaceNSC.h"

namespace motion {
namespace particlefactory {

// Forward reference
class MotionRandomShapeCreator;


/// BASE class for generators of random MotionBody shapes
class MotionRandomShapeCreator {
  public:
    MotionRandomShapeCreator() {
        callback_post_creation = nullptr;
        add_collision_shape = true;
        add_visualization_asset = true;
    }

    virtual ~MotionRandomShapeCreator() {}

    /// Function that creates a random MotionBody 粒子 each
    /// time it is called.
    /// Note: it MUST BE IMPLEMENTED by children classes!
    virtual std::shared_ptr<MotionBody> RandomGenerate(MotionCoordsys<> mcoords) = 0;

    /// This function does RandomGenerate and also executes the
    /// the custom callback, if provided. Usually no need to override.
    virtual std::shared_ptr<MotionBody> RandomGenerateAndCallbacks(MotionCoordsys<> mcoords) {
        std::shared_ptr<MotionBody> mbody = this->RandomGenerate(mcoords);

        if (callback_post_creation)
            callback_post_creation->OnAddBody(mbody, mcoords, *this);
        return mbody;
    }

    /// 类：用于 be used as a callback interface for some user-defined action to be
    /// taken each time a body is generated and added to the system.
    class AddBodyCallback {
      public:
        virtual ~AddBodyCallback() {}

        /// Callback used to process bodies as they are created and added to the system.
        /// A derived class must implement this function. It can be used to modify the
        /// specified body (e.g., add optional assets, adjust material properties, etc)
        virtual void OnAddBody(std::shared_ptr<MotionBody> mbody, MotionCoordsys<> mcoords, MotionRandomShapeCreator& mcreator) = 0;
    };

    /// 设置 callback function to execute at each
    /// each 粒子 generation
    void RegisterAddBodyCallback(std::shared_ptr<AddBodyCallback> callback) { callback_post_creation = callback; }

    /// Set if the created 粒子s must include the collision
    /// shape(s). Note that this is ON by default. Switching off will
    /// turn off the collision.
    void SetAddCollisionShape(bool addcoll) { this->add_collision_shape = addcoll; }

    /// Set if the created 粒子s must include the visualization
    /// asset(s). This is ON by default. Switching off might be more
    /// memory efficient for very large simulations that are batch-processed only.
    void SetAddVisualizationAsset(bool addvisual) { this->add_visualization_asset = addvisual; }

  protected:
    std::shared_ptr<AddBodyCallback> callback_post_creation;
    bool add_collision_shape;
    bool add_visualization_asset;
};

/// 类： generating spheres with variable radius
/// and density. By default uses constant distributions
/// (all spheres with default radius 0.01) but you can provide your distributions.
class MotionRandomShapeCreatorSpheres : public MotionRandomShapeCreator {
  public:
    MotionRandomShapeCreatorSpheres() {
        // defaults
        diameter = motion_types::make_shared<MotionConstantDistribution>(0.02);
        density = motion_types::make_shared<MotionConstantDistribution>(1000);

        material = motion_types::make_shared<MotionMaterialSurfaceNSC>();
    }

    /// Function that creates a random MotionBody 粒子 each
    /// time it is called.
    virtual std::shared_ptr<MotionBody> RandomGenerate(MotionCoordsys<> mcoords) override {
        double mrad = 0.5 * diameter->GetRandom();
        auto mbody = motion_types::make_shared<MotionBodyEasySphere>(
            mrad, density->GetRandom(), this->add_visualization_asset, this->add_collision_shape, material);
        mbody->SetCoord(mcoords);
        return mbody;
    };

    /// 设置 statistical distribution for the random diameter.
    void SetDiameterDistribution(std::shared_ptr<MotionDistribution> mdistr) { diameter = mdistr; }

    /// 设置 statistical distribution for the random density.
    void SetDensityDistribution(std::shared_ptr<MotionDistribution> mdistr) { density = mdistr; }

  private:
    std::shared_ptr<MotionDistribution> diameter;
    std::shared_ptr<MotionDistribution> density;

    std::shared_ptr<MotionMaterialSurfaceNSC> material;
};

/// 类： generating boxes with variable sizes
/// and density. By default uses constant distributions
/// (all boxes with default fixed sizes) but you can provide your distributions.
class MotionRandomShapeCreatorBoxes : public MotionRandomShapeCreator {
  public:
    MotionRandomShapeCreatorBoxes() {
        // defaults
        x_size = motion_types::make_shared<MotionConstantDistribution>(0.01);
        sizeratioYZ = motion_types::make_shared<MotionConstantDistribution>(1.0);
        sizeratioZ = motion_types::make_shared<MotionConstantDistribution>(1.0);
        density = motion_types::make_shared<MotionConstantDistribution>(1000);

        material = motion_types::make_shared<MotionMaterialSurfaceNSC>();
    }

    /// Function that creates a random MotionBody 粒子 each
    /// time it is called.
    virtual std::shared_ptr<MotionBody> RandomGenerate(MotionCoordsys<> mcoords) override {
        double sx = fabs(x_size->GetRandom());
        double sy = fabs(sx * sizeratioYZ->GetRandom());
        double sz = fabs(sx * sizeratioYZ->GetRandom() * sizeratioZ->GetRandom());
        auto mbody = motion_types::make_shared<MotionBodyEasyBox>(
            sx, sy, sz, fabs(density->GetRandom()), this->add_visualization_asset, this->add_collision_shape, material);
        mbody->SetCoord(mcoords);
        return mbody;
    };

    /// 设置 statistical distribution for the x size, that is the longest axis.
    void SetXsizeDistribution(std::shared_ptr<MotionDistribution> mdistr) { x_size = mdistr; }
    /// 设置 statistical distribution for scaling on both Y,Z widths (the lower <1, the thinner, as a needle).
    void SetSizeRatioYZDistribution(std::shared_ptr<MotionDistribution> mdistr) { sizeratioYZ = mdistr; }
    /// 设置 statistical distribution for scaling on Z width (the lower <1, the flatter, as a chip).
    void SetSizeRatioZDistribution(std::shared_ptr<MotionDistribution> mdistr) { sizeratioZ = mdistr; }

    /// 设置 statistical distribution for the random density.
    void SetDensityDistribution(std::shared_ptr<MotionDistribution> mdistr) { density = mdistr; }

  private:
    std::shared_ptr<MotionDistribution> x_size;
    std::shared_ptr<MotionDistribution> sizeratioYZ;
    std::shared_ptr<MotionDistribution> sizeratioZ;
    std::shared_ptr<MotionDistribution> density;

    std::shared_ptr<MotionMaterialSurfaceNSC> material;
};

/// 类： generating cylinders with variable diameter
/// and length. By default uses constant distributions
/// (all cylinders are equal) but you can provide your distributions.
class MotionRandomShapeCreatorCylinders : public MotionRandomShapeCreator {
  public:
    MotionRandomShapeCreatorCylinders() {
        // defaults
        diameter = motion_types::make_shared<MotionConstantDistribution>(0.02);
        length_factor = motion_types::make_shared<MotionConstantDistribution>(2.0);
        density = motion_types::make_shared<MotionConstantDistribution>(1000);

        material = motion_types::make_shared<MotionMaterialSurfaceNSC>();
    }

    /// Function that creates a random MotionBody 粒子 each
    /// time it is called.
    virtual std::shared_ptr<MotionBody> RandomGenerate(MotionCoordsys<> mcoords) override {
        double rad = 0.5 * diameter->GetRandom();
        double height = length_factor->GetRandom() * 2.0 * rad;
        auto mbody = motion_types::make_shared<MotionBodyEasyCylinder>(
            rad, height, density->GetRandom(), this->add_visualization_asset, this->add_collision_shape, material);
        mbody->SetCoord(mcoords);
        return mbody;
    };

    /// 设置 statistical distribution for the diameter.
    void SetDiameterDistribution(std::shared_ptr<MotionDistribution> mdistr) { diameter = mdistr; }
    /// 设置 statistical distribution for the length ratio (length = diameter*length_factor).
    void SetLengthFactorDistribution(std::shared_ptr<MotionDistribution> mdistr) { length_factor = mdistr; }

    /// 设置 statistical distribution for the random density.
    void SetDensityDistribution(std::shared_ptr<MotionDistribution> mdistr) { density = mdistr; }

  private:
    std::shared_ptr<MotionDistribution> diameter;
    std::shared_ptr<MotionDistribution> length_factor;
    std::shared_ptr<MotionDistribution> density;

    std::shared_ptr<MotionMaterialSurfaceNSC> material;
};

/// 类： generating convex hulls with variable chordal size
/// and aspect ratios. By default uses constant distributions
/// (all hulls are equally sized) but you can provide your distributions.
class MotionRandomShapeCreatorConvexHulls : public MotionRandomShapeCreator {
  public:
    MotionRandomShapeCreatorConvexHulls() {
        // defaults
        npoints = 6;
        chord = motion_types::make_shared<MotionConstantDistribution>(0.01);
        sizeratioYZ = motion_types::make_shared<MotionConstantDistribution>(1.0);
        sizeratioZ = motion_types::make_shared<MotionConstantDistribution>(1.0);
        density = motion_types::make_shared<MotionConstantDistribution>(1000);

        material = motion_types::make_shared<MotionMaterialSurfaceNSC>();
    }

    /// Function that creates a random MotionBody 粒子 each
    /// time it is called.
    virtual std::shared_ptr<MotionBody> RandomGenerate(MotionCoordsys<> mcoords) override {
        double mchord = chord->GetRandom();
        double msizeratioYZ = sizeratioYZ->GetRandom();
        double msizeratioZ = sizeratioZ->GetRandom();

        std::vector<MotionVector<> > points;
        points.resize(npoints);
        double hsizex = 0;
        double hsizey = 0;
        double hsizez = 0;
        for (int ip = 0; ip < npoints; ++ip) {
            points[ip].x() = MotionRandom();
            points[ip].y() = MotionRandom();
            points[ip].z() = MotionRandom();
            if (fabs(points[ip].x()) > hsizex)
                hsizex = fabs(points[ip].x());
            if (fabs(points[ip].y()) > hsizey)
                hsizey = fabs(points[ip].y());
            if (fabs(points[ip].z()) > hsizez)
                hsizez = fabs(points[ip].z());
        }
        for (int ip = 0; ip < npoints; ++ip) {
            points[ip].x() *= 0.5 * mchord / hsizex;
            points[ip].y() *= msizeratioYZ * (0.5 * mchord / hsizey);
            points[ip].z() *= msizeratioYZ * (0.5 * mchord / hsizez) * msizeratioZ;
        }
        auto mbody = motion_types::make_shared<MotionBodyEasyConvexHull>(
            points, density->GetRandom(), this->add_visualization_asset, this->add_collision_shape, material);
        mbody->SetCoord(mcoords);
        return mbody;
    };

    /// 设置 number of random vertexes used to generate each random convex hull.
    /// Note that the final number of vertexes in the hull might be lower since
    /// random points that fall inside the convex hull are not used.
    void SetNpoints(int mnpoints) { npoints = mnpoints; }
    /// 设置 statistical distribution for the radius.
    void SetChordDistribution(std::shared_ptr<MotionDistribution> mdistr) { chord = mdistr; }
    /// 设置 statistical distribution for scaling on both Y,Z widths (the lower <1, the thinner, as a needle).
    void SetSizeRatioYZDistribution(std::shared_ptr<MotionDistribution> mdistr) { sizeratioYZ = mdistr; }
    /// 设置 statistical distribution for scaling on Z width (the lower <1, the flatter, as a chip).
    void SetSizeRatioZDistribution(std::shared_ptr<MotionDistribution> mdistr) { sizeratioZ = mdistr; }

    /// 设置 statistical distribution for the random density.
    void SetDensityDistribution(std::shared_ptr<MotionDistribution> mdistr) { density = mdistr; }

  private:
    int npoints;
    std::shared_ptr<MotionDistribution> chord;
    std::shared_ptr<MotionDistribution> sizeratioYZ;
    std::shared_ptr<MotionDistribution> sizeratioZ;
    std::shared_ptr<MotionDistribution> density;

    std::shared_ptr<MotionMaterialSurfaceNSC> material;
};

/// Class for generating worm-like 粒子s, optionally helically twisted.
/// This can be used, for example, to generate shavings or chips as
/// those created in milling and grinding processes, etc.
/// This basic class uses a row of small spheres to approximate the
/// chip shape, in sake of high computational performance in collisions
/// etc.
class MotionRandomShapeCreatorShavings : public MotionRandomShapeCreator {
  public:
    MotionRandomShapeCreatorShavings() {
        // defaults
        spacing_factor = 0.5;
        diameter = motion_types::make_shared<MotionConstantDistribution>(0.02);
        twistU = motion_types::make_shared<MotionConstantDistribution>(0.00);
        twistV = motion_types::make_shared<MotionConstantDistribution>(0.00);
        lengthratio = motion_types::make_shared<MotionConstantDistribution>(3.0);
        density = motion_types::make_shared<MotionConstantDistribution>(1000);

        material = motion_types::make_shared<MotionMaterialSurfaceNSC>();
    }

    /// Function that creates a random MotionBody 粒子 each
    /// time it is called.
    virtual std::shared_ptr<MotionBody> RandomGenerate(MotionCoordsys<> mcoords) override {
        double mtwistU = twistU->GetRandom();
        double mtwistV = twistV->GetRandom();
        double mdiameter = diameter->GetRandom();
        double mlengthratio = MotionMax(1.0, lengthratio->GetRandom());
        double mlength = mdiameter * mlengthratio;
        double mlengthsweep = mlength - mdiameter;
        double targetinterval = mdiameter * spacing_factor;
        double nintervals = ceil(mlengthsweep / targetinterval);
        double realinterval = mlengthsweep / nintervals;
        unsigned int npoints = (unsigned int)nintervals + 1;

        std::vector<MotionVector<> > points;
        points.resize(npoints);
        std::vector<double> radii;
        radii.resize(npoints);

        MotionFrame<> localframe;
        for (unsigned int ip = 0; ip < npoints; ++ip) {
            radii[ip] = 0.5 * mdiameter;
            points[ip] = localframe.GetPos();
            // compute displacement to next sphere:
            MotionFrame<> displacement;
            displacement.SetPos(MotionVector<>(realinterval, 0, 0));  // shift on x
            MotionQuaternion<> mrotU;
            mrotU.Q_from_AngY(realinterval * mtwistU);
            MotionQuaternion<> mrotV;
            mrotV.Q_from_AngX(realinterval * mtwistV);
            displacement.SetRot(mrotU % mrotV);  // rotate on z and y
            localframe.ConcatenatePostTransformation(displacement);
        }

        auto mbody = motion_types::make_shared<MotionBodyEasyClusterOfSpheres>(
            points, radii, density->GetRandom(), this->add_visualization_asset, this->add_collision_shape, material);

        // GetLog() << "Diameter:" << mdiameter << " length:" << mlength << " mass:" << mbody->GetMass() << "\n
        // inertiaXX" << mbody->GetInertiaXX() << "\n inertiaXY:" <<  mbody->GetInertiaXY() << "\n";

        mbody->SetCoord(mcoords);
        return mbody;
    };

    /// Since these worm-like structures are approximated with spheres,
    /// this settings tell how many spheres do you want along the line.
    /// To keep things more intuitive, this 'spacing' value means the
    /// following: spacing between spheres = diameter * spacing_factor.
    /// The lower, the more precise the approximation, but the more the
    /// computational time for collisions. Usually, good values are in 0.4-0.8 range.
    /// The spacing might be adjusted automatically to match the end of the shaving, btw.
    void SetSpheresSpacingFactor(double md) { spacing_factor = md; }
    /// 设置 statistical distribution for the diameter.
    void SetDiameterDistribution(std::shared_ptr<MotionDistribution> mdistr) { diameter = mdistr; }
    /// 设置 statistical distribution for the length/diameter ratio.
    void SetLengthRatioDistribution(std::shared_ptr<MotionDistribution> mdistr) { lengthratio = mdistr; }
    /// 设置 statistical distribution for the twist curvature of line (u direction). Curvature=1/radius
    void SetTwistDistributionU(std::shared_ptr<MotionDistribution> mdistr) { twistU = mdistr; }
    /// 设置 statistical distribution for the twist curvature of line (v direction). Curvature=1/radius
    void SetTwistDistributionV(std::shared_ptr<MotionDistribution> mdistr) { twistV = mdistr; }
    /// 设置 statistical distribution for the random density.
    void SetDensityDistribution(std::shared_ptr<MotionDistribution> mdistr) { density = mdistr; }

  private:
    double spacing_factor;
    std::shared_ptr<MotionDistribution> diameter;
    std::shared_ptr<MotionDistribution> twistU;
    std::shared_ptr<MotionDistribution> twistV;
    std::shared_ptr<MotionDistribution> lengthratio;
    std::shared_ptr<MotionDistribution> density;

    std::shared_ptr<MotionMaterialSurfaceNSC> material;
};

/// 类： generating spheres from different families,
/// each with given probability. It 'mixes' different
/// MotionRandomShapeGenerator sources (among these you can
/// also put other MotionRandomShapeCreatorFromFamilies to create
/// tree-like families).
/// This can be used to make bi-modal or multi-modal distributions,
/// for example suppose that you need a mixture of 30% spheres, with
/// their own size distribution, and 70% cubes, with their own distribution.
class MotionRandomShapeCreatorFromFamilies : public MotionRandomShapeCreator {
  public:
    MotionRandomShapeCreatorFromFamilies() {
        // defaults
        probability_mode = PARTICLE_PROBABILITY;

        Reset();
    }

    enum eChFamilyProbabilityMode {
        PARTICLE_PROBABILITY,
        MASS_PROBABILITY,
    };
    /// Function that creates a random MotionBody 粒子 each
    /// time it is called.

    virtual std::shared_ptr<MotionBody> RandomGenerate(MotionCoordsys<> mcoords) override {
        if (family_generators.size() == 0)
            throw MotionException("Error, cannot randomize particles from a zero length vector of samples");

        std::shared_ptr<MotionBody> sample;  // default null

        // normalize probability of already generated 粒子s
        generated_probability.resize(generated_stats.size());
        double sum = 0;
        for (unsigned int i = 0; i < generated_stats.size(); ++i) {
            sum += generated_stats[i];
        }
        if (sum > 0) {
            for (unsigned int i = 0; i < generated_stats.size(); ++i) {
                generated_probability[i] = generated_stats[i] / sum;
            }
        }
        // Scan families, starting from randomized index, and see which is
        // 'lagging behind'.
        unsigned int tested_family = (int)floor((double)(family_generators.size() - 1) * MotionRandom());
        unsigned int ntests = 0;
        while (true) {
            // windup tested family to scan all families if reached end
            if (tested_family >= family_generators.size())
                tested_family = 0;

            // it should never cycle more than once all the families, but for more safety:
            if (ntests >= family_generators.size())
                break;

            if (generated_probability[tested_family] < family_probability[tested_family])
                break;  // Found family to be incremented!

            ++ntests;
            ++tested_family;
        }

        // Generate 粒子
        sample = family_generators[tested_family]->RandomGenerateAndCallbacks(mcoords);

        if (probability_mode == PARTICLE_PROBABILITY)
            generated_stats[tested_family] += 1;
        if (probability_mode == MASS_PROBABILITY)
            generated_stats[tested_family] += sample->GetMass();

        sample->SetCoord(mcoords);
        return sample;
    };

    /// Call this BEFORE adding a set of samples via AddSample()
    void Reset() {
        family_probability.clear();
        cumulative_probability.clear();
        generated_stats.clear();
        generated_probability.clear();
        sum = 0;
        family_generators.clear();
    }
    /// Call this multiple times to add a set of samples.
    /// Each sample is a body with a given probability.
    /// Finally, use Setup() after you used	AddSample N times
    /// The sum of probabilities should be 1; otherwise will be normalized.
    void AddFamily(std::shared_ptr<MotionRandomShapeCreator> family_generator, double mprobability) {
        family_probability.push_back(mprobability);
        sum += mprobability;
        cumulative_probability.push_back(sum);
        family_generators.push_back(family_generator);
        generated_stats.push_back(0.);
        generated_probability.push_back(0.);
    }
    /// Call this when you finished adding samples via AddSample()
    void Setup() {
        if (family_probability.size() == 0)
            return;
        // normalize if integral of atomic probabilities not unitary
        double scale = 1.0 / sum;
        for (unsigned int i = 0; i < family_probability.size(); ++i) {
            family_probability[i] *= scale;
            cumulative_probability[i] *= scale;
            generated_stats[i] = 0.;
            generated_probability[i] = 0.;
        }
    }
    /// Choose how the probability of each family must be considered:
    /// either in terms of number of 粒子s, as by default,
    /// or either in terms of mass.
    void SetProbabilityMode(eChFamilyProbabilityMode mymode) {
        this->probability_mode = mymode;
        for (unsigned int i = 0; i < generated_stats.size(); ++i) {
            generated_stats[i] = 0.;
            generated_probability[i] = 0.;
        }
    }
    /// Report if the probability of each family is in terms of n.of 粒子s or mass
    eChFamilyProbabilityMode GetProbabilityMode() { return this->probability_mode; }

    /// For debugging. For various reasons (ex. very odd masses in generated 粒子s), especially with a
    /// small number of 粒子s, the desired percentuals of masses or n.of 粒子s for
    /// the families are only approximated. Use this vector to get the actual percentuals obtained so far.
    std::vector<double>& GetObtainedPercentuals() { return generated_probability; }

  private:
    eChFamilyProbabilityMode probability_mode;
    std::vector<double> family_probability;
    std::vector<double> cumulative_probability;
    std::vector<double> generated_stats;
    std::vector<double> generated_probability;
    double sum;
    std::vector<std::shared_ptr<MotionRandomShapeCreator> > family_generators;
};

}  // end of namespace particlefactory
}  // end of namespace motion

#endif
