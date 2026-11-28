#include "session.hpp"
#include "startup_policy.hpp"
#include <iostream>
using namespace sp;
struct State {bool muted=false,running=false,missing=false;std::string scene="g";int writes=0,connections=0,starts=0;};
struct Sim:Rpc {State& s;explicit Sim(State& x):s(x){}
 j::value call(const std::string&,const std::string& m,j::array a)override{
  if(m=="activeSceneId")return j::value(s.scene);
  if(m=="getScenes")return j::array{j::object{{"id","g"},{"name","Game"}},j::object{{"id","b"},{"name","BRB"}}};
  if(m=="getSourcesForCurrentScene"){if(s.missing)return j::array{};return j::array{j::object{{"sourceId","m"},{"name","Mic"},{"muted",s.muted}}};}
  if(m=="getSources")return j::array{j::object{{"sourceId","v"},{"name","Cam"},{"video",true}}};
  if(m=="state")return j::object{{"running",s.running},{"outputType",2},{"outputSelection","v"}};
  if(m=="getInstallStatus")return j::value("installed");
  if(m=="start"){s.running=true;++s.starts;return nullptr;}
  ++s.writes;if(m=="setMuted")s.muted=a[1].as_bool();else if(m=="makeSceneActive")s.scene=std::string(a[0].as_string());else throw Fault("unexpected command");return nullptr;
 }};
