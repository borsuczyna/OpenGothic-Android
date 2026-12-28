#include "videowidget.h"
#include "ui/cursorshape.h"

#include <Tempest/Painter>
#include <Tempest/TextCodec>
#include <Tempest/Log>
#include <Tempest/Application>
#include <Tempest/Platform>
#include <Tempest/Fence>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdio>

#include "bink/video.h"
#include "graphics/shaders.h"
#include "gamemusic.h"
#include "gothic.h"
#include "utils/gthfont.h"
#include "utils/string_frm.h"
#include "world/world.h"

using namespace Tempest;

struct VideoWidget::Input : Bink::Video::Input {
  Input(zenkit::Read& fin):fin(fin) {}

  void read(void *dest, size_t count) override {
    if(fin.read(dest,count)!=count)
      throw std::runtime_error("i/o error");
    at += count;
    }
  void skip(size_t count) override {
    fin.seek(ptrdiff_t(count), zenkit::Whence::CUR);
    at += count;
    }
  void seek(size_t pos) override {
    fin.seek(ptrdiff_t(pos), zenkit::Whence::BEG);
    at = pos;
    }

  zenkit::Read&   fin;
  size_t          at = 0;
  };

struct VideoWidget::Sound : Tempest::SoundProducer {
  Sound(SoundContext& c, uint16_t sampleRate, bool isMono)
    :Tempest::SoundProducer(sampleRate, isMono ? 1 : 2), ctx(c), channels(isMono ? 1 : 2) {
    }
  void renderSound(int16_t *out, size_t n) override;

  SoundContext& ctx;
  size_t        channels = 2;
  };

struct VideoWidget::SoundContext {
  SoundContext(Context& ctx, SoundDevice& dev, uint16_t sampleRate, bool isMono):
    ctx(ctx), sampleRate(sampleRate), numChannels(isMono ? 1 : 2) {
    snd = dev.load(std::unique_ptr<VideoWidget::Sound>(new VideoWidget::Sound(*this,sampleRate,isMono)));
    }

  ~SoundContext() {
    snd = SoundEffect();
    }

  void play() {
    snd.play();
    }

  uint64_t tickCount() const {
    auto smp = processedSamples;
    return uint64_t(smp*1000)/uint64_t(std::max(sampleRate * numChannels, 1));
    }

  void pushSamples(const std::vector<float>& s) {
    std::lock_guard<std::mutex> guard(syncSamples);
    size_t sz = samples.size();
    samples.resize(sz+s.size());
    std::memcpy(samples.data()+sz, s.data(), s.size()*sizeof(s[0]));
    }

  Context&             ctx;
  Tempest::SoundEffect snd;
  std::mutex           syncSamples;
  std::vector<float>   samples;

  uint64_t             processedSamples = 0;
  uint16_t             sampleRate = 0;
  uint16_t             numChannels = 0;
  };

void VideoWidget::Sound::renderSound(int16_t *out, size_t n) {
  n = n*channels; // stereo

  std::lock_guard<std::mutex> guard(ctx.syncSamples);
  auto& s = ctx.samples;
  if(s.size()<n)
    return;
  for(size_t i=0; i<n; ++i) {
    float v = s[i];
    out[i] = (v < -1.00004566f ? int16_t(-32768) : (v > 1.00001514f ? int16_t(32767) : int16_t(v * 32767.5f)));
    }
  ctx.samples.erase(ctx.samples.begin(),ctx.samples.begin()+int(n));
  ctx.processedSamples += n;
  }

struct VideoWidget::Context {
  Context(std::unique_ptr<zenkit::Read>&& f) : fin(std::move(f)), input(*fin), vid(&input) {
    sndCtx.resize(vid.audioCount());
    for(size_t i=0; i<sndCtx.size(); ++i) {
      auto& aud = vid.audio(uint8_t(i));
      sndCtx[i].reset(new SoundContext(*this,sndDev,aud.sampleRate,aud.isMono));
      }

    const float volume = Gothic::settingsSoundVolume();
    sndDev.setGlobalVolume(volume);
    for(size_t i=0; i<vid.audioCount(); ++i)
      sndCtx[i]->play();

    for(size_t i=0; i<Resources::MaxFramesInFlight; ++i) {
      cmd[i] = Resources::device().commandBuffer();
      }

    frameTime = Application::tickCount();
    }

  ~Context() {
    for(auto& i:sync)
      i.wait();
    }

  void advance(Tempest::Device& device, uint8_t fId) {
    auto& f = vid.nextFrame();
    yuvToRgba(f, device, fId);
    for(size_t i=0; i<vid.audioCount(); ++i)
      sndCtx[i]->pushSamples(f.audio(uint8_t(i)).samples);

    const uint64_t destTick = (1000*vid.fps().den*vid.currentFrame())/vid.fps().num;
    const uint64_t tickVis  = Application::tickCount() - frameTime;
    const uint64_t tickSnd  = tickSound();
    const uint64_t tick     = std::min(tickVis, tickSnd);

    if(destTick > tick) {
      Application::sleep(uint32_t(destTick-tick));
      return;
      }
    }

