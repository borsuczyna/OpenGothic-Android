#include "gamemusic.h"
#include "gothic.h"

#include <Tempest/Sound>
#include <Tempest/Log>

#include "game/definitions/musicdefinitions.h"
#include "dmusic/mixer.h"
#include "resources.h"
#include "dmusic.h"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#ifdef OPENGOTHIC_RECORDED_MUSIC
#define OV_EXCLUDE_STATIC_CALLBACKS
#include <minivorbis/minivorbis.h>
#endif

using namespace Tempest;

static constexpr uint16_t SAMPLE_RATE = 44100;

struct GameMusic::RecordedMusic : Tempest::SoundProducer {
#ifdef OPENGOTHIC_RECORDED_MUSIC
  struct Source {
    std::shared_ptr<std::vector<uint8_t>> data = std::make_shared<std::vector<uint8_t>>();
    size_t offset = 0;
    OggVorbis_File file = {};
    bool opened = false;
    int rate = 0, channels = 0;
    ~Source() { if(opened) ov_clear(&file); }
    explicit Source(const std::string& path) {
      // Resolve the KM directory explicitly: basename-only searches can pick
      // a similarly named ambient sound from a different VDF directory.
      auto* entry = Resources::vdfsIndex().resolve(path);
      if(entry==nullptr)
        throw std::runtime_error("Music file not found: "+path);
      auto input = entry->open_read();
      if(input==nullptr)
        throw std::runtime_error("Cannot read OGG music: "+path);
      input->seek(0,zenkit::Whence::END);
      auto& bytes = *data;
      bytes.resize(input->tell());
      input->seek(0,zenkit::Whence::BEG);
      if(input->read(bytes.data(),bytes.size())!=bytes.size())
        throw std::runtime_error("Incomplete OGG music: "+path);
      open(path);
      uint32_t fingerprint = 2166136261u;
      for(const auto byte:bytes)
        fingerprint = (fingerprint^byte)*16777619u;
      Log::i("CoM music data: ",path," bytes=",bytes.size()," fnv1a32=",fingerprint,
             " rate=",rate," channels=",channels);
      }
    /// the second copy of the same track: the loop plays its start over the end of the first one
    Source(const Source& other, const std::string& path) : data(other.data) {
      open(path);
      }

    void open(const std::string& path) {
      ov_callbacks cb = {};
      cb.read_func = [](void* dst, size_t size, size_t n, void* p) -> size_t {
        auto& s = *static_cast<Source*>(p);
        if(size==0) return 0;
        const size_t count = std::min(n,(s.data->size()-s.offset)/size);
        std::memcpy(dst,s.data->data()+s.offset,count*size);
        s.offset += count*size;
        return count;
        };
      cb.seek_func = [](void* p, ogg_int64_t offset, int mode) -> int {
        auto& s = *static_cast<Source*>(p);
        const int64_t base = mode==SEEK_SET ? 0 : mode==SEEK_CUR ? int64_t(s.offset) : mode==SEEK_END ? int64_t(s.data->size()) : -1;
        if(base<0 || offset < -base || offset>int64_t(s.data->size())-base) return -1;
        s.offset = size_t(base+offset);
        return 0;
        };
      cb.tell_func = [](void* p) -> long { return long(static_cast<Source*>(p)->offset); };
      if(ov_open_callbacks(this,&file,nullptr,0,cb)!=0)
        throw std::runtime_error("Invalid OGG music: "+path);
      opened = true;
      const auto* info = ov_info(&file,-1);
      if(info==nullptr) {
        ov_clear(&file);
        opened = false;
        throw std::runtime_error("Missing OGG music header: "+path);
        }
      rate = int(info->rate);
      channels = info->channels;
      if(rate<=0 || rate>65535 || (channels!=1 && channels!=2)) {
        ov_clear(&file);
        opened = false;
        throw std::runtime_error("Unsupported OGG music format: "+path);
        }
      }
    };
  /// One copy of the track with its volume
  struct Voice {
    std::unique_ptr<Source> source;
    float    gain   = 0.f, target = 1.f;
    uint64_t ramp   = 0;       // frames of the volume change that are left
    bool     active = false;

    void fade(float to, int ms) {
      target = to;
      ramp   = uint64_t(std::max(ms,0))*uint64_t(source->rate)/1000;
      if(ramp==0)
        gain = to;
      }
    };
  Voice    voice[2];
  int      current     = 0;
  int64_t  loopFrame   = -1;    // the next copy starts here (-1: a simple loop)
  double   loopStart   = 0;     // seconds
  int      loopFadeOut = 0, loopFadeIn = 0;
  bool     outgoing    = false; // another track plays already
  std::atomic<int32_t> fadeOut{-1};

