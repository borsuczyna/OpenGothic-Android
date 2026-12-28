#include "resources.h"

#include <Tempest/MemReader>
#include <Tempest/Pixmap>
#include <Tempest/Device>
#include <Tempest/Dir>
#include <Tempest/Application>
#include <Tempest/Sound>
#include <Tempest/SoundEffect>
#include <Tempest/TextCodec>
#include <Tempest/Log>
#include <Tempest/Color>

#include <zenkit/MultiResolutionMesh.hh>
#include <zenkit/ModelHierarchy.hh>
#include <zenkit/Model.hh>
#include <zenkit/ModelScript.hh>
#include <zenkit/Material.hh>
#include <zenkit/Texture.hh>
#include <zenkit/addon/texcvt.hh>
#include <zenkit/Texture.hh>

#include "graphics/mesh/submesh/pfxemittermesh.h"
#include "graphics/mesh/submesh/packedmesh.h"
#include "graphics/mesh/skeleton.h"
#include "graphics/mesh/protomesh.h"
#include "graphics/mesh/animation.h"
#include "graphics/mesh/attachbinder.h"
#include "graphics/material.h"
#include "graphics/texturequality.h"
#include "graphics/upscaleartwork.h"
#include "graphics/fontartwork.h"
#include "dmusic/directmusic.h"
#include "utils/fileext.h"
#include "utils/gthfont.h"

#include "gothic.h"
#include "commandline.h"
#include "utils/string_frm.h"

#include <filesystem>
#include <fstream>
#include <set>
#include <functional>

#include <dmusic.h>
#include <cstdlib>

using namespace Tempest;

Resources* Resources::inst=nullptr;

static void emplaceTag(char* buf, char tag){
  for(size_t i=1;buf[i];++i){
    if(buf[i]==tag && buf[i-1]=='_' && buf[i+1]=='0'){
      buf[i  ]='%';
      buf[i+1]='s';
      ++i;
      return;
      }
    }
  }

Resources::Resources(Tempest::Device &device)
  : dev(device) {
  inst=this;

  static const uint16_t index[] = {
      0, 1, 2, 0, 2, 3,
      4, 6, 5, 4, 7, 6,
      1, 5, 2, 2, 5, 6,
      4, 0, 7, 7, 0, 3,
      3, 2, 7, 7, 2, 6,
      4, 5, 0, 0, 5, 1
    };
  cube = device.ibo(index, sizeof(index)/sizeof(index[0]));

  dxMusic.reset(new Dx8::DirectMusic());
  // G2
  dxMusic->addPath(Gothic::nestedPath({u"_work",u"Data",u"Music",u"newworld"},  Dir::FT_Dir));
  dxMusic->addPath(Gothic::nestedPath({u"_work",u"Data",u"Music",u"AddonWorld"},Dir::FT_Dir));
  // G1
  dxMusic->addPath(Gothic::nestedPath({u"_work",u"Data",u"Music",u"dungeon"},  Dir::FT_Dir));
  dxMusic->addPath(Gothic::nestedPath({u"_work",u"Data",u"Music",u"menu_men"}, Dir::FT_Dir));
  dxMusic->addPath(Gothic::nestedPath({u"_work",u"Data",u"Music",u"orchestra"},Dir::FT_Dir));
  // switch-build
  dxMusic->addPath(Gothic::nestedPath({u"_work",u"Data",u"Music"},Dir::FT_Dir));

  fBuff .reserve(8*1024*1024);
  ddsBuf.reserve(8*1024*1024);

  {
  Pixmap pm(1,1,TextureFormat::RGBA8);
  uint8_t* pix = reinterpret_cast<uint8_t*>(pm.data());
  pix[0]=255;
  pix[3]=255;
  fallback = device.texture(pm);
  }

  {
  Pixmap pm(1,1,TextureFormat::RGBA8);
  fbZero = device.texture(pm);
  }

  fbImg = device.image2d(TextureFormat::R32U,1,1);

  // Set up the DirectMusic loader
  DmResult rv = DmLoader_create(&dmLoader, DmLoader_DOWNLOAD);
  if(rv != DmResult_SUCCESS) {
    // DmResult_MEMORY_EXHAUSTED is the only one that is about memory: the other codes (the mutex of the loader, for one) are named by their number
    Log::e("Failed to created DmLoader object. DmResult = ",int(rv),rv==DmResult_MEMORY_EXHAUSTED ? " (out of memory)" : "");
    }

  DmLoader_addResolver(dmLoader, [](void* ctx, char const* name, size_t* len) -> void* {
      auto* slf = reinterpret_cast<Resources*>(ctx);
      auto* node = slf->implFindFile(name);

      if (node == nullptr) {
        return nullptr;
      }

      auto reader = node->open_read();

      reader->seek(0, zenkit::Whence::END);
      *len = reader->tell();

      reader->seek(0, zenkit::Whence::BEG);
      auto* bytes = static_cast<uint8_t *>(malloc(*len));
      reader->read(bytes, *len);

      return bytes;
  }, this);
  }

void Resources::mountWork(const std::filesystem::path& path) {
  // Chronicles of Myrtana 2.0 has all its files in the volumes and no _work folder
  std::error_code ec;
  if(!std::filesystem::is_directory(path,ec))
    return;
  inst->dropFileIndex();
  inst->gothicAssets.mkdir("/_work");
  inst->gothicAssets.mount_host(path, "/_work", zenkit::VfsOverwriteBehavior::NONE);
  }

/// CoM: a download of Steam can bring the volumes of two languages (KM_ScriptsPL.mod and the Russian ones): all of them were loaded
/// and the newer one won, the game started in Russian after Polish had been chosen. One language is kept: the one of
/// opengothic-language.txt in the folder of the game (the launcher writes the choice there), else Polish, English, the first one.
/// The voices stay in the chosen language when it has them, else in another one (the Polish voice pack under English texts).
void Resources::keepOneLanguage(std::vector<Archive>& archives) {
  static const std::pair<const char*,const char*> names[] = {
    {"polish","PL"}, {"english","EN"}, {"german","DE"}, {"russian","RU"}, {"czech","CZ"}, {"czech","CS"},
    {"french","FR"}, {"spanish","ES"}, {"italian","IT"}, {"ukrainian","UA"}, {"hungarian","HU"},
    };
  struct Vol {
    size_t      at = 0;
    std::string rest, code;
    bool        speech = false;
    };
  auto upperName = [](const Archive& a) {
    auto name = TextCodec::toUtf8(a.name);
    if(auto s = name.find_last_of("/\\"); s!=std::string::npos)
      name = name.substr(s+1);
    for(auto& c:name)
      c = char(std::toupper(static_cast<unsigned char>(c)));
    return name;
    };

  std::vector<Vol> cand;
  for(size_t i=0; i<archives.size(); ++i) {
    auto name = upperName(archives[i]);
    if(name.rfind("KM_",0)!=0 || name.size()<10 || name.substr(name.size()-4)!=".MOD")
      continue;
    const auto stem = name.substr(0,name.size()-4);
    const auto code = stem.substr(stem.size()-2);
    bool known = false;
    for(auto& n:names)
      known |= (code==n.second);
    if(!known)
      continue;
    Vol v;
    v.at     = i;
    v.rest   = stem.substr(0,stem.size()-2);
    v.code   = code;
    v.speech = v.rest.find("SPEECH")!=std::string::npos;
    cand.push_back(std::move(v));
    }

  // a volume of a language: of the speech, the scripts, the texts, or one whose name is there in another language too
  // (KM_Meshes.mod and KM_Textures.mod end with "ES" and are not Spanish)
  std::vector<Vol> vols;
  for(auto& v:cand) {
    bool lang = v.speech || v.rest.find("SCRIPT")!=std::string::npos || v.rest.find("LOCALIZ")!=std::string::npos;
    for(auto& o:cand)
      lang |= (&o!=&v && o.rest==v.rest && o.code!=v.code);
    if(lang)
      vols.push_back(v);
    }

  std::set<std::string> codes, speechCodes;
  for(auto& v:vols) {
    codes.insert(v.code);
    if(v.speech)
      speechCodes.insert(v.code);
    }
  if(codes.size()<2)
    return;

  std::string chosen;
  {
  std::ifstream fin(std::filesystem::path(std::u16string(CommandLine::inst().rootPath())+u"opengothic-language.txt"));
  std::getline(fin,chosen);
  while(!chosen.empty() && (chosen.back()=='\r' || chosen.back()==' '))
    chosen.pop_back();
  }
  std::string keep;
  for(auto& n:names)
    if(chosen==n.first && codes.count(n.second)) {
      keep = n.second;
      break;
      }
  if(keep.empty())
    keep = codes.count("PL") ? "PL" : (codes.count("EN") ? "EN" : *codes.begin());
  std::string keepSpeech = keep;
  if(!speechCodes.empty() && !speechCodes.count(keep))
    keepSpeech = speechCodes.count("PL") ? "PL" : *speechCodes.begin();

  std::vector<bool> drop(archives.size(),false);
  std::string dropped;
  for(auto& v:vols) {
    const bool stays = v.speech ? (v.code==keepSpeech) : (v.code==keep);
    if(stays)
      continue;
    drop[v.at] = true;
    dropped += (dropped.empty() ? "" : ", ") + upperName(archives[v.at]);
    }
  std::string present;
  for(auto& c:codes)
    present += (present.empty() ? "" : " ") + c;
  Log::i("the volumes of the mod are in the languages ",present,": ",keep," is kept (",chosen.empty() ? std::string("no choice") : "chosen "+chosen,
         ", the voices ",keepSpeech,"), not loaded: ",dropped);

  std::vector<Archive> ret;
  for(size_t i=0; i<archives.size(); ++i)
    if(!drop[i])
      ret.push_back(std::move(archives[i]));
  archives = std::move(ret);
  }

