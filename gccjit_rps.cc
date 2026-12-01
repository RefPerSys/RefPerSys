/****************************************************************
 * file RefPerSys/gccjit_rps.cc
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Description:
 *      This file is part of the Reflective Persistent System.
 *
 *      It has the code for machine code generation using libgccjit.
 *      See also https://gcc.gnu.org/onlinedocs/jit/
 *
 * Author(s):
 *      Basile Starynkevitch, France       <basile@starynkevitch.net>
 *      Niklas Rozencrantz, Sweden         <niklasro@gmail.com>>
 *
 * former indian contributors:
 *      (Abhishek Chakravarti,  Nimesh Neema)
 *
 *      © Copyright (C) 2023 - 2026 The Reflective Persistent System Team
 *      team@refpersys.org & http://refpersys.org/
 *
 * License:
 *    This program is free software: you can redistribute it and/or modify
 *    it under the terms of the GNU General Public License as published by
 *    the Free Software Foundation, either version 3 of the License, or
 *    (at your option) any later version.
 *
 *    This program is distributed in the hope that it will be useful,
 *    but WITHOUT ANY WARRANTY; without even the implied warranty of
 *    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *    GNU General Public License for more details.
 *
 *    You should have received a copy of the GNU General Public License
 *    along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * Notice:
 *    See also companion file cppgen_rps.cc for C++ code generation.
 *    See https://lists.gnu.org/archive/html/lightning/2024-09/msg00010.html
 ************************************************************************/

#include "refpersys.hh"

#include "libgccjit.h"

// the C++ API of libgccjit is likely to be deprecated in Dec. 2024
// See https://gcc.gnu.org/pipermail/jit/2024q4/001955.html
//#include "libgccjit++.h"

extern "C" const char rps_gccjit_gitid[];
const char rps_gccjit_gitid[]= RPS_GITID;


extern "C" const char rps_gccjit_shortgitid[];
const char rps_gccjit_shortgitid[]= RPS_SHORTGITID;


extern "C" const char rps_gccjit_basename[];
const char rps_gccjit_basename[]= RPS_BASENAME;

extern "C" const char rps_gccjit_baseid[];
const char rps_gccjit_baseid[]= RPS_BASEID;

extern "C" char rps_gccjit_tmp_dirpath[rps_path_byte_size];
char rps_gccjit_tmp_dirpath[rps_path_byte_size];

extern "C" const std::string rps_gccjit_prefix_struct;
const std::string rps_gccjit_prefix_struct="_rps_STRUCT";

extern "C" const std::string rps_gccjit_prefix_field;
const std::string rps_gccjit_prefix_field="_rps_FIELD";

extern "C" void rpsldpy_gccjit(Rps_ObjectZone*obz, Rps_Loader*ld, const Json::Value& jv, Rps_Id spacid, unsigned lineno);


enum class Rps_GccJitType
{
    gjit__NONE,
    gjit_ScalarType,
    gjit_NumberType,
    gjit_PtrType,
    gjit_StructType,
    gjit_Field,
    gjit_Function,
    gjit_Block,
    gjit_Rvalue,
    gjit_Param,
    gjit_LeftValue,
    gjit_Cast,
    gjit_Asm,
    git__LAST
};

