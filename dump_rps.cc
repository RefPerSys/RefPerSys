/****************************************************************
 * file dump_rps.cc
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Description:
 *      This file is part of the Reflective Persistent System.
 *
 *      It has the code for dumping the persistent store, in JSON
 *      format, and also emit some C++ files.  See also http://json.org/ &
 *      https://github.com/open-source-parsers/jsoncpp/
 *
 * Author(s):
 *      Basile STARYNKEVITCH, 92340 Bourg-la-Reine, France
 *                            <basile@starynkevitch.net>
 *
 * old indian contributors
 *      (Abhishek Chakravarti, Nimesh Neema)
 *
 *      © Copyright (C) 2019 - 2026 The Reflective Persistent System Team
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
 *    Same code used to be in store_rps.cc file in july 2022.
 ******************************************************************************/

#include "refpersys.hh"


/// GNU lightning implementation header.
/// See https://www.gnu.org/software/lightning/

/// a GNU lightning library after 2.2.2 (or GNU lightning commit
/// 3b0fff9206a458d7e11db of August 21, 2023) is required.


/// GNU lightning
extern "C" {
#include "lightning.h"
#include "libgccjit.h"
};


extern "C" const char rps_dump_gitid[];
const char rps_dump_gitid[]= RPS_GITID;


extern "C" const char rps_dump_shortgitid[];
const char rps_dump_shortgitid[]= RPS_SHORTGITID;


extern "C" const char rps_dump_basename[];
const char rps_dump_basename[]= RPS_BASENAME;

extern "C" const char rps_dump_baseid[];
const char rps_dump_baseid[]= RPS_BASEID;


// comment for our do-scan-refpersys-pkgconfig.c utility
//@@PKGCONFIG jsoncpp

std::string
rps_dump_json_to_string(const Json::Value&jv)
{
  Json::StreamWriterBuilder builder;
  builder["commentStyle"] = "None";
  builder["indentation"] = " ";
  auto str = Json::writeString(builder, jv);
  return str;
} // end rps_dump_json_to_string


//////////////////////////////////////////////// dumper
class Rps_Dumper
{
  friend class Rps_PayloadSpace;
  friend double rps_dump_start_elapsed_time(Rps_Dumper*);
  friend double rps_dump_start_process_time(Rps_Dumper*);
  friend double rps_dump_start_wallclock_time(Rps_Dumper*);
  friend double rps_dump_start_monotonic_time(Rps_Dumper*);
  friend bool rps_dump_is_scanned_object(Rps_Dumper*,Rps_ObjectRef obr);
  friend Rps_CallFrame* rps_dump_call_frame(Rps_Dumper*);
  friend std::string rps_dumper_temporary_path(Rps_Dumper*du, std::string shortpath);
  friend void rps_dump_into (const std::string dirpath,
                             Rps_CallFrame*callframe,
                             Rps_ObjectRef dumpobarg,
                             Rps_Value dumpvalarg,
                             const char* srcfil,
                             const int srclin);
  friend void rps_dump_scan_code_addr(Rps_Dumper*, const void*);
  friend void rps_dump_scan_object(Rps_Dumper*, Rps_ObjectRef obr);
  friend void rps_dump_scan_space_component(Rps_Dumper*, Rps_ObjectRef obrspace, Rps_ObjectRef obrcomp);
  friend void rps_dump_scan_value(Rps_Dumper*, Rps_Value obr, unsigned depth);
  friend Json::Value rps_dump_json_value(Rps_Dumper*, Rps_Value val);
  friend Json::Value rps_dump_json_objectref(Rps_Dumper*, Rps_ObjectRef obr);

  friend Rps_ObjectRef rps_dump_data_object(Rps_Dumper*);
  friend Rps_Value rps_dump_data_value(Rps_Dumper*);
  friend const std::string rps_dump_data_source_file(Rps_Dumper*);
  friend int rps_dump_data_source_line(Rps_Dumper*);
  friend const std::string rps_dump_explanation_string(Rps_Dumper*);
  std::string du_topdir;
  int du_fdtopdir;    // if >0 should be a file descriptor
  // for du_topdir and usedful for symlinkat
  std::string du_curworkdir;
  Json::StreamWriterBuilder du_jsonwriterbuilder;
  std::recursive_mutex du_mtx;
  std::unordered_map<Rps_Id, Rps_ObjectRef,Rps_Id::Hasher> du_mapobjects;
  std::deque<Rps_ObjectRef> du_scanque;
  std::string du_tempsuffix;
  long du_newobcount;   // counter for new dumped objects
  bool du_is_dumping_into_topdir;
  double du_startelapsedtime;
  double du_startprocesstime;
  double du_startwallclockrealtime;
  double du_startmonotonictime;
  Rps_CallFrame* du_callframe;
  struct du_space_st
  {
    Rps_Id sp_id;
    std::set<Rps_ObjectRef> sp_setob;
    du_space_st(Rps_Id id) : sp_id(id), sp_setob() {};
  };
  std::map<Rps_ObjectRef,std::shared_ptr<du_space_st>> du_spacemap; // map from spaces to objects inside
  std::set<Rps_ObjectRef> du_pluginobset;
  std::set<Rps_ObjectRef> du_constantobset;
  Rps_ObjectRef du_dumpob;
  Rps_Value du_dumpval;
  std::ostringstream du_explout;
  std::string du_srcfil;
  int du_srclin;
  // actually, we better want ao pointer or reference to that object
  // see rps_dump_is_scanned_object and Rps_ObjectZone::dump_json_content
  // we maintain the set of opened file paths, since they are opened
  // with the temporary suffix above, and renamed by
  // rename_opened_files below.
  std::set<std::string> du_openedpathset;
  // a random temporary suffix for written files
  static std::string make_temporary_suffix(void)
  {
    Rps_Id randid(nullptr);
    char buf[32];
    snprintf(buf, sizeof(buf), "%.7s-p%d%%",
             randid.to_string().c_str(), (int)getpid());
    return std::string(buf);
  };
private:
  std::string temporary_opened_path(const std::string& relpath) const
  {
    RPS_ASSERT(relpath.size()>0 && relpath[0] != '/');
    return du_topdir + "/" + relpath + du_tempsuffix;
  };
  void scan_roots(void);
  Rps_ObjectRef pop_object_to_scan(void);
  void scan_loop_pass(void);
  void add_constants_known_from_RefPerSys_system(void);
  /// returned number of found constants
  int scan_source_file_for_constants(const std::string&relfilename);
  void scan_every_source_file_for_constants(void);
  void copy_one_source_file(const std::string& relsrcpath);
  void make_source_directory(const std::string&relsrcdir);
  void write_all_space_files(void);
  void write_all_generated_files(void);
  void write_generated_roots_file(void);
  void write_generated_names_file(void);
  void write_generated_constants_file(void);
  void write_generated_data_file(void);
  void write_generated_rgb_colors_file(void);
  void write_generated_parser_decl_file(Rps_CallFrame*, Rps_ObjectRef);
  void write_generated_parser_impl_file(Rps_CallFrame*, Rps_ObjectRef);
  void write_generated_progopt_decl_file(Rps_CallFrame*, Rps_ObjectRef);
  void write_generated_progopt_impl_file(Rps_CallFrame*, Rps_ObjectRef);
  void write_manifest_file(void);
  void write_space_file(Rps_ObjectRef spacobr);
  void scan_object_contents(Rps_ObjectRef obr);
  std::unique_ptr<std::ofstream> open_output_file(const std::string& relpath);
  void rename_opened_files(void);
  void scan_code_addr(const void*);
public:
  bool is_dumping_into_topdir() const
  {
    return du_is_dumping_into_topdir;
  };
  std::string get_temporary_suffix(void) const
  {
    return du_tempsuffix;
  };
  std::string get_top_dir() const
  {
    return du_topdir;
  };
  Rps_Dumper(const std::string&topdir, Rps_CallFrame*callframe,
             Rps_ObjectRef dumpob, Rps_Value dumpval,
             const char*dumpsrcfil, int dumpsrclin);
  ~Rps_Dumper();
  Rps_CallFrame* dumper_call_frame(void) const
  {
    return du_callframe;
  };
  void scan_object(const Rps_ObjectRef obr);
  void scan_value(const Rps_Value val, unsigned depth);
  Json::Value json_value(const Rps_Value val);
  Json::Value json_objectref(const Rps_ObjectRef obr);
  bool is_dumpable_objref(const Rps_ObjectRef obr);
  bool is_dumpable_objattr(const Rps_ObjectRef obr);
  bool is_dumpable_value(const Rps_Value val);
  void scan_space_component(Rps_ObjectRef obrspace, Rps_ObjectRef obrcomp)
  {
    RPS_ASSERT(obrspace);
    RPS_ASSERT(obrcomp);
    std::lock_guard<std::recursive_mutex> gu(du_mtx);
    auto itspace = du_spacemap.find(obrspace);
    if (itspace == du_spacemap.end())
      {
        auto p = du_spacemap.emplace(obrspace,std::make_shared<du_space_st>(obrspace->oid()));
        itspace = p.first;
      };
    itspace->second->sp_setob.insert(obrcomp);
  };
#warning perhaps keep some temporary dump object inside Rps_Dumper? see rps_dump_into
};        // end class Rps_Dumper

Rps_Dumper::Rps_Dumper(const std::string&topdir, Rps_CallFrame*callframe,
                       Rps_ObjectRef dumpobarg,
                       Rps_Value dumpvalarg,
                       const char* srcfil,
                       const int srclin) :
  du_topdir(),
  du_fdtopdir(-1),
  du_curworkdir(), du_jsonwriterbuilder(), du_mtx(),
  du_mapobjects(), du_scanque(),
  du_tempsuffix(make_temporary_suffix()),
  du_newobcount(0),
  du_is_dumping_into_topdir(false),
  du_startelapsedtime(rps_elapsed_real_time()),
  du_startprocesstime(rps_process_cpu_time()),
  du_startwallclockrealtime(rps_wallclock_real_time()),
  du_startmonotonictime(rps_monotonic_real_time()),
  du_callframe(callframe),
  du_dumpob(dumpobarg),
  du_dumpval(dumpvalarg),
  du_explout(),
  du_srcfil(srcfil),
  du_srclin(srclin),
  du_openedpathset()
{
  RPS_LOCALFRAME(RPS_CALL_FRAME_UNDESCRIBED,callframe,
                 Rps_ObjectRef dumpob;
                 Rps_Value dumpval;);
  _f.dumpob = dumpobarg;
  _f.dumpval = dumpvalarg;
  {
    char topdirpath[PATH_MAX];
    char loadirpath[PATH_MAX];
    memset(topdirpath, 0, sizeof(topdirpath));
    memset(loadirpath, 0, sizeof(loadirpath));
    char *toprealpath = realpath(topdir.c_str(), topdirpath);
    du_topdir.assign(toprealpath);
    du_fdtopdir = open(du_topdir.c_str(), O_RDONLY| O_DIRECTORY);
    if (du_fdtopdir < 0)
      RPS_FATALOUT("open rd of dump top dir " << du_topdir.c_str()
                   << " failed " << strerror(errno));
    RPS_ASSERT(du_fdtopdir > 0);
    char *realoadirpath = realpath(rps_topdirectory, loadirpath);
    du_is_dumping_into_topdir = !strcmp(toprealpath, realoadirpath);
  }
  {
    char cwdbuf[rps_path_byte_size];
    memset(cwdbuf, 0, sizeof(cwdbuf));
    if (!getcwd(cwdbuf, sizeof(cwdbuf)) || cwdbuf[0] == (char)0)
      strcpy(cwdbuf, "./");
    du_curworkdir.assign(cwdbuf);
  }
  du_jsonwriterbuilder["commentStyle"] = "None";
  du_jsonwriterbuilder["indentation"] = " ";
  RPS_DEBUG_LOG(DUMP, "Rps_Dumper constr topdir=" << topdir
                << " this@" << (void*)this
                << std::endl
                << RPS_FULL_BACKTRACE(1, "Rps_Dumper constr"));
  RPS_ASSERT(rps_is_main_thread());
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  char tmbfr[64];   // the time buffer string
  memset(tmbfr, 0, sizeof (tmbfr));
  rps_now_strftime_centiseconds_nolen(tmbfr, "%Y, %b, %D %H:%M:%S.__ %Z");
  du_explout << "creating dumper cwd=" << Rps_QuotedC_String(du_curworkdir)
             << " topdir=" << Rps_QuotedC_String(du_topdir)
             << " git=" << rps_dump_shortgitid
             << " pid=" << rps_decimal_string((intptr_t)getpid())
             << " host=" << rps_hostname()
             << std::endl <<  RPS_FULL_BACKTRACE(1, "Rps_Dumper")
             << std::endl
             << "dumpdate=" << tmbfr << std::endl
             << "source " << du_srcfil << ":" << du_srclin << std::endl;
} // end Rps_Dumper::Rps_Dumper



Rps_Dumper::~Rps_Dumper()
{
  if (du_fdtopdir>0)
    close(du_fdtopdir);
  du_fdtopdir = -1;
  RPS_DEBUG_LOG(DUMP, "Rps_Dumper destr topdir=" << du_topdir
                << " this@" << (void*)this
                << std::endl
                << RPS_FULL_BACKTRACE(1, "Rps_Dumper destr"));
  RPS_ASSERT(rps_is_main_thread());
  du_callframe = nullptr;
} // end Rps_Dumper::~Rps_Dumper

double
rps_dump_start_elapsed_time(Rps_Dumper*du)
{
  if (!du)
    return NAN;
  std::lock_guard<std::recursive_mutex> gu(du->du_mtx);
  return du->du_startelapsedtime;
} // end rps_dump_start_elapsed_time


double
rps_dump_start_process_time(Rps_Dumper*du)
{
  if (!du)
    return NAN;
  std::lock_guard<std::recursive_mutex> gu(du->du_mtx);
  return du->du_startprocesstime;
} // end  rps_dump_start_process_time

double
rps_dump_start_wallclock_time(Rps_Dumper*du)
{
  if (!du)
    return NAN;
  std::lock_guard<std::recursive_mutex> gu(du->du_mtx);
  return du->du_startwallclockrealtime;
} // end rps_dump_start_wallclock_time