std::vector<std::string> Resources::brokenArchives() {
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  return inst->broken;
  }

Resources::UnionParts Resources::unionParts() {
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  return inst->unionFound;
  }

static std::string upperAscii(std::string s) {
  for(auto& c:s)
    if(c>='a' && c<='z')
      c = char(c-'a'+'A');
  return s;
  }

/// one file of System/Autorun (of a volume or of the folder) by its kind: a plugin, a script of zParserExtender, a patch
static void classifyAutorun(Resources::UnionParts& u, const std::string& rel, const std::string& where) {
  const std::string up   = upperAscii(rel);
  const auto        dot  = up.find_last_of('.');
  const auto        ext  = dot==std::string::npos ? std::string() : up.substr(dot);
  const auto        sl   = up.find_last_of('/');
  const std::string base = up.substr(sl==std::string::npos ? 0 : sl+1, dot==std::string::npos ? std::string::npos : dot-(sl==std::string::npos ? 0 : sl+1));
  if(ext==".DLL") {
    // the libraries that the plugins load (bass of zBassMusic, UnionAPI) are not plugins of their own
    if(base.rfind("BASS",0)==0 || base=="UNIONAPI")
      return;
    u.plugins.push_back(base + " (" + where + ")");
    }
  else if(ext==".D")
    u.scripts.push_back(up + " (" + where + ")");
  else if(ext==".PATCH")
    u.patches.push_back(base + " (" + where + ")");
  }

void Resources::collectUnion(const std::string& where) {
  // the archives are mounted one after another without overwriting: what is new under System/Autorun and Ninja/ came
  // with this one (the same file in a later archive is not counted again)
  std::function<void(const zenkit::VfsNode&, const std::string&)> walk;
  walk = [&](const zenkit::VfsNode& n, const std::string& rel) {
    for(auto& c:n.children()) {
      const std::string path = rel.empty() ? c.name() : rel + "/" + c.name();
      if(c.type()==zenkit::VfsNodeType::DIRECTORY) {
        walk(c,path);
        continue;
        }
      if(unionSeen.insert(upperAscii("AUTORUN/"+path)).second)
        classifyAutorun(unionFound,path,where);
      }
    };
  if(auto* autorun = gothicAssets.resolve("SYSTEM/AUTORUN"))
    walk(*autorun,"");
  if(auto* ninja = gothicAssets.resolve("NINJA")) {
    for(auto& c:ninja->children())
      if(c.type()==zenkit::VfsNodeType::DIRECTORY && unionSeen.insert(upperAscii("NINJA/"+c.name())).second)
        unionFound.ninja.push_back(upperAscii(c.name()) + " (" + where + ")");
    }
  }

void Resources::collectUnionHost() {
  // the files of the folder of the game: System/Autorun of a mod (zGoldenGate2.dll, zBowRelaxFix.patch of Golden Gate 2),
  // the .patch in System/ (Union.patch)
  std::error_code ec;
  const auto autorun = Gothic::nestedPath({u"System",u"Autorun"},Dir::FT_Dir);
  if(!autorun.empty()) {
    const std::filesystem::path root(autorun);
    for(auto it = std::filesystem::recursive_directory_iterator(root,ec); !ec && it!=std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
      if(!it->is_regular_file(ec))
        continue;
      const auto rel = std::filesystem::relative(it->path(),root,ec).generic_u8string();
      const std::string path(rel.begin(),rel.end());
      if(unionSeen.insert(upperAscii("AUTORUN/"+path)).second)
        classifyAutorun(unionFound,path,"System/Autorun");
      }
    }
  ec.clear();
  const auto system = Gothic::nestedPath({u"System"},Dir::FT_Dir);
  if(!system.empty()) {
    for(auto& e:std::filesystem::directory_iterator(std::filesystem::path(system),ec)) {
      if(!e.is_regular_file(ec))
        continue;
      const auto name = e.path().filename().generic_u8string();
      const std::string file(name.begin(),name.end());
      if(upperAscii(file).size()>6 && upperAscii(file).ends_with(".PATCH"))
        classifyAutorun(unionFound,file,"System");
      }
    }
  }

static void logUnionList(const char* what, const std::vector<std::string>& list) {
  if(list.empty())
    return;
  std::string text;
  for(size_t i=0; i<list.size() && i<40; ++i)
    text += (i==0 ? "" : ", ") + list[i];
  if(list.size()>40)
    text += ", ...";
  Log::i(what," (",list.size(),"): ",text);
  }

