#include "commandline.h"

#include <Tempest/Log>
#include <Tempest/TextCodec>
#include <cstring>
#include <cassert>

#if defined(__APPLE__) || defined(__ANDROID__)
#include <filesystem>
#endif

#ifdef __WINDOWS__
#include <windows.h>
#include <shellapi.h>
#include <cwchar>
#endif

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>

#include "utils/installdetect.h"
#include "utils/fileutil.h"
#include "utils/inifile.h"
#include "utils/string_frm.h"

using namespace Tempest;
using namespace FileUtil;

static CommandLine* instance = nullptr;

static const char16_t* toString(ScriptLang lang) {
  switch(lang) {
    case ScriptLang::EN: return u"Scripts_EN";
    case ScriptLang::DE: return u"Scripts_DE";
    case ScriptLang::PL: return u"Scripts_PL";
    case ScriptLang::RU: return u"Scripts_RU";
    case ScriptLang::FR: return u"Scripts_FR";
    case ScriptLang::ES: return u"Scripts_ES";
    case ScriptLang::IT: return u"Scripts_IT";
    case ScriptLang::CZ: return u"Scripts_CZ";
    case ScriptLang::NONE:
      break;
    }
  return u"Scripts";
  }

static bool boolArg(std::string_view v) {
  return std::string_view(v)!="0" && std::string_view(v)!="false";
  }

static int intArg(std::string_view v) {
  if(v=="false")
    return 0;
  return (std::stoi(std::string(v)));
  }

#if defined(__ANDROID__)
/// A phone has no command line, so the mod of the installation is chosen here as -game: does on a computer.
/// It is the ini in System that names its own world, game or VDFs, for example TheChroniclesOfMyrtana.ini; none means the plain Gothic.
static std::string detectModIni(const std::u16string& root) {
  const auto sys = FileUtil::nestedPath(root,{u"system"},Dir::FT_Dir);
  if(sys.empty())
    return "";

  std::vector<std::string> found;
  std::error_code          ec;
  for(auto& e:std::filesystem::directory_iterator(std::filesystem::path(sys),ec)) {
    if(!e.is_regular_file(ec))
      continue;
    std::string name = e.path().filename().string();
    std::string low  = name;
    std::transform(low.begin(),low.end(),low.begin(),[](unsigned char c){ return char(std::tolower(c)); });
    if(low.size()<5 || low.compare(low.size()-4,4,".ini")!=0)
      continue;
    if(low=="gothic.ini" || low=="gothicgame.ini" || low=="systempack.ini" || low=="gothicstarter.ini")
      continue;
    if(low.compare(0,10,"g2_classic")==0)
      continue;   // the profile of Gothic II without the addon, not a mod

    // a mod ini says which world it starts in (TheChroniclesOfMyrtana.ini has nothing else), or which files it brings
    IniFile ini(e.path().u16string());
    if(ini.has("SETTINGS","WORLD") || ini.has("FILES","GAME") || ini.has("FILES","VDF"))
      found.push_back(name);
    }
  if(found.empty())
    return "";

  std::sort(found.begin(),found.end());
  for(auto& f:found) {
    std::string low = f;
    std::transform(low.begin(),low.end(),low.begin(),[](unsigned char c){ return char(std::tolower(c)); });
    if(low=="thechroniclesofmyrtana.ini")
      return f;
    }
  return found[0];
  }
#endif

static std::u16string u16Argv(const char** argv, int i) {
#ifdef __WINDOWS__
  // argv is in the system code page, the wide command line is not
  int     wargc = 0;
  LPWSTR* wargv = nullptr;
  try {
    wargv = CommandLineToArgvW(GetCommandLineW(),&wargc);
    std::u16string ret;
    if(wargv!=nullptr && i<wargc)
      ret = std::u16string(reinterpret_cast<const char16_t*>(wargv[i]));
    LocalFree(wargv);
    return ret;
    }
  catch(...) {
    if(wargv!=nullptr)
      LocalFree(wargv);
    throw;
    }
#else
  return TextCodec::toUtf16(argv[i]);
#endif
  }