double
rps_dump_start_monotonic_time(Rps_Dumper*du)
{
  if (!du)
    return NAN;
  std::lock_guard<std::recursive_mutex> gu(du->du_mtx);
  return du->du_startmonotonictime;
} // end  rps_dump_start_monotonic_time

Rps_CallFrame*
rps_dump_call_frame(Rps_Dumper*du)
{
  Rps_CallFrame*cf = nullptr;
  if (!du)
    return nullptr;
  std::lock_guard<std::recursive_mutex> gu(du->du_mtx);
  cf = du->du_callframe;
  RPS_UNIQUE_BREAKPOINT();
  RPS_ASSERT_CALLFRAME(cf);
  return cf;
} // end rps_dumper_call_frame

Rps_ObjectRef
rps_dump_data_object(Rps_Dumper*du)
{
  if (!du)
    return nullptr;
  std::lock_guard<std::recursive_mutex> gu(du->du_mtx);
  return du->du_dumpob;
} // end rps_dump_data_object

const std::string
rps_dump_data_source_file(Rps_Dumper*du)
{
  if (!du)
    return std::string();
  std::lock_guard<std::recursive_mutex> gu(du->du_mtx);
  return std::string(du->du_srcfil);
} // end rps_dump_data_source_file

int
rps_dump_data_source_line(Rps_Dumper*du)
{
  if (!du)
    return 0;
  std::lock_guard<std::recursive_mutex> gu(du->du_mtx);
  return du->du_srclin;
} // end rps_dump_data_source_line


const std::string
rps_dump_explanation_string(Rps_Dumper*du)
{
  if (!du)
    return std::string("");
  std::lock_guard<std::recursive_mutex> gu(du->du_mtx);
  return du->du_explout.str();
} // end rps_dump_explanation_string

std::string
rps_dumper_temporary_path(Rps_Dumper*du, std::string shortpath)
{
  RPS_ASSERT(du != nullptr);
  std::string restemp;
  std::lock_guard<std::recursive_mutex> gu(du->du_mtx);
  if (shortpath.empty())
    {
      RPS_WARNOUT("empty shortpath"
                  << RPS_FULL_BACKTRACE(1, "rps_dumper_temporary_path/E"));
      throw RPS_RUNTIME_ERROR_OUT("empty shortpath");
    }
  int splen = shortpath.length();
  if (splen<4)
    {
      RPS_WARNOUT("too small shortpath=" << Rps_Cjson_String(shortpath)
                  << std::endl
                  << RPS_FULL_BACKTRACE(1, "rps_dumper_temporary_path/S"));
      throw RPS_RUNTIME_ERROR_OUT("too small shortpath");
    };
  bool goodshortpath = true;
  if (shortpath[0] == '.'
      && !(isalnum(shortpath[1]) || shortpath[1]=='_'))
    goodshortpath = false;
  for (int i=0; goodshortpath && i<splen; i++)
    {
      if (i>0 && shortpath[i]=='.' && shortpath[i-1]=='.')
        goodshortpath= false;
      else if (isalnum(shortpath[i]) || shortpath[i]=='_')
        continue;
      else
        goodshortpath= false;
    };
  if (!goodshortpath)
    {
      RPS_WARNOUT("bad shortpath=" << Rps_Cjson_String(shortpath)
                  << std::endl
                  << RPS_FULL_BACKTRACE(1, "rps_dumper_temporary_path/D"));
      throw RPS_RUNTIME_ERROR_OUT("bad shortpath");
    };
  restemp = du->temporary_opened_path(shortpath);
  return restemp;
} // end rps_dumper_temporary_path


bool
rps_dump_is_scanned_object(Rps_Dumper*du, Rps_ObjectRef obr)
{
  RPS_ASSERT(du);
  if (!obr)
    return false;
  std::lock_guard<std::recursive_mutex> gu(du->du_mtx);
  return (du->du_mapobjects.find(obr->oid()) != du->du_mapobjects.end());
} // end rps_dump_is_scanned_object

void
Rps_Dumper::scan_object(const Rps_ObjectRef obr)
{
  if (!obr)
    return;
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  if (du_mapobjects.find(obr->oid()) != du_mapobjects.end())
    return;
  if (!obr->get_space()) // transient
    return;
  du_mapobjects.insert({obr->oid(), obr});
  if (obr->get_mtime() > rps_get_start_wallclock_real_time())
    {
      du_newobcount++;
      RPS_DEBUG_LOG(DUMP, "new object #" << du_newobcount << ": " << obr
                    << " with mtime " << obr->get_mtime()
                    << " and start wallclock " <<  rps_get_start_wallclock_real_time());
    }
  du_scanque.push_back(obr);
  //  RPS_INFORMOUT("Rps_Dumper::scan_object adding oid " << obr->oid());
} // end Rps_Dumper::scan_object

void
Rps_Dumper::scan_value(const Rps_Value val, unsigned depth)
{
  if (!val || val.is_empty() || !val.is_ptr())
    return;
  val.to_ptr()->dump_scan(this,depth);
} // end Rps_Dumper::scan_value

Json::Value
Rps_Dumper::json_value(Rps_Value val)
{
  if (!val || val.is_empty())
    return Json::Value(Json::nullValue);
  else if (val.is_int())
    return Json::Value(Json::Int64(val.as_int()));
  else if (val.is_ptr() && is_dumpable_value(val))
    {
      return val.to_ptr()->dump_json(this);
    }
  else
    return Json::Value(Json::nullValue);
} // end Rps_Dumper::json_value

bool
Rps_Dumper::is_dumpable_objref(const Rps_ObjectRef obr)
{
  if (!obr)
    return false;
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  if (du_mapobjects.find(obr->oid()) != du_mapobjects.end())
    return true;
  auto obrspace = obr->get_space();
  if (!obrspace) // transient
    return false;
  return true;
} // end Rps_Dumper::is_dumpable_objref


bool
Rps_Dumper::is_dumpable_objattr(const Rps_ObjectRef obr)
{
  if (!obr)
    return false;
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  RPS_ASSERT(du_callframe && du_callframe->is_good_call_frame());
  if (!is_dumpable_objref(obr))
    return false;
  RPS_LOCALFRAME(RPS_CALL_FRAME_UNDESCRIBED,
                 du_callframe,
                 Rps_ObjectRef attrob;
                );
  RPS_POSSIBLE_BREAKPOINT(); // reached in commit ced1132d56d9 (May 2026)
  _f.attrob = obr;
#warning incomplete Rps_Dumper::is_dumpable_objattr
  return true;
} // end Rps_Dumper::is_dumpable_objattr


bool
Rps_Dumper::is_dumpable_value(const Rps_Value val)
{
  if (!val) return true;
  if (val.is_int() || val.is_string() || val.is_set() || val.is_tuple())
    return true;
  if (val.is_closure())
    {
      auto closv = val.as_closure();
      if (closv->is_transient()) return false;
      else
        return is_dumpable_objref(closv->conn());
    }
  else if (val.is_instance())
    {
      auto instv = val.as_instance();
      if (instv->is_transient()) return false;
      else
        return is_dumpable_objref(instv->conn());
    }
  if (val.is_object())
    return is_dumpable_objref(val.to_object());
  RPS_FATALOUT("Rps_Dumper::is_dumpable_value partly unimplemented for " << val);
#warning Rps_Dumper::is_dumpable_value partly unimplemented
} // end Rps_Dumper::is_dumpable_value

std::unique_ptr<std::ofstream>
Rps_Dumper::open_output_file(const std::string& relpath)
{
  RPS_ASSERT(relpath.size()>1 && relpath[0] != '/');
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  if (RPS_UNLIKELY(du_openedpathset.find(relpath) != du_openedpathset.end()))
    {
      RPS_WARNOUT("duplicate opened dump file " << relpath);
      throw std::runtime_error(std::string{"duplicate opened dump file "} + relpath);
    }
  std::string tempathstr =  temporary_opened_path(relpath);
  auto poutf= std::make_unique<std::ofstream>(tempathstr);
  if (!poutf || !poutf->is_open())
    {
      RPS_WARNOUT("dump failed to open ofstream " << tempathstr);
      throw std::runtime_error(std::string{"duplicate failed to open "} + tempathstr + ":" + strerror(errno));
    }
  du_openedpathset.insert(relpath);
  return poutf;
} // end Rps_Dumper::open_output_file


int
Rps_Dumper::scan_source_file_for_constants(const std::string&relfilename)
{
  int nbconst = 0;
  RPS_DEBUG_LOG(DUMP, "start dumper scan_source_file_for_constants file " << relfilename
                << std::endl
                << RPS_FULL_BACKTRACE(1, "Rps_Dumper::scan_source_file_for_constants"));
  RPS_ASSERT(relfilename.size()>2 && isalpha(relfilename[0]));
  std::string fullpath = std::string(rps_topdirectory)
                         + "/" + relfilename;
  std::ifstream ins(fullpath);
  unsigned lincnt = 0;
  for (std::string linbuf; std::getline(ins, linbuf); )
    {
      lincnt++;
      if (u8_check(reinterpret_cast<const uint8_t*> (linbuf.c_str()),
                   linbuf.size()))
        {
          RPS_WARNOUT("file " << fullpath << ", line " << lincnt
                      << " non UTF8:" << linbuf);
          continue;
        };
      const char*curpos = linbuf.c_str();
      char*foundpos = nullptr;
      while ((foundpos
              = strstr((char*)curpos, RPS_CONSTANTOBJ_PREFIX)) != nullptr)
        {
          const char*endpos=nullptr;
          bool ok=false;
          Rps_Id oid(foundpos + strlen(RPS_CONSTANTOBJ_PREFIX), &endpos, &ok);
          if (ok)
            {
              Rps_ObjectZone* curobz = Rps_ObjectZone::find(oid);
              Rps_ObjectRef obr(curobz);
              if (obr)
                {
                  scan_object(obr);
                  nbconst++;
                  std::lock_guard<std::recursive_mutex> gu(du_mtx);
                  if (du_constantobset.find(obr) != du_constantobset.end())
                    RPS_DEBUG_LOG(DUMP,
                                  "scan_source_file_for_constants const#"
                                  << nbconst << " is " << obr);
                  du_constantobset.insert(obr);
                }
              else
                RPS_WARNOUT("unknown object of oid " << oid
                            << " in file " << fullpath << " line " << lincnt);
              curpos = endpos;
            }
          else break;
        };
    }
  if (nbconst>0)
    RPS_INFORMOUT("found " << nbconst
                  << " constant[s] prefixed by "
                  << RPS_CONSTANTOBJ_PREFIX
                  << " in file " << rps_real_shell_file_path(fullpath)
                  << " of " << rps_decimal_string(lincnt) << " lines.");
  else
    RPS_DEBUG_LOG(DUMP, "scan_source_file_for_constants no constants in " << fullpath);
  return nbconst;
} // end Rps_Dumper::scan_source_file_for_constants

void
Rps_Dumper::add_constants_known_from_RefPerSys_system(void)
{
  Rps_ObjectRef obsystem = RPS_ROOT_OB(_1Io89yIORqn02SXx4p); //RefPerSys_system∈the_system_class);
  //RPS_ASSERT(obsystem == rpsKob_1Io89yIORqn02SXx4p);
  std::lock_guard<std::recursive_mutex> gudump(du_mtx);
  std::set<Rps_ObjectRef> constset;
  std::lock_guard<std::recursive_mutex> gusystem(*obsystem->objmtxptr());
  /// see code of rps_add_constant_object in utilities_rps.cc
  Rps_Value oldset = obsystem->get_physical_attr
                     (RPS_ROOT_OB(_2aNcYqKwdDR01zp0Xp)); // //"constant"∈named_attribute
  RPS_ASSERT(oldset.is_set());
  const Rps_SetOb* constoldset = oldset.as_set();
  /// TODO: please code review; Basile S. consider in start of july
  /// 2024 that in rare cases the garbage collector might move
  /// constoldset in the below for loop.
  for (auto it : *constoldset)
    {
      Rps_ObjectRef oldelem = *it;
      RPS_ASSERT(oldelem);
      RPS_DEBUG_LOG(DUMP, "add_constants_known_from_RefPerSys_system with oldelem=" << oldelem);
      this->du_constantobset.insert(oldelem);
    };
} // end Rps_Dumper::add_constants_known_from_RefPerSys_system

void
Rps_Dumper::scan_code_addr(const void*ad)
{
  /**
   * If we wanted to be more efficient, we should parse the
   * pseudo-file /proc/self/maps at start of dump, perhaps making some
   * std::map or other container from it.... See
   * http://man7.org/linux/man-pages/man5/proc.5.html for more....
   **/
  if (!ad)
    return;
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  static char rpsmodfmt[80];
  static size_t rpsmodfmtlen;
  if (!rpsmodfmt[0])
    {
      /// see GNUmakefile near its comment line containing:
      ///       # **generated binary modules.
      /// and the rps-generate-buildinfo.sh script.
      snprintf(rpsmodfmt, sizeof(rpsmodfmt),
               "__rps_%s_%s_%%-mod.so",
               rps_building_machname, rps_building_opersysname);
      rpsmodfmtlen = strlen(rpsmodfmt);
      RPS_ASSERT(rpsmodfmtlen<sizeof(rpsmodfmt)-4);
    };
  Dl_info di;
  memset(&di, 0, sizeof(di));
  if (!dladdr(ad, &di))
    return;
  if (!di.dli_fname)
    return;
  const char*lastslash = strrchr(di.dli_fname, '/');
  if (!lastslash)
    return;
  char idbuf[32];
  memset (idbuf, 0, sizeof(idbuf));
  int endpos = -1;
  if (sscanf(lastslash+1, rpsmodfmt, idbuf, &endpos) >= 1
      && endpos>(int) rpsmodfmtlen)
    {
      const char* endid=nullptr;
      bool okid=false;
      Rps_Id plugid (idbuf, &endid, &okid);
      if (plugid.valid() && *endid == (char)0 && okid)
        {
          Rps_ObjectZone* obz = Rps_ObjectZone::find(plugid);
          if (obz)
            {
              Rps_ObjectRef plugobr(obz);
              if (du_pluginobset.find(plugobr)
                  == du_pluginobset.end())
                {
                  du_pluginobset.insert(plugobr);
                  scan_object(plugobr);
                }
            };
        }
    }
} // end of Rps_Dumper::scan_code_addr