/// payload for GNU libgccjit code generation:
class Rps_PayloadGccjit : public Rps_Payload
{
    friend void rpsldpy_gccjit(Rps_ObjectZone*obz, Rps_Loader*ld,
                               const Json::Value& jv, Rps_Id spacid,
                               unsigned lineno);
    /**
     * This class should store the data to generate code (probably a
     * dlopen-able plugin) from some libgccjit compatible and rather
     * portable representation.
     **/
    struct gcc_jit_context* _gji_ctxt;  // context for code generation
    /// We maintain a mapping between RefPerSys objects representing
    /// code and the gccjit::object-s for them.
    /// TODO: document the representation of GCCJIT code.
    std::map<Rps_ObjectRef, struct gcc_jit_object*> _gji_rpsobj2jit;
    friend Rps_PayloadGccjit*
    Rps_QuasiZone::rps_allocate1<Rps_PayloadGccjit,Rps_ObjectZone*>(Rps_ObjectZone*);
public:
    virtual void gc_mark(Rps_GarbageCollector&gc) const;
    virtual void dump_scan(Rps_Dumper*du) const;
    virtual void dump_json_content(Rps_Dumper*, Json::Value&) const;
    inline Rps_PayloadGccjit(Rps_ObjectZone*owner);
    Rps_PayloadGccjit(Rps_ObjectRef obr) :
        Rps_PayloadGccjit(obr?obr.optr():nullptr) {};
    virtual const std::string payload_type_name(void) const
    {
        return "gccjit";
    };
    virtual uint32_t wordsize(void) const
    {
        return sizeof(*this)/sizeof(void*);
    };
    virtual bool is_erasable(void) const
    {
        return false;
    };
    virtual ~Rps_PayloadGccjit();
    struct gcc_jit_location* make_csrc_location(const char*filename,
            int line, int col)
    {
        RPS_ASSERT(filename);
        RPS_ASSERT(filename[0] != '_');
        std::lock_guard<std::recursive_mutex> guown(*owner()->objmtxptr());
        return gcc_jit_context_new_location(_gji_ctxt, filename, line, col);
    };
    struct gcc_jit_location* make_string_src_location(const std::string&filen,
            int line, int col)
    {
        RPS_ASSERT(!filen.empty());
        RPS_ASSERT(filen[0] != '_');
        std::lock_guard<std::recursive_mutex> guown(*owner()->objmtxptr());
        return  make_csrc_location(filen.c_str(), line, col);
    };
    struct gcc_jit_location* no_src_location(void) const
    {
        return nullptr;
    };
    struct gcc_jit_location* json_to_src_location(const Json::Value &jv);
    // json_to_jit_object is needed by load_jit_josn
    struct gcc_jit_object* json_to_jit_object(const Json::Value&jv);
    // symmetric routine
    Json::Value jit_object_to_json(struct gcc_jit_object*jitob);
    Json::Value src_location_to_json(struct gcc_jit_location*loc) const;
    // an arbitrary refpersys object may represent a fictuous "source file"
    struct gcc_jit_location* make_rpsobj_location(Rps_ObjectRef ob, int line, int col=0);
    void locked_register_object_jit(Rps_ObjectRef ob, Rps_GccJitType jty,
                                    struct gcc_jit_object* jit);
    void locked_unregister_object_jit(Rps_ObjectRef ob);
protected:
    void load_jit_json(Rps_Loader*ld, Rps_Id spacid, unsigned lineno, Json::Value&jseq);
    void raw_register_object_jit(Rps_ObjectRef ob,
                                 Rps_GccJitType jty,
                                 struct gcc_jit_object* jit);
    void raw_unregister_object_jit(Rps_ObjectRef ob);
    ///
    //////////////// GCCJIT TYPES
    /// Member functions for making a type; the raw versions don't lock
    /// the owner object, the locked ones do... Names are inspired by
    /// those in https://gcc.gnu.org/onlinedocs/jit/topics/types.html
    struct gcc_jit_type* raw_get_gccjit_builtin_type(enum gcc_jit_types);
    struct gcc_jit_type* locked_get_gccjit_builtin_type(enum gcc_jit_types);
    //// pointer, const, volatile, aligned types of a given type
    struct gcc_jit_type* raw_get_gccjit_pointer_type(struct gcc_jit_type*);
    struct gcc_jit_type* locked_get_gccjit_pointer_type(struct gcc_jit_type*);
    struct gcc_jit_type* raw_get_gccjit_const_type(struct gcc_jit_type*);
    struct gcc_jit_type* locked_get_gccjit_const_type(struct gcc_jit_type*);
    struct gcc_jit_type* raw_get_gccjit_volatile_type(struct gcc_jit_type*);
    struct gcc_jit_type* locked_get_gccjit_volatile_type(struct gcc_jit_type*);
    struct gcc_jit_type* raw_get_gccjit_aligned_type(struct gcc_jit_type*,size_t alignment);
    struct gcc_jit_type* locked_get_gccjit_aligned_type(struct gcc_jit_type*, size_t alignment);
    /// array type of a given type with or without location
    struct gcc_jit_type* raw_new_gccjit_array_type(struct gcc_jit_type* elemtype, int nbelem, struct gcc_jit_location* loc=nullptr);
    struct gcc_jit_type* locked_new_gccjit_array_type(struct gcc_jit_type* elemtype, int nbelem, struct gcc_jit_location* loc=nullptr);
    /// NB. The opaque struct below can be given a vector of fields using raw_gccjit_set_struct_fields or locked_gccjit_set_strict_fields
    /// opaque struct of a given name with or without location
    struct gcc_jit_struct* raw_new_gccjit_opaque_struct(const std::string&name, struct gcc_jit_location*loc=nullptr);
    struct gcc_jit_struct* locked_new_gccjit_opaque_struct(const std::string&name, struct gcc_jit_location* loc=nullptr);
    /// opaque struct of a given object with or without location; in
    /// the locked member functions variants the RefPerSys object is
    /// registered...
    struct gcc_jit_struct* raw_new_gccjit_opaque_struct(const Rps_ObjectRef ob, struct gcc_jit_location* loc=nullptr);
    struct gcc_jit_struct* locked_new_gccjit_opaque_struct(const Rps_ObjectRef ob, struct gcc_jit_location* loc=nullptr);
    /// create a field
    struct gcc_jit_field* raw_new_gccjit_field(struct gcc_jit_type* type, const std::string&name, struct gcc_jit_location* loc=nullptr);
    struct gcc_jit_field* locked_new_gccjit_field(struct gcc_jit_type* type, const std::string&name, struct gcc_jit_location* loc=nullptr);
    /// create a field
    struct gcc_jit_field* raw_new_gccjit_field(struct gcc_jit_type* type, const Rps_ObjectRef obf, struct gcc_jit_location* loc=nullptr);
    struct gcc_jit_field* locked_new_gccjit_field(struct gcc_jit_type* type, const Rps_ObjectRef obf, struct gcc_jit_location* loc=nullptr);
    ////
};        // end class Rps_PayloadGccjit



Rps_PayloadGccjit::Rps_PayloadGccjit(Rps_ObjectZone*owner)
    : Rps_Payload(Rps_Type::PaylGccjit,owner), // is that thread-safe?
      _gji_ctxt(nullptr),
      _gji_rpsobj2jit()
{
#warning incomplete Rps_PayloadGccjit::Rps_PayloadGccjit
} // end of Rps_PayloadGccjit::Rps_PayloadGccjit



