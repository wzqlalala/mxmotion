#ifndef MOTION_ARCHIVEJSON_H
#define MOTION_ARCHIVEJSON_H

#include "motion/serialization/Archive.h"
#include "motion/core/Log.h"
#include "motion/core/Mathematics.h"

#include "motion/third_party/rapidjson/document.h"
#include "motion/third_party/rapidjson/prettywriter.h"
#include "motion/third_party/rapidjson/filereadstream.h"
#include "motion/third_party/rapidjson/filewritestream.h"

#include <stack>
#include <fstream>
#include <iostream>
#include <sstream>

namespace motion {


///
/// This is a class for serializing to JSON
///

class  MotionArchiveOutJSON : public MotionArchiveOut {
  public:

      MotionArchiveOutJSON( MotionStreamOutAsciiFile& mostream) {
          ostream = &mostream;
          
          (*ostream) << "{ ";
          ++tablevel;

          tablevel = 1;
          nitems.push(0);
          is_array.push(false);
      };

      virtual ~MotionArchiveOutJSON() {
          --tablevel;
          nitems.pop();
          is_array.pop();

          (*ostream) << "\n}\n";
      };

      void indent() {
          for (int i=0; i<tablevel; ++i)
              (*ostream) << "\t";
      }

      void comma_cr() {
          if (this->nitems.top() > 0) {
            (*ostream) << ",";
          } 
          (*ostream) << "\n";
      }

      virtual void out     (MotionNameValue<bool> bVal) {
            comma_cr();
            indent();
            if (is_array.top()==false) 
                (*ostream) << "\"" << bVal.name() << "\"" << "\t: ";
            if (bVal.value())
                (*ostream) << "true";
            else
                (*ostream) << "false";
            ++nitems.top();
      }
      virtual void out     (MotionNameValue<int> bVal) {
            comma_cr();
            indent();
            if (is_array.top()==false)
                (*ostream) << "\"" << bVal.name() << "\"";
            (*ostream) << "\t: ";
            (*ostream) << bVal.value();
            ++nitems.top();
      }
      virtual void out     (MotionNameValue<double> bVal) {
            comma_cr();
            indent();
            if (is_array.top()==false)
                (*ostream) << "\"" << bVal.name() << "\"" << "\t: ";
            (*ostream) << bVal.value();
            ++nitems.top();
      }
      virtual void out     (MotionNameValue<float> bVal){
            comma_cr();
            indent();
            if (is_array.top()==false)
                (*ostream) << "\"" << bVal.name() << "\"" << "\t: ";
            (*ostream) << bVal.value();
            ++nitems.top();
      }
      virtual void out     (MotionNameValue<char> bVal){
            comma_cr();
            indent();
            if (is_array.top()==false)
                (*ostream) << "\"" << bVal.name() << "\"" << "\t: ";
            (*ostream) << (int)bVal.value();
            ++nitems.top();
      }
      virtual void out     (MotionNameValue<unsigned int> bVal){
            comma_cr();
            indent();
            if (is_array.top()==false)
                (*ostream) << "\"" << bVal.name() << "\"" << "\t: ";
            (*ostream) << bVal.value();
            ++nitems.top();
      }
      virtual void out     (MotionNameValue<const char*> bVal){
            comma_cr();
            indent();
            if (is_array.top()==false)
                (*ostream) << "\"" << bVal.name()  << "\"" << "\t: ";
            (*ostream) << "\"" << bVal.value() << "\"";
            ++nitems.top();
      }
      virtual void out     (MotionNameValue<std::string> bVal){
            comma_cr();
            indent();
            if (is_array.top()==false)
                (*ostream) << "\"" << bVal.name() << "\"" << "\t: ";
            (*ostream) << "\"" << bVal.value() << "\"";
            ++nitems.top();
      }
      virtual void out     (MotionNameValue<unsigned long> bVal){
            comma_cr();
            indent();
            if (is_array.top()==false)
                (*ostream) << "\"" << bVal.name() << "\"" << "\t: ";
            (*ostream) << bVal.value();
            ++nitems.top();
      }
      virtual void out     (MotionNameValue<unsigned long long> bVal){
            comma_cr();
            indent();
            if (is_array.top()==false)
                (*ostream) << "\"" << bVal.name() << "\"" << "\t: ";
            (*ostream) << bVal.value();
            ++nitems.top();
      }
      virtual void out     (MotionNameValue<MotionEnumMapperBase> bVal) {
            comma_cr();
            indent();
            if (is_array.top()==false)
                (*ostream) << "\"" << bVal.name() << "\"" << "\t: ";
            std::string mstr = bVal.value().GetValueAsString();
            (*ostream) << "\"" << mstr << "\"";
            ++nitems.top();
      }

