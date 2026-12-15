#ifndef MOTION_External_DRIVER_H
#define MOTION_External_DRIVER_H

#include "motion/vehicle/Driver.h"
#include "motion/utils/Socket.h"

#include "motion/third_party/rapidjson/writer.h"
#include "motion/third_party/rapidjson/document.h"
#include "motion/third_party/rapidjson/stringbuffer.h"

#include <functional>
#include <array>

// Take care of Microsoft global definition
#ifdef _WIN32
    #ifdef GetObject
        #undef GetObject
    #endif
#endif

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_driver
/// @{

class MotionJSONWriter;
class MotionJSONReader;

/// Driver
class MOTION_VEHICLE_API MotionExternalDriver : public MotionDriver {
  public:
    MotionExternalDriver(MotionVehicle& vehicle, int port);
    virtual ~MotionExternalDriver();

    /// Update the state of this driver system at the current time.
    virtual void Synchronize(double time) override;

    // ---------
    // Generator
    // ---------

    class MOTION_VEHICLE_API DataGeneratorFunctor {
      public:
        DataGeneratorFunctor(const std::string& type, const std::string& id) : type(type), id(id) {}
        virtual ~DataGeneratorFunctor() {}

        virtual void Serialize(MotionJSONWriter& writer) = 0;
        virtual bool HasData() { return true; }

        std::string type;
        std::string id;
    };

    /// Add a data generator that is used to send data.
    /// On each Synchronize, generators are invoked based on their update rate,
    /// and data is sent to the client (external control stack).
    void AddDataGenerator(std::shared_ptr<DataGeneratorFunctor> functor, float updateRate = -1);

    // ------
    // Parser
    // ------

    class MOTION_VEHICLE_API DataParserFunctor {
      public:
        DataParserFunctor(const std::string& type) : type(type) {}
        virtual ~DataParserFunctor() {}

        virtual void Deserialize(MotionJSONReader& reader) = 0;

        std::string type;
    };

    /// Add a data parser that is used when receiving data.
    /// On each Synchronize, parser are invoked based on the messages that are received
    void AddDataParser(std::shared_ptr<DataParserFunctor> functor);

  protected:
    /// Exchange data with the client, by sending a
    /// vector of floating point values over TCP socket
    /// connection (values are double precision, little endian, 4 bytes each)
    /// Simulator actual time is also passed as first value.
    bool SendData(double time);

    /// Exchange data with the client, by receiving a
    /// vector of floating point values over TCP socket
    /// connection (values are double precision, little endian, 4 bytes each)
    /// External time is also received as first value.
    bool ReceiveData();

    /// Wait for a client to connect to the interface,
    /// on a given port, and wait until not connected.
    /// \a port is a free port number, for example 50009.
    bool WaitConnection(int port);

  private:
    motion::utils::MotionSocketFramework m_framework;
    motion::utils::MotionSocketTCP* m_server;
    motion::utils::MotionSocketTCP* m_client;
    int m_port;

    struct DataGenerator {
        std::shared_ptr<DataGeneratorFunctor> functor;  ///< generates the data to be sent elsewhere
        float updateRate;                               ///< sensor update rate
        unsigned int numLaunches;                       ///< number of times the generator been updated
        float lastTimeUpdated;                          ///< time since previous update

        std::string type;  ///< the type used to unparse on receive
        std::string id;    ///< the name of the message type (for duplicate types)
    };
    std::vector<DataGenerator> m_generators;

    struct DataParser {
        std::shared_ptr<DataParserFunctor> functor;  ///< generates the data to be sent elsewhere

        std::string type;  ///< the type used to unparse on receive
    };
    std::map<std::string, DataParser> m_parsers;
};

/**
 * This is a helper class to generate serialized JSON messages that can be passed to/from Motion. The expectation the
 * replciate class for this object should be used on the Motion side
 *
 * This works as follows:
 * - The MotionJSONWriter implements << operators that correspond to the types provided by rapidjson
 * - The MotionJSONWriter is responsible for interacting with rapidjson, generating JSON buffers that are suitable to be
 * read on the other side
 */
class MOTION_VEHICLE_API MotionJSONWriter {
  public:
    MotionJSONWriter();

    //  Operators

    MotionJSONWriter& operator<<(bool v);
    MotionJSONWriter& operator<<(const int v);
    MotionJSONWriter& operator<<(const long int v);
    MotionJSONWriter& operator<<(const double v);
    MotionJSONWriter& operator<<(unsigned int v);
    MotionJSONWriter& operator<<(const char* v);
    MotionJSONWriter& operator<<(std::string& v);
    MotionJSONWriter& operator<<(const std::string& v);
    MotionJSONWriter& operator<<(unsigned long v);
    MotionJSONWriter& operator<<(unsigned long long v);
    MotionJSONWriter& operator<<(MotionVector<> v);
    MotionJSONWriter& operator<<(MotionQuaternion<> v);
    MotionJSONWriter& operator<<(MotionJSONWriter&) { return *this; }

    MotionJSONWriter& Key(const std::string& v);

    MotionJSONWriter& PointerAsString(size_t v, unsigned int len);

    MotionJSONWriter& StartObject(const std::string& type, const std::string& id);
    MotionJSONWriter& EndObject();

    std::string Finish();

  private:
    rapidjson::StringBuffer m_buffer;
    rapidjson::Writer<rapidjson::StringBuffer> m_writer;
};

// ------------------------------------------------------------------------------------

class MOTION_VEHICLE_API MotionJSONReader {
  public:
    MotionJSONReader();

    void Parse(const std::string& message);

    //  Operators

    MotionJSONReader& operator>>(bool& v);
    MotionJSONReader& operator>>(int& v);
    MotionJSONReader& operator>>(long int& v);
    MotionJSONReader& operator>>(double& v);
    MotionJSONReader& operator>>(float& v);
    MotionJSONReader& operator>>(unsigned int& v);
    MotionJSONReader& operator>>(std::string& v);
    MotionJSONReader& operator>>(unsigned long& v);
    MotionJSONReader& operator>>(unsigned long long& v);
    MotionJSONReader& operator>>(std::array<double, 3>& v);
    MotionJSONReader& operator>>(std::array<double, 4>& v);
    MotionJSONReader& operator>>(MotionJSONReader&) { return *this; }

    // Primarily for Python users

    bool GetBool();
    int GetInt();
    long int GetLongInt();
    double GetDouble();
    float GetFloat();
    unsigned int GetUint();
    std::string GetString();

    MotionJSONReader& Next();
    MotionJSONReader& Back();

    MotionJSONReader& StartObject();
    MotionJSONReader& GetObject();
    MotionJSONReader& EndObject();

    bool HasMembers();

  private:
    rapidjson::Document m_d;
    rapidjson::Value::ConstValueIterator m_arr_iterator;
    rapidjson::Value::ConstMemberIterator m_obj_iterator;
};

/// @} vehicle_driver

}  // end namespace vehicle
}  // end namespace motion

#endif
