#pragma once
#include <cmath>
#include <cstdint>
#include <mutex>
namespace sp {
// Approval belongs to a specific live preview generation. Once explicitly
// approved, reconnect is allowed only with the same pinned camera identity.
class PreviewGate {
 mutable std::mutex mutex_; std::uint64_t generation_=0; bool approved_=false,ready_=false;double latest_=0.;
 bool live(std::uint64_t generation,double now)const{return ready_&&generation==generation_&&std::isfinite(now)&&now>=latest_&&now-latest_<=1.5;}
public:
 void reset(bool approved){std::lock_guard lock(mutex_);++generation_;approved_=approved;ready_=false;}
 std::uint64_t invalidate(){std::lock_guard lock(mutex_);ready_=false;return ++generation_;}
 bool publish(std::uint64_t generation,double now){std::lock_guard lock(mutex_);if(generation!=generation_||!std::isfinite(now))return false;ready_=true;latest_=now;return true;}
 bool can_approve(std::uint64_t generation,double now)const{std::lock_guard lock(mutex_);return !approved_&&live(generation,now);}
 bool approve(std::uint64_t generation,double now){std::lock_guard lock(mutex_);if(approved_||!live(generation,now))return false;approved_=true;return true;}
 bool current(std::uint64_t generation,double now)const{std::lock_guard lock(mutex_);return live(generation,now);}
 bool approved()const{std::lock_guard lock(mutex_);return approved_;}
};
}