      virtual void out_array_pre (MotionValue& bVal, size_t msize) {
            comma_cr();
            if (is_array.top()==false)
            {
                indent();
                (*ostream) << "\"" << bVal.name() << "\"" << "\t: ";
            }
            (*ostream) << "\n";
            indent();
            (*ostream) << "[ ";

            ++tablevel;
            nitems.push(0);
            is_array.push(true);
      }
      virtual void out_array_between (MotionValue& bVal, size_t msize) {

      }
      virtual void out_array_end (MotionValue& bVal, size_t msize) {
            --tablevel;
            nitems.pop();
            is_array.pop();

            (*ostream) << "\n";
            indent();
            (*ostream) << "]";
            ++nitems.top();
      }

        // for custom c++ objects:
      virtual void out     (MotionValue& bVal, bool tracked, size_t obj_ID) {
            comma_cr();
            if (is_array.top()==false)
            {
                indent();
                (*ostream) << "\"" << bVal.name() << "\"" << "\t: \n";
            }
            indent();
            (*ostream) << "{";
            
            ++tablevel;
            nitems.push(0);
            is_array.push(false);

            if(tracked) {
                comma_cr();
                indent();
                (*ostream) << "\"_object_ID\"\t: "  << obj_ID;
                ++nitems.top();
            }

            bVal.CallArchiveOut(*this);
            
            --tablevel;
            nitems.pop();
            is_array.pop();
            
            (*ostream) << "\n";
            indent();
            (*ostream) << "}";
            ++nitems.top();
      }


      virtual void out_ref          (MotionValue& bVal,  bool already_inserted, size_t obj_ID, size_t ext_ID)  {
          const char* classname = bVal.GetClassRegisteredName().c_str();
          comma_cr();
		  if (is_array.top() == false) {
			  indent();
			  (*ostream) << "\"" << bVal.name() << "\"" << "\t: \n";
		  }
          indent();
          (*ostream) << "{ ";
          
          ++tablevel;
          nitems.push(0);
          is_array.push(false);

          if(strlen(classname)>0) {
              comma_cr();
              indent();
              (*ostream) << "\"_type\"\t: "  << "\"" << classname << "\"";
              ++nitems.top();
          }
          
          if (!already_inserted) {
            comma_cr();
            indent();
            (*ostream) << "\"_object_ID\"\t: "  << obj_ID;
            ++nitems.top();
          
            // New Object, we have to full serialize it
            bVal.CallArchiveOutConstructor(*this);
            bVal.CallArchiveOut(*this);
          } else {
              if (obj_ID || bVal.IsNull() ) {
                comma_cr();
                indent();
                (*ostream) << "\"_reference_ID\"\t: "  << obj_ID;
                ++nitems.top();
              }
              if (ext_ID) {
                comma_cr();
                indent();
                (*ostream) << "\"_external_ID\"\t: "  << ext_ID;
                ++nitems.top();
              }
          }
          --tablevel;
          nitems.pop();
          is_array.pop();

          (*ostream) << "\n";
          indent();
          (*ostream) << "}";
          ++nitems.top();
      }

  protected:
      int tablevel;
      MotionStreamOutAsciiFile* ostream;
      std::stack<int> nitems;
      std::stack<bool> is_array;
};





///
/// This is a class for deserializing from JSON archives
///


class  MotionArchiveInJSON : public MotionArchiveIn {
  public:

      MotionArchiveInJSON( MotionStreamInAsciiFile& mistream) {
            istream = &mistream;

            std::stringstream buffer;
			buffer << istream->GetFstream().rdbuf();
			std::string mstr = buffer.str();
			const char* stringbuffer = mstr.c_str();

			document.Parse<0>( stringbuffer );
			if (document.HasParseError()) {
				std::string errstrA( (const char*)(&stringbuffer[MotionMax((int)document.GetErrorOffset()-10,0)]) ); errstrA.resize(10);
				std::string errstrB( (const char*)(&stringbuffer[document.GetErrorOffset()]) ); errstrB.resize(20);
				throw (MotionExceptionArchive("the file has bad JSON syntax," + std::to_string(document.GetParseError()) + " \n\n[...]" + errstrA + " <--- " + errstrB + "[...]\n" ));
			}
			if (!document.IsObject())
				throw (MotionExceptionArchive("the file is not a valid JSON document"));

            level = &document;
            levels.push(level);
            is_array.push(false);

            tolerate_missing_tokens = false;
      }

      virtual ~MotionArchiveInJSON() {}