void Resources::loadVdfs(const std::vector<std::u16string>& modvdfs, bool modFilter) {
  std::vector<Archive> archives;
  inst->broken.clear();
  inst->unionFound = UnionParts();
  inst->unionSeen.clear();
  inst->detectVdf(archives,Gothic::nestedPath({u"Data"},Dir::FT_Dir));
  keepOneLanguage(archives);

  // Remove all mod files, that are not listed in modvdfs
  if(modFilter) {
    // NOTE: apparently in CoM there is no mods list declaration. In such case - assume all modes
    // the names of the ini are compared without the case, as Windows does (Odyssee_PL.ini: "VDF=ODYSSEE.MOD" for
    // Odyssee.mod), and as the whole name of the file (ODYSSEE.MOD is not XODYSSEE.MOD)
    auto lower = [](char16_t c) { return (c>=u'A' && c<=u'Z') ? char16_t(c-u'A'+u'a') : (c==u'\\' ? u'/' : c); };
    auto listed = [&](const Archive& a, std::u16string_view file_name) {
      const std::u16string_view full_path = a.name;
      if(file_name.empty() || file_name.size()>full_path.size())
        return false;
      const size_t at = full_path.size()-file_name.size();
      if(at>0 && full_path[at-1]!=u'/' && full_path[at-1]!=u'\\')
        return false;
      for(size_t i=0; i<file_name.size(); ++i)
        if(lower(full_path[at+i])!=lower(file_name[i]))
          return false;
      return true;
      };
    archives.erase(std::remove_if(archives.begin(), archives.end(),
                  [&](const Archive& a){
                    return a.isMod && modvdfs.end() == std::find_if(modvdfs.begin(), modvdfs.end(),
                          [&](const std::u16string& modname) { return listed(a,modname); });
                    }), archives.end());
    }

  // addon archives first!
  std::stable_sort(archives.begin(),archives.end(),[](const Archive& a,const Archive& b){
    int aIsMod = a.isMod ? 1 : -1;
    int bIsMod = b.isMod ? 1 : -1;
    return std::make_tuple(aIsMod,a.time,int(a.ord)) >
           std::make_tuple(bIsMod,b.time,int(b.ord));
    });

  {
  // the archives in the order of their priority, for the logs of the phones: a download that brought two languages of a mod
  // (KM_ScriptsPL.mod and KM_ScriptsRU.mod of CoM), a file that is missing or empty
  std::string list;
  for(auto& i:archives) {
    auto name = TextCodec::toUtf8(i.name);
    if(auto s = name.find_last_of("/\\"); s!=std::string::npos)
      name = name.substr(s+1);
    std::error_code ec;
    const auto size = std::filesystem::file_size(i.name,ec);
    list += (list.empty() ? "" : ", ") + name + " " + std::to_string(ec ? 0 : size/(1024*1024)) + " MB";
    }
  Log::i("archives (",archives.size(),", the first one wins): ",list);
  }

  inst->dropFileIndex();
  for(auto& i:archives) {
    try {
#ifdef __IOS__
      // causes OOM on iPhone7
      if(i.name.find(u"Speech")!=std::string::npos)
        continue;
#endif
      // Archives are already sorted by mod priority and descending timestamp.
      // Keep that order: a newer vanilla VDF must not overwrite a mod's file.
      inst->gothicAssets.mount_disk(i.name, zenkit::VfsOverwriteBehavior::NONE);
      auto name = TextCodec::toUtf8(i.name);
      if(auto s = name.find_last_of("/\\"); s!=std::string::npos)
        name = name.substr(s+1);
      inst->collectUnion(name);
      }
    catch(const zenkit::VfsBrokenDiskError& err) {
      Log::e("unable to load archive: \"", TextCodec::toUtf8(i.name), "\", reason: ", err.what());
      // a packed volume of Union (zNoFriendlyFire.vdf) is a known limit, not a damaged file
      if(std::string_view(err.what()).find("compressed")==std::string_view::npos)
        inst->broken.push_back(TextCodec::toUtf8(i.name));
      }
    catch(const std::exception& err) {
      Log::e("unable to load archive: \"", TextCodec::toUtf8(i.name), "\", reason: ", err.what());
      inst->broken.push_back(TextCodec::toUtf8(i.name));
      }
    }

  inst->collectUnionHost();
  {
  // the parts of Union and Ninja that the mod brings: OpenGothic does not run them (yet), the log of a player tells what
  // the mod may miss and which plugins are worth doing (docs: the plan of the support of Union)
  auto& u = inst->unionFound;
  if(u.empty()) {
    Log::i("Union: no plugins, scripts of zParserExtender, patches or Ninja");
    } else {
    logUnionList("Union: plugins of Windows, not run by OpenGothic",u.plugins);
    logUnionList("Union: scripts of zParserExtender (System/Autorun), not run yet",u.scripts);
    logUnionList("Union: patches of the engine (.patch), not applied",u.patches);
    logUnionList("Ninja: script patches, not run",u.ninja);
    }
  }

  //for(auto& i:inst->gothicAssets.getKnownFiles())
  //  Log::i(i);

  // auto v = getFileData("DRAGONISLAND.ZEN");
  // Tempest::WFile f("../../internal/DRAGONISLAND.ZEN");
  // f.write(v.data(),v.size());
  }

void Resources::unloadAll() {
  device().waitIdle();

  std::lock_guard musicGuard(inst->musicSync);
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  inst->dropFileIndex();
  inst->gothicAssets = zenkit::Vfs();
  inst->texCache.clear();
  inst->upscaledTexCache.clear();
  inst->worldTexCache.clear();
  inst->pixCache.clear();
  inst->aniMeshCache.clear();
  inst->decalMeshCache.clear();
  inst->skeletonCache.clear();
  inst->animCache.clear();
  inst->bindCache.clear();
  inst->emiMeshCache.clear();
  inst->zenCache.clear();

  std::lock_guard<std::recursive_mutex> gf(inst->syncFont);
  inst->gothicFnt.clear();
  }

Resources::~Resources() {
  DmLoader_release(dmLoader);
  inst=nullptr;
  }

bool Resources::hasFile(std::string_view name) {
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  return inst->implFindFile(name) != nullptr;
  }

bool Resources::getFileData(std::string_view name, std::vector<uint8_t> &dat) {
  dat.clear();

  const auto* entry = Resources::findFile(name);
  if(entry==nullptr)
    return false;

  // TODO: This should return a buffer!
  auto reader = entry->open_read();

  reader->seek(0, zenkit::Whence::END);
  dat.resize(reader->tell());
  reader->seek(0, zenkit::Whence::BEG);
  reader->read(dat.data(), dat.size());

  return true;
  }

std::vector<uint8_t> Resources::getFileData(std::string_view name) {
  std::vector<uint8_t> data;
  getFileData(name,data);
  return data;
  }

std::unique_ptr<zenkit::Read> Resources::getFileBuffer(std::string_view name) {
  const auto* entry = Resources::findFile(name);
  if (entry == nullptr)
    throw std::runtime_error("failed to open resource: " + std::string{name});
  return entry->open_read();
  }

std::unique_ptr<zenkit::ReadArchive> Resources::openReader(std::string_view name, std::unique_ptr<zenkit::Read>& read) {
  const auto* entry = Resources::findFile(name);
  if(entry == nullptr)
    throw std::runtime_error("failed to open resource: " + std::string{name});
  auto buf = entry->open_read();
  if(buf == nullptr)
    throw std::runtime_error("failed to open resource: " + std::string{name});
  auto zen = zenkit::ReadArchive::from(buf.get());
  if(zen == nullptr)
    throw std::runtime_error("failed to open resource: " + std::string{name});
  read = std::move(buf);
  return zen;
  }

const char* Resources::renderer() {
  return inst->dev.properties().name;
  }

static Sampler implShadowSampler() {
  Tempest::Sampler smp;
  smp.setFiltration(Tempest::Filter::Nearest);
  smp.setClamping(Tempest::ClampMode::ClampToEdge);
  smp.anisotropic = false;
  return smp;
  }

const Sampler& Resources::shadowSampler() {
  static Tempest::Sampler smp = implShadowSampler();
  return smp;
  }

void Resources::detectVdf(std::vector<Archive>& ret, const std::u16string &root) {
  Dir::scan(root,[this,&root,&ret](const std::u16string& vdf, Dir::FileType t){
    if(t==Dir::FT_File) {
      // only the volumes, as the original: the DLLs and pictures of Data/$Templates$ of CoM were tried as archives, each one an error
      auto ext = vdf.size()>=4 ? vdf.substr(vdf.size()-4) : std::u16string();
      for(auto& c:ext)
        if(c>=u'A' && c<=u'Z')
          c = char16_t(c-u'A'+u'a');
      if(ext!=u".vdf" && ext!=u".mod")
        return;
      auto file = root + vdf;
      Archive ar;
      ar.name  = root+vdf;
      ar.time  = vdfTimestamp(ar.name);
      ar.ord   = uint16_t(ret.size());
      ar.isMod = ext==u".mod";   // in any case: ODYSSEE.MOD was taken for a volume of the game and loaded without its mod

      if(std::filesystem::file_size(ar.name)>0)
        ret.emplace_back(std::move(ar));
      return;
      }

    // switch uses NX extension for language dependant stuff
    if(vdf.find(u".NX.")!=std::string::npos)
      return;

    if(t==Dir::FT_Dir && vdf!=u".." && vdf!=u".") {
      auto dir = root + vdf + u"/";
      detectVdf(ret,dir);
      }
    });
  }

const GthFont& Resources::dialogFont(const float scale) {
  return font("font_old_10_white.tga",FontType::Normal,scale);
  }

const GthFont& Resources::font(const float scale) {
  return font("font_old_10_white.tga",FontType::Normal,scale);
  }

const GthFont& Resources::font(Resources::FontType type, const float scale) {
  return font("font_old_10_white.tga",type,scale);
  }