  RecordedMusic(std::unique_ptr<Source> input, const std::string& path, const MusicDefinitions::RecordedTrack& track, int startMs)
    : SoundProducer(uint16_t(input->rate),2) {
    auto&         v     = voice[0];
    const int64_t total = ov_pcm_total(&input->file,-1);
    const int64_t shift = int64_t(track.loopOffset)*input->rate/1000;
    v.source = std::move(input);
    v.active = true;
    v.fade(1.f,track.fadeIn);
    if(shift>0 && shift<total) {
      voice[1].source = std::make_unique<Source>(*v.source,path);
      loopFrame       = total-shift;
      loopStart       = double(track.loopStart)/1000.0;
      loopFadeOut     = track.loopFadeOut;
      loopFadeIn      = track.loopFadeIn;
      if(loopStart*double(v.source->rate)>=double(loopFrame))
        loopStart = 0;
      }
    if(startMs>0 && double(startMs)/1000.0<ov_time_total(&v.source->file,-1))
      ov_time_seek(&v.source->file,double(startMs)/1000.0);
    }

  /// adds the copy to the mix
  void mix(Voice& v, float* out, size_t frames, bool loop) {
    size_t done   = 0;
    bool   sought = false;
    while(done<frames && v.active) {
      int16_t buffer[2048];
      const size_t wanted = std::min(frames-done,size_t(1024));
      int section = 0;
      const long bytes = ov_read(&v.source->file,reinterpret_cast<char*>(buffer),int(wanted*size_t(v.source->channels)*2),0,2,1,&section);
      const size_t count = bytes>0 ? size_t(bytes)/(size_t(v.source->channels)*2) : 0;
      if(count==0) {
        if(!loop || bytes<0 || sought || ov_pcm_seek(&v.source->file,0)!=0) {
          v.active = false;
          return;
          }
        sought = true;
        continue;
        }
      sought = false;
      for(size_t i=0; i<count; ++i) {
        if(v.ramp>0) {
          v.gain += (v.target-v.gain)/float(v.ramp);
          --v.ramp;
          }
        const size_t at = i*size_t(v.source->channels);
        out[(done+i)*2]   += float(buffer[at])*v.gain;
        out[(done+i)*2+1] += float(buffer[at+(v.source->channels==2 ? 1 : 0)])*v.gain;
        }
      if(v.ramp==0 && v.target==0.f)
        v.active = false;
      done += count;
      }
    }

  void renderSound(int16_t* out, size_t frames) override {
    if(const int ms = fadeOut.exchange(-1); ms>=0) {
      outgoing = true;
      for(auto& v:voice)
        if(v.source!=nullptr)
          v.fade(0.f,ms);
      }
    float  sum[2048];
    size_t done = 0;
    while(done<frames) {
      size_t count = std::min(frames-done,size_t(1024));
      auto&  cur   = voice[current];
      if(loopFrame>=0 && !outgoing && cur.active) {
        const int64_t at = ov_pcm_tell(&cur.source->file);
        if(at>=loopFrame) {
          auto& next = voice[1-current];
          if(ov_time_seek(&next.source->file,loopStart)==0) {
            next.gain   = 0.f;
            next.active = true;
            next.fade(1.f,loopFadeIn);
            if(loopFadeOut>0)
              cur.fade(0.f,loopFadeOut);
            current = 1-current;
            } else {
            loopFrame = -1;
            }
          } else {
          count = size_t(std::min<int64_t>(int64_t(count),loopFrame-at));
          }
        }
      std::fill(sum,sum+count*2,0.f);
      for(auto& v:voice)
        if(v.active)
          mix(v,sum,count,loopFrame<0);
      for(size_t i=0; i<count*2; ++i)
        out[done*2+i] = int16_t(std::clamp(sum[i],-32768.f,32767.f));
      done += count;
      }
    }
#else
  RecordedMusic() : SoundProducer(SAMPLE_RATE,2) {}
  void renderSound(int16_t* out, size_t frames) override { std::fill(out,out+frames*2,int16_t(0)); }
#endif
  };

struct GameMusic::MusicProvider : Tempest::SoundProducer {
  using Tempest::SoundProducer::SoundProducer;