  uint64_t tickSound() const {
    uint64_t tickSnd = uint64_t(-1);
    // return tickSnd;

    for(size_t i=0; i<vid.audioCount(); ++i)
      tickSnd = std::min(tickSnd, sndCtx[i]->tickCount());
    return tickSnd;
    }

  void yuvToRgba(const Bink::Frame& f, Tempest::Device& device, uint8_t fId) {
    if(uint32_t(frameImg.w())!=f.width() || uint32_t(frameImg.h())!=f.height()) {
      Resources::recycle(std::move(frameImg));
      frameImg = device.attachment(Tempest::RGBA8, f.width(), f.height());
      }
    sync[fId].wait();

    // alignment for ssbo offsets
    auto alignBuf = [](size_t size, size_t align) { return (size+align-1) & ~(align-1); };

    auto& planeY = f.plane(0);
    auto& planeU = f.plane(1);
    auto& planeV = f.plane(2);

    auto  align  = std::max<size_t>(device.properties().ssbo.offsetAlign, 4);
    auto  sizeY  = alignBuf(f.height()*planeY.stride(),     align);
    auto  sizeU  = alignBuf((f.height()/2)*planeU.stride(), align);
    auto  sizeV  = alignBuf((f.height()/2)*planeV.stride(), align);
    auto  size   = sizeY + sizeU + sizeV;

    auto& stage  = staging[fId];
    if(stage.byteSize()!=size) {
      Resources::recycle(std::move(stage));
      stage = device.ssbo(BufferHeap::Upload, Uninitialized, size);
      }
    stage.update(planeY.data(), 0,           (f.height())  *planeY.stride());
    stage.update(planeU.data(), sizeY,       (f.height()/2)*planeU.stride());
    stage.update(planeV.data(), sizeY+sizeU, (f.height()/2)*planeV.stride());

    {
      auto cmd = this->cmd[fId].startEncoding(device);
      cmd.setFramebuffer({{frameImg, Vec4(0), Tempest::Preserve}});

      struct Push { uint32_t strideY; uint32_t strideU; uint32_t strideV; } push = {};
      push.strideY = planeY.stride();
      push.strideU = planeU.stride();
      push.strideV = planeV.stride();

      cmd.setDebugMarker("Bink");
      cmd.setPushData(push);
      cmd.setBinding(0, stage, 0);
      cmd.setBinding(1, stage, sizeY);
      cmd.setBinding(2, stage, sizeY + sizeU);
      cmd.setPipeline(Shaders::inst().bink);
      cmd.draw(nullptr, 0, 3);
    }
    sync[fId] = device.submit(this->cmd[fId]);
    }

  [[deprecated]]
  void yuvToRgba(const Bink::Frame& f, Pixmap& pm) {
    if(pm.w()!=f.width() || pm.h()!=f.height())
      pm = Pixmap(f.width(),f.height(),TextureFormat::RGBA8);
    auto& planeY = f.plane(0);
    auto& planeU = f.plane(1);
    auto& planeV = f.plane(2);
    auto  dst    = reinterpret_cast<uint8_t*>(pm.data());

    const uint32_t w = pm.w();
    for(uint32_t y=0; y<pm.h(); ++y)
      for(uint32_t x=0; x<w; ++x) {
        uint8_t* rgb = &dst[(x+y*w)*4];
        float Y = planeY.at(x,  y  );
        float U = planeU.at(x/2,y/2);
        float V = planeV.at(x/2,y/2);

        float r = 1.164f * (Y - 16.f) + 1.596f * (V - 128.f);
        float g = 1.164f * (Y - 16.f) - 0.813f * (V - 128.f) - 0.391f * (U - 128.f);
        float b = 1.164f * (Y - 16.f) + 2.018f * (U - 128.f);

        r = std::max(0.f,std::min(r,255.f));
        g = std::max(0.f,std::min(g,255.f));
        b = std::max(0.f,std::min(b,255.f));

        rgb[0] = uint8_t(r);
        rgb[1] = uint8_t(g);
        rgb[2] = uint8_t(b);
        rgb[3] = 255;
        }
    }

  bool isEof() const {
    return vid.currentFrame()>=vid.frameCount();
    }

  std::unique_ptr<zenkit::Read> fin;
  Input                         input;
  Bink::Video                   vid;
  uint64_t                      frameTime = 0;