///////////// builtin types
struct gcc_jit_type*
Rps_PayloadGccjit::raw_get_gccjit_builtin_type(enum gcc_jit_types gcty)
{
    RPS_ASSERT(owner());
    return gcc_jit_context_get_type(_gji_ctxt,gcty);
} // end Rps_PayloadGccjit::raw_get_gccjit_builtin_type

struct gcc_jit_type*
Rps_PayloadGccjit::locked_get_gccjit_builtin_type(enum gcc_jit_types gcty)
{
    RPS_ASSERT(owner());
    std::lock_guard<std::recursive_mutex> guown(*owner()->objmtxptr());
    return raw_get_gccjit_builtin_type(gcty);
} // end Rps_PayloadGccjit::locked_get_gccjit_builtin_type



///////////// pointer types
struct gcc_jit_type*
Rps_PayloadGccjit::raw_get_gccjit_pointer_type(struct gcc_jit_type* srcty)
{
    RPS_ASSERT(owner());
    return gcc_jit_type_get_pointer(srcty);
} // end Rps_PayloadGccjit::raw_get_gccjit_pointer_type

struct gcc_jit_type*
Rps_PayloadGccjit::locked_get_gccjit_pointer_type(struct gcc_jit_type* srcty)
{
    std::lock_guard<std::recursive_mutex> guown(*owner()->objmtxptr());
    return raw_get_gccjit_pointer_type(srcty);
} // end Rps_PayloadGccjit::locked_get_gccjit_pointer_type




///////////// constant types
struct gcc_jit_type*
Rps_PayloadGccjit::raw_get_gccjit_const_type(struct gcc_jit_type* srcty)
{
    RPS_ASSERT(owner());
    return gcc_jit_type_get_const(srcty);
} // end Rps_PayloadGccjit::raw_get_gccjit_const_type

struct gcc_jit_type*
Rps_PayloadGccjit::locked_get_gccjit_const_type(struct gcc_jit_type* srcty)
{
    std::lock_guard<std::recursive_mutex> guown(*owner()->objmtxptr());
    return raw_get_gccjit_const_type(srcty);
} // end Rps_PayloadGccjit::locked_get_gccjit_const_type


///////////// volatile types
struct gcc_jit_type*
Rps_PayloadGccjit::raw_get_gccjit_volatile_type(struct gcc_jit_type* srcty)
{
    RPS_ASSERT(owner());
    return gcc_jit_type_get_volatile(srcty);
} // end Rps_PayloadGccjit::raw_get_gccjit_volatile_type

struct gcc_jit_type*
Rps_PayloadGccjit::locked_get_gccjit_volatile_type(struct gcc_jit_type* srcty)
{
    std::lock_guard<std::recursive_mutex> guown(*owner()->objmtxptr());
    return raw_get_gccjit_volatile_type(srcty);
} // end Rps_PayloadGccjit::locked_get_gccjit_volatile_type

///////////// aligned types, the alignment is a power of two
struct gcc_jit_type*
Rps_PayloadGccjit::raw_get_gccjit_aligned_type(struct gcc_jit_type* srcty, size_t alignment)
{
    RPS_ASSERT(owner());
    RPS_ASSERT(((alignment-1)&alignment)==0);
    return gcc_jit_type_get_aligned(srcty,alignment);
} // end Rps_PayloadGccjit::raw_get_gccjit_aligned_type

struct gcc_jit_type*
Rps_PayloadGccjit::locked_get_gccjit_aligned_type(struct gcc_jit_type* srcty, size_t alignment)
{
    std::lock_guard<std::recursive_mutex> guown(*owner()->objmtxptr());
    return raw_get_gccjit_aligned_type(srcty, alignment);
} // end Rps_PayloadGccjit::locked_get_gccjit_aligned_type


struct gcc_jit_type*
Rps_PayloadGccjit::raw_new_gccjit_array_type(struct gcc_jit_type* elemtype, int nbelem, struct gcc_jit_location* loc)
{
    RPS_ASSERT(owner());
    RPS_ASSERT(nbelem>=0);
    return  gcc_jit_context_new_array_type(_gji_ctxt,loc,elemtype,nbelem);
}// end Rps_PayloadGccjit::raw_new_gccjit_array_type

struct gcc_jit_type*
Rps_PayloadGccjit::locked_new_gccjit_array_type(struct gcc_jit_type* elemtype, int nbelem, struct gcc_jit_location* loc)
{
    std::lock_guard<std::recursive_mutex> guown(*owner()->objmtxptr());
    return raw_new_gccjit_array_type(elemtype,nbelem,loc);
} // end Rps_PayloadGccjit::locked_new_gccjit_array_type


/// Opaque struct types are global but could have a location
struct gcc_jit_struct*
    Rps_PayloadGccjit::raw_new_gccjit_opaque_struct(const std::string&strname,
        struct gcc_jit_location*loc)
{
    RPS_ASSERT(owner());
    RPS_ASSERT(!strname.empty());
    return  gcc_jit_context_new_opaque_struct(_gji_ctxt,loc,
            strname.c_str());
}// end Rps_PayloadGccjit::raw_new_gccjit_opaque_struct_type