void
Rps_Dumper::rename_opened_files(void)
{
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  for (std::string curelpath: du_openedpathset)
    {
      std::string curpath = du_topdir + "/" + curelpath;
      if (!access(curpath.c_str(), F_OK))
        {
          std::string bak0path = curpath + "~";
          if (!access(bak0path.c_str(), F_OK))
            {
              std::string bak1path = bak0path + "~";
              (void) rename(bak0path.c_str(), bak1path.c_str());
            };
          if (rename(curpath.c_str(), bak0path.c_str()))
            RPS_WARNOUT("dump failed to backup " << curpath
                        << " to " << bak0path << ":" << strerror(errno));
        };
      std::string tempath = temporary_opened_path(curelpath);
      if (rename(tempath.c_str(), curpath.c_str()))
        RPS_FATALOUT("dump failed to rename " << tempath
                     << " as " << curpath);
    };
  du_openedpathset.clear();
} // end Rps_Dumper::rename_opened_files


//////////////// public interface to dumper::::
bool
rps_is_dumpable_objref(Rps_Dumper*du, const Rps_ObjectRef obr)
{
  RPS_ASSERT(du != nullptr);
  return du->is_dumpable_objref(obr);
} // end rps_is_dumpable_objref

bool rps_is_dumpable_objattr(Rps_Dumper*du, const Rps_ObjectRef obr)
{
  RPS_ASSERT(du != nullptr);
  return du->is_dumpable_objattr(obr);
} // end rps_is_dumpable_objattr

bool rps_is_dumpable_value(Rps_Dumper*du, const Rps_Value val)
{

  RPS_ASSERT(du != nullptr);
  return du->is_dumpable_value(val);
} // end rps_is_dumpable_value

void
rps_dump_scan_code_addr(Rps_Dumper*du, const void* ad)
{
  RPS_ASSERT(du != nullptr);
  if (ad)
    du->scan_code_addr(ad);
} // end rps_dump_scan_code_addr


void
rps_dump_scan_space_component(Rps_Dumper*du, Rps_ObjectRef obrspace, Rps_ObjectRef obrcomp)
{
  RPS_ASSERT(du != nullptr);
  du->scan_space_component(obrspace, obrcomp);
} // end rps_dump_scan_space_component

void
rps_dump_scan_object(Rps_Dumper*du, const Rps_ObjectRef obr)
{
  RPS_ASSERT(du != nullptr);
  du->scan_object(obr);
} // end rps_dump_scan_object

void rps_dump_scan_value(Rps_Dumper*du, const Rps_Value val, unsigned depth)
{
  RPS_ASSERT(du != nullptr);
  du->scan_value(val, depth);
} // end rps_dump_scan_value

Json::Value
rps_dump_json_value(Rps_Dumper*du, Rps_Value val)
{
  RPS_ASSERT(du != nullptr);
  if (!val || !rps_is_dumpable_value(du,val))
    return Json::Value(Json::nullValue);
  else return du->json_value(val);
} // end rps_dump_json_value

Json::Value
rps_dump_json_objectref(Rps_Dumper*du, Rps_ObjectRef obr)
{
  RPS_ASSERT(du != nullptr);
  if (!obr || !rps_is_dumpable_objref(du,obr))
    return Json::Value(Json::nullValue);
  else
    return Json::Value(obr->oid().to_string());
} // end rps_dump_json_objectref

void
Rps_TupleOb::dump_scan(Rps_Dumper*du, unsigned) const
{
  RPS_ASSERT(du != nullptr);
  for (auto obr: *this)
    du->scan_object(obr);
}

Json::Value
Rps_TupleOb::dump_json(Rps_Dumper*du) const
{
  RPS_ASSERT(du != nullptr);
  auto jtup = Json::Value(Json::objectValue);
  jtup["vtype"] = Json::Value("tuple");
  auto jvec = Json::Value(Json::arrayValue);
  jvec.resize(cnt()); // reservation
  int ix=0;
  for (auto obr: *this)
    if (rps_is_dumpable_objref(du,obr))
      jvec[ix++] = rps_dump_json_objectref(du,obr);
  jvec.resize(ix);  // shrink to fit
  jtup["comp"] = jvec;
  return jtup;
} // end Rps_TupleOb::dump_json


////////////////
void
Rps_SetOb::dump_scan(Rps_Dumper*du, unsigned) const
{
  RPS_ASSERT(du != nullptr);
  for (auto obr: *this)
    du->scan_object(obr);
}

Json::Value
Rps_SetOb::dump_json(Rps_Dumper*du) const
{
  RPS_ASSERT(du != nullptr);
  auto  jset = Json::Value(Json::objectValue);
  jset["vtype"] = Json::Value("set");
  auto jvec = Json::Value(Json::arrayValue);
  for (auto obr: *this)
    if (rps_is_dumpable_objref(du,obr))
      jvec.append(rps_dump_json_objectref(du,obr));
  jset["elem"] = jvec;
  return jset;
} // end Rps_SetOb::dump_json

////////////////
void
Rps_ClosureZone::dump_scan(Rps_Dumper*du, unsigned depth) const
{
  RPS_ASSERT(du != nullptr);
  auto obrcon = conn();
  du->scan_object(obrcon);
  if (du->is_dumpable_objref(obrcon))
    {
      for (auto v: *this)
        du->scan_value(v, depth+1);
    }
  if (!is_metatransient())
    du->scan_object(metaobject());
} // end Rps_ClosureZone::dump_scan



Json::Value
Rps_ClosureZone::dump_json(Rps_Dumper*du) const
{
  RPS_ASSERT(du != nullptr);
  if (!rps_is_dumpable_objref(du,conn()) || is_transient())
    return Json::Value(Json::nullValue);
  auto  hjclo = Json::Value(Json::objectValue);
  hjclo["vtype"] = Json::Value("closure");
  hjclo["fn"] = rps_dump_json_objectref(du,conn());
  auto jvec = Json::Value(Json::arrayValue);
  for (Rps_Value sonval: *this)
    jvec.append(rps_dump_json_value(du,sonval));
  hjclo["env"] = jvec;
  if (!is_metatransient())
    {
      auto md = get_metadata();
      Rps_ObjectRef metaobr = md.first;
      int32_t metarank = md.second;
      if (metaobr)
        {
          hjclo["metaobj"] = rps_dump_json_objectref(du,metaobr);
          hjclo["metarank"] = Json::Value(metarank);
        }
    }
  return hjclo;
} // end Rps_ClosureZone::dump_json

////////////////


void
Rps_InstanceZone::dump_scan(Rps_Dumper*du, unsigned depth) const
{
  RPS_ASSERT(du != nullptr);
  auto obrcon = conn();
  du->scan_object(obrcon);
  if (du->is_dumpable_objref(obrcon))
    {
      for (auto v: *this)
        du->scan_value(v, depth+1);
    }
  if (!is_metatransient())
    du->scan_object(metaobject());
} // end Rps_InstanceZone::dump_scan


Json::Value
Rps_InstanceZone::dump_json(Rps_Dumper*du) const
{
  RPS_ASSERT(du != nullptr);
  if (!rps_is_dumpable_objref(du,conn()) || is_transient())
    return Json::Value(Json::nullValue);
  auto  hjins = Json::Value(Json::objectValue);
  hjins["vtype"] = Json::Value("instance");
  hjins["isize"] = Json::Value(cnt());
  hjins["iclass"] = rps_dump_json_objectref(du,get_class());
  auto atset = set_attributes();
  const  Rps_Value* csons = const_sons();
  unsigned nbsons = cnt();
  int atlen = 0;
  int nbattrs = 0;
  if (atset)
    {
      atlen = atset->cardinal();
      auto jvattrs = Json::Value(Json::arrayValue);
      jvattrs.resize(atlen); // reservation
      int attrix = 0;
      for (Rps_ObjectRef obattr: *atset)
        {
          attrix++;
          if (attrix > (int)nbsons)
            break;
          if (!rps_is_dumpable_objref(du, obattr))
            {
              jvattrs.append(Json::Value(Json::nullValue));
              continue;
            }
          auto jent = Json::Value(Json::objectValue);
          jent["iat"] = rps_dump_json_objectref(du,obattr);
          jent["iva"] = rps_dump_json_value(du,csons[attrix-1]);
          jvattrs.append(jent);
          nbattrs++;
        }
      jvattrs.resize(nbattrs); // reservation
      hjins["iattrs"] = jvattrs;
      auto jvcomps = Json::Value(Json::arrayValue);
      jvcomps.resize(nbsons-nbattrs); // reservation
      for (int compix = attrix; compix<(int)nbsons; compix++)
        {
          jvcomps.append(rps_dump_json_value(du,csons[compix]));
        }
      hjins["icomps"] = jvcomps;
    }
  if (!is_metatransient())
    {
      auto md = get_metadata();
      Rps_ObjectRef metaobr = md.first;
      int32_t metarank = md.second;
      if (metaobr)
        {
          hjins["metaobj"] = rps_dump_json_objectref(du,metaobr);
          hjins["metarank"] = Json::Value(metarank);
        }
    }
  return hjins;
} // end Rps_InstanceZone::dump_json


////////////////
void
Rps_ObjectZone::dump_scan(Rps_Dumper*du, unsigned) const
{
  RPS_ASSERT(du != nullptr);
  rps_dump_scan_object(du,Rps_ObjectRef(this));
}

Json::Value
Rps_ObjectZone::dump_json(Rps_Dumper*du) const
{
  RPS_ASSERT(du != nullptr);
  RPS_UNIQUE_BREAKPOINT();
  return rps_dump_json_objectref(du,Rps_ObjectRef(this));
} // end Rps_ObjectZone::dump_json

//////////////////////////////////////////////////////////////// dump

void
Rps_Dumper::scan_roots(void)
{
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  int nbroots = 0;
  RPS_DEBUG_LOG(DUMP, "dumper: scan_roots begin");
  rps_each_root_object([&](Rps_ObjectRef obr)
  {
    rps_dump_scan_object(this,obr);
    nbroots++;
  });
  RPS_DEBUG_LOG(DUMP, "dumper: scan_roots ends nbroots#" << nbroots);
} // end Rps_Dumper::scan_roots

Rps_ObjectRef
Rps_Dumper::pop_object_to_scan(void)
{
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  if (du_scanque.empty())
    return Rps_ObjectRef(nullptr);
  auto obr = du_scanque.front();
  du_scanque.pop_front();
  return obr;
} // end Rps_Dumper::pop_object_to_scan


void
Rps_Dumper::scan_loop_pass(void)
{
  Rps_ObjectRef curobr;
  int count=0;
  // no locking here, it happens in pop_object_to_scan & scan_object_contents
  //  RPS_INFORMOUT("scan_loop_pass start");
  while ((curobr=pop_object_to_scan()))
    {
      count++;
      // RPS_INFORMOUT("scan_loop_pass count#" << count
      //              << " curobr=" << curobr->oid());
      scan_object_contents(curobr);
    };
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  du_explout << "Scanned " << rps_decimal_string (count) << " objects"
             << " (" << __FILE__ << ":" << rps_decimal_string(__LINE__)
             << ")"
             << std::endl;
  RPS_DEBUG_LOG(DUMP, "dumper: scan_loop_pass end count#" << count);
} // end Rps_Dumper::scan_loop_pass



void
Rps_Dumper::scan_object_contents(Rps_ObjectRef obr)
{
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  obr->dump_scan_contents(this);
  Rps_ObjectRef spacobr(obr->get_space());
  rps_dump_scan_object(this,spacobr);
} // end Rps_Dumper::scan_object_contents



void
Rps_Dumper::scan_every_source_file_for_constants(void)
{
  int nbscanedfiles = 0;
  int nbtotconsts = 0;
  for (const char*const*pcurfilename = rps_files;
       *pcurfilename; pcurfilename++)
    {
      const char*curpath = *pcurfilename;
      int lencurpath = strlen(curpath);
      /// Files inside generated/ are generated by some previous dump
      /// so should be skipped
      /// files under .attic are also ignored
      if (lencurpath < 8
          || strstr(curpath, "generated/") || strstr(curpath, ".attic/"))
        continue;
      // Files whose name start with _ are also temporary C or C++
      // source code
      if (lencurpath>6 && curpath[0]=='_'
          && (!strcmp(curpath+lencurpath-3, ".cc")
              || !strcmp(curpath+lencurpath-3, ".hh")
              || !strcmp(curpath+lencurpath-2, ".c")
              || !strcmp(curpath+lencurpath-2, ".h")))
        continue;
      if (!strcmp(curpath+lencurpath-3, ".cc")
          || !strcmp(curpath+lencurpath-3, ".hh")
          || !strcmp(curpath+lencurpath-3, ".yy")
          || !strcmp(curpath+lencurpath-4, ".yyp")
          || (!strcmp(curpath+lencurpath-5, ".cbrt")))
        {
          std::string relfilname = curpath;
          nbtotconsts += scan_source_file_for_constants(relfilname);
          nbscanedfiles++;
        };
    };
  RPS_INFORMOUT("scanned " << nbscanedfiles << " source files for constants." << std::endl
                << "found " << nbtotconsts << " occurrences.");
} // end of scan_every_source_file_for_constants