struct Camera:Feed {double& t;State& s;bool away_fault;bool normal_fault;Camera(double& time,State& state,bool a,bool n):t(time),s(state),away_fault(a),normal_fault(n){}Evidence current()override{if(away_fault&&s.scene=="b")throw Temporary("lost feed while away");if(normal_fault&&s.connections==1&&t>=.5){s.running=false;throw Temporary("stopped camera");}bool present=t<1.||t>=3.;return {t,present,present};}};
void check(bool b){if(!b)throw std::runtime_error("assertion failed");}
void retry_cap(){
 double t=0.;int attempts=0;std::vector<double> delays;SessionHooks h;
 h.connect=[&]()->std::unique_ptr<Rpc>{++attempts;throw Temporary("offline");};
 h.clock=[&]{return t;};h.wait=[&](double d){delays.push_back(d);t+=d;};
 h.status=[](auto&){};h.cancelled=[&]{return delays.size()>=6;};h.approved=[](){return true;};
 run_session({"v","m","b"},h,false);
 check(attempts==6&&delays==std::vector<double>({2.,4.,8.,10.,10.,10.}));
 std::cout<<"PASS retry delay capped at 10 seconds\n";
}
void cold_start(){
 check(launch_mode(true,true,false)==LaunchMode::automatic);
 check(launch_mode(false,true,false)==LaunchMode::setup);
 check(launch_mode(true,false,false)==LaunchMode::setup);
 check(launch_mode(true,true,true)==LaunchMode::review);
 State s;double t=0.;bool pending=false;int attempts=0;SessionHooks h;
 h.connect=[&]()->std::unique_ptr<Rpc>{if(++attempts<=2)throw Temporary("Streamlabs offline");++s.connections;return std::make_unique<Sim>(s);};
 h.capture=[&](const Settings&){return std::make_unique<Camera>(t,s,false,false);};
 h.clock=[&]{return t;};h.wait=[&](double d){t+=d;};h.cancelled=[&]{return t>=8.;};h.status=[](auto&){};h.approved=[](){return true;};h.risk=[&](bool value){pending=value;};
 run_session({"v","m","b"},h,false);check(attempts==3&&s.starts==1&&s.writes==0&&!pending);
 std::cout<<"PASS saved setup auto-start after Streamlabs opens\n";
}
void startup_manual_hold(){
 for(int mode=0;mode<2;++mode){State s;s.scene=mode==0?"b":"g";s.missing=mode==1;double t=0.;int attempts=0;SessionHooks h;
 h.connect=[&]()->std::unique_ptr<Rpc>{if(++attempts>=2){s.scene="g";s.missing=false;}return std::make_unique<Sim>(s);};
 h.capture=[&](const Settings&){return std::make_unique<Camera>(t,s,false,false);};h.clock=[&]{return t;};h.wait=[&](double d){t+=d;};h.cancelled=[&]{return t>=4.;};h.status=[](auto&){};h.approved=[](){return true;};
 run_session({"v","m","b"},h,false);check(attempts==2&&s.starts==1&&s.writes==0);}
 std::cout<<"PASS cold start waits for supported scene without writes\n";
}
void pause_live_session(){
 State s;double t=0.;int captures=0;bool saw_pause=false,saw_resume=false;SessionHooks h;
 h.connect=[&](){return std::make_unique<Sim>(s);};
 h.capture=[&](const Settings&){++captures;return std::make_unique<Camera>(t,s,false,false);};
 h.clock=[&]{return t;};h.wait=[&](double d){t+=d;};h.cancelled=[&]{return t>=8.;};h.approved=[](){return true;};h.paused=[&]{return t>=.9&&t<3.;};
 h.status=[&](const std::string& status){if(status=="Paused")saw_pause=true;if(saw_pause&&status.rfind("Active - ",0)==0)saw_resume=true;};
 run_session({"v","m","b"},h,false);check(saw_pause&&saw_resume&&captures==1&&s.writes==0);
 std::cout<<"PASS pause resumes same approved capture without writes\\n";
}
void safe_reconfiguration(){
 State s;double t=0.;int captures=0;bool ready=false;SessionHooks h;
 h.connect=[&](){return std::make_unique<Sim>(s);};
 h.capture=[&](const Settings&){++captures;return std::make_unique<Camera>(t,s,false,false);};
 h.clock=[&]{return t;};h.wait=[&](double d){t+=d;};h.cancelled=[&]{return t>=8.;};h.approved=[](){return true;};
 h.reconfigure=[&]{if(t<2.)return false;check(s.scene=="g"&&!s.muted);ready=true;return true;};
 h.status=[](const std::string&){};
 run_session({"v","m","b"},h,false);check(ready&&captures==1&&s.writes==4&&t>=3.);
}
struct EnduranceFeed : Feed {
 double& t; State& s; int& interruptions; bool late_owned_fault;
 EnduranceFeed(double& time,State& state,int& count,bool owned)
  :t(time),s(state),interruptions(count),late_owned_fault(owned){}
 Evidence current() override {
  const double phase=std::fmod(t,600.);
  if(late_owned_fault){
   if(t>=39600.+150.&&s.scene=="b"){
    ++interruptions;s.running=false;throw Temporary("late interruption during owned BRB");
   }
  }else if(interruptions<12&&t>=3600.*(interruptions+1)-300.){
   check(s.scene=="g"&&!s.muted);
   ++interruptions;s.running=false;throw Temporary("hourly simulated feed interruption");
  }
  const bool present=phase<120.||phase>=180.;
  return {t,present,present};
 }
};
void endurance_session(bool late_owned_fault){
 State s;double t=0.;int interruptions=0,captures=0,invalidations=0;
 int normal_samples=0,brb_samples=0,hourly_reports=0,minute_reports=0;bool pending=false,hard=false;
 SessionHooks h;
 h.connect=[&]{++s.connections;return std::make_unique<Sim>(s);};
 h.capture=[&](const Settings&){++captures;return std::make_unique<EnduranceFeed>(t,s,interruptions,late_owned_fault);};
 h.clock=[&]{return t;};h.wait=[&](double d){t+=d;};
 h.cancelled=[&]{return t>=43200.;};h.approved=[](){return true;};
 h.invalidate_preview=[&]{++invalidations;};
 h.risk=[&](bool value){pending=value;};
 h.health_report=[&](bool hourly){if(hourly)++hourly_reports;else ++minute_reports;};
 h.status=[&](const std::string& status){
  if(status.rfind("Active - ",0)!=0)return;
  const double phase=std::fmod(t,600.);
  if(phase>=125.&&phase<175.){
   check(s.scene=="b"&&s.muted&&pending);++brb_samples;
  }else if((phase>=10.&&phase<115.)||(phase>=190.&&phase<290.)||phase>=330.){
   check(s.scene=="g"&&!s.muted&&!pending);++normal_samples;
  }
 };
 try{run_session({"v","m","b"},h,false);}catch(const Fault&){hard=true;}
 check(normal_samples>1000&&brb_samples>1000);
 if(late_owned_fault){
  check(hard&&interruptions==1&&invalidations==1&&captures==1&&s.connections==1);
  check(t>=39750.&&t<39800.&&pending&&s.scene=="b"&&s.muted&&s.writes==266);
  std::cout<<"PASS late owned-BRB interruption fails closed after 11 simulated hours"<<std::endl;
 }else{
  check(!hard&&t>=43200.&&interruptions==12&&invalidations==12);
  check(s.connections==13&&captures==13&&s.starts==13);
  check(s.writes==288&&!pending&&s.scene=="g"&&!s.muted);
  check(hourly_reports>=10&&minute_reports>=690);
  std::cout<<"PASS 12 simulated hours, 72 BRB cycles, 12 recoverable interruptions, 288 writes"<<std::endl;
 }
}
struct WatchdogFeed : Feed{
 double& t;int& probes;bool owned;int& failures;
 WatchdogFeed(double& time,int& p,bool b,int& f):t(time),probes(p),owned(b),failures(f){}
 Evidence current() override{
  bool present=!owned||t<50.||t>=100.;return {t,present,present};
 }
 void check_health(double now) override{
  Feed::check_health(now);++probes;
  if((owned||probes==2)&&failures==0){++failures;throw Temporary("injected watchdog fault");}
 }
};
void watchdog_session(bool owned){
 State s;double t=0.;int probes=0,failures=0,reports=0,invalidations=0;bool hard=false,pending=false;
 SessionHooks h;
 h.connect=[&]{++s.connections;return std::make_unique<Sim>(s);};
 h.capture=[&](const Settings&){return std::make_unique<WatchdogFeed>(t,probes,owned,failures);};
 h.clock=[&]{return t;};h.wait=[&](double d){t+=d;};
 h.cancelled=[&]{return t>=185.;};h.approved=[](){return true;};
 h.status=[](const std::string&){};
 h.invalidate_preview=[&]{++invalidations;};
 h.risk=[&](bool value){pending=value;};
 h.health_report=[&](bool hourly){check(!hourly);++reports;};
 try{run_session({"v","m","b"},h,false);}catch(const Fault&){hard=true;}
 if(owned){
  check(hard&&probes==1&&failures==1&&reports==0&&invalidations==1);
  check(s.writes==2&&s.connections==1&&s.scene=="b"&&s.muted&&pending);
 }else{
  check(!hard&&probes==3&&failures==1&&reports==2&&invalidations==1);
  check(s.writes==0&&s.connections==2&&s.scene=="g"&&!s.muted&&!pending);
 }
 std::cout<<"PASS minute watchdog "<<(owned?"owned transition fails closed":"safe silent recovery")<<std::endl;
}
struct OwnedRecoveryFeed : Feed{
 double& t;State& s;bool& interrupted;int mode;
 OwnedRecoveryFeed(double& time,State& state,bool& stopped,int m):t(time),s(state),interrupted(stopped),mode(m){}
 Evidence current() override{
  if(!interrupted&&s.scene=="b"&&t>=2.5){
   interrupted=true;s.running=false;throw CameraInterrupted("simulated virtual webcam stop");
  }
  bool present=t<1.||t>=7.;
  return {t,present,present};
 }
};
void owned_recovery(int mode){
 // mode 0: restore original unmuted mic; mode 1: preserve preexisting
 // mute; mode 2: observable manual change; mode 3: API connection lost.
 State s;s.muted=mode==1;double t=0.;bool interrupted=false,pending=false,hard=false;
 int invalidations=0,captures=0;bool stayed_away=false;SessionHooks h;
 h.connect=[&]()->std::unique_ptr<Rpc>{
  ++s.connections;
  if(s.connections==2){
   if(mode==2)s.muted=false;
   if(mode==3)throw Temporary("lost Streamlabs connection");
  }
  return std::make_unique<Sim>(s);
 };
 h.capture=[&](const Settings&){++captures;return std::make_unique<OwnedRecoveryFeed>(t,s,interrupted,mode);};
 h.clock=[&]{return t;};h.wait=[&](double d){t+=d;};
 h.cancelled=[&]{return t>=12.;};h.approved=[](){return true;};
 h.invalidate_preview=[&]{++invalidations;};
 h.risk=[&](bool value){pending=value;};
 h.status=[&](const std::string& status){
  if(interrupted&&t<7.&&status=="Active - BRB, microphone muted"){
   check(s.scene=="b"&&s.muted&&pending);stayed_away=true;
  }
 };
 try{run_session({"v","m","b"},h,false);}catch(const Fault&){hard=true;}
 check(interrupted&&s.connections==2);
 if(mode<=1){
  check(!hard&&stayed_away&&captures==2&&invalidations==1&&s.starts==2);
  check(s.scene=="g"&&s.muted==(mode==1)&&!pending&&s.writes==(mode==1?2:4));
 }else{
  check(hard&&captures==1&&pending&&s.scene=="b"&&s.writes==2);
  check(s.muted==(mode==3)); // preserve observable manual change
 }
 std::cout<<"PASS owned BRB recovery case "<<mode<<std::endl;
}
int main(){try{retry_cap();cold_start();startup_manual_hold();pause_live_session();safe_reconfiguration();endurance_session(false);endurance_session(true);watchdog_session(false);watchdog_session(true);for(int mode=0;mode<4;++mode)owned_recovery(mode);for(int mode=0;mode<4;++mode){State s;double t=0.;bool approved=mode!=3;int invalidations=0;bool pending=false;std::vector<bool> journal;SessionHooks h;h.risk=[&](bool value){pending=value;journal.push_back(value);};h.invalidate_preview=[&]{++invalidations;};h.connect=[&](){++s.connections;return std::make_unique<Sim>(s);};h.capture=[&](const Settings&){return std::make_unique<Camera>(t,s,mode==2,mode==1);};h.clock=[&]{return t;};h.wait=[&](double d){t+=d;};h.status=[](auto&){};h.cancelled=[&]{return t>=5.;};h.approved=[&]{return approved;};bool hard=false;try{run_session({"v","m","b"},h,true);}catch(const Fault&){hard=true;}if(mode==0)check(!hard&&s.writes==4&&!s.muted&&s.scene=="g"&&s.connections==1&&!pending&&journal==std::vector<bool>({false,true,true,false}));if(mode==1)check(!hard&&s.connections==2&&s.starts==2&&invalidations==1);if(mode==2)check(hard&&s.muted&&s.scene=="b"&&s.connections==1&&invalidations==1&&pending);if(mode==3)check(!hard&&s.writes==0&&journal.empty());std::cout<<"PASS session case "<<mode<<'\n';}return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