struct gcc_jit_struct*
    Rps_PayloadGccjit::locked_new_gccjit_opaque_struct(const std::string&strname, struct gcc_jit_location* loc)
{
    std::lock_guard<std::recursive_mutex> guown(*owner()->objmtxptr());
    return raw_new_gccjit_opaque_struct(strname,loc);
} // end Rps_PayloadGccjit::locked_new_gccjit_opaque_struct



/// Opaque struct types are global; they could be defined by a
/// RefPerSys object, but could have a location
struct gcc_jit_struct*
    Rps_PayloadGccjit::raw_new_gccjit_opaque_struct(const Rps_ObjectRef ob,
        struct gcc_jit_location* loc)
{
    RPS_ASSERT(owner());
    RPS_ASSERT(ob);
    /// the prefix is rps_stru defined before class Rps_PayloadGccjit
    return
        gcc_jit_context_new_opaque_struct
        (_gji_ctxt, loc,
         (rps_gccjit_prefix_struct+ob->oid().to_string()).c_str());
} // end Rps_PayloadGccjit::raw_new_gccjit_opaque_struct

struct gcc_jit_struct*
    Rps_PayloadGccjit::locked_new_gccjit_opaque_struct(const Rps_ObjectRef ob,
        struct gcc_jit_location* loc)
{
    std::lock_guard<std::recursive_mutex> guown(*owner()->objmtxptr());
    struct gcc_jit_struct* newst= raw_new_gccjit_opaque_struct(ob, loc);
    raw_register_object_jit(ob, Rps_GccJitType::gjit_StructType,
                            gcc_jit_type_as_object(gcc_jit_struct_as_type (newst)));
    return newst;
} // end Rps_PayloadGccjit::locked_new_gccjit_opaque_struct_type


struct gcc_jit_field*
Rps_PayloadGccjit::raw_new_gccjit_field(struct gcc_jit_type* type,
                                        const std::string&name,
                                        struct gcc_jit_location* loc)
{
    RPS_ASSERT(owner());
    RPS_ASSERT(!name.empty());
    return
        gcc_jit_context_new_field(_gji_ctxt, loc, type, name.c_str());
} // end Rps_PayloadGccjit::raw_new_gccjit_field

struct gcc_jit_field*
Rps_PayloadGccjit::raw_new_gccjit_field(struct gcc_jit_type* type,
                                        const Rps_ObjectRef obf,
                                        struct gcc_jit_location* loc)
{
    RPS_ASSERT(owner());
    RPS_ASSERT(obf);
    std::string fstr = rps_gccjit_prefix_field+obf->oid().to_string();
    return
        gcc_jit_context_new_field(_gji_ctxt, loc, type, fstr.c_str());
} // end Rps_PayloadGccjit::raw_new_gccjit_field

struct gcc_jit_field*
Rps_PayloadGccjit::locked_new_gccjit_field(struct gcc_jit_type* type,
        const std::string&name,
        struct gcc_jit_location* loc)
{
    std::lock_guard<std::recursive_mutex> guown(*owner()->objmtxptr());
    return raw_new_gccjit_field(type, name, loc);
} // end Rps_PayloadGccjit::locked_new_gccjit_field


struct gcc_jit_field*
Rps_PayloadGccjit::locked_new_gccjit_field(struct gcc_jit_type* type,
        const Rps_ObjectRef obf,
        struct gcc_jit_location* loc)
{
    std::lock_guard<std::recursive_mutex> guown(*owner()->objmtxptr());
    return raw_new_gccjit_field(type, obf, loc);
} // end Rps_PayloadGccjit::locked_new_gccjit_field


////////////////////////////////////////////////////////////////
////// managing RefPerSys objects and their gccjit
void
Rps_PayloadGccjit::raw_register_object_jit(Rps_ObjectRef ob,
        Rps_GccJitType jty,
        struct gcc_jit_object* jit)
{
    RPS_ASSERT(ob);
    RPS_ASSERT(owner());
    RPS_ASSERT(jit);
    _gji_rpsobj2jit.insert(std::pair{ob,jit});
} // end protected Rps_PayloadGccjit::raw_register_object_jit

void
Rps_PayloadGccjit::locked_register_object_jit(Rps_ObjectRef ob,
        Rps_GccJitType jty,
        struct gcc_jit_object* jit)
{
    RPS_ASSERT(ob);
    RPS_ASSERT(owner());
    std::lock_guard<std::recursive_mutex> guown(*owner()->objmtxptr());
    std::lock_guard<std::recursive_mutex> guob(*ob->objmtxptr());
    raw_register_object_jit(ob, jty, jit);
} // end Rps_PayloadGccjit::locked_register_object_jit

void
Rps_PayloadGccjit::raw_unregister_object_jit(Rps_ObjectRef ob)
{
    RPS_ASSERT(ob);
    RPS_ASSERT(owner());
    _gji_rpsobj2jit.erase(ob);
} // end protected Rps_PayloadGccjit::raw_unregister_object_jit


void
Rps_PayloadGccjit::locked_unregister_object_jit(Rps_ObjectRef ob)
{
    RPS_ASSERT(ob);
    RPS_ASSERT(owner());
    std::lock_guard<std::recursive_mutex> guown(*owner()->objmtxptr());
    std::lock_guard<std::recursive_mutex> guob(*ob->objmtxptr());
    raw_unregister_object_jit(ob);
} // end Rps_PayloadGccjit::locked_unregister_object_jit