const GthFont& Resources::font(std::string_view fname, FontType type, const float scale) {
  if(fname.empty())
    return font(scale);
  return inst->implLoadFont(fname, type, scale);
  }

const Texture2d& Resources::fallbackTexture() {
  return inst->fallback;
  }

const Texture2d &Resources::fallbackBlack() {
  return inst->fbZero;
  }

const Texture2d& Resources::rainDropTexture() {
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  if(inst->fbRainDrop.isEmpty()) {
    const int sz = 32;
    Pixmap pm(uint32_t(sz),uint32_t(sz),TextureFormat::RGBA8);
    uint8_t* pix = reinterpret_cast<uint8_t*>(pm.data());
    for(int y=0; y<sz; ++y)
      for(int x=0; x<sz; ++x) {
        const float dx = (float(x)+0.5f)/float(sz)*2.f-1.f;
        const float dy = (float(y)+0.5f)/float(sz)*2.f-1.f;
        const float r  = std::sqrt(dx*dx+dy*dy);
        const float a  = std::pow(std::clamp(1.f-r,0.f,1.f),1.3f);
        uint8_t*    p  = pix + size_t(y*sz+x)*4;
        p[0] = 255;
        p[1] = 255;
        p[2] = 255;
        p[3] = uint8_t(a*255.f);
        }
    inst->fbRainDrop = inst->dev.texture(pm);
    }
  return inst->fbRainDrop;
  }

const Tempest::StorageImage& Resources::fallbackImage() {
  return inst->fbImg;
  }

const zenkit::Vfs& Resources::vdfsIndex() {
  return inst->gothicAssets;
  }

const zenkit::VfsNode* Resources::findFile(std::string_view name) {
  return inst->implFindFile(name);
  }

static char lowerAscii(char c) {
  return ('A'<=c && c<='Z') ? char(c-'A'+'a') : c;
  }

size_t Resources::FileNameHash::operator()(std::string_view s) const {
  uint64_t h = 14695981039346656037ull;
  for(char c:s)
    h = (h ^ uint8_t(lowerAscii(c)))*1099511628211ull;
  return size_t(h);
  }

bool Resources::FileNameEq::operator()(std::string_view a, std::string_view b) const {
  return std::equal(a.begin(),a.end(),b.begin(),b.end(),[](char x, char y){ return lowerAscii(x)==lowerAscii(y); });
  }

/// The same answer as Vfs::find: the folders are visited in the same order and the first file of the name is the one
const zenkit::VfsNode* Resources::implFindFile(std::string_view name) {
  if(!fileIndexReady.load(std::memory_order_acquire)) {
    std::lock_guard<std::mutex> g(fileIndexSync);
    if(!fileIndexReady.load(std::memory_order_relaxed)) {
      std::vector<const zenkit::VfsNode*> tree = {&gothicAssets.root()};
      while(!tree.empty()) {
        auto* node = tree.back();
        tree.pop_back();
        for(auto& c:node->children()) {
          fileIndex.try_emplace(c.name(),&c);
          if(c.type()!=zenkit::VfsNodeType::FILE)
            tree.push_back(&c);
          }
        }
      fileIndexReady.store(true,std::memory_order_release);
      }
    }
  while(!name.empty() && std::isspace(static_cast<unsigned char>(name.back())))
    name.remove_suffix(1);
  auto it = fileIndex.find(name);
  return it==fileIndex.end() ? nullptr : it->second;
  }

void Resources::dropFileIndex() {
  std::lock_guard<std::mutex> g(fileIndexSync);
  fileIndexReady.store(false,std::memory_order_release);
  fileIndex.clear();
  }

const Tempest::IndexBuffer<uint16_t>& Resources::cubeIbo() {
  return inst->cube;
  }

int64_t Resources::vdfTimestamp(const std::u16string& name) {
  enum {
    VDF_COMMENT_LENGTH   = 256,
    VDF_SIGNATURE_LENGTH = 16,
    };
  uint32_t count=0, timestamp=0;
  char sign[VDF_SIGNATURE_LENGTH]={};

  try {
    RFile fin(name);
    fin.seek(VDF_COMMENT_LENGTH);
    fin.read(sign,VDF_SIGNATURE_LENGTH);
    fin.read(&count,sizeof(count));
    fin.seek(4);
    fin.read(&timestamp,sizeof(timestamp));

    return int64_t(timestamp);
    }
  catch(...) {
    return -1;
    }
  }

Tempest::Texture2d* Resources::implLoadTexture(std::string_view cname, bool forceMips, bool world) {
  if(cname.empty())
    return nullptr;

  //TODO: __cpp_lib_generic_unordered_lookup
  std::string name = std::string(cname);
  auto& cache = world ? worldTexCache : texCache;
  auto it=cache.find(name);
  if(it!=cache.end())
    return it->second.get();

  auto tex = implLoadTextureUncached(cname, forceMips, world ? textureMipSkip.load(std::memory_order_relaxed) : 0);
  if(!tex.isEmpty()) {
    std::unique_ptr<Texture2d> t{new Texture2d(std::move(tex))};
    Texture2d* ret=t.get();
    cache[std::move(name)] = std::move(t);
    return ret;
    }
  cache[std::move(name)] = nullptr;
  return nullptr;
  }

Texture2d Resources::implLoadTextureUncached(std::string_view name, bool forceMips, uint32_t mipSkip) {
  if(name.empty())
    return Texture2d();

  if(FileExt::hasExt(name,"TGA")) {
    auto nameAlt = std::string(name);
    nameAlt.resize(nameAlt.size() + 2);
    std::memcpy(&nameAlt[0]+nameAlt.size()-6, "-C.TEX", 6);

    if(const auto* entry = Resources::findFile(nameAlt)) {
      zenkit::Texture tex;

      auto reader = entry->open_read();
      tex.load(reader.get());

      if(tex.format() == zenkit::TextureFormat::DXT1 ||
         tex.format() == zenkit::TextureFormat::DXT2 ||
         tex.format() == zenkit::TextureFormat::DXT3 ||
         tex.format() == zenkit::TextureFormat::DXT4 ||
         tex.format() == zenkit::TextureFormat::DXT5) {
        auto dds = zenkit::to_dds(tex);
        auto ddsRead = zenkit::Read::from(dds);

        return implLoadTextureUncached(name, *ddsRead, forceMips, mipSkip);
        } else {
        const auto level = TextureQuality::mipLevel(tex.width(),tex.height(),tex.mipmaps(),mipSkip);
        auto rgba = tex.as_rgba8(level);

        try {
          Tempest::Pixmap    pm(tex.mipmap_width(level), tex.mipmap_height(level), TextureFormat::RGBA8);
          std::memcpy(pm.data(), rgba.data(), rgba.size());
          pm = TextureQuality::reduce(std::move(pm),mipSkip-level);
          return dev.texture(pm,forceMips);
          }
        catch (...) {
          }
        }
      }
    }

  if(auto* entry = Resources::findFile(name)) {
    auto reader = entry->open_read();
    return implLoadTextureUncached(name, *reader, forceMips, mipSkip);
    }
  return Texture2d();
  }

Texture2d Resources::implLoadTextureUncached(std::string_view name, zenkit::Read& data, bool forceMips, uint32_t mipSkip) {
  try {
    std::vector<uint8_t> raw;
    data.seek(0, zenkit::Whence::END);
    raw.resize(data.tell());
    data.seek(0, zenkit::Whence::BEG);
    data.read(raw.data(), raw.size());

    const bool reducedDds = TextureQuality::reduceDds(raw,mipSkip);
    Tempest::MemReader rd((uint8_t*)raw.data(), raw.size());
    Tempest::Pixmap    pm(rd);

    const bool compressed = pm.format()==TextureFormat::DXT1 || pm.format()==TextureFormat::DXT3 || pm.format()==TextureFormat::DXT5;
    // Generating missing BC mipmaps would expand the entire image to RGBA.
    const bool useMipmap = (forceMips && !compressed) || (pm.mipCount()>1);
    if(!reducedDds)
      pm = TextureQuality::reduce(std::move(pm),mipSkip);
    return dev.texture(pm, useMipmap);
    }
  catch(...){
    return Texture2d();
    }
  }