void
Rps_Dumper::copy_one_source_file(const std::string& relsrcpath)
{
  /// This function should copy the given relative source path in the
  /// top directory (e.g. refpersys.hh) to the dump directory. It should
  /// not do anything if the dump directory is the source one
  /// rps_topdirectory....  See also the rps_files constant array.
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  if (is_dumping_into_topdir())
    return;
  std::string fullsrcpath = std::string(rps_topdirectory) + "/" + relsrcpath;
  char* realsrc = realpath(fullsrcpath.c_str(), nullptr);
  if (!realsrc)
    RPS_FATALOUT("copy_one_source_file fails realpath " << Rps_QuotedC_String(fullsrcpath)
                 << ":" << strerror(errno));
  {
    std::string outnam(std::string(du_topdir) + "/" + basename(realsrc));
    std::ifstream infil(realsrc);
    std::ofstream outfil(outnam);
    do
      {
        constexpr int rdsiz = 256;
        char ibuf[rdsiz+8];
        memset(ibuf, 0, sizeof(ibuf));
        infil.read(ibuf, rdsiz);
        if (!infil)
          break;
        int rdcnt = infil.gcount();
        if (rdcnt<0)
          break;
        outfil.write(ibuf, rdcnt);
        if (outfil.fail())
          RPS_FATALOUT("copy_one_source_file realpath "
                       << Rps_QuotedC_String(fullsrcpath)
                       << " write failure  to " << outnam);
      }
    while (infil);
  }
#warning review needed for Rps_Dumper::copy_one_source_file
  free (realsrc);
} // end Rps_Dumper::copy_one_source_file

void
Rps_Dumper::make_source_directory(const std::string& relsrcdir)
{
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  /// This function should make a given source directory
  /// e.g. refpersys.hh to the dump directory. It should not do
  /// anything if the dump directory is the source one
  /// rps_topdirectory....
  /// See also the rps_subdirectories constant array.
  if (is_dumping_into_topdir())
    return;
#warning unimplemented  Rps_Dumper::make_source_directory
  RPS_FATALOUT("unimplemented Rps_Dumper::make_source_directory relsrcdir="
               << relsrcdir << " to dumpdir " << du_topdir);
} // end Rps_Dumper::make_source_directory

void
Rps_Dumper::write_all_space_files(void)
{
  RPS_DEBUG_LOG(DUMP, "dumper write_all_space_files start");
  std::set<Rps_ObjectRef> spaceset;
  {
    std::lock_guard<std::recursive_mutex> gu(du_mtx);
    for (auto it: du_spacemap)
      spaceset.insert(it.first);
  }
  int nbspace = 0;
  for (Rps_ObjectRef spacobr : spaceset)
    {
      write_space_file(spacobr);
      nbspace++;
    }
  RPS_INFORMOUT("wrote " << nbspace << " space files into "
                << du_topdir);
} // end Rps_Dumper::write_all_space_files

void
Rps_Dumper::write_generated_roots_file(void)
{
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  RPS_DEBUG_LOG(DUMP, "dumper write_generated_roots_file start");
  auto rootpathstr = std::string{"generated/rps-roots.hh"};
  auto pouts = open_output_file(rootpathstr);
  rps_emit_gplv3_copyright_notice(*pouts, /*path:*/rootpathstr,
                                  /*prefix:*/ "//:", /*suffix:*/"",
                                  /*owner:*/"", /*reason:*/"");
  *pouts << "/// generated by write_generated_roots_file from "
         << __FILE__ << ":" << rps_decimal_string(__LINE__) << std::endl;
  *pouts << "///! To add a new generated root, use rps_add_root_object"
         << std::endl
         << "///! or several plugins under plugins_dir/"
         << std::endl;
  *pouts << std::endl
         << "#ifndef RPS_INSTALL_ROOT_OB" << std::endl
         << "#error RPS_INSTALL_ROOT_OB(Oid) macro undefined" << std::endl
         << "#endif /*undefined RPS_INSTALL_ROOT_OB*/" << std::endl << std::endl;
  int rootcnt = 0;
  //  std::ofstream& out = *pouts;
  rps_each_root_object([=, &pouts, &rootcnt](Rps_ObjectRef obr)
  {
    rootcnt++;
    if (rootcnt % 10 == 0)
      {
        (*pouts) << std::endl
                 << "///~#°" << rps_decimal_string(rootcnt) << std::endl;
      };
    RPS_ASSERT(obr);
    (*pouts) << "RPS_INSTALL_ROOT_OB(" << obr->oid() << ") //";
    std::lock_guard<std::recursive_mutex> guobr(*(obr->objmtxptr()));
    Rps_ObjectRef obclass = obr->get_class();
    RPS_ASSERT(obclass);
    if (auto clapayl = obr->get_dynamic_payload<Rps_PayloadClassInfo>())
      {
        if (obclass == Rps_ObjectRef::the_class_class())
          {
            (*pouts) << clapayl->class_name_str() << "∈class";
          }
        else
          {
            auto claclapayl = obclass->get_dynamic_payload<Rps_PayloadClassInfo>();
            RPS_ASSERT(claclapayl);
            (*pouts) << clapayl->class_name_str() << "∈" << claclapayl->class_name_str();
          }
      }
    else if (auto symbpayl = obr->get_dynamic_payload<Rps_PayloadSymbol>())
      {
        if (obclass == Rps_ObjectRef::the_symbol_class())
          {
            (*pouts) << symbpayl->symbol_name()  << "∈symbol";
          }
        else
          {
            auto claclapayl = obclass->get_dynamic_payload<Rps_PayloadClassInfo>();
            RPS_ASSERT(claclapayl);
            (*pouts) << symbpayl->symbol_name() << "∈" << claclapayl->class_name_str();
          }
      }
    else
      {
        auto claclapayl = obclass->get_dynamic_payload<Rps_PayloadClassInfo>();
        Rps_Value nameval = obr->get_physical_attr(Rps_ObjectRef::the_name_object());
        RPS_ASSERT(claclapayl);
        if (nameval.is_string())
          (*pouts) << '"' << Rps_Cjson_String(nameval.to_cppstring()) << '"';
        (*pouts) << "∈" << claclapayl->class_name_str();
      };
    (*pouts) << " h:" << rps_decimal_string(obr->obhash()) << std::endl;
  });
  /// output a 72 stars comment to ease GNU emacs rectangle facilities
  {
    *pouts << "/";
    for (int k=0; k<72; k++) *pouts << "*";
    *pouts << "/" << std::endl;
  }
  *pouts << std::endl
         << "#undef RPS_NB_ROOT_OB" << std::endl
         << "#define RPS_NB_ROOT_OB " << rootcnt << std::endl;
  *pouts << std::endl
         << "#undef RPS_INSTALL_ROOT_OB" << std::endl;
  *pouts << "/// end of RefPerSys roots file " << rootpathstr << std::endl;
  RPS_DEBUG_LOG(DUMP, "dumper write_generated_roots_file end rootcnt=" << rootcnt << std::endl);
} // end Rps_Dumper::write_generated_roots_file

void
Rps_Dumper::write_generated_names_file(void)
{
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  auto rootpathstr = std::string{"generated/rps-names.hh"};
  RPS_DEBUG_LOG(DUMP, "dumper write_generated_names_file start");
  auto pouts = open_output_file(rootpathstr);
  rps_emit_gplv3_copyright_notice(*pouts, rootpathstr,
                                  /*prefix:*/ "//:", /*suffix:*/"",
                                  /*owner:*/"", /*reason:*/"");
  *pouts << "/// generated by write_generated_names_file from "
         << __FILE__ << ":" << rps_decimal_string(__LINE__) << std::endl;
  ///
  *pouts << "///! To add a new generated name, use rps_add_root_object"
         << std::endl
         << "///! or several plugins under plugins_dir/"
         << std::endl
         << "///! or Rps_PayloadSymbol:: register_name" << std::endl
         << "///! or Rps_PayloadSymbol:: register_strong_name" << std::endl
         << "///! or Rps_PayloadSymbol:: register_weak_name" << std::endl;

  *pouts << std::endl
         << "#ifndef RPS_INSTALL_NAMED_ROOT_OB" << std::endl
         << "#error RPS_INSTALL_NAMED_ROOT_OB(Oid,Name) macro undefined" << std::endl
         << "#endif /*undefined RPS_INSTALL_NAMED_ROOT_OB*/" << std::endl << std::endl;
  int namecnt = 0;
  //  std::ofstream& out = *pouts;
  rps_each_root_object([=, &pouts, &namecnt](Rps_ObjectRef obr)
  {
    Rps_PayloadSymbol* cursym = obr->get_dynamic_payload<Rps_PayloadSymbol>();
    if (!cursym || cursym->symbol_is_weak())
      return;
    std::lock_guard<std::recursive_mutex> gu(*(obr->objmtxptr()));
    std::lock_guard<std::recursive_mutex> gucla(*(obr->get_class()->objmtxptr()));
    (*pouts) << "RPS_INSTALL_NAMED_ROOT_OB(" << obr->oid()
             << "," << (cursym->symbol_name()) << ")"
             << " //∈" << obr->get_class()
             << " h:" << rps_decimal_string(obr->obhash())
             << std::endl;
    namecnt++;
  });
  *pouts << std::endl
         << "#undef RPS_NB_NAMED_ROOT_OB" << std::endl
         << "#define RPS_NB_NAMED_ROOT_OB " << namecnt << std::endl;
  *pouts << std::endl
         << "#undef RPS_INSTALL_NAMED_ROOT_OB" << std::endl;
  *pouts << "/// end of RefPerSys roots file " << rootpathstr << std::endl;
  RPS_DEBUG_LOG(DUMP, "dumper write_generated_names_file end namecnt=" << namecnt << std::endl);

} // end Rps_Dumper::write_generated_names_file



void
Rps_Dumper::write_generated_constants_file(void)
{
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  auto rootpathstr = std::string{"generated/rps-constants.hh"};
  RPS_DEBUG_LOG(DUMP, "dumper write_generated_constants_file start");
  auto pouts = open_output_file(rootpathstr);
  rps_emit_gplv3_copyright_notice(*pouts, rootpathstr,
                                  /*prefix:*/ "//:", /*suffix:*/"",
                                  /*owner:*/"", /*reason:*/"");
  unsigned constcnt = 0;
  *pouts << std::endl << "/// collection of constant objects, mentioned in C++ files, "<< std::endl
         << "/// .... prefixed with '"
         <<  RPS_CONSTANTOBJ_PREFIX << "' followed by an oid." << std::endl;
  *pouts << "/// also the constant _2aNcYqKwdDR01zp0Xp attribute" << std::endl
         << "/// .... in _1Io89yIORqn02SXx4p == RefPerSys_system" << std::endl;
  *pouts << "/// generated by write_generated_constants_file from " << __FILE__
         << ":" << rps_decimal_string(__LINE__-1) << std::endl;
  *pouts << "///! To add a new generated constant, use rps_add_constant_object"
         << std::endl
         << "///! or several plugins under plugins_dir/";
  *pouts << std::endl
         << "#ifndef RPS_INSTALL_CONSTANT_OB" << std::endl
         << "#error RPS_INSTALL_CONSTANT_OB(Oid) macro undefined" << std::endl
         << "#endif /*undefined RPS_INSTALL_CONSTANT_OB*/" << std::endl << std::endl;
  for (Rps_ObjectRef constobr : du_constantobset)
    {
      if (constcnt % 10 == 0)
        *pouts << std::endl;
      std::string constname;
      RPS_ASSERT(constobr);
      bool constissymb = false;
      std::lock_guard<std::recursive_mutex> guconstobr(*(constobr->objmtxptr()));
      Rps_Value constnamev =
        constobr->get_physical_attr(RPS_ROOT_OB(_1EBVGSfW2m200z18rx)); //name
      if (constnamev && constnamev.is_ptr() && constnamev.is_string())
        constname = constnamev.to_cppstring();
      else
        {
          Rps_PayloadSymbol*constsymbpayl = constobr->get_dynamic_payload<Rps_PayloadSymbol>();
          if (constsymbpayl)
            {
              constissymb = true;
              constname = constsymbpayl->symbol_name();
            }
        };
      Rps_ObjectRef obclass = constobr->get_class();
      std::string klassname;
      RPS_ASSERT(obclass);
      std::lock_guard<std::recursive_mutex> guclassobr(*(obclass->objmtxptr()));
      Rps_Value classnamev =
        obclass->get_physical_attr(RPS_ROOT_OB(_1EBVGSfW2m200z18rx)); //name
      if (classnamev && classnamev.is_ptr() && classnamev.is_string())
        klassname = classnamev.to_cppstring();
      *pouts << "RPS_INSTALL_CONSTANT_OB(" << constobr->oid() << ")";
      if (!constname.empty() && !klassname.empty())
        *pouts << " //" << (constissymb?"€":"!") << constname << "∈"// U+2208 ELEMENT OF
               << klassname;
      else if (!constname.empty())
        {
          if (constissymb)
            *pouts << " //$" << constname;
          else
            *pouts << " //:" << constname;
        }
      else if (!klassname.empty())
        *pouts << " //-∈" // U+2208 ELEMENT OF
               << klassname;
      *pouts << " h:" << rps_decimal_string(constobr->obhash()) << std::endl;
      constcnt ++;
    }
  *pouts << std::endl << "#undef RPS_INSTALL_CONSTANT_OB" << std::endl << std::endl;
  *pouts << std::endl
         << "#undef  RPS_NB_CONSTANT_OB" << std::endl
         << "#define RPS_NB_CONSTANT_OB " << constcnt << std::endl << std::endl;
  *pouts << "/// end of RefPerSys constants file " << rootpathstr << std::endl;
  RPS_DEBUG_LOG(DUMP, "dumper write_generated_constants_file end constcnt=" << constcnt << std::endl);
} // end Rps_Dumper::write_generated_constants_file