CommandLine::CommandLine(int argc, const char** argv) {
  instance = this;
  if(argc<1)
    return;

  for(int i=1; i<argc; ++i)
    arguments.emplace_back(argv[i]);

  std::string_view mod;
  std::string      autoMod;
  for(int i=1;i<argc;++i) {
    std::string_view arg = argv[i];
    if(arg.find("-game:")==0) {
      if(!mod.empty())
        Log::e("-game specified twice");
      mod = arg.substr(6);
      }
    else if(arg=="-g") {
      ++i;
      if(i<argc)
        gpath = u16Argv(argv,i);
      }
    else if(arg=="-showerrors") {
      showErrors = true;
      }
    else if(arg=="-noerrors") {
      showErrors = false;
      }
    else if(arg=="-devmode") {
      // http://www.gothic-library.ru/publ/marvin/1-1-0-547
      devmode = true;
      }
    else if(arg=="-save") {
      ++i;
      if(i<argc){
        if(std::strcmp(argv[i],"q")==0) {
          saveSlot = 0;
          } else {
          try { saveSlot = std::max(0,std::stoi(argv[i])); } catch(...) { Log::e("-save: not a number: ",argv[i]); }
          }
        }
      }
    else if(arg=="-w") {
      ++i;
      if(i<argc)
        wrldDef = argv[i];
      }
    else if(arg=="-window") {
      isWindow = true;
      }
    else if(arg=="-hardcore") {
      ++i;
      if(i<argc)
        hardcoreArg = std::strcmp(argv[i],"0")==0 ? 0 : 1;
      }
    else if(arg=="-nomenu") {
      noMenu = true;
      }
    else if(arg=="-benchmark") {
      isBenchmark = Benchmark::Normal;
      if(i+1<argc && argv[i+1][0]!='-') {
        ++i;
        isBenchmark = std::string_view(argv[i])=="ci" ? Benchmark::CiTooling : isBenchmark;
        }
      }
    else if(arg=="-g1") {
      forceG1 = true;
      }
    else if(arg=="-g2c") {
      forceG2 = true;
      }
    else if(arg=="-g2") {
      forceG2NR = true;
      }
    else if(arg=="-dx12") {
      graphics = GraphicBackend::DirectX12;
      }
    else if(arg=="-validation" || arg=="-v") {
      isDebug  = true;
      }
    else if(arg=="-rt") {
      ++i;
      if(i<argc)
        isRQuery = boolArg(argv[i]);
      }
    else if(arg=="-aa") {
      ++i;
      if(i<argc) {
        try {
          const int arg = std::max(0, intArg(argv[i]));
          aaPresetId = std::clamp(uint32_t(arg), 0u, uint32_t(AaPreset::PRESETS_COUNT)-1u);
          }
        catch (const std::exception& e) {
          Log::i("failed to read cmaa2 preset: \"", std::string(argv[i]), "\"");
          }
        }
      }
    else if(arg=="-gi") {
      ++i;
      if(i<argc) {
        const int arg = std::max(0, intArg(argv[i]));
        isGi = GiMethod(std::clamp(arg, 0, GiMethod::Count-1));
        }
      }
    else if(arg=="-ms") {
      ++i;
      if(i<argc)
        isMeshSh = boolArg(argv[i]);
      }
    else if(arg=="-bl") {
      // not to document - debug only
      ++i;
      if(i<argc)
        isBindlessSh = boolArg(argv[i]);
      }
    else if(arg=="-safegpu") {
      // safe GPU mode: auto (default), off, on, minimal
      ++i;
      if(i<argc) {
        const std::string_view v = argv[i];
        if(v=="off" || v=="0")
          safeGpu = 0;
        else if(v=="on" || v=="1")
          safeGpu = 1;
        else if(v=="minimal" || v=="2")
          safeGpu = 2;
        else
          safeGpu = -1;
        }
      }
    else if(arg=="-vsm") {
      // not to document - debug only
      ++i;
      if(i<argc)
        isVsm = boolArg(argv[i]);
      }
    else if(arg=="-rtsm") {
      // not to document - debug only
      ++i;
      if(i<argc)
        isRtSm = boolArg(argv[i]);
      }
    else {
      Log::i("unrecognized commandline option: \"", arg, "\"");
      }
    }

  if(gpath.empty()) {
    InstallDetect inst;
    gpath = inst.detectG2();
#if defined(__APPLE__)
    if(!gpath.empty() && gpath==inst.applicationSupportDirectory()) {
      std::filesystem::current_path(gpath);
      }
#endif
    }

  for(auto& i:gpath)
    if(i=='\\')
      i='/';

  if(gpath.size()>0 && gpath.back()!='/')
    gpath.push_back('/');

#if defined(__ANDROID__)
  if(mod.empty() && !gpath.empty()) {
    // the launcher says which mod is played ("-" none), only an installation that it did not start is looked into
    const std::string chosen = InstallDetect::androidModIni();
    if(chosen=="-") {
      Log::i("no mod: the launcher has chosen the game");
      } else {
      autoMod = chosen.empty() ? detectModIni(gpath) : chosen;
      if(!autoMod.empty()) {
        Log::i("mod of the installation: ",autoMod);
        mod = autoMod;
        }
      }
    }
#endif

  gscript   = nestedPath({u"_work",u"Data",u"Scripts",   u"_compiled"},Dir::FT_Dir);
  gcutscene = nestedPath({u"_work",u"Data",u"Scripts",   u"content",u"CUTSCENE"},Dir::FT_Dir);

  // The Chronicles of Myrtana 2.0 is a game of its own: it is started without -game: and has no ini. KM_Patches.mod is its patch of the
  // engine (Union). The name of the ini of 1.x stays the name of the mod: the launcher and the shortcuts of the players have it.
  archolos2 = !gpath.empty() && FileUtil::exists(nestedPath({u"Data",u"KM_Patches.mod"},Dir::FT_File));
  if(archolos2 && mod.empty())
    mod = "TheChroniclesOfMyrtana.ini";
  // The original is always Hardcore when the addon is installed. Here the player can keep it and play the usual game: the launcher asks
  // and writes "0" to opengothic-hardcore.txt of the folder, -hardcore 0/1 is for the computer
  if(archolos2 && FileUtil::exists(nestedPath({u"Data",u"KM_Patches_Hardcore.mod"},Dir::FT_File))) {
    char off = '1';
    std::ifstream fin(std::filesystem::path(std::u16string(gpath)+u"opengothic-hardcore.txt"));
    fin.get(off);
    hardcore = hardcoreArg<0 ? off!='0' : hardcoreArg!=0;
    }

  gmod    = TextCodec::toUtf16(mod);
  if(!gmod.empty())
    gmod = nestedPath({u"system",gmod.c_str()},Dir::FT_File);

  if(!validateGothicPath()) {
    if(gpath.empty()) {
      Log::e("Gothic path is not provided. Please use command line argument -g <path>");
      } else {
      Log::e("Invalid gothic path: \"",TextCodec::toUtf8(gpath),"\"");
      }
    throw GothicNotFoundException("gothic not found!"); // TODO: user-friendly message-box
    }
  }