ProtoMesh* Resources::implLoadMesh(std::string_view name) {
  if(name.size()==0)
    return nullptr;

  auto cname = std::string(name);
  auto it    = aniMeshCache.find(cname);
  if(it!=aniMeshCache.end())
    return it->second.get();

  auto  t   = implLoadMeshMain(cname);
  auto  ret = t.get();
  aniMeshCache[cname] = std::move(t);
  if(ret==nullptr)
    Log::e("unable to load mesh \"",cname,"\"");
  return ret;
  }

std::unique_ptr<ProtoMesh> Resources::implLoadMeshMain(std::string name) {
  if(FileExt::hasExt(name,"3DS")) {
    FileExt::exchangeExt(name,"3DS","MRM");

    const auto* entry = Resources::findFile(name);
    if(entry == nullptr)
      return nullptr;

    zenkit::MultiResolutionMesh zmsh;

    auto reader = entry->open_read();
    zmsh.load(reader.get());

    if(zmsh.sub_meshes.empty())
      return nullptr;

    PackedMesh packed(zmsh,PackedMesh::PK_Visual);
    return std::unique_ptr<ProtoMesh>{new ProtoMesh(std::move(packed),name)};
    }

  if(FileExt::hasExt(name,"MMS") || FileExt::hasExt(name,"MMB")) {
    FileExt::exchangeExt(name,"MMS","MMB");

    const auto* entry = Resources::findFile(name);
    if(entry == nullptr) {
      // a missing head is a character without a head in Gothic, not a game that cannot be loaded (the exception ended the
      // loading of the new game of Nostalgic Edition); implLoadMesh logs it as any missing mesh
      return nullptr;
      }

    zenkit::MorphMesh zmm;
    auto reader = entry->open_read();
    zmm.load(reader.get());

    if(zmm.mesh.sub_meshes.empty())
      return nullptr;

    PackedMesh packed(zmm.mesh,PackedMesh::PK_VisualMorph);
    return std::unique_ptr<ProtoMesh>{new ProtoMesh(std::move(packed),zmm.animations,name)};
    }

  if(FileExt::hasExt(name,"MDS")) {
    auto anim = Resources::loadAnimation(name);
    if(anim==nullptr)
      return nullptr;

    auto mesh   = std::string(anim->defaultMesh());

    FileExt::exchangeExt(mesh,nullptr,"MDM") ||
    FileExt::exchangeExt(mesh,"ASC",  "MDM");

    auto mdhName = std::string(anim->defaultMesh());
    if(mdhName.empty())
      mdhName = name;
    FileExt::assignExt(mdhName,"MDH");

    const auto* entryMdh = Resources::findFile(mdhName);
    if(entryMdh==nullptr) {
      // the hierarchy of a model is named after the model, its mesh after the mesh (CoM: HumanS_Hay.mds is KM_STRAW.MDM with
      // HUMANS_HAY.MDH, the hay that a character hides in)
      auto byModel = std::string(name);
      FileExt::assignExt(byModel,"MDH");
      if(const auto* e = Resources::findFile(byModel)) {
        entryMdh = e;
        mdhName  = byModel;
        }
      }

    if(entryMdh!=nullptr) {
      // Find a MDH hirarchy file and separate mesh
      zenkit::ModelHierarchy mdh;
      auto reader = entryMdh->open_read();
      mdh.load(reader.get());

      std::unique_ptr<Skeleton> sk{new Skeleton(mdh,anim,name)};
      std::unique_ptr<ProtoMesh> t;

      if(const auto* entry = Resources::findFile(mesh)) {
        auto reader = entry->open_read();

        zenkit::ModelMesh mdm {};
        mdm.load(reader.get());
        t.reset(new ProtoMesh(mdm,std::move(sk),name));
        }
      else
        t.reset(new ProtoMesh(mdh,std::move(sk),name));

      return t;
      }

    // MDL files contain both the hirarchy and mesh, try to find one as a fallback
    FileExt::exchangeExt(mdhName,"MDH","MDL");
    if(const auto* entryMdl = Resources::findFile(mdhName)) {
      if(entryMdl==nullptr)
        throw std::runtime_error("failed to open resource: " + mdhName);

      zenkit::Model mdm;
      auto reader = entryMdl->open_read();
      mdm.load(reader.get());

      std::unique_ptr<Skeleton> sk{new Skeleton(mdm.hierarchy,anim,name)};
      std::unique_ptr<ProtoMesh> t{new ProtoMesh(mdm,std::move(sk),name)};
      return t;
      }
    }

  if(FileExt::hasExt(name,"MDM") || FileExt::hasExt(name,"ASC")) {
    FileExt::exchangeExt(name,"ASC","MDM");

    if(!hasFile(name))
      return nullptr;

    const auto* entry = Resources::findFile(name);
    if(entry == nullptr)
      return nullptr;

    zenkit::ModelMesh mdm;
    auto reader = entry->open_read();
    mdm.load(reader.get());

    std::unique_ptr<ProtoMesh> t{new ProtoMesh(std::move(mdm),nullptr,name)};
    return t;
    }

  if(FileExt::hasExt(name,"MDL")) {
    if(!hasFile(name))
      return nullptr;

    const auto* entry = Resources::findFile(name);
    if(entry == nullptr)
      throw std::runtime_error("failed to open resource: " + name);
    zenkit::Model mdm;
    auto reader = entry->open_read();
    mdm.load(reader.get());

    std::unique_ptr<Skeleton> sk{new Skeleton(mdm.hierarchy,nullptr,name)};
    std::unique_ptr<ProtoMesh> t{new ProtoMesh(mdm,std::move(sk),name)};
    return t;
    }

  if(FileExt::hasExt(name,"TGA")) {
    Log::e("decals should be loaded by Resources::implDecalMesh instead");
    }

  // The original finds the class of a visual by its extension anywhere in the name (zCVisual::LoadVisual: zSTRING::Search
  // of ".3DS") and the mesh by the name without its extension (zCProgMeshProto: zPATH::GetFilename + ".MRM"), so a typo
  // after the extension still shows the mesh (CoM worlds: "KM_VOB_FLOWERS_08.3DSM", "NW_NATURE_WATERGRASS_02_100P.3DSS",
  // the crates QA304_CHEST_* with "NW_HARBOUR_CRATE_01.3DS ")
  if(!FileExt::hasExt(name,"3DS")) {
    std::string up = name;
    for(auto& c:up)
      c = char(std::toupper(static_cast<unsigned char>(c)));
    const size_t dot = name.rfind('.');
    if(dot!=std::string::npos && dot>0 && up.find(".3DS")!=std::string::npos)
      return implLoadMeshMain(name.substr(0,dot)+".3DS");
    }

  return nullptr;
  }