void
Rps_Dumper::write_generated_data_file(void)
{
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  char osbuf[64];
  struct rps_type_info_st parser_typinf = rps_parser_query_type_info();
  memset (osbuf, 0, sizeof(osbuf));
  char cwdbuf[rps_path_byte_size+4];
  memset (cwdbuf, 0, sizeof(cwdbuf));
  if (getcwd(cwdbuf, rps_path_byte_size) == nullptr)
    RPS_FATALOUT("failed to getcwd into buffer of "
                 << (rps_path_byte_size+4) << " bytes: "
                 << strerror(errno));
  int osl = strlen(rps_building_operating_system);
  if (osl > (int)sizeof(osbuf)-2)
    osl = sizeof(osbuf)-2;
  for (int i=0; i<osl; i++)
    {
      if (isalnum(rps_building_operating_system[i]))
        osbuf[i] = rps_building_operating_system[i];
      else osbuf[i] = '_';
    };
  char machinebuf[48];
  memset(machinebuf, 0, sizeof(machinebuf));
  int ml = strlen(rps_building_machine);
  if (ml>(int)sizeof(machinebuf)-2)
    ml = (int)sizeof(machinebuf)-2;
  for (int i=0; i<ml; i++)
    {
      if (isalnum(rps_building_machine[i]))
        machinebuf[i] = rps_building_machine[i];
      else
        machinebuf[i] = '_';
    }
  std::string datapathstr = std::string{"generated/rpsdata_"}
                            + std::string(osbuf)+std::string{"_"} + std::string(machinebuf) + ".h";
  std::string gendatapathstr = std::string{"generated/rpsdata.h"};
  auto pouts = open_output_file(datapathstr);
  rps_emit_gplv3_copyright_notice(*pouts, datapathstr,
                                  /*prefix:*/ "//:", /*suffix:*/"",
                                  /*owner:*/"", /*reason:*/"");
  *pouts << "/// generated by write_generated_data_file from "
         << __FILE__ << ":" << rps_decimal_string(__LINE__) << std::endl;
  *pouts << "/// pass RPS_SILENT_COMPILE to preprocessor to skip ..."
         << std::endl
         << "///.... a generated pragma message" << std::endl;
  *pouts << "#ifndef RPS_DATA_INCLUDED\n" << "#define RPS_DATA_INCLUDED /*really!*/1" << std::endl;
  *pouts << "#define RPS_BUILDING_HOST \"" << rps_building_host << "\"" << std::endl;
  *pouts << "#define RPS_BUILDING_OPERATING_SYSTEM \"" << osbuf << "\"" << std::endl;
  *pouts << "#define RPS_BUILDING_MACHINE \"" << machinebuf << "\"" << std::endl;
  *pouts << "#define RPS_PATH_BYTE_SIZE " << rps_decimal_string(rps_path_byte_size) << std::endl;
  *pouts << "#define RPS_SC_VERSION " << rps_decimal_string(sysconf(_SC_VERSION)) << std::endl;
  *pouts << "#define RPS_XOPEN_VERSION " << rps_decimal_string(sysconf(_SC_XOPEN_VERSION)) << std::endl;
  *pouts << "#define RPS_POSIX_LINE_MAX " << rps_decimal_string(sysconf(_SC_LINE_MAX)) << std::endl;
  *pouts << "#define RPS_POSIX_ARG_MAX " << rps_decimal_string(sysconf(_SC_ARG_MAX)) << std::endl;
  *pouts << "#define RPS_POSIX_PAGE_SIZE " << rps_decimal_string(sysconf(_SC_PAGE_SIZE)) << std::endl;
  *pouts << "#define RPS_POSIX_PATH_MAX /*for $HOME°*/ "
         << rps_decimal_string(pathconf(getenv("HOME"),_PC_PATH_MAX)) << std::endl;
  RPS_POSSIBLE_BREAKPOINT();
  if (!strcmp(cwdbuf, rps_topdirectory))
    *pouts << "#define RPS_BUILDING_WORKING_DIRECTORY rps_topdirectory" << std::endl;
  else
    *pouts << "#define RPS_BUILDING_WORKING_DIRECTORY " << Rps_QuotedC_String(cwdbuf) << std::endl;
  /// all the below sizeof are very unlikely to exceed 100 so dont neeed rps_decimal_string
  *pouts << "/// common `sizeof' from " << __FILE__ << ":"
         << rps_decimal_string(__LINE__)
         << " " << __FUNCTION__ << std::endl;
  *pouts << "#define RPS_SIZEOF_BOOL " << sizeof(bool) << std::endl;
  *pouts << "#define RPS_SIZEOF_SHORT " << sizeof(short) << std::endl;
  *pouts << "#define RPS_SIZEOF_INT " << sizeof(int) << std::endl;
  *pouts << "#define RPS_SIZEOF_LONG " << sizeof(long) << std::endl;
  *pouts << "#define RPS_SIZEOF_FLOAT " << sizeof(float) << std::endl;
  *pouts << "#define RPS_SIZEOF_DOUBLE " << sizeof(double) << std::endl;
  *pouts << "#define RPS_SIZEOF_PTR " << sizeof(void*) << std::endl;
  *pouts << "#define RPS_SIZEOF_INTPTR_T " << sizeof(intptr_t) << std::endl;
  *pouts << "#define RPS_SIZEOF_LONG " << sizeof(long) << std::endl;
  *pouts << "#define RPS_SIZEOF_PTR " << sizeof(void*) << std::endl;
  *pouts << "/// c++ size std::mutex & std::recursive_mtx & std::string" << std::endl;
  *pouts << "#define RPS_SIZEOF_STDMUTEX " << sizeof(std::mutex) << std::endl;
  *pouts << "#define RPS_SIZEOF_STDRECURSIVEMUTEX " << sizeof(std::recursive_mutex) << std::endl;
  *pouts << "#define RPS_SIZEOF_STDSTRING " << sizeof(std::string) << std::endl;
  *pouts << "/// c++ size std::lock_guard<std::recursive_mutex> & std::map<std::string,void*>" << std::endl;
  *pouts << "#define RPS_SIZEOF_LOCKGURECMTX " << sizeof(std::lock_guard<std::recursive_mutex>) << std::endl;
  *pouts << "#define RPS_SIZEOF_MAPSTR2PTR " << sizeof(std::map<std::string,void*>) << std::endl;
  *pouts << "#define RPS_SIZEOF_FILE " << sizeof(FILE) << std::endl;
  *pouts << "#define RPS_SIZEOF_STRINGSTREAM " << sizeof(std::stringstream) << std::endl;
  *pouts << "#define RPS_SIZEOF_INTPTR_T " << sizeof(std::intptr_t) << std::endl;
  *pouts << "#define RPS_SIZEOF_PID_T " << sizeof(pid_t) << std::endl;
  *pouts << "#define RPS_SIZEOF_PTHREAD_T " << sizeof(pthread_t) << std::endl;
  *pouts << "#define RPS_SIZEOF_JMP_BUF " << sizeof(jmp_buf) << std::endl;
  *pouts << "#define RPS_SIZEOF_VALUE " << sizeof(Rps_Value) << std::endl;
  *pouts << "#define RPS_SIZEOF_TWOVALUES " << sizeof(Rps_TwoValues) << std::endl;
  *pouts << "#define RPS_SIZEOF_OBJECTREF " << sizeof(Rps_ObjectRef) << std::endl;
  *pouts << "#define RPS_SIZEOF_RPS_OBJECTZONE " << sizeof(Rps_ObjectZone) << std::endl;
  *pouts << "#define RPS_SIZEOF_RPS_OBJECTVALUE " << sizeof(Rps_ObjectValue) << std::endl;
  *pouts << "#define RPS_SIZEOF_RPS_STRING " << sizeof(Rps_String) << std::endl;
  *pouts << "#define RPS_SIZEOF_RPS_DOUBLE " << sizeof(Rps_Double) << std::endl;
  *pouts << "#define RPS_SIZEOF_RPS_SETOB " << sizeof(Rps_SetOb) << std::endl;
  *pouts << "#define RPS_SIZEOF_RPS_TUPLEOB " << sizeof(Rps_TupleOb) << std::endl;
  *pouts << "#define RPS_SIZEOF_RPS_CLOSUREZONE " << sizeof(Rps_ClosureZone) << std::endl;
  *pouts << "#define RPS_SIZEOF_RPS_INSTANCEZONE " << sizeof(Rps_InstanceZone) << std::endl;
  *pouts << "#define RPS_SIZEOF_RPS_CALLFRAME " << sizeof(Rps_CallFrame) << std::endl;
  *pouts << "#define RPS_SIZEOF_RPS_PAYLOAD " << sizeof(Rps_Payload) << std::endl;
  *pouts << "#define RPS_SIZEOF_RPS_TOKENSOURCE " << sizeof(Rps_TokenSource) << std::endl;
  *pouts << "#define RPS_SIZEOF_RPS_PARSER_DATA " << parser_typinf.typinf_size << std::endl;
  ///
  *pouts << "///" << std::endl;
  *pouts << "/// common `alignof' from " << __FILE__ << ":"
         << rps_decimal_string(__LINE__)
         << " " << __FUNCTION__ << std::endl;
  *pouts << "#define RPS_ALIGNOF_BOOL " << alignof(bool) << std::endl;
  *pouts << "#define RPS_ALIGNOF_SHORT " << alignof(short) << std::endl;
  *pouts << "#define RPS_ALIGNOF_INT " << alignof(int) << std::endl;
  *pouts << "#define RPS_ALIGNOF_LONG " << alignof(long) << std::endl;
  *pouts << "#define RPS_ALIGNOF_FLOAT " << alignof(float) << std::endl;
  *pouts << "#define RPS_ALIGNOF_DOUBLE " << alignof(double) << std::endl;
  *pouts << "#define RPS_ALIGNOF_PTR " << alignof(void*) << std::endl;
  *pouts << "#define RPS_ALIGNOF_LONG " << alignof(long) << std::endl;
  *pouts << "#define RPS_ALIGNOF_INTPTR_T " << alignof(std::intptr_t) << std::endl;
  *pouts << "#define RPS_ALIGNOF_STDMUTEX " << alignof(std::mutex) << std::endl;
  *pouts << "#define RPS_ALIGNOF_STDRECURSIVEMUTEX " << alignof(std::recursive_mutex) << std::endl;
  *pouts << "#define RPS_ALIGNOF_STDSTRING " << alignof(std::string) << std::endl;
  *pouts << "/// c++ align std::lock_guard<std::recursive_mutex> & std::map<std::string,void*>" << std::endl;
  *pouts << "#define RPS_ALIGNOF_LOCKGURECMTX " << alignof(std::lock_guard<std::recursive_mutex>) << std::endl;
  *pouts << "#define RPS_ALIGNOF_MAPSTR2PTR " << alignof(std::map<std::string,void*>) << std::endl;
  *pouts << "#define RPS_ALIGNOF_FILE " << alignof(FILE) << std::endl;
  *pouts << "#define RPS_ALIGNOF_STRINGSTREAM " << alignof(std::stringstream) << std::endl;
  *pouts << "#define RPS_ALIGNOF_PID_T " << alignof(pid_t) << std::endl;
  *pouts << "#define RPS_ALIGNOF_PTHREAD_T " << alignof(pthread_t) << std::endl;
  *pouts << "#define RPS_ALIGNOF_JMP_BUF " << alignof(jmp_buf) << std::endl;
  *pouts << "#define RPS_ALIGNOF_VALUE " << alignof(Rps_Value) << std::endl;
  *pouts << "#define RPS_ALIGNOF_TWOVALUES " << alignof(Rps_TwoValues) << std::endl;
  *pouts << "#define RPS_ALIGNOF_OBJECTREF " << alignof(Rps_ObjectRef) << std::endl;
  *pouts << "#define RPS_ALIGNOF_RPS_OBJECTZONE " << alignof(Rps_ObjectZone) << std::endl;
  *pouts << "#define RPS_ALIGNOF_RPS_OBJECTVALUE " << alignof(Rps_ObjectValue) << std::endl;
  *pouts << "#define RPS_ALIGNOF_RPS_STRING " << alignof(Rps_String) << std::endl;
  *pouts << "#define RPS_ALIGNOF_RPS_DOUBLE " << alignof(Rps_Double) << std::endl;
  *pouts << "#define RPS_ALIGNOF_RPS_SETOB " << alignof(Rps_SetOb) << std::endl;
  *pouts << "#define RPS_ALIGNOF_RPS_TUPLEOB " << alignof(Rps_TupleOb) << std::endl;
  *pouts << "#define RPS_ALIGNOF_RPS_CLOSUREZONE " << alignof(Rps_ClosureZone) << std::endl;
  *pouts << "#define RPS_ALIGNOF_RPS_INSTANCEZONE " << alignof(Rps_InstanceZone) << std::endl;
  *pouts << "#define RPS_ALIGNOF_RPS_CALLFRAME " << alignof(Rps_CallFrame) << std::endl;
  *pouts << "#define RPS_ALIGNOF_RPS_PAYLOAD " << alignof(Rps_Payload) << std::endl;
  *pouts << "#define RPS_ALIGNOF_RPS_TOKENSOURCE " << alignof(Rps_TokenSource) << std::endl;
  *pouts << "#define RPS_ALIGNOF_RPS_PARSER_DATA " << parser_typinf.typinf_align << std::endl;
  *pouts << "\n\n//// Generated from " << __FILE__ << ":"
         << rps_decimal_string(__LINE__)
         << " shortgit " << rps_shortgitid << std::endl;
  *pouts << std::endl;
  if (sizeof(Rps_Value) == sizeof(void*)
      && alignof(Rps_Value) == alignof(void*))
    *pouts << "#define RPS_VALUE_IS_VOIDPTR 1" << std::endl;
  else
    *pouts << "#define RPS_VALUE_IS_VOIDPTR 0" << std::endl;
  if (sizeof(Rps_ObjectRef) == sizeof(void*)
      && alignof(Rps_ObjectRef) == alignof(void*))
    *pouts << "#define RPS_OBJECTREF_IS_OBJECTPTR 1" << std::endl;
  else
    *pouts << "#define RPS_OBJECTREF_IS_OBJECTPTR 0" << std::endl;
  *pouts << std::endl << std::endl;
  /// emit a few GNU lightning constants (it is a runtime code generation
  /// library www.gnu.org/software/lightning/ ...)
  {
    *pouts << "/// GNU lightning code generation constants" << std::endl
           << "/// see www.gnu.org/software/lightning" << std::endl
           << "/// from " << __FILE__ << ":"
           << rps_decimal_string(__LINE__)
           << " " << __FUNCTION__ << std::endl
           << "#define RPS_LIGHTNING_JIT_R_NUM " << JIT_R_NUM << std::endl
           << "#define RPS_LIGHTNING_JIT_V_NUM " << JIT_V_NUM << std::endl
           << "#define RPS_LIGHTNING_JIT_F_NUM " << JIT_F_NUM << std::endl;
  }
  ////
  // emit the libgccjit version constants
  {
    *pouts << "/// GCC libgccjit version constants at dump" << std::endl
           << "/// See gcc.gnu.org/onlinedocs/jit/" << std::endl
           << "/// from " << __FILE__ << ":"
           << rps_decimal_string(__LINE__)
           << " " << __FUNCTION__ << std::endl
           << "#define RPS_LIBGCCJIT_MAJOR_VERSION " << rps_decimal_string(gcc_jit_version_major())
           << std::endl
           << "#define RPS_LIBGCCJIT_MINOR_VERSION " << rps_decimal_string(gcc_jit_version_minor())
           << std::endl
           << "#define RPS_LIBGCCJIT_PATCHLEVEL " << rps_decimal_string(gcc_jit_version_patchlevel())
           << std::endl;
  }
  ////
  {
    /// unless compiled with RPS_SILENT_COMPILE emit a pragma message
    *pouts << "#ifndef RPS_SILENT_COMPILE" << std::endl;
    /// GCC also offers a simple mechanism for printing messages
    /// during compilation.
    /// gcc.gnu.org/onlinedocs/gcc/Diagnostic-Pragmas.html #pragma
    /// message string Clang also has it
    /// clang.llvm.org/docs/UsersManual.html#controlling-diagnostics-via-pragmas
    *pouts << "#pragma message \"RPS-including-data " << datapathstr.c_str()
           << " %" << rps_shortgitid
           << "\"" << std::endl;
    *pouts << "#endif /"<< "*RPS_SILENT_COMPILE*" << "/" << std::endl;
  }
  *pouts << "///" << std::endl;
  *pouts << "#endif //RPS_DATA_INCLUDED\n" << std::endl;
  {
    char nowtimbuf[128];
    memset (nowtimbuf, 0, sizeof(nowtimbuf));
    *pouts << std::endl
           << "//// generated at "
           << rps_now_strftime_centiseconds(nowtimbuf, sizeof(nowtimbuf),
                                            "%Y-%b-%d %H:%M:%S %Z")
           << " on " << rps_hostname() << std::endl;
  }
  *pouts << std::endl << std::endl
         << "//// end of generated file " << datapathstr << std::endl
         << "//// by " << __FUNCTION__ << " at "
         << __FILE__ << ":" << rps_decimal_string(__LINE__)
         << " for shortgitid:" << rps_shortgitid << std::endl;
  (void) remove(gendatapathstr.c_str());
  /* FIXME: we need to add a symbolic link in the generated/
     subdirectory, using symlinkat since chdir is process-global and
     multi-thread unfriendly, and later we might dump in a single
     thread...... */
  const char *bdataslash = strrchr(datapathstr.c_str(), '/');
  const char *bdata = bdataslash?(bdataslash+1):datapathstr.c_str();
  RPS_UNIQUE_BREAKPOINT();
  if (symlinkat(/*target:*/bdata, du_fdtopdir, gendatapathstr.c_str()))
    {
      RPS_UNIQUE_BREAKPOINT();
      int er = errno;
      RPS_FATALOUT("failed to symlinkat " << gendatapathstr << " to "
                   << bdata << " fdtopdir#" << du_fdtopdir
                   << " dump topdir " << du_topdir
                   << ":" << strerror(er)
                   << " in " << du_curworkdir);
    }
  RPS_DEBUG_LOG(DUMP, "dumper write_generated_data_file end " << datapathstr);
} //  end Rps_Dumper::write_generated_data_file