  Tempest::Attachment           frameImg;
  Tempest::CommandBuffer        cmd    [Resources::MaxFramesInFlight];
  Tempest::StorageBuffer        staging[Resources::MaxFramesInFlight];
  Tempest::Fence                sync   [Resources::MaxFramesInFlight];

  Tempest::SoundDevice          sndDev;
  std::vector<std::unique_ptr<SoundContext>> sndCtx;
  };

VideoWidget::VideoWidget() {
  setCursorShape(HiddenCursor);
  }

VideoWidget::~VideoWidget() {
  }

void VideoWidget::pushVideo(std::string_view filename) {
  const int scaleVideos = Gothic::settingsGetI("GAME", "scaleVideos");
  if(scaleVideos<0 && !Credits::isCreditsFile(filename))
    return;
  std::lock_guard<std::mutex> guard(syncVideo);
  pendingVideo.emplace(filename);
  hasPendingVideo.store(true);
  }

bool VideoWidget::isActive() const {
  return ctx!=nullptr || credits!=nullptr || hasPendingVideo.load();
  }

void VideoWidget::tick() {
  if(ctx!=nullptr && ctx->isEof()) {
    stopVideo();
    }

  if(credits!=nullptr && credits->isFinished())
    stopVideo();

  if(ctx!=nullptr || credits!=nullptr)
    return;

  if(!hasPendingVideo)
    return;

  std::string filename;
  {
  std::lock_guard<std::mutex> guard(syncVideo);
  if(pendingVideo.empty())
    return;
  filename = std::move(pendingVideo.front());
  pendingVideo.pop();
  if(pendingVideo.size()==0)
    hasPendingVideo.store(false);
  }

  if(Credits::isCreditsFile(filename)) {
    if(!startCredits(filename))
      stopVideo();
    return;
    }

  std::unique_ptr<zenkit::Read> read;
  if(auto* entry = Resources::findFile(filename)) {
    read = entry->open_read();
    }
  else if(auto* entry = Resources::findFile(filename+".bik")) {
    // some api-calls are missing extension
    read = entry->open_read();
    }
  else {
    Log::e("unable to locate video file: \"",filename,"\"");
    stopVideo();
    return;
    }

  try {
    ctx.reset(new Context(std::move(read)));
    loadSubtitles(filename);
    if(!active) {
      active       = true;
      restoreMusic = GameMusic::inst().isEnabled();
      GameMusic::inst().setEnabled(false);
      }
    }
  catch(...){
    Log::e("unable to play video: \"",filename,"\"");
    stopVideo();
    }
  }

/// The authors of the game (CoM 2.0): a text that moves up, the music of the game plays
bool VideoWidget::startCredits(std::string_view filename) {
  auto* entry = Resources::findFile(filename);
  if(entry==nullptr) {
    Log::e("unable to locate the credits: \"",filename,"\"");
    return false;
    }
  auto        read = entry->open_read();
  std::string text;
  read->seek(0,zenkit::Whence::END);
  text.resize(read->tell());
  read->seek(0,zenkit::Whence::BEG);
  text.resize(read->read(text.data(),text.size()));
  credits.reset(new Credits(text));
  creditsStart = Application::tickCount();
  if(active) {
    // a video before them has stopped the music
    GameMusic::inst().setEnabled(restoreMusic);
    }
  active       = true;
  restoreMusic = GameMusic::inst().isEnabled();
  update();
  return true;
  }