PfxEmitterMesh* Resources::implLoadEmiterMesh(std::string_view name) {
  // TODO: reuse code from Resources::implLoadMeshMain
  auto cname = std::string(name);
  auto it    = emiMeshCache.find(cname);
  if(it!=emiMeshCache.end())
    return it->second.get();

  auto& ret = emiMeshCache[cname];

  if(FileExt::hasExt(cname,"3DS")) {
    FileExt::exchangeExt(cname,"3DS","MRM");

    const auto* entry = Resources::findFile(cname);
    if (entry == nullptr) return nullptr;
    zenkit::MultiResolutionMesh zmsh;
    auto reader = entry->open_read();
    zmsh.load(reader.get());

    if(zmsh.sub_meshes.empty())
      return nullptr;

    PackedMesh packed(zmsh,PackedMesh::PK_Visual);
    ret = std::unique_ptr<PfxEmitterMesh>(new PfxEmitterMesh(packed));
    return ret.get();
    }

  // The meshes of the items (weapons, ammunition) come here under the name that ProtoMesh keeps: the compiled one (3DS -> MRM, MMS -> MMB)
  if(FileExt::hasExt(cname,"MRM")) {
    const auto* entry = Resources::findFile(cname);
    if(entry == nullptr) return nullptr;
    zenkit::MultiResolutionMesh zmsh;
    auto reader = entry->open_read();
    zmsh.load(reader.get());

    if(zmsh.sub_meshes.empty())
      return nullptr;

    PackedMesh packed(zmsh,PackedMesh::PK_Visual);
    ret = std::unique_ptr<PfxEmitterMesh>(new PfxEmitterMesh(packed));
    return ret.get();
    }

  if(FileExt::hasExt(cname,"MMB")) {
    const auto* entry = Resources::findFile(cname);
    if(entry == nullptr) return nullptr;
    zenkit::MorphMesh zmm;
    auto reader = entry->open_read();
    zmm.load(reader.get());

    if(zmm.mesh.sub_meshes.empty())
      return nullptr;

    PackedMesh packed(zmm.mesh,PackedMesh::PK_VisualMorph);
    ret = std::unique_ptr<PfxEmitterMesh>(new PfxEmitterMesh(packed));
    return ret.get();
    }

  if(FileExt::hasExt(name,"MDM")) {
    if(!hasFile(name))
      return nullptr;

    const auto* entry = Resources::findFile(cname);
    if(entry == nullptr)
      throw std::runtime_error("failed to open resource: " + cname);
    zenkit::ModelMesh mdm;
    auto reader = entry->open_read();
    mdm.load(reader.get());

    ret = std::unique_ptr<PfxEmitterMesh>(new PfxEmitterMesh(std::move(mdm)));
    return ret.get();
    }

  return nullptr;
  }

ProtoMesh* Resources::implDecalMesh(const zenkit::VisualDecal& decal) {
  DecalK key;
  key.mat         = Material(decal);
  key.sX          = decal.dimension.x;
  key.sY          = decal.dimension.y;
  key.decal2Sided = decal.two_sided;

  if(key.mat.tex==nullptr)
    return nullptr;

  auto it = decalMeshCache.find(key);
  if(it!=decalMeshCache.end())
    return it->second.get();

  Resources::Vertex vbo[8] = {
    {{-1.f, -1.f, 0.f},{0,0,-1},{0,1}, 0xFFFFFFFF},
    {{ 1.f, -1.f, 0.f},{0,0,-1},{1,1}, 0xFFFFFFFF},
    {{ 1.f,  1.f, 0.f},{0,0,-1},{1,0}, 0xFFFFFFFF},
    {{-1.f,  1.f, 0.f},{0,0,-1},{0,0}, 0xFFFFFFFF},

    {{-1.f, -1.f, 0.f},{0,0, 1},{0,1}, 0xFFFFFFFF},
    {{ 1.f, -1.f, 0.f},{0,0, 1},{1,1}, 0xFFFFFFFF},
    {{ 1.f,  1.f, 0.f},{0,0, 1},{1,0}, 0xFFFFFFFF},
    {{-1.f,  1.f, 0.f},{0,0, 1},{0,0}, 0xFFFFFFFF},
    };
  for(auto& i:vbo) {
    i.pos[0]*=key.sX;
    i.pos[1]*=key.sY;
    }

  std::vector<Resources::Vertex> cvbo(vbo,vbo+8);
  std::vector<uint32_t>          cibo;
  if(key.decal2Sided)
    cibo = { 0,1,2, 0,2,3, 4,6,5, 4,7,6 }; else
    cibo = { 0,1,2, 0,2,3 };

  std::unique_ptr<ProtoMesh> t{new ProtoMesh(key.mat, std::move(cvbo), std::move(cibo))};

  auto ret = t.get();
  decalMeshCache[key] = std::move(t);
  return ret;
  }

std::unique_ptr<Animation> Resources::implLoadAnimation(std::string name) {
  if(name.size()<4)
    return nullptr;

  const std::string source = name;
  if(Gothic::inst().version().game==2)
    FileExt::exchangeExt(name,"MDS","MSB");

  const auto* entry = Resources::findFile(name);
  if(entry == nullptr && source!=name) {
    // no compiled MSB: the engine of Gothic II compiles the MDS of the mod at the start (Golden Gate 2: CHESTBIG_XARDAS.MDS is in
    // GoldenGate2.mod, its MSB is not), ZenKit reads the source too
    entry = Resources::findFile(source);
    if(entry != nullptr)
      name = source;
    }
  if(entry == nullptr)
    return nullptr;

  if(FileExt::hasExt(name,"MSB") || FileExt::hasExt(name,"MDS")) {
    zenkit::ModelScript mds;
    auto reader = entry->open_read();
    mds.load(reader.get());
    return std::unique_ptr<Animation>{new Animation(mds,name.substr(0,name.size()-4),false)};
    }

  return nullptr;
  }

Dx8::PatternList Resources::implLoadDxMusic(std::string_view name) {
  auto u = Tempest::TextCodec::toUtf16(name);
  return dxMusic->load(u.c_str());
  }

DmSegment* Resources::implLoadMusicSegment(char const* name) {
  DmSegment* sgt = nullptr;
  DmResult rv = DmLoader_getSegment(dmLoader, name, &sgt);
  if(rv != DmResult_SUCCESS) {
    Log::e("Music segment not found: ", name);
    return nullptr;
    }
  return sgt;
  }

Tempest::Sound Resources::implLoadSoundBuffer(std::string_view name) {
  if(name.empty())
    return Tempest::Sound();

  if(!getFileData(name,fBuff))
    return Tempest::Sound();
  if(std::getenv("OPENGOTHIC_TRACE_AUDIO")!=nullptr)
    Log::i("[audio] resource ",name," encodedBytes=",fBuff.size());
  try {
    Tempest::MemReader rd(fBuff.data(),fBuff.size());
    return Tempest::Sound(rd);
    }
  catch(...) {
    auto cname = std::string (name);
    Log::e("unable to load sound \"",cname,"\"");
    return Tempest::Sound();
    }
  }

GthFont &Resources::implLoadFont(std::string_view name, FontType type, const float scale) {
  std::lock_guard<std::recursive_mutex> g(inst->syncFont);

  auto key   = FontK(std::string(name), type, scale);
  auto it    = gothicFnt.find(key);
  if(it!=gothicFnt.end())
    return *(*it).second;

  std::string_view file = name;
  for(size_t i=0; i<name.size();++i) {
    if(name[i]=='.') {
      file = name.substr(0, i);
      break;
      }
    }

  string_frm tex, fnt;
  switch(type) {
    case FontType::Normal:
    case FontType::Disabled:
    case FontType::Yellow:
    case FontType::Red:
      tex = string_frm(file,".tga");
      fnt = string_frm(file,".fnt");
      break;
    case FontType::Hi:
      tex = string_frm(file,"_hi.tga");
      fnt = string_frm(file,"_hi.fnt");
      break;
    }

  auto color = Tempest::Color(1.f);
  switch(type) {
    case FontType::Normal:
    case FontType::Hi:
      color = Tempest::Color(1.f);
      break;
    case FontType::Disabled:
      color = Tempest::Color(1.f,1.f,1.f,0.6f);
      break;
    case FontType::Yellow:
      color = Tempest::Color(1.f,1.f,0.1f,1.f);
      //color = Tempest::Color(0.81f,0.78f,0.01f,1.f);
      break;
    case FontType::Red:
      color = Tempest::Color(1.f,0.f,0.f,1.f);
      break;
    }

  const auto* entry = Resources::findFile(fnt);
  if(entry == nullptr) {
    Log::e("failed to open resource: ", fnt);
    // throw std::runtime_error("failed to open resource: " + std::string{fnt});
    auto ptr   = std::make_unique<GthFont>();
    GthFont* f = ptr.get();
    gothicFnt[key] = std::move(ptr);
    return *f;
    }

  auto ptr   = std::make_unique<GthFont>(*entry->open_read(),tex,color);
  GthFont* f = ptr.get();
  f->setScale(scale);
  gothicFnt[key] = std::move(ptr);
  return *f;
  }