void
Rps_Dumper::write_generated_rgb_colors_file(void)
{
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
#define RPS_RGB_COLOR(Red,Green,Blue,Name)
  /*** TODO: should perhaps improve this, but could use this function
       to add one or two more colors */
#include "generated/rps-rgb-colors.hh"
#undef RPS_RGB_COLOR

  static struct rgbcol_st
  {
    int r, g, b;
    const char *colorname;
  } rgbarr[(RPS_NB_RGB_COLORS|7)+1] =
  {
#define RPS_RGB_COLOR(Red,Green,Blue,Name) \
    { Red, Green, Blue, Name },

#include "generated/rps-rgb-colors.hh"
    { -1, -1, -1, nullptr }
  };
  std::string gencolorpathstr = std::string{"generated/rps-rgb-colors.hh"};
  auto pouts = open_output_file(gencolorpathstr);
  rps_emit_gplv3_copyright_notice(*pouts, gencolorpathstr,
                                  /*prefix:*/ "//:", /*suffix:*/"",
                                  /*owner:*/"", /*reason:*/"");
  *pouts << "/// generated by write_generated_rgb_colors_file from "
         << __FILE__ << ":" << rps_decimal_string(__LINE__) << std::endl;
  *pouts << "#undef RPS_NB_RGB_COLORS" << std::endl;
  *pouts << "#undef RPS_WIDEST_RGB_COLORS" << std::endl;
  *pouts << "#ifndef RPS_RGB_COLOR" << std::endl
         << "#error RPS_RGB_COLOR should be defined with (Red,Green,Blue,ColornameString)" << std::endl
         << "#endif /*RPS_RGB_COLOR*/" << std::endl;
  int nbcolors = 0;
  int widestcolor = 0;
  for (int ix=0; ix<(int)(sizeof(rgbarr)/sizeof(rgbarr[0])); ix++)
    {
      if (rgbarr[ix].r >= 0 && rgbarr[ix].g >= 0 && rgbarr[ix].r >= 0 && rgbarr[ix].colorname
          && isalpha(rgbarr[ix].colorname[0]))
        {
          nbcolors++;
          if (strlen(rgbarr[ix].colorname) > (size_t)widestcolor)
            widestcolor = (int)strlen(rgbarr[ix].colorname);
        }
      else
        continue;
    };
  *pouts << "#define RPS_NB_RGB_COLORS " << nbcolors << std::endl;
  *pouts << "#define RPS_WIDEST_RGB_COLOR " << widestcolor << "/*bytes*/" << std::endl;
  *pouts << std::endl;
  for (int ix=0; ix<nbcolors; ix++)
    {
      char nbuf[64];
      memset(nbuf, 0, sizeof(nbuf));
      snprintf(nbuf, sizeof(nbuf), "%3d,%3d,%3d", rgbarr[ix].r, rgbarr[ix].g, rgbarr[ix].b);
      *pouts << "RPS_RGB_COLOR(" << nbuf << ",\"" << Rps_Cjson_String(rgbarr[ix].colorname) << "\")"
             << std::endl;
    };
  *pouts << std::endl;
  *pouts << "/// end of RefPerSys RGB colors file " << gencolorpathstr << std::endl;
} // end Rps_Dumper::write_generated_rgb_colors_file

void
Rps_Dumper::write_generated_parser_decl_file(Rps_CallFrame*callfr, Rps_ObjectRef genobarg)
{
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  RPS_LOCALFRAME(RPS_CALL_FRAME_UNDESCRIBED,
                 callfr,
                 Rps_ObjectRef genob;
                 Rps_Value msgv;
                );
  auto rootpathstr = std::string{"generated/rps-parser-decl.hh"};
  _f.genob = genobarg;
  RPS_DEBUG_LOG(DUMP, "dumper write_generated_parser_decl_file start"
                " genob="
                <<_f.genob);
  auto pouts = open_output_file(rootpathstr);
  rps_emit_gplv3_copyright_notice
  (*pouts, rootpathstr,
   /*prefix:*/ "//§", /*suffix:*/"",
   /*owner:*/"",
   /*reason:*/"generated °parser declaration");
  *pouts << "/// generated by write_generated_parser_decl_file from "
         << __FILE__ << ":" << rps_decimal_string(__LINE__) << std::endl;
  /// should use rpskob_4Doq8xpQ0zi001mbBX !generate_cpp_parser_declaration∈named_selector
#if 0 && TODO
  {
    ///Rps_TwoValues two =  _f.genob⋯.send(&_, rpskob_4Doq8xpQ0zi001mbBX, ⋯);
  }
#endif // 0 && TODO */
  *pouts << "#warning empty parser declaration file " << rootpathstr
         << " from " << __FILE__ << ":" << rps_decimal_string(__LINE__)
         << std::endl;
  *pouts << "/// generator object " << _f.genob << std::endl;
  *pouts << "/// git " << RPS_SHORTGITID << std::endl;
#warning Rps_Dumper::write_generated_parser_decl_file needs to be written
} // end Rps_Dumper::write_generated_parser_decl_file

void
Rps_Dumper::write_generated_parser_impl_file(Rps_CallFrame*callfr, Rps_ObjectRef genobarg)
{
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  RPS_LOCALFRAME(RPS_CALL_FRAME_UNDESCRIBED,
                 callfr,
                 Rps_ObjectRef genob;
                 Rps_Value closv;
                );
  _f.genob = genobarg;
  auto rootpathstr = std::string{"generated/rps-parser-impl.cc"};
  RPS_DEBUG_LOG(DUMP, "dumper write_generated_parser_decl_file"
                " start genob="<<_f.genob);
  auto pouts = open_output_file(rootpathstr);
  rps_emit_gplv3_copyright_notice
  (*pouts, rootpathstr,
   /*prefix:*/ "//°", /*suffix:*/"",
   /*owner:*/"",
   /*reason:*/"generated parser implementation");
  *pouts << "/// generated by write_generated_parser_impl_file from "
         << __FILE__ << ":" << rps_decimal_string(__LINE__) << std::endl;
  /// should use rpskob_0sggcz6Pq110236mRm !generate_cpp_parser_definition∈named_selector
#if 0 && TODO
  {
    ///Rps_TwoValues two =  _f.genob.send⋯(&_, rpskob_0sggcz6Pq110236mRm, ⋯);
  }
#endif // 0 && TODO */
  *pouts << "#warning empty parser implementation file " << rootpathstr
         << " from " << __FILE__ << ":" << rps_decimal_string(__LINE__)
         << std::endl;
  *pouts << "/// generator object " << _f.genob << std::endl;
  *pouts << "/// git " << RPS_SHORTGITID << std::endl;
#warning Rps_Dumper::write_generated_parser_impl_file needs to be written
} // end Rps_Dumper::write_generated_parser_impl_file

void
Rps_Dumper::write_generated_progopt_decl_file(Rps_CallFrame*callfr, Rps_ObjectRef genobarg)
{
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  RPS_LOCALFRAME(RPS_CALL_FRAME_UNDESCRIBED,
                 callfr,
                 Rps_ObjectRef genob;
                 Rps_Value closv;
                );
  _f.genob = genobarg;
  auto rootpathstr = std::string{"generated/rps-progopt-decl.hh"};
  RPS_DEBUG_LOG(DUMP, "dumper write_generated_progopt_decl_file"
                " start genob="<<_f.genob);
  auto pouts = open_output_file(rootpathstr);
  rps_emit_gplv3_copyright_notice
  (*pouts, rootpathstr,
   /*prefix:*/ "//°", /*suffix:*/"",
   /*owner:*/"",
   /*reason:*/"generated program options declaration");
  *pouts << "/// generated by write_generated_progopt_decl_file from "
         << __FILE__ << ":" << rps_decimal_string(__LINE__) << std::endl;
} // end Rps_Dumper::write_generated_progopt_decl_file


void
Rps_Dumper::write_generated_progopt_impl_file(Rps_CallFrame*callfr, Rps_ObjectRef genobarg)
{
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  RPS_LOCALFRAME(RPS_CALL_FRAME_UNDESCRIBED,
                 callfr,
                 Rps_ObjectRef genob;
                 Rps_Value closv;
                );
  _f.genob = genobarg;
  auto rootpathstr = std::string{"generated/rps-progopt-impl.cc"};
  RPS_DEBUG_LOG(DUMP, "dumper write_generated_progopt_impl_file"
                " start genob="<<_f.genob);
  auto pouts = open_output_file(rootpathstr);
  rps_emit_gplv3_copyright_notice
  (*pouts, rootpathstr,
   /*prefix:*/ "//°", /*suffix:*/"",
   /*owner:*/"",
   /*reason:*/"generated program options implementation");
  *pouts << "/// generated by write_generated_progopt_impl_file from "
         << __FILE__ << ":" << rps_decimal_string(__LINE__) << std::endl;
} // end Rps_Dumper::write_generated_progopt_decl_file

