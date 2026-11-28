#pragma once
#include "tcp.hpp"
#include <atomic>
#include <algorithm>
#include <chrono>
#include <functional>
#include <memory>
namespace sp {
struct Settings {std::string source,mic,brb; double away=0.,back=0.; Advanced advanced;std::shared_ptr<LiveAdvanced> live;std::string previous_source;};
// Injected capture and transport let the recovery rules be tested without hardware.
class Feed {
public:
 virtual ~Feed()=default; virtual Evidence current()=0;
 virtual void check_health(double now){
  auto e=current();
  if(!std::isfinite(e.time)||!std::isfinite(now)||e.time>now||now-e.time>1.5)
   throw CameraInterrupted("Watchdog: stale camera evidence");
 }
};
using Status=std::function<void(const std::string&)>;
struct SessionHooks {
 std::function<std::unique_ptr<Rpc>()> connect;
 std::function<std::unique_ptr<Feed>(const Settings&)> capture;
 std::function<double()> clock;
 std::function<void(double)> wait;
 Status status;
 std::function<bool()> cancelled;
 std::function<void()> invalidate_preview; // retire an interrupted capture before reconnect
 std::function<void(bool)> risk; // durable marker around uncertain scene/mic writes
 std::function<void(Discovery)> discovered;
 std::function<bool()> approved;
 std::function<bool()> paused;
 std::function<bool()> reconfigure;
 std::function<void(bool)> health_report; // diagnostic only; true = hourly resource sample // explicit preview confirmation, or a saved approved configuration
};
inline void run_session(const Settings& cfg,SessionHooks h,bool allow_configure) {
 std::optional<Snapshot> initial; bool first=true; double delay=2.;
 std::optional<Controller::OwnedBrb> owned;
 unsigned owned_retries=0;
 auto settings=[&]{if(cfg.live){cfg.live->apply();return cfg.live->read().value;}return cfg.advanced;};
 auto paused=[&]{return h.paused&&h.paused();};
 double next_health=h.clock()+60.,next_hour=h.clock()+3600.;
 auto health=[&](Streamlabs& api,Feed& feed){
  if(!h.approved()||paused()||h.cancelled())return;
  const double t=h.clock();
  if(t<next_health&&t<next_hour)return;
  const bool hourly=t>=next_hour;
  if(t>=next_health)next_health=t+60.;
  if(hourly)next_hour=t+3600.;
  // Read-only. Any fault follows the existing transaction-aware recovery
  // path. Never try to reset Streamlabs or change a scene here.
  api.verify_camera();feed.check_health(h.clock());
  if(h.health_report)h.health_report(hourly);
 };
 while(!h.cancelled()){
  if(!first&&h.reconfigure&&h.reconfigure())return;
  std::unique_ptr<Rpc> rpc; std::unique_ptr<Streamlabs> api; std::unique_ptr<Feed> feed; std::unique_ptr<Controller> control;
  try {
   h.status("Connecting to Streamlabs");rpc=h.connect();api=std::make_unique<Streamlabs>(*rpc);
   // Reaching here after a recoverable interruption implies no owned BRB or uncertain write.
   // Adopt a fresh normal baseline rather than demanding the old scene/mute state.
   if(owned){
    if(!h.approved()||settings().excludes(owned->original.scene)||settings().excludes(cfg.brb))
     throw Fault("Previous BRB cannot safely resume; check scene and microphone");
    // A fresh API object has not pinned the camera yet, so a stopped
    // camera does not prevent reading the actual scene and microphone.
    if(api->snapshot(cfg.mic)!=owned->expected)
     throw Fault("Scene or microphone changed during BRB recovery; check Streamlabs");
    initial=owned->original;
   }else{
    if(api->active()==cfg.brb)throw Temporary("Manual BRB - waiting for normal scene");
    initial=api->snapshot(cfg.mic);
    if(initial->scene==cfg.brb)throw Temporary("Manual BRB - waiting for normal scene");
    if(settings().excludes(initial->scene))throw Temporary("Excluded scene - waiting for normal scene");
   }
   if(h.cancelled())return;
   api->prepare(cfg.source,cfg.mic,owned?owned->expected:*initial,!owned&&first&&allow_configure,!owned&&first?cfg.previous_source:std::string{});first=false;
   if(h.cancelled())return;
   auto d=api->discover();
   if(std::count_if(d.scenes.begin(),d.scenes.end(),[&](const auto& item){return item.id==cfg.brb;})!=1)throw Fault("Selected BRB scene missing or ambiguous");
   if(h.discovered)h.discovered(std::move(d));
   feed=h.capture(cfg);h.status(owned?"Waiting to reconnect: recovering camera during BRB":h.approved()?"Waiting for confirmed presence":"Check the virtual camera preview and confirm setup");
   double start=h.clock();
   while(!h.cancelled()){
    settings();
    if(h.reconfigure&&h.reconfigure())return;
    if(paused()){h.status("Paused");h.wait(.1);start=h.clock();continue;}
    health(*api,*feed);
    auto e=feed->current();
    if(h.approved()&&e.raw&&e.raw==e.confirmed&&(owned||e.raw==Flag(true))&&h.clock()>=e.time&&h.clock()-e.time<=1.5)break;
    if(h.clock()-start>90.&&h.approved()){
     if(owned)throw CameraInterrupted("Waiting for confirmed presence after camera recovery");
     throw Temporary("Waiting for confirmed presence");
    }
    h.wait(.1);
   }
   if(h.cancelled())return;
   control=std::make_unique<Controller>(*api,[&]{if(h.cancelled())throw Fault("Paused by user");return feed->current();},h.clock,[&]{h.wait(.25);},cfg.mic,*initial,cfg.brb,h.risk,cfg.live?cfg.live->read().value:cfg.advanced);
   if(owned){
    control->resume_owned(*owned);owned.reset();
    h.status(control->status());
   }else{control->arm();if(h.risk)h.risk(false);h.status("Active - normal stream");}auto armed_at=h.clock();
   while(!h.cancelled()){
    control->set_advanced(settings());
    if(control->recoverable()&&h.reconfigure&&h.reconfigure())return;
    if(paused()){h.status("Paused");h.wait(.1);continue;}
    health(*api,*feed);
    control->tick();h.status(control->status());
    if(h.clock()-armed_at>=10.){delay=2.;owned_retries=0;}h.wait(.5);
   }
   return;
  }catch(const Temporary& e){
   if(h.invalidate_preview)h.invalidate_preview();
   const bool camera_fault=dynamic_cast<const CameraInterrupted*>(&e)!=nullptr;
   if(control&&!control->recoverable()){
    auto checkpoint=control->owned_brb();
    if(!camera_fault||!checkpoint||!h.approved())
     throw Fault("Interrupted during BRB or uncertain transition. Check scene and microphone before resuming.");
    owned=std::move(checkpoint);
   }
   if(owned&&(!camera_fault||++owned_retries>3))
    throw Fault("Unable to safely recover BRB camera. Check scene and microphone before resuming.");
   if(h.cancelled())return;
   control.reset();feed.reset();api.reset();rpc.reset();
   h.status(std::string("Waiting to reconnect: ")+e.what());h.wait(delay);delay=std::min(10.,delay*2.);
  }
 }
}
}