struct gcc_jit_location*
Rps_PayloadGccjit::make_rpsobj_location(Rps_ObjectRef ob,
                                        int line, int col)
{
    std::lock_guard<std::recursive_mutex> guown(*owner()->objmtxptr());
    RPS_ASSERT(ob);
    std::lock_guard<std::recursive_mutex> guob(*ob->objmtxptr());
    char cbuf[24];
    memset(cbuf, 0, sizeof(cbuf));
    ob->oid().to_cbuf24(cbuf);
    return  gcc_jit_context_new_location(_gji_ctxt, cbuf, line, col);
} // end Rps_PayloadGccjit::make_rpsobj_location



struct gcc_jit_location*
Rps_PayloadGccjit::json_to_src_location(const Json::Value &jv)
{
    RPS_ASSERT(owner());
    std::lock_guard<std::recursive_mutex> guown(*owner()->objmtxptr());
    if (jv.type() != Json::objectValue)
        return nullptr;
    if (!jv.isMember("srcloc_file") && !jv.isMember("srcloc_line"))
        return nullptr;
    const Json::Value& jfile = jv["srcloc_file"];
    const Json::Value& jline = jv["srcloc_line"];
    if (jfile.type() != Json::stringValue)
        return nullptr;
    if (jline.type() != Json::intValue)
        return nullptr;
    const std::string& srcfil = jfile.asString();
    long lin = jline.asInt();
    long col = 0;
    if (jv.isMember("srcloc_col"))
    {
        if (jv["srcloc_col"].type() == Json::intValue)
            col = jv["srcloc_col"].asInt();
    };
    return  gcc_jit_context_new_location(_gji_ctxt,
                                         srcfil.c_str(), lin, col);
} // end Rps_PayloadGccjit::json_to_src_location


Json::Value
Rps_PayloadGccjit::src_location_to_json(struct gcc_jit_location*loc) const
{
    if (!loc)
        return Json::Value(Json::nullValue);
    RPS_ASSERT(owner());
    std::lock_guard<std::recursive_mutex> guown(*owner()->objmtxptr());
    Json::Value job(Json::objectValue);
    /// once GCC has accepted gcc-patches/2025-January/674439.html
    /// or gcc-patches/2026-May/716001.html
#warning Rps_PayloadGccjit::src_location_to_json depends on GCC/libgccjit features
    //job["srcloc_file"] = loc->get_filename();
    //job["srcloc_line"] = loc->get_line();
    //job["srcloc_col"] = loc->get_column();
    //job["srcloc_is_created_by_user"] = loc->is_created_by_user();
    // https://gcc.gnu.org/pipermail/gcc-help/2025-January/143958.html
    // https://gcc.gnu.org/bugzilla/show_bug.cgi?id=118587
    RPS_WARNOUT("Rps_PayloadGccjit::src_location_to_json owner="
                << owner() << " unimplemented: job=" << job
                << RPS_FULL_BACKTRACE
                (1, "Rps_PayloadGccjit::src_location_to_json"));
    return Json::nullValue;
} // end of Rps_PayloadGccjit::src_location_to_json



/* Should transform a JSON value into data relevant to GCCJIT and
   create if needed the necessary code. */
void
Rps_PayloadGccjit::load_jit_json(Rps_Loader*ld, Rps_Id spacid,
                                 unsigned lineno, Json::Value&job)
{
    std::lock_guard<std::recursive_mutex> guown(*owner()->objmtxptr());
    if (job.type() != Json::objectValue)
    {
        RPS_WARNOUT("Rps_PayloadGccjit::load_jit_json bad job=" << job
                    << "in spacid=" << spacid
                    << " lineno=" << lineno);
    };
    RPS_FATALOUT("unimplemented Rps_PayloadGccjit::load_jit_json spacid="
                 << spacid << " lineno=" << lineno << " job=" << job);
#warning unimplemented load_jit_json
} // end Rps_PayloadGccjit::load_jit_json


void
Rps_PayloadGccjit::gc_mark(Rps_GarbageCollector&gc) const
{
    for (auto it: _gji_rpsobj2jit)
    {
        Rps_ObjectRef obr = it.first;
        RPS_ASSERT(obr);
        obr->gc_mark(gc);
    }
#warning incomplete Rps_PayloadGccjit::gc_mark
} // end Rps_PayloadGccjit::gc_mark

void
Rps_PayloadGccjit::dump_scan(Rps_Dumper*du) const
{
    for (auto it: _gji_rpsobj2jit)
    {
        Rps_ObjectRef obr = it.first;
        RPS_ASSERT(obr);
        rps_dump_scan_object(du, obr);
    };
#warning incomplete Rps_PayloadGccjit::dump_scan
} // end Rps_PayloadGccjit::dump_scan

void
Rps_PayloadGccjit::dump_json_content(Rps_Dumper*du, Json::Value&jv) const
{
    Json::Value jarr(Json::arrayValue);
    for (auto it: _gji_rpsobj2jit)
    {
        Rps_ObjectRef obr = it.first;
        RPS_ASSERT(obr);
        Json::Value job = rps_dump_json_objectref(du, obr);
        /// TODO: dump obr and add it somehow to jv
        if (job)
        {
            jarr.append(job);
        }
    };
    jv["payload"] = "gccjit"; // since rpsldpy_gccjit exists
    jv["jitseq"] = jarr;
#warning incomplete Rps_PayloadGccjit::dump_json_content
} // end Rps_PayloadGccjit::dump_json_content

