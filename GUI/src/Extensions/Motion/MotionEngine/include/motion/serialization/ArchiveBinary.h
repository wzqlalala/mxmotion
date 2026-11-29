#ifndef MOTION_ARCHIVEBINARY_H
#define MOTION_ARCHIVEBINARY_H

#include "motion/serialization/Archive.h"
#include "motion/core/Log.h"

namespace motion {

///
/// This is a class for serializing to binary archives
///

class  MotionArchiveOutBinary : public MotionArchiveOut {
  public:

      MotionArchiveOutBinary( MotionStreamOutBinary& mostream) {
          ostream = &mostream;
      };

      virtual ~MotionArchiveOutBinary() {};

      virtual void out     (MotionNameValue<bool> bVal) {
            (*ostream) << bVal.value();
      }
      virtual void out     (MotionNameValue<int> bVal) {
            (*ostream) << bVal.value();
      }
      virtual void out     (MotionNameValue<double> bVal) {
            (*ostream) << bVal.value();
      }
      virtual void out     (MotionNameValue<float> bVal){
            (*ostream) << bVal.value();
      }
      virtual void out     (MotionNameValue<char> bVal){
            (*ostream) << bVal.value();
      }
      virtual void out     (MotionNameValue<unsigned int> bVal){
            (*ostream) << bVal.value();
      }
      virtual void out     (MotionNameValue<const char*> bVal){
            (*ostream) << bVal.value();
      }
      virtual void out     (MotionNameValue<std::string> bVal){
            (*ostream) << bVal.value();
      }
      virtual void out     (MotionNameValue<unsigned long> bVal){
            (*ostream) << bVal.value();
      }
      virtual void out     (MotionNameValue<unsigned long long> bVal){
            (*ostream) << bVal.value();
      }
      virtual void out     (MotionNameValue<MotionEnumMapperBase> bVal) {
            (*ostream) << bVal.value().GetValueAsInt();
      }

      virtual void out_array_pre (MotionValue& bVal, size_t msize) {
            (*ostream) << msize;
      }
      virtual void out_array_between (MotionValue& bVal, size_t msize) {}
      virtual void out_array_end (MotionValue& bVal, size_t msize) {}


        // for custom c++ objects:
      virtual void out     (MotionValue& bVal, bool tracked, size_t obj_ID) {
          bVal.CallArchiveOut(*this);
      }


      virtual void out_ref          (MotionValue& bVal, bool already_inserted, size_t obj_ID, size_t ext_ID) 
      {
          const char* classname = bVal.GetClassRegisteredName().c_str();
          if (!already_inserted) {
            // New Object, we have to full serialize it
            std::string str(classname); 
            (*ostream) << str;    
            bVal.CallArchiveOutConstructor(*this);
            bVal.CallArchiveOut(*this);
          } else {
              if (obj_ID || bVal.IsNull() ) {
                // Object already in list. Only store obj_ID as ID
                std::string str("oID");
                (*ostream) << str;       // serialize 'this was already saved' info as "oID" string
                (*ostream) << obj_ID;    // serialize obj_ID in pointers vector as ID
              }
              if (ext_ID) {
                // Object is external. Only store ref_ID as ID
                std::string str("eID");
                (*ostream) << str;       // serialize info as "eID" string
                (*ostream) << ext_ID;    // serialize ext_ID in pointers vector as ID
              }
          }
      }

  protected:
      MotionStreamOutBinary* ostream;
};





///
/// This is a class for serializing from binary archives
///

class  MotionArchiveInBinary : public MotionArchiveIn {
  public:

      MotionArchiveInBinary( MotionStreamInBinary& mistream) {
          istream = &mistream;
      };

      virtual ~MotionArchiveInBinary() {};

      virtual void in     (MotionNameValue<bool> bVal) {
            (*istream) >> bVal.value();
      }
      virtual void in     (MotionNameValue<int> bVal) {
            (*istream) >> bVal.value();
      }
      virtual void in     (MotionNameValue<double> bVal) {
            (*istream) >> bVal.value();
      }
      virtual void in     (MotionNameValue<float> bVal){
            (*istream) >> bVal.value();
      }
      virtual void in     (MotionNameValue<char> bVal){
            (*istream) >> bVal.value();
      }
      virtual void in     (MotionNameValue<unsigned int> bVal){
            (*istream) >> bVal.value();
      }
      virtual void in     (MotionNameValue<std::string> bVal){
            (*istream) >> bVal.value();
      }
      virtual void in     (MotionNameValue<unsigned long> bVal){
            (*istream) >> bVal.value();
      }
      virtual void in     (MotionNameValue<unsigned long long> bVal){
            (*istream) >> bVal.value();
      }
      virtual void in     (MotionNameValue<MotionEnumMapperBase> bVal) {
            int foo;
            (*istream) >>  foo;
            bVal.value().SetValueAsInt(foo);
      }
         // for wrapping arrays and lists
      virtual void in_array_pre (const char* name, size_t& msize) {
            (*istream) >> msize;
      }
      virtual void in_array_between (const char* name) {}
      virtual void in_array_end (const char* name) {}

        //  for custom c++ objects:
      virtual void in     (MotionNameValue<MotionFunctorArchiveIn> bVal) {
          if (bVal.flags() & NVP_TRACK_OBJECT){
              bool already_stored; size_t obj_ID;
              PutPointer(bVal.value().GetRawPtr(), already_stored, obj_ID);
          }
          bVal.value().CallArchiveIn(*this);
      }

      virtual void* in_ref          (MotionNameValue<MotionFunctorArchiveIn> bVal)
      {
          void* new_ptr = nullptr;

          std::string cls_name;
          (*istream) >> cls_name;

          if (cls_name == "oID") {
            size_t obj_ID = 0;
            //  Was a shared object: just get the pointer to already-retrieved
            (*istream) >> obj_ID;

            if (this->internal_id_ptr.find(obj_ID) == this->internal_id_ptr.end()) 
                    throw (MotionExceptionArchive( "In object '" + std::string(bVal.name()) +"' the reference ID " + std::to_string((int)obj_ID) +" is not a valid number." ));

            bVal.value().SetRawPtr(internal_id_ptr[obj_ID]);
          }
          else if (cls_name == "eID") {
            size_t ext_ID = 0;
            // Was an external object: just get the pointer to external
            (*istream) >> ext_ID;

            if (this->external_id_ptr.find(ext_ID) == this->external_id_ptr.end()) 
                    throw (MotionExceptionArchive( "In object '" + std::string(bVal.name()) +"' the external reference ID " + std::to_string((int)ext_ID) +" cannot be rebuilt." ));

            bVal.value().SetRawPtr(external_id_ptr[ext_ID]);
          }
          else {
            // Dynamically create (no class factory will be invoked for non-polymorphic obj):
            // call new(), or deserialize constructor params+call new():
            bVal.value().CallArchiveInConstructor(*this, cls_name.c_str()); 

            if (bVal.value().GetRawPtr()) {
                bool already_stored; size_t obj_ID;
                PutPointer(bVal.value().GetRawPtr(), already_stored, obj_ID);
                // 3) Deserialize
                bVal.value().CallArchiveIn(*this);
            } else {
                throw(MotionExceptionArchive("Archive cannot create object" + cls_name + "\n"));
            }
            new_ptr = bVal.value().GetRawPtr();
          } 

          return new_ptr;
      }

  protected:
      MotionStreamInBinary* istream;
};

}  // end namespace motion

#endif