Texture2d Resources::loadTextureUncached(std::string_view name, bool forceMips) {
  return inst->implLoadTextureUncached(name, forceMips);
  }

const Texture2d* Resources::loadTexture(std::string_view name, bool forceMips) {
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  return inst->implLoadTexture(name,forceMips);
  }

const Texture2d* Resources::loadUpscaledTexture(std::string_view name, bool tile, const zenkit::Font* font) {
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  std::string key(name);
  if(font!=nullptr)
    key.insert(0,"font:");
  std::string prefix(name.substr(0,13));
  for(auto& c:prefix)
    c = char(std::toupper(static_cast<unsigned char>(c)));
  const bool logo = prefix=="CREDITS_LOGO_";
  auto it = inst->upscaledTexCache.find(key);
  if(it==inst->upscaledTexCache.end()) {
    std::unique_ptr<Texture2d> texture;
    try {
      Pixmap pixels;
      const auto compiled = std::string(name.substr(0,name.rfind('.')))+"-C.TEX";
      if(const auto* entry = findFile(compiled)) {
        zenkit::Texture source;
        source.load(entry->open_read().get());
        if(std::max(source.width(),source.height())<=(font!=nullptr || logo ? 2048u : 1024u)) {
          pixels = Pixmap(source.width(),source.height(),TextureFormat::RGBA8);
          const auto rgba = source.as_rgba8(0);
          if(rgba.size()==pixels.dataSize())
            std::memcpy(pixels.data(),rgba.data(),rgba.size());
          else
            pixels = Pixmap();
          }
        } else {
        const auto raw = getFileData(name);
        if(!raw.empty()) {
          MemReader reader(raw.data(),raw.size());
          Pixmap original(reader);
          if(std::max(original.w(),original.h())<=1024)
            pixels = Pixmap(original,TextureFormat::RGBA8);
          }
        }
      if(!pixels.isEmpty() && (font!=nullptr || logo)) {
        // the fonts and the logos of the credits of CoM 2.0 are black, only their alpha has the letters: the color comes from the text
        auto*  rgba  = reinterpret_cast<uint8_t*>(pixels.data());
        bool   black = true;
        for(size_t i=0; i+3<pixels.dataSize() && black; i+=4)
          black = rgba[i+3]==0 || (rgba[i]<8 && rgba[i+1]<8 && rgba[i+2]<8);
        if(black)
          for(size_t i=0; i+3<pixels.dataSize(); i+=4)
            rgba[i] = rgba[i+1] = rgba[i+2] = 255;
        }
      if(!pixels.isEmpty() && std::max(pixels.w(),pixels.h())>1024) {
        texture = std::make_unique<Texture2d>(device().texture(pixels,true));
        }
      else if(!pixels.isEmpty()) {
        auto image = font!=nullptr ? FontArtwork::rasterize(pixels,*font,device().properties().tex2d.maxSize)
                                   : TextureQuality::upscaleArtwork(pixels,tile);
        texture = std::make_unique<Texture2d>(device().texture(image,true));
        }
      }
    catch(const std::exception& e) {
      Log::e("Unable to upscale ",name,": ",e.what());
      }
    it = inst->upscaledTexCache.emplace(std::move(key),std::move(texture)).first;
    }
  return it->second ? it->second.get() : loadTexture(name,tile);
  }

const Texture2d* Resources::loadTextureWorld(std::string_view name) {
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  return inst->implLoadTexture(name,true,true);
  }

void Resources::updateTextureQuality(float quality) {
  const auto skip = TextureQuality::mipSkip(quality);
  if(inst->textureMipSkip.load(std::memory_order_relaxed)==skip)
    return;
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  // Called before frame command recording. Preserve Texture2d addresses used
  // by materials and refresh bindless descriptors through the generation.
  inst->dev.waitIdle();
  inst->textureMipSkip = skip;
  for(auto& [name,texture]:inst->worldTexCache) {
    if(texture==nullptr)
      continue;
    auto reduced = inst->implLoadTextureUncached(name,true,skip);
    if(!reduced.isEmpty())
      *texture = std::move(reduced);
    }
  ++inst->textureVersion;
  }

uint64_t Resources::textureGeneration() {
  return inst->textureVersion;
  }

const Texture2d* Resources::loadTexture(Tempest::Color color) {
  if(color==Color())
    return nullptr;
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  auto& cache = inst->pixCache;
  auto it = cache.find(color);
  if(it!=cache.end())
    return it->second.get();

  uint8_t iv[4] = { uint8_t(255.f*color.r()), uint8_t(255.f*color.g()), uint8_t(255.f*color.b()), uint8_t(255.f*color.a()) };
  Pixmap p2(1,1,TextureFormat::RGBA8);
  std::memcpy(p2.data(),iv,4);

  auto t       = std::make_unique<Texture2d>(inst->dev.texture(p2));
  auto ret     = t.get();
  cache[color] = std::move(t);
  return ret;
  }

const Texture2d *Resources::loadTexture(std::string_view name, int32_t iv, int32_t ic) {
  if(name.size()>=128)
    return loadTextureWorld(name);

  char v[16]={};
  char c[16]={};
  char buf1[128]={};
  char buf2[128]={};

  std::snprintf(v,sizeof(v),"V%d",iv);
  std::snprintf(c,sizeof(c),"C%d",ic);
  std::snprintf(buf1,sizeof(buf1),"%.*s",int(name.size()),name.data());

  emplaceTag(buf1,'V');
  std::snprintf(buf2,sizeof(buf2),buf1,v);

  emplaceTag(buf2,'C');
  std::snprintf(buf1,sizeof(buf1),buf2,c);

  return loadTextureWorld(buf1);
  }

std::vector<const Texture2d*> Resources::loadTextureAnim(std::string_view name) {
  std::vector<const Texture2d*> ret;
  if(name.find("_A0")==std::string::npos &&
     name.find("_a0")==std::string::npos)
    return ret;

  for(int id=0; ; ++id) {
    size_t at = 0;
    char   buf[128]={};
    for(size_t i=0;i<name.size();++i) {
      if(i+2<name.size() && name[i]=='_' && (name[i+1]=='A' || name[i+1]=='a') && name[i+2]=='0'){
        at += size_t(std::snprintf(buf+at,sizeof(buf)-at,"_A%d",id));
        i+=2;
        } else {
        buf[at] = name[i];
        if('a'<=buf[at] && buf[at]<='z')
          buf[at] = char(buf[at]+'A'-'a');
        at++;
        }
      if(at>sizeof(buf))
        return ret;
      }
   auto t = loadTextureWorld(buf);
    if(t==nullptr) {
      string_frm buf2(buf,".TGA");
      t = loadTextureWorld(buf2);
      if(t==nullptr)
        return ret;
      }
    ret.push_back(t);
    }
  }

Texture2d Resources::loadTexturePm(const Pixmap &pm) {
  if(pm.isEmpty()) {
    Pixmap p2(1,1,TextureFormat::R8);
    std::memset(p2.data(),0,1);
    return inst->dev.texture(p2);
    }
  return inst->dev.texture(pm);
  }

Material Resources::loadMaterial(const zenkit::Material& src, bool enableAlphaTest) {
  return Material(src,enableAlphaTest);
  }

const ProtoMesh* Resources::loadMesh(std::string_view name) {
  if(name.size()==0)
    return nullptr;
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  return inst->implLoadMesh(name);
  }

const PfxEmitterMesh* Resources::loadEmiterMesh(std::string_view name) {
  if(name.empty())
    return nullptr;
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  return inst->implLoadEmiterMesh(name);
  }

const Skeleton* Resources::loadSkeleton(std::string_view name) {
  auto s = Resources::loadMesh(name);
  if(s==nullptr)
    return nullptr;
  return s->skeleton.get();
  }

const Animation* Resources::loadAnimation(std::string_view name) {
  auto cname = std::string(name);

  std::lock_guard<std::recursive_mutex> g(inst->sync);
  auto& cache = inst->animCache;
  auto it=cache.find(cname);
  if(it!=cache.end())
    return it->second.get();
  auto t       = inst->implLoadAnimation(cname);
  auto ret     = t.get();
  cache[cname] = std::move(t);
  return ret;
  }