Rps_PayloadGccjit::~Rps_PayloadGccjit()
{
    _gji_rpsobj2jit.clear();
} // end of Rps_PayloadGccjit::~Rps_PayloadGccjit

/// loading of Gccjit payload; see above
///Rps_PayloadGccjit::dump_json_content

void
rpsldpy_gccjit(Rps_ObjectZone*obz, Rps_Loader*ld,
               const Json::Value& jv, Rps_Id spacid, unsigned lineno)
{
    RPS_ASSERT(obz != nullptr);
    RPS_ASSERT(ld != nullptr);
    RPS_ASSERT(obz->get_payload() == nullptr);
    RPS_ASSERT(jv.type() == Json::objectValue);
    RPS_DEBUG_LOG(LOAD,"start rpsldpy_gccjit obz=" << obz
                  << " jv=" << jv
                  << " spacid=" << spacid
                  << " lineno=" << lineno);
    auto paylgccj= obz->put_new_plain_payload<Rps_PayloadGccjit>();
    Json::Value jseq = jv["jitseq"];
    RPS_ASSERT(paylgccj);
    /// should iterate on jseq and create appropriate libgccjit data
    if (jseq.type() == Json::arrayValue)
    {
        unsigned seqsiz = jseq.size();
        for (unsigned ix=0; ix<seqsiz; ix++)
        {
            Json::Value jvcurelem = jseq[ix];
            paylgccj->load_jit_json(ld, spacid, lineno, jvcurelem);
        }
    }
    else
    {
        char spacename[24];
        memset (spacename, 0, sizeof(spacename));
        spacid.to_cbuf24(spacename);
        RPS_WARN("bad jitseq JSON attribute for gccjit data in space %s:%d",
                 spacename, lineno);
    }
#warning incomplete rpsldpy_gccjit
} // end of rpsldpy_gccjit



Json::Value
Rps_PayloadGccjit::jit_object_to_json(struct gcc_jit_object*jitob)
{
    if (!jitob)
        return Json::Value(Json::nullValue);
    RPS_FATALOUT("unimplemented Rps_PayloadGccjit::jit_object_to_json jitob@"
                 << (void*)jitob);
#warning unimplemented Rps_PayloadGccjit::json_to_jit_object
} // end Rps_PayloadGccjit::jit_object_to_json


struct gcc_jit_object*
Rps_PayloadGccjit::json_to_jit_object(const Json::Value&jv)
{
    if (jv.isNull())
        return nullptr;
    RPS_FATALOUT("unimplemented Rps_PayloadGccjit::json_to_jit_object jv="
                 << jv);
#warning unimplemented Rps_PayloadGccjit::json_to_jit_object
} // end Rps_PayloadGccjit::json_to_jit_object

// create a code in memory, return the strdup-ed function name
static char*
rps_gccjit_create_test_memcode(const char*tempdir, gcc_jit_context*ctxt,
                               const char*timbuf, const char*suffix)
{
    /* create a routine rpsgccjit_<suffix>_<pid> without parameters and
       returning the literal string timbuf */
    char routname[64];
    memset(routname, 0, sizeof(routname));
    snprintf(routname, sizeof(routname)-2, "rpsmemgccjit_%s_%d",
             suffix, (int)getpid());
    gcc_jit_type* cstr_type =
        gcc_jit_context_get_type(ctxt, GCC_JIT_TYPE_CONST_CHAR_PTR);
    gcc_jit_function *func =
        gcc_jit_context_new_function (ctxt, (gcc_jit_location*)nullptr,
                                      GCC_JIT_FUNCTION_EXPORTED,
                                      cstr_type,
                                      routname,
                                      0, nullptr,
                                      0);
    gcc_jit_block* block =
        gcc_jit_function_new_block(func, "_simple_block_");
    gcc_jit_rvalue* retval =
        gcc_jit_context_new_string_literal(ctxt, timbuf);
    gcc_jit_block_end_with_return(block,
                                  (gcc_jit_location*)nullptr,
                                  retval);
    RPS_POSSIBLE_BREAKPOINT();
    return strdup(routname);
} // end rps_gccjit_create_test_memcode

