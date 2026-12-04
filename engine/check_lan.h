#pragma once
#include "lan.h"
#include "room_map.h"

// Drives actual graphical clients against the dedicated executable during CTest.
class LanPlaythrough {
  public:
    LanPlaythrough(std::string role, std::filesystem::path dir) : role_(std::move(role)), dir_(std::move(dir)) {}
    bool waiting() const;
    room::WalkInput drive(lan::Client&, const room::RoomMap&);
    bool presented(const lan::Frame&, float doorX, bool batteryVisible, unsigned heard,
                   const std::wstring& inventory, bool patrolMatches);

  private:
    std::string role_, guid_, epoch_;
    std::filesystem::path dir_;
    bool ready_ = false, contested_ = false, resolved_ = false, winner_ = false, usedDoor_ = false,
         rejoined_ = false, moved_ = false;
    unsigned id_ = 0, resumeAt_ = 0, resumeStep_ = 0, firstStep_ = 0;
    unsigned lastDiagnostic_ = 0;
    std::map<unsigned,std::string> patrolTrace_;
    bool sawPatrolWait_ = false, sawPatrolCross_ = false;
};