  public:
    virtual void stopTheme() {
      std::lock_guard<std::recursive_mutex> guard(pendingSync);
      pendingMusic.reset();
      }

    void setEnabled(bool b) {
      if(enable == b)
        return;

      std::lock_guard<std::recursive_mutex> guard(pendingSync);
      if(b) {
        hasPending = true;
        reloadTheme = true;
        enable.store(true);
        } else {
        enable.store(false);
        stopTheme();
        }
      }

    bool isEnabled() const {
      return enable.load();
      }

    void playTheme(const zenkit::IMusicTheme &theme, GameMusic::Tags tags) {
      std::lock_guard<std::recursive_mutex> guard(pendingSync);
      reloadTheme  = !pendingMusic || pendingMusic->file != theme.file;
      pendingMusic = theme;
      pendingTags  = tags;
      hasPending   = true;
      }

  protected:
    bool updateTheme(zenkit::IMusicTheme& theme, Tags& tags) {
      bool reloadTheme = false;

      std::lock_guard<std::recursive_mutex> guard(pendingSync);
      if(hasPending && pendingMusic && enable.load()) {
        hasPending  = false;
        reloadTheme = this->reloadTheme;
        theme       = this->pendingMusic.value();
        tags        = this->pendingTags;
        }

      this->reloadTheme = false;
      return reloadTheme;
      }

    static zenkit::MusicTransitionEffect computeTransitionEffect(Tags nextTags, Tags currTags, zenkit::MusicTransitionEffect transtype) {
      const int cur  = currTags & (Tags::Std | Tags::Fgt | Tags::Thr);
      const int next = nextTags & (Tags::Std | Tags::Fgt | Tags::Thr);

      //zenkit::MusicTransitionEffect embellishment = transtype;
      zenkit::MusicTransitionEffect embellishment = zenkit::MusicTransitionEffect::NONE;
      if(next == Tags::Std) {
        if(cur != Tags::Std)
          embellishment = zenkit::MusicTransitionEffect::BREAK;
        }
      else if(next == Tags::Fgt) {
        if(cur == Tags::Thr)
          embellishment = zenkit::MusicTransitionEffect::FILL;
        }
      else if(next == Tags::Thr) {
        if(cur == Tags::Fgt)
          embellishment = zenkit::MusicTransitionEffect::NONE;
        }

      return embellishment;
      }

  private:
    std::atomic_bool     enable{true};

    std::recursive_mutex pendingSync;
    bool                 hasPending  = false;
    bool                 reloadTheme = false;
    Tags                 pendingTags = Tags::Day;
    std::optional<zenkit::IMusicTheme> pendingMusic;

  protected:
    Tags                 currentTags = Tags::Day;
  };

struct GameMusic::OpenGothicMusicProvider : GameMusic::MusicProvider {
  using GameMusic::MusicProvider::MusicProvider;

  void renderSound(int16_t *out, size_t n) override {
    if(!isEnabled()) {
      std::memset(out, 0, n * sizeof(out[0]) * 2);
      return;
      }
    updateTheme();
    mix.mix(out, n);
    }

  void updateTheme() {
    zenkit::IMusicTheme theme;
    Tags                tags;
    if(!GameMusic::MusicProvider::updateTheme(theme, tags))
      return;

    if(theme.file.empty()) {
      stopTheme();
      return;
      }

    try {
      if(/*reloadTheme*/true) {
        Dx8::PatternList p = Resources::loadDxMusic(theme.file);

        Dx8::Music m;
        m.addPattern(p);
        m.setVolume(theme.vol);

        auto effect = computeTransitionEffect(tags, currentTags, theme.transtype);
        Dx8::DMUS_EMBELLISHT_TYPES em = computeEmbellishment(effect);
        mix.setMusic(m, em);
        currentTags = tags;
        }
      }
    catch (std::runtime_error &) {
      Log::e("unable to load sound: \"", theme.file, "\"");
      stopTheme();
      }
    catch (std::bad_alloc &) {
      Log::e("out of memory for sound: \"", theme.file, "\"");
      stopTheme();
      }
    }

  void stopTheme() override {
    GameMusic::MusicProvider::stopTheme();
    }