// create a code in a dlopen-able plugin, return the strdup-ed
// function name
static
char*
rps_gccjit_create_test_plugin(const char*tempdir, gcc_jit_context*ctxt,
                              const char*timbuf, const char*suffix)
{
    RPS_ASSERT(ctxt != nullptr);
    char funame[64];
    memset (funame, 0, sizeof(funame));
    snprintf(funame, sizeof(funame)-1, "rpsjitplug_%s", suffix);
    /* Create the function named `funame` above which takes two integer
       arguments x, y and returns x+pid*y where pid is the current
       pid */
    gcc_jit_type *int_type =
        gcc_jit_context_get_type (ctxt, GCC_JIT_TYPE_INT);
    RPS_ASSERT(int_type != nullptr);
    gcc_jit_param *param_x =
        gcc_jit_context_new_param (ctxt, NULL, int_type, "x");
    RPS_ASSERT(param_x != nullptr);
    gcc_jit_param *param_y =
        gcc_jit_context_new_param (ctxt, NULL, int_type, "y");
    RPS_ASSERT(param_y != nullptr);
    gcc_jit_param* arr_param[] = { param_x, param_y };
    gcc_jit_function *func =
        gcc_jit_context_new_function (ctxt, NULL,
                                      GCC_JIT_FUNCTION_EXPORTED,
                                      int_type,
                                      funame,
                                      2, arr_param,
                                      /*nonvariadic*/0);
    gcc_jit_block* block =
        gcc_jit_function_new_block(func, "_pluginblock_");
    gcc_jit_rvalue*pidval
        = gcc_jit_context_new_rvalue_from_int(ctxt, int_type, (int)getpid());
    gcc_jit_rvalue*prodval
        = gcc_jit_context_new_binary_op
          (ctxt,
           (gcc_jit_location*)nullptr,
           GCC_JIT_BINARY_OP_MULT, int_type, pidval,
           gcc_jit_param_as_rvalue(param_y));
    gcc_jit_rvalue *retval
        = gcc_jit_context_new_binary_op
          (ctxt,
           (gcc_jit_location*)nullptr,
           GCC_JIT_BINARY_OP_PLUS, int_type,
           gcc_jit_param_as_rvalue(param_x),
           prodval);
    gcc_jit_block_end_with_return (block,
                                   (gcc_jit_location*)nullptr,
                                   retval);
    gcc_jit_context_add_command_line_option(ctxt, "-O1");
    gcc_jit_context_add_command_line_option(ctxt, "-g");
    gcc_jit_context_add_command_line_option(ctxt, "-fPIC");
    gcc_jit_context_set_bool_option(ctxt,
                                    GCC_JIT_BOOL_OPTION_DEBUGINFO,
                                    (int)true);
    char sopath[rps_path_byte_size];
    memset(sopath, 0, sizeof(sopath));
    snprintf(sopath, sizeof(sopath)-2, "%s/pluginrpsjit_%s.so",
             tempdir, suffix);
    RPS_POSSIBLE_BREAKPOINT();
    gcc_jit_context_compile_to_file
    (ctxt,
     GCC_JIT_OUTPUT_KIND_DYNAMIC_LIBRARY,
     sopath);
    void*sohdlr = dlopen(sopath, RTLD_GLOBAL|RTLD_NOW);
    if (!sohdlr)
        RPS_FATALOUT("failed to dlopen " << sopath
                     << " : " << dlerror());
    void*funad = dlsym(sohdlr, funame);
    if (!funad)
        RPS_FATALOUT("failed to dlsym " << funame
                     << " : " << dlerror());
    RPS_POSSIBLE_BREAKPOINT();
#warning incomplete rps_gccjit_create_test_plugin
    return strdup(funame);
} // end rps_gccjit_create_test_plugin

static void
rps_gccjit_try_simple_jit_in_tempdir(const char*tempdir)
{
    /// The tempdir has been obtained with mkdtemp(3) so ends with six
    /// alphanumerical bytes.
    //// for in memory compilation
    gcc_jit_context *memjitctxt = nullptr;
    gcc_jit_result *memjitresult = nullptr;
    /// for plugin generation
    gcc_jit_context *pluginctxt = nullptr;
    gcc_jit_result *pluginresult = nullptr;
    /// see https://gcc.gnu.org/onlinedocs/jit/intro/tutorial02.html
    RPS_ASSERT(tempdir && strlen(tempdir)>10);
    const char*tempsuffix = tempdir + strlen(tempdir) -7;
    char timbuf[64];
    memset(timbuf, 0, sizeof(timbuf));
    time_t nowtim = time(nullptr);
    ctime_r(&nowtim, timbuf);
    if (timbuf[0])
        timbuf[strlen(timbuf)-1] = (char)0; //remove ending newline
    /* TODO: test that GCCJIT works there by generating some unique
       function (in a *.so plugin) returning the timbuf string */
    memjitctxt = gcc_jit_context_acquire();
    if (!memjitctxt)
        RPS_FATALOUT("failed to acquire gccjit memjit context for "
                     << tempdir);
    gcc_jit_context_add_command_line_option(memjitctxt, "-O1");
    gcc_jit_context_add_command_line_option(memjitctxt, "-g");
    gcc_jit_context_add_command_line_option(memjitctxt, "-fPIC");
    gcc_jit_context_set_bool_option(memjitctxt,
                                    GCC_JIT_BOOL_OPTION_DEBUGINFO,
                                    (int)true);
    RPS_POSSIBLE_BREAKPOINT();
    char*memjitfuname =
        rps_gccjit_create_test_memcode(tempdir, memjitctxt,
                                       timbuf, tempsuffix);
    char genfile[rps_path_byte_size];
    memset(genfile, 0, sizeof(genfile));
    snprintf(genfile, sizeof(genfile)-1, "%s/_dumpedgen_.c", tempdir);
    RPS_POSSIBLE_BREAKPOINT();
    gcc_jit_context_dump_to_file(memjitctxt, genfile,
                                 1 /*update locations*/);
    memjitresult = gcc_jit_context_compile(memjitctxt);

    if (!memjitresult)
    {
        const char *err = gcc_jit_context_get_first_error(memjitctxt);
        RPS_FATALOUT("GCCJIT in-memory compilation failed: "
                     << (err ? err : "unknown error"));
    }

    void* memjitresfunad =
        gcc_jit_result_get_code(memjitresult, memjitfuname);

    if (!memjitresfunad)
        RPS_FATALOUT("GCCJIT generated function not found: "
                     << memjitfuname);

    gcc_jit_context_release(memjitctxt);
    memjitctxt = nullptr;

    RPS_POSSIBLE_BREAKPOINT();
    typedef const char* resfuntype_sig_t(void);
    resfuntype_sig_t*memjitfunptr = (resfuntype_sig_t*)memjitresfunad;
    const char*memjitreslit = (*memjitfunptr)();
    RPS_POSSIBLE_BREAKPOINT();
    RPS_DEBUG_LOG(REPL,"rps_gccjit_try_simple_jit_in_tempdir"
                  << std::endl
                  << "… tempdir=" << tempdir
                  << std::endl
                  << "… tempsuffix=" << Rps_QuotedC_String(tempsuffix)
                  << " timbuf=" << Rps_QuotedC_String(timbuf)
                  << " memjitreslit=" << Rps_QuotedC_String(memjitreslit)
                  << " rps_libopcodes_dir=" << Rps_QuotedC_String(rps_libopcodes_dir));
    RPS_POSSIBLE_BREAKPOINT();
    free(memjitfuname), memjitfuname = NULL;
    pluginctxt = gcc_jit_context_acquire();
    if (!pluginctxt)
        RPS_FATALOUT("failed to acquire gccjit plugin context for "
                     << tempdir);
    char*pluginfuname =
        rps_gccjit_create_test_plugin(tempdir, pluginctxt,
                                      timbuf, tempsuffix);
#warning should compile the plugin in rps_gccjit_try_simple_jit_in_tempdir
} // end rps_gccjit_try_simple_jit_in_tempdir

