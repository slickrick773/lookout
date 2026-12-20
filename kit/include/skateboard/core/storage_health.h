#pragma once
#include <atomic>
#include <cstdint>
namespace skateboard::core {
// Observation-only health: an unprobed/absent device is unavailable, not a fault.
// Independent clients must recover their own failures; another writer cannot clear them.
class StorageHealth {
public:
 enum class State : uint8_t { Unavailable, Ready, Error };
 void mounted() {bits_.fetch_or(present|seen);bits_.fetch_and(~mountFault);}
 void mountFailed() {
  if(bits_.load()&seen)bits_.fetch_or(mountFault);
  bits_.fetch_and(~present);
 }
 void unmounted() {bits_.fetch_and(~present);}
 void failed(unsigned client) {if(client<8)bits_.fetch_or(uint32_t(1)<<client);}
 void recovered(unsigned client) {if(client<8)bits_.fetch_and(~(uint32_t(1)<<client));}
 State state() const {
  const auto bits=bits_.load();
  return bits&(0xffu|mountFault)?State::Error:bits&present?State::Ready:State::Unavailable;
 }
private:
 static constexpr uint32_t present=1u<<30,seen=1u<<31,mountFault=1u<<8;
 std::atomic<uint32_t> bits_{0};
};
}
