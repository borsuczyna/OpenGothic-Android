#pragma once

#include <zenkit/DaedalusVm.hh>
#include <zenkit/addon/daedalus.hh>

#include <memory>
#include <unordered_map>

class MusicDefinitions final {
  public:
    MusicDefinitions();
    ~MusicDefinitions();

    const zenkit::IMusicTheme* operator[](std::string_view name) const;
    struct RecordedTrack {
      zenkit::IMusicTheme theme = {};
      int32_t loopOffset  = 0;   // the next copy of the track starts so long before the end (0: a simple loop)
      int32_t loopFadeOut = 0;   // the end of the old copy (0: it plays to its end)
      int32_t loopFadeIn  = 0;
      int32_t loopStart   = 0;   // where the next copy starts
      int32_t fadeOut     = 0;
      int32_t fadeIn      = 0;
      int32_t startNext   = 0;   // the track after this one starts at one of its starting positions
      std::vector<int32_t> startingPositions;
      };
    const RecordedTrack* recordedTrack(std::string_view file) const;
    const RecordedTrack* recordedTrack(uint32_t instance) const;
    bool hasRecordedMusic() const { return !recorded.empty(); }

  private:
    std::unique_ptr<zenkit::DaedalusVm>  vm;
    std::vector<std::shared_ptr<zenkit::IMusicTheme>> themes;
    void loadRecordedMusic();
    std::unordered_map<std::string,RecordedTrack> recorded;
    std::unordered_map<uint32_t,std::string> recordedIds;
    std::unordered_map<std::string,zenkit::IMusicTheme> recordedThemes;
  };