void
Rps_Dumper::write_all_generated_files(void)
{
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  write_generated_roots_file();
  write_generated_names_file();
  write_generated_constants_file();
  write_generated_data_file();
  write_generated_rgb_colors_file();
  RPS_LOCALFRAME(RPS_CALL_FRAME_UNDESCRIBED,
                 du_callframe,
                 Rps_Value dumpdirnamev;
                 Rps_Value tempsuffixv;
                 Rps_ObjectRef refpersysob;
                 Rps_ObjectRef gencodselob;
                 Rps_ObjectRef genstoreob;
                 Rps_Value mainv;
                 Rps_Value refpersysv;
                 Rps_Value xtrav;
                );
  _f.dumpdirnamev = Rps_StringValue(du_topdir);
  _f.tempsuffixv = Rps_StringValue(du_tempsuffix);
  _f.refpersysob = RPS_ROOT_OB(_1Io89yIORqn02SXx4p); //RefPerSys_system∈the_system_class
  _f.gencodselob = RPS_ROOT_OB(_5VC4IuJ0dyr01b8lA0); //generate_code∈named_selector
  try
    {
      std::unique_lock<std::recursive_mutex> gurefpersysob(*(_f.refpersysob->objmtxptr()));
      _f.refpersysv = Rps_ObjectValue(_f.refpersysob);
      /* We create a temporary object to hold some "arbitrary"
      information about this particular generation */
      _f.genstoreob = Rps_ObjectRef::make_object(&_, Rps_ObjectRef::the_object_class());
      std::unique_lock<std::recursive_mutex> gugenstorsob(*(_f.genstoreob->objmtxptr()));
      /* TODO: some closure should be extracted from a root or constant object and applied to the generator object */
      RPS_DEBUG_LOG(DUMP, "Rps_Dumper::write_all_generated_files before sending "<< _f.gencodselob << " to "
                    << _f.refpersysv << " with " << _f.dumpdirnamev << " & " << _f.tempsuffixv
                    << " genstoreob=" << _f.genstoreob
                    << std::endl
                    << Rps_ShowCallFrame(&_));
      Rps_TwoValues two = _f.refpersysv.send3(&_, _f.gencodselob, _f.dumpdirnamev, _f.tempsuffixv, _f.genstoreob);
      _f.mainv = two.mainv();
      _f.xtrav  = two.xtrav();
      RPS_DEBUG_LOG(DUMP, "Rps_Dumper::write_all_generated_files after sending "<< _f.gencodselob << " to "
                    << _f.refpersysv << " with " << _f.dumpdirnamev << " & " << _f.tempsuffixv
                    << std::endl << " --> mainv=" << _f.mainv << " & xtrav=" << _f.xtrav
                    << std::endl
                    << Rps_ShowCallFrame(&_));
      if (!_f.mainv && !_f.xtrav)
        {
          RPS_WARNOUT("Rps_Dumper::write_all_generated_files failed to send " << _f.gencodselob << " to "
                      << _f.refpersysob << " (of class "
                      <<  _f.refpersysob->get_class() << " and "
                      << "payload type " << _f.refpersysob->payload_type_name() << ")"
                      << " genstoreob:" << _f.genstoreob
                      << " with " << _f.dumpdirnamev << " & " << _f.tempsuffixv
                      << std::endl << Rps_ShowCallFrame(&_)
                      << std::endl
                      << RPS_FULL_BACKTRACE(1,"Rps_Dumper::write_all_generated_files"));
        }
      write_generated_parser_decl_file(&_, _f.genstoreob);
      write_generated_parser_impl_file(&_, _f.genstoreob);
      write_generated_progopt_decl_file(&_, _f.genstoreob);
      write_generated_progopt_impl_file(&_, _f.genstoreob);
      sync();
    }
  catch (std::exception&exc)
    {
      RPS_WARNOUT("write_all_generated_files failed to generate_code on RefPerSys_system dumpdirnamev=" << _f.dumpdirnamev
                  << " tempsuffixv=" << _f.tempsuffixv
                  << " got exception " << exc.what()
                  << std::endl
                  << RPS_FULL_BACKTRACE(1,"Rps_Dumper::write_all_generated_files"));
    }
} // end Rps_Dumper::write_all_generated_files


void
Rps_Dumper::write_manifest_file(void)
{
  std::unique_ptr<Json::StreamWriter> jsonwriter(du_jsonwriterbuilder.newStreamWriter());
  std::lock_guard<std::recursive_mutex> gu(du_mtx);
  int nbroots =0;
  int nbspaces =0;
  int nbconst =0;
  int nbplugins =0;
  int namecnt =0;
  RPS_DEBUG_LOG(DUMP, "dumper write_manifest_file start");
  auto pouts = open_output_file(RPS_MANIFEST_JSON);
  rps_emit_gplv3_copyright_notice(*pouts, RPS_MANIFEST_JSON,
                                  /*prefix:*/ "//!!", /*suffix:*/"",
                                  /*owner:*/"", /*reason:*/"");
  Json::Value jmanifest(Json::objectValue);
  time_t dtim = time(nullptr);
  struct tm dtm = {};
  char dtimbuf[64];
  memset(dtimbuf, 0, sizeof(dtimbuf));
  gmtime_r (&dtim, &dtm);
  strftime(dtimbuf, sizeof(dtimbuf)-1, "%Y-%b-%d", &dtm);
  jmanifest["format"] = Json::Value (RPS_MANIFEST_FORMAT);
  jmanifest["jsoncppversion"] = JSONCPP_VERSION_STRING;
  jmanifest["rpsmajorversion"] = Json::Value(rps_get_major_version());
  jmanifest["rpsminorversion"] = Json::Value(rps_get_minor_version());
  jmanifest["shortgitid"] = rps_shortgitid;
  jmanifest["gitbranch"] = rps_gitbranch;
  jmanifest["dumpgmdate"] = Json::Value(dtimbuf);
  {
    Json::Value jglobalroots(Json::arrayValue);
    rps_each_root_object([=,&jglobalroots,&nbroots](Rps_ObjectRef obr)
    {
      jglobalroots.append(Json::Value(obr->oid().to_string()));
      nbroots++;
    });
    jmanifest["globalroots"] = jglobalroots;
    RPS_DEBUG_LOG(DUMP, "dumper write_manifest_file wrote " << nbroots << " global roots.");
  }
  {
    Json::Value jspaceset(Json::arrayValue);
    for (auto it: du_spacemap)
      {
        RPS_ASSERT(it.first);
        jspaceset.append(Json::Value(it.first->oid().to_string()));
        nbspaces++;
      }
    jmanifest["spaceset"] = jspaceset;
    RPS_DEBUG_LOG(DUMP, "dumper write_manifest_file wrote " << nbspaces << " spaces.");
  }
  {
    Json::Value jconstset(Json::arrayValue);
    for (Rps_ObjectRef obr: du_constantobset)
      {
        RPS_ASSERT(obr);
        jconstset.append(Json::Value(obr->oid().to_string()));
        nbconst++;
      }
    jmanifest["constset"] = jconstset;
    RPS_DEBUG_LOG(DUMP, "dumper write_manifest_file wrote " << nbconst << " constants.");
  }
  {
    Json::Value jplugins(Json::arrayValue);
    for (auto plugobr: du_pluginobset)
      {
        RPS_ASSERT(plugobr);
        jplugins.append(Json::Value(plugobr->oid().to_string()));
        nbplugins++;
      }
    jmanifest["plugins"] = jplugins;
    RPS_DEBUG_LOG(DUMP, "dumper write_manifest_file wrote " << nbplugins << " plugins.");
  }
  {
    Json::Value jglobalnames(Json::arrayValue);
    //  std::ofstream& out = *pouts;
    rps_each_root_object([=, &pouts, &namecnt, &jglobalnames](Rps_ObjectRef obr)
    {
      Rps_PayloadSymbol* cursym = obr->get_dynamic_payload<Rps_PayloadSymbol>();
      if (!cursym || cursym->symbol_is_weak())
        return;
      Json::Value jnaming(Json::objectValue);
      jnaming["nam"] = Json::Value(cursym->symbol_name());
      jnaming["obj"] = Json::Value(obr->oid().to_string());
      jglobalnames.append(jnaming);
      namecnt++;
    });
    jmanifest["globalnames"] = jglobalnames;
    RPS_DEBUG_LOG(DUMP, "dumper write_manifest_file wrote " << namecnt << " global names.");
  }
  /// this is not used for loading, but could be useful for other purposes.
  jmanifest["origitid"] = Json::Value (rps_gitid);
  jmanifest["progname"] = Json::Value (rps_progname);
  jmanifest["progmd5sum"] = Json::Value(rps_md5sum);
  jsonwriter->write(jmanifest, pouts.get());
  *pouts << std::endl <<  std::endl << "//// end of RefPerSys manifest file" << std::endl;
  du_explout << "Wrote manifest file for " << rps_decimal_string(namecnt)
             << " names, "<< rps_decimal_string(nbroots) << " roots,"
             <<  " " << rps_decimal_string(nbconst)
             << " constants, " << rps_decimal_string(nbplugins) << " plugins."
             << std::endl;
  RPS_DEBUG_LOG(DUMP, "dumper write_manifest_file ending ... " << rps_gitid << std::endl);
} // end Rps_Dumper::write_manifest_file


void
Rps_Dumper::write_space_file(Rps_ObjectRef spacobr)
{
  du_space_st* curspa = nullptr;
  {
    std::lock_guard<std::recursive_mutex> gu(du_mtx);
    curspa = du_spacemap[spacobr].get();
  }
  RPS_ASSERT(curspa);
  std::string curelpath;
  std::set<Rps_ObjectRef> curspaset;
  Rps_Id spacid;
  std::unique_ptr<std::ofstream> pouts;
  RPS_UNIQUE_BREAKPOINT();
  RPS_ASSERT(du_jsonwriterbuilder["indentation"] == std::string{" "});
  std::unique_ptr<Json::StreamWriter> jsonwriter(du_jsonwriterbuilder.newStreamWriter());
  {
    std::lock_guard<std::recursive_mutex> gu(du_mtx);
    spacid = curspa->sp_id;
    curelpath = std::string{"persistore/sp"} + spacid.to_string() + "-rps.json";
    pouts = open_output_file(curelpath);
    curspaset = curspa->sp_setob;
  }
  std::lock_guard<std::recursive_mutex> guspacob(*(spacobr->objmtxptr()));
  RPS_ASSERT(pouts);
  rps_emit_gplv3_copyright_notice(*pouts, curelpath,
                                  /*prefix:*/ "///.", /*suffix:*/"",
                                  /*owner:*/"", /*reason:*/"");
  *pouts << std::endl;
  // emit the prologue
  {
    *pouts << std::endl
           << "///!!! prologue of RefPerSys space "
           <<  spacid.to_string()
           << " file:" << std::endl;
    RPS_UNIQUE_BREAKPOINT();
    Json::Value jprologue(Json::objectValue);
    time_t dtim = time(nullptr);
    struct tm dtm = {};
    char dtimbuf[64];
    memset(dtimbuf, 0, sizeof(dtimbuf));
    gmtime_r (&dtim, &dtm);
    strftime(dtimbuf, sizeof(dtimbuf)-1, "%Y-%b-%d", &dtm);
    jprologue["format"] = Json::Value (RPS_MANIFEST_FORMAT);
    jprologue["spaceid"] = Json::Value (spacid.to_string());
    jprologue["jsoncppversion"] =  JSONCPP_VERSION_STRING;
    jprologue["shortgit"] = Json::Value(rps_shortgitid);
    jprologue["dumpgmdate"] = Json::Value(dtimbuf);
    jprologue["nbobjects"] = Json::Value ((int)(curspaset.size()));
    jprologue["rpsmajorversion"] = Json::Value(rps_get_major_version());
    jprologue["rpsminorversion"] = Json::Value(rps_get_minor_version());
    jsonwriter->write(jprologue, pouts.get());
    *pouts << std::endl;
  }
  int count = 0;
  for (auto curobr: curspaset)
    {
      *pouts << std::endl << std::endl;
      ++count;
      std::lock_guard<std::recursive_mutex> gucurob(*(curobr->objmtxptr()));
      std::string namestr;
      Rps_Value vname = curobr //
                        ->get_physical_attr(RPS_ROOT_OB(_1EBVGSfW2m200z18rx)); //name∈named_attribute
      if (vname && vname.is_string())
        namestr = vname.to_cppstring();
      *pouts << "//+ob" << curobr->oid().to_string();
      /// emit some comments useful to humans (or perhaps simple GNU awk scripts)
      if (!namestr.empty())
        *pouts << ":" << namestr;
      if (curobr->get_class() == RPS_ROOT_OB(_41OFI3r0S1t03qdB2E)) //class∈class
        *pouts << "/CLASS";
      if (curobr->get_space() == RPS_ROOT_OB(_8J6vNYtP5E800eCr5q)) //"initial_space"∈space
        *pouts << "!";
      RPS_NOPRINTOUT("Rps_Dumper::write_space_file emits " << (curobr->oid().to_string())
                     << " of hi=" <<  (curobr->oid().hi())
                     << " #" << count);
      /// output a comment giving the class name for readability
      {
        Rps_ObjectRef obclass = curobr->get_class();
        Rps_ObjectRef obsymb;
        if (obclass)
          {
            RPS_NOPRINTOUT("Rps_Dumper::write_space_file obclass " << obclass->oid().to_string()
                           << " for obr " <<curobr->oid().to_string());
            usleep(1000);
            std::lock_guard<std::recursive_mutex> gu(*(obclass->objmtxptr()));
            auto classinfo = obclass->get_dynamic_payload<Rps_PayloadClassInfo>();
            if (classinfo)
              obsymb = classinfo->symbname();
          };
        if (obsymb)
          {
            RPS_NOPRINTOUT("Rps_Dumper::write_space_file obsymb " << obsymb->oid().to_string()
                           << " for obr " <<curobr->oid().to_string());
            std::lock_guard<std::recursive_mutex> gu(*(obsymb->objmtxptr()));
            auto symb = obsymb->get_dynamic_payload<Rps_PayloadSymbol>();
            if (!namestr.empty() && symb)
              {
                *pouts << "//$" << namestr << "∈" /*U+2208 ELEMENT OF*/
                       << symb->symbol_name()
                       << " h:" << rps_decimal_string(curobr->obhash())
                       <<  std::endl;
              }
            else if (symb)
              *pouts << "//∈" /*U+2208 ELEMENT OF*/
                     << symb->symbol_name()
                     << " h:" << rps_decimal_string(curobr->obhash())
                     <<  std::endl;
          }
        else
          RPS_WARNOUT("Rps_Dumper::write_space_file no obsymb for obr "
                      <<curobr->oid().to_string());

      } // end of start of object comment
      //
      Json::Value jobject(Json::objectValue);
      jobject["oid"] = Json::Value (curobr->oid().to_string());
      curobr->dump_json_content(this,jobject);
      *pouts << "{" << std::endl;
      *pouts << " \"oid\": \"" << curobr->oid().to_string() << '"' << ',' << std::endl;
      {
        double curmtim = curobr->ob_mtime;
        char mtimbuf[16];
        memset (mtimbuf, 0, sizeof(mtimbuf));
        snprintf (mtimbuf, sizeof(mtimbuf), "%.2f", curmtim);
        *pouts << " \"mtime\": " << mtimbuf << ',' << std::endl;
      }
      int countjat = 2; // both oid & mtime have been output
      int nbjat = jobject.size();
      Json::Value::Members jmembvec = jobject.getMemberNames();
      for (const std::string& curmemstr : jmembvec)
        {
          const Json::Value& jcurmem = jobject[curmemstr];
          if (curmemstr != std::string{"oid"}
              && curmemstr != std::string{"mtime"})
            {
              std::ostringstream outmem;
              outmem << jcurmem << std::flush;
              std::string outstr = outmem.str();
              if (!outstr.empty() && outstr[outstr.size()-1] == '\n')
                {
                  outstr.pop_back();
                }
              RPS_DEBUG_LOG(DUMP, "outstr=\"" << Rps_QuotedC_String(outstr)
                            << "\" for oid=" << curobr->oid().to_string());
              *pouts << " \"" << curmemstr << "\" : ";
              int cnt = 0;
              for (char c : outstr)
                {
                  if (c=='\n' && cnt>0)
                    {
                      *pouts << "\n  ";
                    }
                  else
                    *pouts << c;
                  cnt++;
                }
              if (countjat+1 < nbjat)
                *pouts << ',' << std::endl;
              else
                *pouts << std::endl;
              countjat++;
            }
        }
      *pouts << "}" << std::endl;
      *pouts << "//-ob" << curobr->oid().to_string();
      if (!namestr.empty())
        *pouts << ":" << namestr;
      *pouts << std::endl;
      *pouts << std::endl;
    } // end for curobr: ....
  ////
  *pouts << std::endl << std::endl;
  *pouts << "//// end of RefPerSys generated space file " << curelpath << std::endl;
  du_explout << "Wrote space file " << curelpath
             << " for space " << spacobr
             << " with "
             << rps_decimal_string(count) << " objects." << std::endl
             << RPS_FULL_BACKTRACE(1,"dumper/write_space_file") << std::endl;
  RPS_DEBUG_LOG(DUMP, "dumper write_space_file end " << curelpath
                << " with " << rps_decimal_string(count) << " objects." << std::endl);
} // end Rps_Dumper::write_space_file