const CommandLine& CommandLine::inst() {
  assert(instance!=nullptr);
  return *instance;
  }

CommandLine::GraphicBackend CommandLine::graphicsApi() const {
  return graphics;
  }

std::string CommandLine::commandLine() const {
  std::string result;
  for(const auto& arg:arguments) {
    if(!result.empty())
      result += ' ';
    if(arg.find_first_of(" \t\"")==std::string::npos) {
      result += arg;
      continue;
      }
    result += '"';
    size_t slashes = 0;
    for(char c:arg) {
      if(c=='\\') {
        ++slashes;
        continue;
        }
      result.append(c=='"' ? slashes*2+1 : slashes,'\\');
      result += c;
      slashes = 0;
      }
    result.append(slashes*2,'\\');
    result += '"';
    }
  return result;
  }

std::string CommandLine::parameterValue(std::string_view name) const {
  auto trimPrefix = [](std::string_view v) {
    while(!v.empty() && (v.front()=='-' || v.front()=='/'))
      v.remove_prefix(1);
    return v;
    };
  name = trimPrefix(name);
  if(name.empty())
    return {};
  for(size_t i=0; i<arguments.size(); ++i) {
    std::string_view arg = arguments[i];
    if(arg.empty() || (arg.front()!='-' && arg.front()!='/'))
      continue;
    arg = trimPrefix(arg);
    const auto split = arg.find_first_of(":=");
    const auto key = arg.substr(0,split);
    if(key.size()!=name.size() || !std::equal(key.begin(),key.end(),name.begin(),[](char a,char b) {
        return std::toupper(static_cast<unsigned char>(a))==std::toupper(static_cast<unsigned char>(b));
        }))
      continue;
    if(split!=std::string_view::npos)
      return std::string(arg.substr(split+1));
    if(i+1<arguments.size() && !arguments[i+1].empty() && arguments[i+1].front()!='-')
      return arguments[i+1];
    return {};
    }
  return {};
  }

std::u16string_view CommandLine::rootPath() const {
  return gpath;
  }

std::u16string CommandLine::scriptPath() const {
  return gscript;
  }

std::u16string CommandLine::scriptPath(ScriptLang lang) const {
  const char16_t* scripts = toString(lang);
  return nestedPath({u"_work",u"Data",scripts,u"_compiled"},Dir::FT_Dir);
  }

std::u16string CommandLine::cutscenePath() const {
  return gcutscene;
  }

std::u16string CommandLine::cutscenePath(ScriptLang lang) const {
  const char16_t* scripts = toString(lang);
  return nestedPath({u"_work",u"Data",scripts},Dir::FT_Dir);
  }

std::u16string CommandLine::nestedPath(const std::initializer_list<const char16_t*>& name, Tempest::Dir::FileType type) const {
  return FileUtil::nestedPath(gpath, name, type);
  }

bool CommandLine::validateGothicPath() const {
  if(gpath.empty())
    return false;
  // Data holds the volumes of the game: without it there is no game. The scripts are read from the volumes first
  // (Gothic::loadScript), _work/Data/Scripts/_compiled is only the fallback of the old installations: an installation copied
  // in a ZIP loses its empty folders (CoM from a ZIP of a player, Android: a grey screen, "Invalid gothic path")
  if(!FileUtil::exists(nestedPath({u"Data"},Dir::FT_Dir))) {
    Log::e("Invalid gothic path: no Data folder");
    return false;
    }
  if(!FileUtil::exists(nestedPath({u"_work",u"Data"},Dir::FT_Dir)))
    Log::i("the game has no _work/Data folder (the files of the volumes are used)");
  else if(!FileUtil::exists(gscript))
    Log::i("the game has no _work/Data/Scripts/_compiled folder (the scripts of the volumes are used)");
  return true;
  }