  static Dx8::DMUS_EMBELLISHT_TYPES computeEmbellishment(zenkit::MusicTransitionEffect ef) {
    switch (ef) {
      case zenkit::MusicTransitionEffect::UNKNOWN:
      case zenkit::MusicTransitionEffect::NONE:
        return Dx8::DMUS_EMBELLISHT_NORMAL;
      case zenkit::MusicTransitionEffect::GROOVE:
        return Dx8::DMUS_EMBELLISHT_NORMAL;
      case zenkit::MusicTransitionEffect::FILL:
        return Dx8::DMUS_EMBELLISHT_FILL;
      case zenkit::MusicTransitionEffect::BREAK:
        return Dx8::DMUS_EMBELLISHT_BREAK;
      case zenkit::MusicTransitionEffect::INTRO:
        return Dx8::DMUS_EMBELLISHT_INTRO;
      case zenkit::MusicTransitionEffect::END:
      case zenkit::MusicTransitionEffect::END_AND_INTO:
        return Dx8::DMUS_EMBELLISHT_END;
      }
    return Dx8::DMUS_EMBELLISHT_NORMAL;
    }

  private:
    Dx8::Mixer mix;
  };

static std::pair<DmTiming, DmEmbellishmentType> computeEmbellishmentAndTiming(const zenkit::MusicTransitionEffect effect, const zenkit::MusicTransitionType type) {
  DmEmbellishmentType embellishment = DmEmbellishment_NONE;
  switch (effect) {
    case zenkit::MusicTransitionEffect::UNKNOWN:
    case zenkit::MusicTransitionEffect::NONE:
      embellishment = DmEmbellishment_NONE;
      break;
    case zenkit::MusicTransitionEffect::GROOVE:
      embellishment = DmEmbellishment_GROOVE;
      break;
    case zenkit::MusicTransitionEffect::FILL:
      embellishment = DmEmbellishment_FILL;
      break;
    case zenkit::MusicTransitionEffect::BREAK:
      embellishment = DmEmbellishment_BREAK;
      break;
    case zenkit::MusicTransitionEffect::INTRO:
      embellishment = DmEmbellishment_INTRO;
      break;
    case zenkit::MusicTransitionEffect::END:
      embellishment = DmEmbellishment_END;
      break;
    case zenkit::MusicTransitionEffect::END_AND_INTO:
      embellishment = DmEmbellishment_END_AND_INTRO;
      break;
    }

  DmTiming timing = DmTiming_MEASURE;
  switch (type) {
    case zenkit::MusicTransitionType::UNKNOWN:
    case zenkit::MusicTransitionType::MEASURE:
      timing = DmTiming_MEASURE;
      break;
    case zenkit::MusicTransitionType::IMMEDIATE:
      timing = DmTiming_INSTANT;
      break;
    case zenkit::MusicTransitionType::BEAT:
      timing = DmTiming_BEAT;
      break;
    }

  return std::make_pair(timing, embellishment);
  }

struct GameMusic::GothicKitMusicProvider : GameMusic::MusicProvider {
  GothicKitMusicProvider(uint16_t rate, uint16_t channels) : GameMusic::MusicProvider(rate, channels) {
    /*
    Dm_setRandomNumberGenerator([](void*) -> uint32_t {
      return 0;
      }, nullptr);
    */

    DmResult rv = DmPerformance_create(&performance, rate);
    if(rv != DmResult_SUCCESS) {
      Log::e("Unable to create DmPerformance object. Out of memory?");
      }
    }

  ~GothicKitMusicProvider() override {
    DmPerformance_release(performance);
    }

  void renderSound(int16_t *out, size_t n) override {
    if(!isEnabled()) {
      std::memset(out, 0, n * sizeof(out[0]) * 2);
      return;
      }
    updateTheme();
    DmPerformance_renderPcm(performance, out, n * 2, DmRenderOptions(DmRender_SHORT | DmRender_STEREO));
    }

  void updateTheme() {
    zenkit::IMusicTheme theme;
    Tags                tags;
    if(!GameMusic::MusicProvider::updateTheme(theme, tags))
      return;

    if(theme.file.empty()) {
      stopTheme();
      return;
      }

    auto effect = computeTransitionEffect(tags, currentTags, theme.transtype);
    auto [timing, embellishment] = computeEmbellishmentAndTiming(effect, theme.transsubtype);

    DmSegment* sgt = Resources::loadMusicSegment(theme.file.c_str());
    DmResult rv = DmPerformance_playTransition(performance, sgt, embellishment, timing);
    if(rv != DmResult_SUCCESS) {
      Log::e("Failed to play theme: ", theme.file);
      stopTheme();
      }

    DmPerformance_setVolume(performance, theme.vol);
    DmSegment_release(sgt);
    currentTags = tags;
    }