void
Rps_PayloadSpace::dump_scan(Rps_Dumper*du) const
{
  RPS_ASSERT(du != nullptr);
} // end Rps_PayloadSpace::dump_scan



////////////////////////////////////////////////////////////////
void rps_dump_into (std::string dirpath, Rps_CallFrame* callframe,
                    Rps_ObjectRef dumpobarg,
                    Rps_Value dumpvalarg,
                    const char* srcfil,
                    const int srclin)
{
  RPS_LOCALFRAME(RPS_CALL_FRAME_UNDESCRIBED, //
                 /*callerframe:*/callframe, //
                 Rps_ObjectRef obdumper;
                 Rps_Value valdumper;
                );
  double startelapsed = rps_elapsed_real_time();
  double startcputime = rps_process_cpu_time();
  RPS_UNIQUE_BREAKPOINT();
  _f.obdumper = dumpobarg;
  _f.valdumper = dumpvalarg;
  // keep the adress of _f.obdumper in the Rps_Dumper class
  std::string cwdpath;
  {
    // not very good, but in practice good enough before bootstrapping
    // see https://softwareengineering.stackexchange.com/q/289427/40065
    char cwdbuf[rps_path_byte_size];
    memset(cwdbuf, 0, sizeof(cwdbuf));
    if (!getcwd(cwdbuf, sizeof(cwdbuf)-1))
      RPS_FATAL("getcwd failed: %m");
    cwdpath = std::string(cwdbuf);
  }
  RPS_UNIQUE_BREAKPOINT();
  RPS_DEBUG_LOG(DUMP, "rps_dump_into start dirpath=" << dirpath
                << std::endl
                << RPS_FULL_BACKTRACE(1, "rps_dump_into"));
  if (dirpath.empty())
    dirpath = std::string(".");
  int lendirpath = dirpath.size();
  if (dirpath[0] == '.' && lendirpath > 2
      && dirpath[1] != '/' && dirpath[1] != '.')
    {
      RPS_WARNOUT("invalid directory to dump into " << Rps_QuotedC_String(dirpath));
      throw std::runtime_error("bad dump directory with dot");
    }
  if (dirpath[0] == '-' || isspace(dirpath[0]))
    {
      RPS_WARNOUT("invalid directory to dump into " << Rps_QuotedC_String(dirpath));
      throw std::runtime_error("bad dump directory with dash or space");
    }
  ////
  {
    DIR* d = opendir(dirpath.c_str());
    if (d)
      closedir(d);
    else
      {
        if (mkdir(dirpath.c_str(), 0750))
          RPS_WARN("failed to mkdir %s: %m", dirpath.c_str());
        else
          RPS_INFORM("made directory %s to dump into", dirpath.c_str());
      }
  }
  RPS_UNIQUE_BREAKPOINT();
  std::string realdirpath;
  {
    char* rp = realpath(dirpath.c_str(), nullptr);
    if (!rp)
      {
        RPS_WARN("cannot dump into %s: %m", dirpath.c_str());
        throw std::runtime_error(std::string{"cannot dump into "} + dirpath);
      };
    realdirpath=rp;
    free (rp);
  }
  RPS_UNIQUE_BREAKPOINT();
  RPS_DEBUG_LOG(DUMP, "rps_dump_into realdirpath=" << realdirpath
                << " cwdpath=" << cwdpath);
  RPS_UNIQUE_BREAKPOINT();
  /// ensure that realdirpath exists
  {
    RPS_ASSERT(strrchr(realdirpath.c_str(), '/') != nullptr);
  }
  Rps_Dumper dumper(realdirpath, &_, _f.obdumper, _f.valdumper,
                    srcfil, srclin);
  RPS_INFORMOUT("start dumping into " << dumper.get_top_dir()
                << std::endl
                << "… "
                << (dumper.is_dumping_into_topdir()
                    ?"the loaded directory":"other directory")
                << std::endl
                << "… with temporary suffix "
                << dumper.get_temporary_suffix()
                << std::endl
                << "… cwd=" << cwdpath);
  try
    {
      RPS_UNIQUE_BREAKPOINT();
      if (realdirpath != cwdpath)
        {
          RPS_UNIQUE_BREAKPOINT();
          if (access(realdirpath.c_str(), F_OK))
            {
              RPS_UNIQUE_BREAKPOINT();
              int m = mkdir(realdirpath.c_str(), 0600);
              RPS_UNIQUE_BREAKPOINT();
              if (m)
                RPS_WARNOUT("failed to mkdir realdirpath="
                            << realdirpath
                            << " with cwd " << cwdpath
                            << " " << strerror(errno));
            }
          RPS_UNIQUE_BREAKPOINT();
          if (!std::filesystem::create_directories(realdirpath
              + "/persistore"))
            {
              RPS_WARNOUT("failed to make dump sub-directory "
                          << realdirpath
                          << "/persistore:" << strerror(errno));
              RPS_POSSIBLE_BREAKPOINT();
              throw std::runtime_error(std::string{"failed to make dump directory:"} + realdirpath + "/persistore");
            }
          else
            RPS_INFORMOUT("made real dump sub-directory: " << realdirpath
                          << "/persistore");
          RPS_UNIQUE_BREAKPOINT();
          if (!std::filesystem::create_directories(realdirpath
              + "/generated"))
            {
              RPS_UNIQUE_BREAKPOINT();
              RPS_WARNOUT("failed to make dump sub-directory " << realdirpath
                          << "/generated :" << strerror(errno));
              std::string errmsg
                = std::string{"failed to make dump directory:"}
                  + realdirpath + "/persistore";
              RPS_UNIQUE_BREAKPOINT();
              RPS_DEBUG_LOG(DUMP, "runtime error in rps_dump_into:"
                            << errmsg);
              RPS_UNIQUE_BREAKPOINT();
              throw std::runtime_error(errmsg);
            }
          else
            RPS_INFORMOUT("made real dump sub-directory: " << realdirpath
                          << "/generated");
        }
      dumper.scan_roots();
      RPS_UNIQUE_BREAKPOINT();
      dumper.add_constants_known_from_RefPerSys_system();
      RPS_UNIQUE_BREAKPOINT();
      dumper.scan_every_source_file_for_constants();
      RPS_UNIQUE_BREAKPOINT();
      dumper.scan_loop_pass();
      RPS_DEBUG_LOG(DUMP, "rps_dump_into realdirpath=" << realdirpath
                    << " start writing "
                    << (rps_elapsed_real_time() - startelapsed)
                    << " elapsed, "
                    << (rps_process_cpu_time() - startcputime)
                    << " cpu seconds." << std::endl
                    << Rps_ShowCallFrame(&_));
      dumper.write_all_space_files();
      RPS_UNIQUE_BREAKPOINT();
      dumper.write_all_generated_files();
      RPS_UNIQUE_BREAKPOINT();
      dumper.write_manifest_file();
      {
        dumper.du_explout << "Dumped "
                          << dumper.du_newobcount << " objects"
                          << " in " <<  (rps_elapsed_real_time() - startelapsed)
                          << " elapsed, "
                          << (rps_process_cpu_time() - startcputime)
                          << " cpu seconds into " << Rps_QuotedC_String(realdirpath)
                          << " program " << Rps_QuotedC_String(rps_program_invocation)
                          << std::endl;
        auto pexplout = dumper.open_output_file(RPS_EXPLAIN_DUMP);
        rps_emit_gplv3_copyright_notice(*pexplout, RPS_EXPLAIN_DUMP,
                                        /*prefix:*/ "##", /*suffix:*/"",
                                        /*owner:*/"", /*reason:*/"(explanation of dump)");
        *pexplout << dumper.du_explout.str() << std::endl;
      };
      RPS_UNIQUE_BREAKPOINT();
      dumper.rename_opened_files();
      sync();

      RPS_UNIQUE_BREAKPOINT();
      double endelapsed = rps_elapsed_real_time();
      double endcputime = rps_process_cpu_time();
      RPS_INFORMOUT("dump into " << dumper.get_top_dir()
                    << " completed in " << (endelapsed-startelapsed) << " wallclock, "
                    << (endcputime-startcputime) << " cpu seconds"
                    << " with " << dumper.du_newobcount
                    << " new objects dumped");
    }
  catch (const std::exception& exc)
    {
      RPS_UNIQUE_BREAKPOINT();
      RPS_WARNOUT("failure in dump to " << dumper.get_top_dir()
                  << std::endl
                  << "… got exception of type "
                  << typeid(exc).name()
                  << ":"
                  << exc.what());
      throw;
    };
  ///
} // end of rps_dump_into

/// NB rpsapply_5Q5E0Lw9v4f046uAKZ is installed as
/// "generate_code°the_system_class" in commit  a87e55f74f78537 and before
/***
 * We had to manually edit the persistore/sp_8J6vNYtP5E800eCr5q-rps.json to avoid:::

 RefPerSys WARN! dump_rps.cc:1020::
 Rps_Dumper::write_all_generated_files failed to send
 ◌_5VC4IuJ0dyr01b8lA0/generate_code to
 ◌_1Io89yIORqn02SXx4p/RefPerSys_system (of class
 ◌_10YXWeY7lYc01RpQTA/the_system_class and payload type symbol)
 genstoreob:◌_9wFykw9FYCj01qGGmB with
 "/tmp/refpersys-822d425661847d20+_144752" & "_2Z5MwS-p144753%"

***/

extern "C" rps_applyingfun_t rpsapply_5Q5E0Lw9v4f046uAKZ;
/// method generate_code°the_system_class
Rps_TwoValues
rpsapply_5Q5E0Lw9v4f046uAKZ(Rps_CallFrame*callerframe, /// "generate_code°the_system_class"
                            const Rps_Value arg0,
                            const Rps_Value arg1,
                            const Rps_Value arg2,
                            const Rps_Value arg3,
                            [[maybe_unused]] const std::vector<Rps_Value>* restargs)
{
  RPS_ASSERT(callerframe && callerframe->is_good_call_frame());
  RPS_ASSERT(restargs == nullptr);
  RPS_LOCALFRAME(RPS_CALL_FRAME_UNDESCRIBED, //
                 callerframe,
                 Rps_ObjectRef sysob;
                 Rps_Value dumpstrv;
                 Rps_Value suffixstrv;
                 Rps_ObjectRef dumpob;
                 Rps_Value closurev;
                );
  char cwdbuf[rps_path_byte_size];
  memset (cwdbuf, 0, sizeof(cwdbuf));
  RPS_ASSERT(arg0.is_object());
  _f.sysob = arg0.as_object();
  _f.dumpstrv = arg1;
  _f.suffixstrv = arg2;
  _f.dumpob = arg3.as_object();
  _f.closurev = callerframe->call_frame_closure();
  const char*cwds = getcwd(cwdbuf, sizeof(cwdbuf)-1);
  if (!cwds)
    cwds = ".";
  RPS_WARNOUT("unimplemented rpsapply_5Q5E0Lw9v4f046uAKZ"
              << std::endl << "… generate_code°the_system_class"
              << std::endl
              << "… sysob=" << RPS_OBJECT_DISPLAY(_f.sysob) << std::endl
              << "… dumpstr=" <<  Rps_OutputValue(_f.dumpstrv,0)
              << " suffixstr=" << Rps_OutputValue(_f.suffixstrv,0)
              << std::endl
              << "… dumpob=" << RPS_OBJECT_DISPLAY(_f.dumpob) << std::endl
              << "… closurev=" << Rps_OutputValue(_f.closurev,0)
              << std::endl
              << "… cwds=" << cwds << " pid:" << (int)getpid()
              << " from " << (rps_is_main_thread()?"main":"other")
              << " thread"
              << std::endl
              << RPS_FULL_BACKTRACE(1, "generate_code°the_system_class"));
  // arg1 is the dumped directory string, e.g. ~/RefPerSys
  RPS_ASSERT(_f.dumpstrv.is_string());
  // arg2 is a temporary suffix like "_3MPAZx-p1084952%"
  RPS_ASSERT(_f.suffixstrv.is_string());
  // arg3 is a temporary dump object
  RPS_ASSERT(_f.dumpob);
  /*** in commit e5f25652be89 on Sept, 28, 2026 running
  ./refpersys --plugin-after-load=/tmp/rpsplug_createsymbol.so \
  --plugin-arg=rpsplug_createsymbol:new_symbol_name \
  --extra=comment='some comment' \
  --extra=rooted=0 \
  --extra=constant=1 \
  --batch --dump=.
  is triggering this warning above.
  ***/
#warning unimplemented rpsapply_5Q5E0Lw9v4f046uAKZ "generate_code°the_system_class"
  //// for inspiration read https://en.wikipedia.org/wiki/Quine_(computing)
  return {arg0,nullptr};
} // end  rpsapply_5Q5E0Lw9v4f046uAKZ generate_code°the_system_class

//// end of file dump_rps.cc