/// The subtitles of a video: a file .SRT next to it (CoM 2.0). "$NAME" is a text of the scripts.
void VideoWidget::loadSubtitles(std::string_view filename) {
  subtitles.clear();
  if(Gothic::settingsGetI("GAME","subTitles")==0)
    return;
  std::string name(filename.substr(0,filename.rfind('.')));
  auto* entry = Resources::findFile(name+".SRT");
  if(entry==nullptr)
    return;
  auto        read = entry->open_read();
  std::string src;
  read->seek(0,zenkit::Whence::END);
  src.resize(read->tell());
  read->seek(0,zenkit::Whence::BEG);
  src.resize(read->read(src.data(),src.size()));

  bool scripts = false;
  for(size_t at=0; at<src.size(); ) {
    const size_t nl   = std::min(src.find('\n',at),src.size());
    std::string  line = src.substr(at,nl-at);
    at = nl+1;
    while(!line.empty() && (line.back()=='\r' || line.back()==' '))
      line.pop_back();
    unsigned a[4] = {}, b[4] = {};
    if(std::sscanf(line.c_str(),"%u:%u:%u,%u --> %u:%u:%u,%u",&a[0],&a[1],&a[2],&a[3],&b[0],&b[1],&b[2],&b[3])==8) {
      Subtitle s;
      s.from = ((a[0]*60ull+a[1])*60ull+a[2])*1000ull+a[3];
      s.to   = ((b[0]*60ull+b[1])*60ull+b[2])*1000ull+b[3];
      subtitles.push_back(std::move(s));
      continue;
      }
    if(subtitles.empty() || line.empty())
      continue;
    if(line.find_first_not_of("0123456789")==std::string::npos)
      continue; // the number of the next one
    auto& text = subtitles.back().text;
    if(!text.empty())
      text += '\n';
    text += line;
    scripts |= line[0]=='$';
    }
  if(!scripts)
    return;

  // the scripts of the game are not loaded yet when the video is started from the main menu
  std::unique_ptr<zenkit::DaedalusScript> file;
  zenkit::DaedalusScript* vm = nullptr;
  if(auto* w = Gothic::inst().world())
    vm = &w->script().getVm();
  if(vm==nullptr) {
    try {
      file.reset(new zenkit::DaedalusScript(Gothic::inst().loadScript("GOTHIC.DAT",ScriptLang(Gothic::settingsGetI("GAME","language")))));
      vm = file.get();
      }
    catch(const std::exception& e) {
      Log::e("the texts of the subtitles cannot be read: ",e.what());
      }
    }
  for(auto& s:subtitles) {
    if(s.text.empty() || s.text[0]!='$')
      continue;
    auto* sym = vm==nullptr ? nullptr : vm->find_symbol_by_name(std::string_view(s.text).substr(1));
    if(sym!=nullptr && sym->type()==zenkit::DaedalusDataType::STRING)
      s.text = sym->get_string(); else
      s.text.clear();
    }
  }

void VideoWidget::paintSubtitles(Painter& p) {
  if(ctx==nullptr || subtitles.empty())
    return;
  const uint64_t now = (1000*uint64_t(ctx->vid.fps().den)*ctx->vid.currentFrame())/std::max<uint64_t>(1,ctx->vid.fps().num);
  for(auto& s:subtitles) {
    if(now<s.from || now>=s.to || s.text.empty())
      continue;
    auto&     fnt = Resources::font(std::max(1.f,float(h())/600.f));
    const int tw  = w()*8/10;
    const int th  = fnt.textSize(tw,s.text).h;
    const int x   = (w()-tw)/2;
    const int y   = h()-h()/16-th;
    fnt.tinted(Color(0.f,0.f,0.f,0.9f)).drawText(p,x+2,y+fnt.pixelSize()+2,tw,0,s.text,AlignHCenter);
    fnt.drawText(p,x,y+fnt.pixelSize(),tw,0,s.text,AlignHCenter);
    }
  }

void VideoWidget::keyDownEvent(KeyEvent& event) {
  if(event.key==Event::K_ESCAPE) {
    stopVideo();
    }
  }

void VideoWidget::keyUpEvent(KeyEvent&) {
  }

void VideoWidget::mouseDownEvent(Tempest::MouseEvent& event) {
#ifdef OPENGOTHIC_TOUCH_UI
  event.ignore();
  return;
#endif
  if(!active) {
    event.ignore();
    return;
    }
#if defined(__MOBILE_PLATFORM__)
  stopVideo();
#endif
  }

void VideoWidget::stopVideo() {
  ctx.reset();
  subtitles.clear();
  if(credits!=nullptr) {
    credits.reset();
    GameMusic::inst().stopMusic();
    }
  if(!hasPendingVideo) {
    if(restoreMusic && !GameMusic::inst().isEnabled())
      GameMusic::inst().setEnabled(true);
    active = false;
    }
  update();
  }

void VideoWidget::paint(Tempest::Device& device, uint8_t fId) {
  if(ctx==nullptr)
    return;
  try {
    ctx->advance(device, fId);
    frame = &textureCast<Texture2d&>(ctx->frameImg);
    update();
    }
  catch(const Bink::VideoDecodingException& e) { // video exception is recoverable
    Log::e("video decoding error. frame: ",ctx->vid.currentFrame(),", what: \"", e.what(), "\"");
    }
  catch(...) {
    Log::e("video decoding error. frame: ",ctx->vid.currentFrame());
    ctx.reset();
    }
  }

void VideoWidget::paintEvent(PaintEvent& e) {
  if(credits!=nullptr) {
    Painter p(e);
    credits->paint(p,w(),h(),Application::tickCount()-creditsStart);
    update();
    return;
    }
  if(ctx==nullptr || frame==nullptr)
    return;
  float k  = float(w())/float(frame->w());
  int   vh = int(k*float(frame->h()));

  Painter p(e);
  p.setBrush(Color(0,0,0,1));
  p.drawRect(0,0,w(),h());

  p.setBrush(Brush(*frame,Painter::NoBlend,ClampMode::ClampToEdge));
  p.drawRect(0,(h()-vh)/2,w(),vh,
             0,0,p.brush().w(),p.brush().h());
  paintSubtitles(p);
  }