  void stopTheme() override {
    GameMusic::MusicProvider::stopTheme();
    DmPerformance_playTransition(performance, nullptr, DmEmbellishment_NONE, DmTiming_INSTANT);
    }

  DmEmbellishmentType computeEmbellishment(Tags nextTags, Tags currTags, zenkit::MusicTransitionEffect transtype) const {
    const int cur  = currTags & (Tags::Std | Tags::Fgt | Tags::Thr);
    const int next = nextTags & (Tags::Std | Tags::Fgt | Tags::Thr);

    DmEmbellishmentType embellishment = DmEmbellishment_NONE;
    switch (transtype) {
      case zenkit::MusicTransitionEffect::UNKNOWN:
      case zenkit::MusicTransitionEffect::NONE:
        embellishment = DmEmbellishment_NONE;
        break;
      case zenkit::MusicTransitionEffect::GROOVE:
        embellishment = DmEmbellishment_GROOVE;
        break;
      case zenkit::MusicTransitionEffect::FILL:
        embellishment = DmEmbellishment_FILL;
        break;
      case zenkit::MusicTransitionEffect::BREAK:
        embellishment = DmEmbellishment_BREAK;
        break;
      case zenkit::MusicTransitionEffect::INTRO:
        embellishment = DmEmbellishment_INTRO;
        break;
      case zenkit::MusicTransitionEffect::END:
        embellishment = DmEmbellishment_END;
        break;
      case zenkit::MusicTransitionEffect::END_AND_INTO:
        embellishment = DmEmbellishment_END_AND_INTRO;
        break;
      }

    if(next == Tags::Std) {
      if(cur != Tags::Std)
        embellishment = DmEmbellishmentType::DmEmbellishment_BREAK;
      }
    else if(next == Tags::Fgt) {
      if(cur == Tags::Thr)
        embellishment = DmEmbellishmentType::DmEmbellishment_FILL;
      }
    else if(next == Tags::Thr) {
      if(cur == Tags::Fgt)
        embellishment = DmEmbellishmentType::DmEmbellishment_NONE;
      }

    return embellishment;
    }

  private:
    DmPerformance *performance = nullptr;
  };

static constexpr int PROVIDER_UNINITIALIZED = -1;
static constexpr int PROVIDER_OPENGOTHIC = 0;
// static constexpr int PROVIDER_GOTHICKIT = 1;

GameMusic *GameMusic::instance = nullptr;

GameMusic::GameMusic() {
  instance = this;
  provider = PROVIDER_UNINITIALIZED;

  Gothic::inst().onSettingsChanged.bind(this, &GameMusic::setupSettings);
  setupSettings();
  }

GameMusic::~GameMusic() {
  outgoingSound = SoundEffect();
  recordedSound = SoundEffect();
  sound = SoundEffect();
  instance = nullptr;
  Gothic::inst().onSettingsChanged.ubind(this, &GameMusic::setupSettings);
  }

GameMusic &GameMusic::inst() {
  return *instance;
  }

GameMusic::Tags GameMusic::mkTags(GameMusic::Tags daytime, GameMusic::Tags mode) {
  return Tags(daytime | mode);
  }

void GameMusic::setEnabled(bool e) {
  const bool wasEnabled = enabled;
  enabled = e;
  const bool hasMusic = zoneMusicActive || overrideTheme.has_value();
  impl->setEnabled(e && recordedImpl==nullptr && hasMusic);
  // Stop the OpenAL source as well as the legacy provider. Its streaming
  // buffer may still contain samples prepared before the provider was disabled.
  if(!e || recordedImpl!=nullptr || !hasMusic)
    sound.pause();
  else if(!wasEnabled)
    sound.play();
  if(recordedImpl!=nullptr) {
    if(!e)
      recordedSound.pause();
    else if(!wasEnabled)
      recordedSound.play();
    }
  if(!e)
    outgoingSound.pause();
  }

bool GameMusic::isEnabled() const {
  return enabled;
  }

void GameMusic::setMusic(GameMusic::Music m) {
  const char *clsTheme = "";
  switch (m) {
    case GameMusic::SysLoading:
      clsTheme = "SYS_Loading";
      break;
    }
  if(auto theme = Gothic::musicDef()[clsTheme])
    setMusic(*theme, GameMusic::mkTags(GameMusic::Std, GameMusic::Day));
  }