static void
rps_gccjit_initialize_tmpdir(const char*tempdir)
{
    char rdmbuf[rps_path_byte_size+4];
    memset(rdmbuf, 0, sizeof(rdmbuf));
    char timbuf[64];
    memset(timbuf, 0, sizeof(timbuf));
    time_t nowtim = time(nullptr);
    ctime_r(&nowtim, timbuf);
    snprintf(rdmbuf, rps_path_byte_size, "%s/!README", tempdir);
    FILE*f = fopen(rdmbuf, "w");
    if (!f)
        RPS_FATALOUT("failed to fopen for write " << rdmbuf);
    fprintf(f,
            "file %s is for temporary libgccjit generated files with %s\n",
            tempdir, rdmbuf);
    fprintf(f, "for refpersys.org & github.com/RefPerSys/RefPerSys git %s\n",
            rps_shortgitid);
    fprintf(f, "on host %s (OS %s machine %s)\n", rps_hostname(),
            rps_building_opersysname, rps_building_machine);
    fprintf(f, "generated %s\n", timbuf);
    fflush(f);
    fprintf(f, "### eof generated %s ###\n", rdmbuf);
    fclose(f);
    RPS_POSSIBLE_BREAKPOINT();
} // end rps_gccjit_initialize_tmpdir

void
rps_gccjit_initialize(void)
{
    ///called from main
    RPS_ASSERT(rps_is_main_thread());
    RPS_DEBUG_LOG(REPL, "rps_gccjit_initialize-d" << std::endl
                  << RPS_FULL_BACKTRACE(1, "rps_gccjit_initialize"));
    RPS_ASSERT(rps_gccjit_tmp_dirpath[0] == 0);
    snprintf(rps_gccjit_tmp_dirpath, sizeof(rps_gccjit_tmp_dirpath),
             "/tmp/rpsgccjit-p%d-g%s-XXXXXXX",
             (int)getpid(), rps_shortgitid);
    char*tempdir = mkdtemp(rps_gccjit_tmp_dirpath);
    if (!tempdir || tempdir != rps_gccjit_tmp_dirpath)
        RPS_FATALOUT("failed to make gccjit temporary directory "
                     << rps_gccjit_tmp_dirpath);
    RPS_POSSIBLE_BREAKPOINT();
    rps_atexit(rps_gccjit_finalize);
    rps_gccjit_initialize_tmpdir(tempdir);
    rps_gccjit_try_simple_jit_in_tempdir(tempdir);
} // end rps_gccjit_initialize

static volatile std::atomic_flag rps_gccjit_finalized = ATOMIC_FLAG_INIT;

/// the finalize routine is called thru atexit
void
rps_gccjit_finalize(void)
{
    if (std::atomic_flag_test_and_set(&rps_gccjit_finalized))
        return;
    FILE* patcmd = popen("/bin/at -M now + 15 minutes > /dev/null 2>&1",
                         "w");
    if (!patcmd)
        RPS_FATALOUT("rps_gccjit_finalize failed to popen /bin/at");
    fprintf(patcmd, "/bin/rm -rf '%s'\n", rps_gccjit_tmp_dirpath);
    int fail = pclose(patcmd);
    if (fail)
        RPS_FATALOUT("rps_gccjit_finalize failed to delay remove "
                     << rps_gccjit_tmp_dirpath);
#warning rps_gccjit_finalize incomplete
} // end rps_gccjit_finalize

// end of file gccjit_rps.cc