      rapidjson::Value* GetValueFromNameOrArray(const char* mname)
      {
          rapidjson::Value* mval = nullptr;
          if (this->is_array.top() == true) {
              if (!level->IsArray()) {throw (MotionExceptionArchive( "Cannot retrieve from ID num in non-array object."));}
              mval = &(*level)[this->array_index.top()];
          } else {
              if (level->HasMember(mname))
                  mval = &(*level)[mname];
              else { token_notfound(mname);}
          }
          return mval;
      }

      virtual void in     (MotionNameValue<bool> bVal) {
            rapidjson::Value* mval = GetValueFromNameOrArray(bVal.name());
		    if (!mval->IsBool()) {throw (MotionExceptionArchive( "Invalid true/false flag after '"+std::string(bVal.name())+"'"));}
			bVal.value() = mval->GetBool();
      }
      virtual void in     (MotionNameValue<int> bVal) {
            rapidjson::Value* mval = GetValueFromNameOrArray(bVal.name());
			if (!mval->IsInt()) {throw (MotionExceptionArchive( "Invalid integer number after '"+std::string(bVal.name())+"'"));}
			bVal.value() = mval->GetInt();
      }
      virtual void in     (MotionNameValue<double> bVal) {
            rapidjson::Value* mval = GetValueFromNameOrArray(bVal.name());
		    if (!mval->IsNumber()) {throw (MotionExceptionArchive( "Invalid number after '"+std::string(bVal.name())+"'"));}
			bVal.value() = mval->GetDouble();
      }
      virtual void in     (MotionNameValue<float> bVal){
            rapidjson::Value* mval = GetValueFromNameOrArray(bVal.name());
			if (!mval->IsNumber()) {throw (MotionExceptionArchive( "Invalid number after '"+std::string(bVal.name())+"'"));}
			bVal.value() = (float)mval->GetDouble();
      }
      virtual void in     (MotionNameValue<char> bVal){
            rapidjson::Value* mval = GetValueFromNameOrArray(bVal.name());
			if (!mval->IsInt()) {throw (MotionExceptionArchive( "Invalid char code after '"+std::string(bVal.name())+"'"));}
			bVal.value() = (char)mval->GetInt();
      }
      virtual void in     (MotionNameValue<unsigned int> bVal){
            rapidjson::Value* mval = GetValueFromNameOrArray(bVal.name());
			if (!mval->IsUint()) {throw (MotionExceptionArchive( "Invalid unsigned integer number after '"+std::string(bVal.name())+"'"));}
			bVal.value() = mval->GetUint();
      }
      virtual void in     (MotionNameValue<std::string> bVal){
            rapidjson::Value* mval = GetValueFromNameOrArray(bVal.name());
            if (!mval->IsString()) {throw (MotionExceptionArchive( "Invalid string after '"+std::string(bVal.name())+"'"));}
			bVal.value() = mval->GetString();
      }
      virtual void in     (MotionNameValue<unsigned long> bVal){
            rapidjson::Value* mval = GetValueFromNameOrArray(bVal.name());
            if (!mval->IsUint64()) {throw (MotionExceptionArchive( "Invalid unsigned long number after '"+std::string(bVal.name())+"'"));}
			bVal.value() = (unsigned long)mval->GetUint64();
      }
      virtual void in     (MotionNameValue<unsigned long long> bVal){
            rapidjson::Value* mval = GetValueFromNameOrArray(bVal.name());
            if (!mval->IsUint64()) {throw (MotionExceptionArchive( "Invalid unsigned long long number after '"+std::string(bVal.name())+"'"));}
			bVal.value() = mval->GetUint64();
      }
      virtual void in     (MotionNameValue<MotionEnumMapperBase> bVal) {
            rapidjson::Value* mval = GetValueFromNameOrArray(bVal.name());
            if (!mval->IsString()) {throw (MotionExceptionArchive( "Invalid string after '"+std::string(bVal.name())+"'"));}
			std::string mstr = mval->GetString();
            if (!bVal.value().SetValueAsString(mstr)) {throw (MotionExceptionArchive( "Not recognized enum type '"+mstr+"'"));}
      }

         // for wrapping arrays and lists
      virtual void in_array_pre (const char* name, size_t& msize) {
            rapidjson::Value* mval = GetValueFromNameOrArray(name);
            if (!mval->IsArray()) {throw (MotionExceptionArchive( "Invalid array [...] after '"+std::string(name)+"'"));}
            msize = mval->Size();
            this->levels.push(mval);
            this->level = this->levels.top();
            this->is_array.push(true);
            this->array_index.push(0);
      }
      virtual void in_array_between (const char* name) {
          ++this->array_index.top();
      }
      virtual void in_array_end (const char* name) {
          this->levels.pop();
          this->level = this->levels.top();
          this->is_array.pop();
          this->array_index.pop();
      }