void GameMusic::setMusic(const zenkit::IMusicTheme &theme, Tags tags) {
  zoneMusicActive = true;
  currentMusic.theme = theme;
  currentMusic.tags  = tags;
  playCurrent();
  }

void GameMusic::clearZoneMusic() {
  zoneMusicActive = false;
  playCurrent();
  }

void GameMusic::overrideTrack(uint32_t instance) {
  if(const auto* track = Gothic::musicDef().recordedTrack(instance)) {
    overrideTheme = track->theme;
    playCurrent();
    }
  else
    Log::e("CoM music: unknown track instance ",instance);
  }

void GameMusic::clearTrackOverride() {
  overrideTheme.reset();
  playCurrent();
  }

void GameMusic::playCurrent() {
  if(!zoneMusicActive && !overrideTheme) {
    recordedSound = SoundEffect();
    outgoingSound = SoundEffect();
    recordedImpl = nullptr;
    recordedFile.clear();
    impl->setEnabled(false);
    sound.pause();
    return;
    }
  const auto& theme = overrideTheme ? *overrideTheme : currentMusic.theme;
  const auto* track = Gothic::musicDef().recordedTrack(theme.file);
  if(track!=nullptr) {
#ifdef OPENGOTHIC_RECORDED_MUSIC
    if(recordedFile==theme.file)
      return;
    try {
      auto input = std::make_unique<RecordedMusic::Source>(theme.file);
      // a track of a tavern or of a fight goes on from one of the places that its author has chosen
      int start = 0;
      if(recordedStartNext && !track->startingPositions.empty())
        start = track->startingPositions[size_t(std::rand())%track->startingPositions.size()];
      auto producer = std::make_unique<RecordedMusic>(std::move(input),theme.file,*track,start);
      auto* implementation = producer.get();
      auto next = device.load(std::move(producer));
      outgoingSound = SoundEffect();
      if(recordedImpl!=nullptr) {
        recordedImpl->fadeOut.store(recordedFadeOut);
        outgoingSound = std::move(recordedSound);
        }
      recordedSound = std::move(next);
      recordedImpl = implementation;
      recordedFile = theme.file;
      recordedFadeOut = track->fadeOut;
      recordedStartNext = track->startNext==1;
      recordedSound.setVolume(Gothic::settingsGetF("SOUND","musicVolume"));
      impl->setEnabled(false);
      sound.pause();
      if(enabled)
        recordedSound.play();
      Log::i("CoM music: playing ",theme.file);
      }
    catch(const std::exception& e) {
      Log::e("CoM music: ",e.what());
      }
#else
    Log::e("CoM OGG music requires audio/Vorbis support");
#endif
    return;
    }
  recordedSound = SoundEffect();
  outgoingSound = SoundEffect();
  recordedImpl = nullptr;
  recordedFile.clear();
  impl->playTheme(theme,currentMusic.tags);
  impl->setEnabled(enabled);
  if(enabled)
    sound.play();
  else
    sound.pause();
  }

void GameMusic::stopMusic() {
  setEnabled(false);
  }

void GameMusic::setupSettings() {
  const int   musicEnabled  = Gothic::settingsGetI("SOUND",    "musicEnabled");
  const float musicVolume   = Gothic::settingsGetF("SOUND",    "musicVolume");
  const int   providerIndex = Gothic::settingsGetI("INTERNAL", "soundProviderIndex");

  if(providerIndex != provider || musicEnabled!=isEnabled()) {
    Log::i("Switching music provider to ", providerIndex == PROVIDER_OPENGOTHIC ? "'OpenGothic'" : "'GothicKit'");
    sound = SoundEffect();

    std::unique_ptr<MusicProvider> p;
    if(providerIndex == PROVIDER_OPENGOTHIC) {
      p = std::make_unique<OpenGothicMusicProvider>(SAMPLE_RATE, 2);
      } else {
      p = std::make_unique<GothicKitMusicProvider>(SAMPLE_RATE, 2);
      }

    provider = providerIndex;
    impl = p.get();
    if(recordedImpl==nullptr)
      impl->playTheme(currentMusic.theme, currentMusic.tags);
    else
      impl->setEnabled(false);

    sound = device.load(std::move(p));
    if(recordedImpl==nullptr)
      sound.play();
    }

  setEnabled(musicEnabled != 0);
  sound.setVolume(musicVolume);
  recordedSound.setVolume(musicVolume);
  outgoingSound.setVolume(musicVolume);
  }