Tempest::Sound Resources::loadSoundBuffer(std::string_view name) {
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  return inst->implLoadSoundBuffer(name);
  }

Dx8::PatternList Resources::loadDxMusic(std::string_view name) {
  std::lock_guard guard(inst->musicSync);
  return inst->implLoadDxMusic(name);
  }

DmSegment* Resources::loadMusicSegment(char const* name) {
  std::lock_guard guard(inst->musicSync);
  return inst->implLoadMusicSegment(name);
  }

const ProtoMesh* Resources::decalMesh(const zenkit::VisualDecal& decal) {
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  return inst->implDecalMesh(decal);
  }

const Resources::VobTree* Resources::loadVobBundle(std::string_view name) {
  std::lock_guard<std::recursive_mutex> g(inst->sync);
  return inst->implLoadVobBundle(name);
  }

void Resources::resetRecycled(uint8_t fId) {
  std::lock_guard g(inst->recycledSync);
  inst->recycledId = fId;
  inst->recycled[fId].ssbo.clear();
  inst->recycled[fId].img.clear();
  inst->recycled[fId].att.clear();
  inst->recycled[fId].zb.clear();
  inst->recycled[fId].arr.clear();
  inst->recycled[fId].rtas.clear();
  }

void Resources::recycle(Tempest::DescriptorArray &&arr) {
  if(arr.isEmpty())
    return;
  std::lock_guard g(inst->recycledSync);
  inst->recycled[inst->recycledId].arr.emplace_back(std::move(arr));
  }

void Resources::recycle(Tempest::StorageBuffer&& ssbo) {
  if(ssbo.isEmpty())
    return;
  std::lock_guard g(inst->recycledSync);
  inst->recycled[inst->recycledId].ssbo.emplace_back(std::move(ssbo));
  }

void Resources::recycle(Tempest::StorageImage&& img) {
  if(img.isEmpty())
    return;
  std::lock_guard g(inst->recycledSync);
  inst->recycled[inst->recycledId].img.emplace_back(std::move(img));
  }

void Resources::recycle(Tempest::Attachment&& img) {
  if(img.isEmpty())
    return;
  std::lock_guard g(inst->recycledSync);
  inst->recycled[inst->recycledId].att.emplace_back(std::move(img));
  }

void Resources::recycle(Tempest::ZBuffer&& img) {
  if(img.isEmpty())
    return;
  std::lock_guard g(inst->recycledSync);
  inst->recycled[inst->recycledId].zb.emplace_back(std::move(img));
  }

void Resources::recycle(Tempest::AccelerationStructure&& rtas) {
  if(rtas.isEmpty())
    return;
  std::lock_guard g(inst->recycledSync);
  inst->recycled[inst->recycledId].rtas.emplace_back(std::move(rtas));
  }

const Resources::VobTree* Resources::implLoadVobBundle(std::string_view filename) {
  auto cname = std::string(filename);
  auto i     = zenCache.find(cname);
  if(i!=zenCache.end())
    return i->second.get();

  std::vector<std::shared_ptr<zenkit::VirtualObject>> bundle;
  try {
    const auto* entry = Resources::findFile(cname);
    if(entry == nullptr)
      throw std::runtime_error("failed to open resource: " + cname);

    zenkit::World wrld;

    auto reader = entry->open_read();
    wrld.load(reader.get(), Gothic::inst().version().game==1 ? zenkit::GameVersion::GOTHIC_1
                                                             : zenkit::GameVersion::GOTHIC_2);

    bundle = std::move(wrld.world_vobs);
    }
  catch(...) {
    Log::e("unable to load Zen-file: \"",cname,"\"");
    }

  auto ret = zenCache.insert(std::make_pair(filename,std::make_unique<VobTree>(std::move(bundle))));
  return ret.first->second.get();
  }

const AttachBinder *Resources::bindMesh(const ProtoMesh &anim, const Skeleton &s) {
  std::lock_guard<std::recursive_mutex> g(inst->sync);

  if(anim.submeshId.size()==0){
    static AttachBinder empty;
    return &empty;
    }
  BindK k = BindK(&s,&anim);

  auto it = inst->bindCache.find(k);
  if(it!=inst->bindCache.end())
    return it->second.get();

  std::unique_ptr<AttachBinder> ret(new AttachBinder(s,anim));
  auto p = ret.get();
  inst->bindCache[k] = std::move(ret);
  return p;
  }

Tempest::VertexBuffer<Resources::Vertex> Resources::sphere(int passCount, float R){
  std::vector<Resources::Vertex> r;
  r.reserve( size_t(4*pow(3, passCount+1)) );

  static const double pi = 3.141592654;

  Resources::Vertex v1 = {
    {1, 0, -0.5},
    {0,0,0},{0,0},0
    };
  Resources::Vertex v2 = {
    {float(cos(2*pi/3)), float(sin(2*pi/3)), -0.5},
    {0,0,0},{0,0},0
    };
  Resources::Vertex v3 = {
    {float(cos(2*pi/3)), -float(sin(2*pi/3)), -0.5},
    {0,0,0},{0,0},0
    };

  Resources::Vertex v4 = {
    {0, 0, 0.5},
    {0,0,0},{0,0},0
    };

  r.push_back(v1);
  r.push_back(v3);
  r.push_back(v2);

  r.push_back(v1);
  r.push_back(v2);
  r.push_back(v4);

  r.push_back(v2);
  r.push_back(v3);
  r.push_back(v4);

  r.push_back(v1);
  r.push_back(v4);
  r.push_back(v3);

  for(size_t i=0; i<r.size(); ++i){
    Resources::Vertex& v = r[i];
    float l = std::sqrt(v.pos[0]*v.pos[0] + v.pos[1]*v.pos[1] + v.pos[2]*v.pos[2]);

    v.pos[0] /= l;
    v.pos[1] /= l;
    v.pos[2] /= l;
    }

  for(int c=0; c<passCount; ++c){
    size_t maxI = r.size();
    for( size_t i=0; i<maxI; i+=3 ){
      Resources::Vertex x = {
        {
          0.5f*(r[i].pos[0]+r[i+1].pos[0]),
          0.5f*(r[i].pos[1]+r[i+1].pos[1]),
          0.5f*(r[i].pos[2]+r[i+1].pos[2])
        },
        {0,0,0},{0,0},0
      };
      Resources::Vertex y = {
        {
          0.5f*(r[i+2].pos[0]+r[i+1].pos[0]),
          0.5f*(r[i+2].pos[1]+r[i+1].pos[1]),
          0.5f*(r[i+2].pos[2]+r[i+1].pos[2])
        },
        {0,0,0},{0,0},0
      };
      Resources::Vertex z = {
        {
          0.5f*(r[i].pos[0]+r[i+2].pos[0]),
          0.5f*(r[i].pos[1]+r[i+2].pos[1]),
          0.5f*(r[i].pos[2]+r[i+2].pos[2])
        },
        {0,0,0},{0,0},0
      };

      r.push_back( r[i] );
      r.push_back( x );
      r.push_back( z );

      r.push_back( x );
      r.push_back( r[i+1] );
      r.push_back( y );

      r.push_back( y );
      r.push_back( r[i+2] );
      r.push_back( z );

      r[i]   = x;
      r[i+1] = y;
      r[i+2] = z;
      }

    for(size_t i=0; i<r.size(); ++i){
      Resources::Vertex & v = r[i];
      float l = std::sqrt(v.pos[0]*v.pos[0] + v.pos[1]*v.pos[1] + v.pos[2]*v.pos[2]);

      v.pos[0] /= l;
      v.pos[1] /= l;
      v.pos[2] /= l;
      }
    }

  for(size_t i=0; i<r.size(); ++i){
    Resources::Vertex & v = r[i];
    v.norm[0] = v.pos[0];
    v.norm[1] = v.pos[1];
    v.norm[2] = v.pos[2];

    v.pos[0] *= R;
    v.pos[1] *= R;
    v.pos[2] *= R;
    }

  return dev.vbo(r);
  }