        //  for custom c++ objects:
      virtual void in     (MotionNameValue<MotionFunctorArchiveIn> bVal) {
            rapidjson::Value* mval = GetValueFromNameOrArray(bVal.name());
            if (!mval->IsObject()) {throw (MotionExceptionArchive( "Invalid object {...} after '"+std::string(bVal.name())+"'"));}

            if (bVal.flags() & NVP_TRACK_OBJECT){
              bool already_stored; size_t obj_ID;
              PutPointer(bVal.value().GetRawPtr(), already_stored, obj_ID);  
            }
            
            this->levels.push(mval);
            this->level = this->levels.top();
            this->is_array.push(false);

	        bVal.value().CallArchiveIn(*this);

            this->levels.pop();
            this->level = this->levels.top();
            this->is_array.pop();
      }

        // for objects to construct, return non-null ptr if new object, return null ptr if just reused obj
      virtual void* in_ref          (MotionNameValue<MotionFunctorArchiveIn> bVal)
      {
            void* new_ptr = nullptr;

            rapidjson::Value* mval = GetValueFromNameOrArray(bVal.name());
            if (!mval->IsObject()) {throw (MotionExceptionArchive( "Invalid object {...} after '"+std::string(bVal.name())+"'"));}
            this->levels.push(mval);
            this->level = this->levels.top();
            this->is_array.push(false);

            std::string cls_name = "";
            if (bVal.value().IsPolymorphic()) {
                if (level->HasMember("_type")) {
                    if (!(*level)["_type"].IsString()) {throw (MotionExceptionArchive( "Invalid string after '"+std::string(bVal.name())+"'"));}
                    cls_name = (*level)["_type"].GetString();
                }
            }
            bool is_reference = false;
            size_t ref_ID = 0;
            if (level->HasMember("_reference_ID")) {
                if (!(*level)["_reference_ID"].IsUint64()) {throw (MotionExceptionArchive( "Invalid number after '"+std::string(bVal.name())+"'"));}
                ref_ID = (*level)["_reference_ID"].GetUint64();
                is_reference = true;
            }
            size_t ext_ID = 0;
            if (level->HasMember("_external_ID")) {
                if (!(*level)["_external_ID"].IsUint64()) {throw (MotionExceptionArchive( "Invalid number after '"+std::string(bVal.name())+"'"));}
                ext_ID = (*level)["_external_ID"].GetUint64();
                is_reference = true;
            }

            if (!is_reference) {
                // 2) Dynamically create 
                // call new(), or deserialize constructor params+call new():
                bVal.value().CallArchiveInConstructor(*this, cls_name.c_str());
            
                if (bVal.value().GetRawPtr()) {
                    bool already_stored; size_t obj_ID;
                    PutPointer(bVal.value().GetRawPtr(), already_stored, obj_ID);
                    // 3) Deserialize
                    bVal.value().CallArchiveIn(*this);
                } else {
                    throw(MotionExceptionArchive("Archive cannot create object " + std::string(bVal.name()) +"\n"));
                }
                new_ptr = bVal.value().GetRawPtr();
            } 
            else {
                if (this->internal_id_ptr.find(ref_ID) == this->internal_id_ptr.end()) {
                    throw (MotionExceptionArchive( "In object '" + std::string(bVal.name()) +"' the _reference_ID " + std::to_string((int)ref_ID) +" is not a valid number." ));
                }
                bVal.value().SetRawPtr(internal_id_ptr[ref_ID]);

                if (ext_ID) {
                    if (this->external_id_ptr.find(ext_ID) == this->external_id_ptr.end()) {
                        throw (MotionExceptionArchive( "In object '" + std::string(bVal.name()) +"' the _external_ID " + std::to_string((int)ext_ID) +" is not valid." ));
                    }
                    bVal.value().SetRawPtr(external_id_ptr[ext_ID]);
                }
            }
            this->levels.pop();
            this->level = this->levels.top();
            this->is_array.pop();

            return new_ptr;
      }


        /// By default, if a token is missing (respect to those required by << deserialization in c++) 
        /// an exception is thrown. This function can deactivate the exception throwing, so 
        /// the default c++ variables values are left, if no token is found.
      void SetTolerateMissingTokens(bool mtol) { tolerate_missing_tokens = mtol;}

  protected:

      void token_notfound(const char* mname) {
          if (!tolerate_missing_tokens)
            throw (MotionExceptionArchive( "Cannot find '"+std::string(mname)+"'"));
      }

      MotionStreamInAsciiFile* istream;
      rapidjson::Document document;
      rapidjson::Value* level;
      std::stack<rapidjson::Value*> levels; 
      std::stack<bool> is_array;
      std::stack<int>  array_index;
      bool tolerate_missing_tokens;   
};

}  // end namespace motion

#endif
