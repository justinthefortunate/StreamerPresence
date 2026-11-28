#include "core.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <vector>
using namespace sp;
void ensure(bool b){if(!b) throw std::runtime_error("assertion failed");}
template<class F> void throws(F f){bool caught=false;try{f();}catch(const Fault&){caught=true;}ensure(caught);}
struct Fake:Api {
    Snapshot state{"g",false}; std::vector<std::string> ops; bool lost=false, missing=false, ignore=false, race=false; std::function<void()> after_scene=[]{};
    Snapshot snapshot(const std::string&) override { if(race){race=false;throw ManualRead("scene changed");}if(missing) throw MissingMic(state.scene); return state; }
    void mute(const std::string&,bool b) override {ops.push_back(b?"mute":"unmute");if(!ignore)state.muted=b;if(lost)throw Temporary("lost acknowledgement");}
    void scene(const std::string& id) override {ops.push_back(id);if(!ignore)state.scene=id;after_scene();}
};
struct Fixture {Fake api; double now=10; Evidence e{10,true,true}; Controller c;
    Fixture(bool muted=false):c(api,[&]{return e;},[&]{return now;},[]{},"mic",{"g",muted},"b"){api.state.muted=muted;c.arm();}
    void set(bool b){e={now,b,b};}
};
int main(int argc,char**argv){int n=0; auto test=[&](const char* name,auto f){try{f();++n;std::cout<<"PASS "<<name<<'\n';}catch(const std::exception& e){std::cerr<<"FAIL "<<name<<": "<<e.what()<<'\n';std::exit(1);}};
 test("zero-second absence and return",[]{Presence p(0,0);ensure(p.update(false,0)==Flag(false));ensure(p.update(true,.5)==Flag(true));ensure(!p.update({},1));ensure(!p.state());ensure(p.update(false,1.5)==Flag(false));});
 test("zero-second delays independently",[]{Presence p(0,2);ensure(p.update(false,0)==Flag(false));ensure(!p.update(true,.5));ensure(!p.update(true,1.5));ensure(p.update(true,2.5)==Flag(true));Presence q(2,0);ensure(q.update(true,0)==Flag(true));ensure(!q.update(false,.5));ensure(!q.update(false,1.5));ensure(q.update(false,2.5)==Flag(false));});
 test("zero delays still reject duplicate frames",[]{CameraEvidence c(0,0);ensure(c.sample(0,"first",.9).confirmed==Flag(true));ensure(!c.sample(.5,"first",.1).confirmed);ensure(c.sample(1,"second",.1).confirmed==Flag(false));ensure(!c.sample(1.5,"second",.9).confirmed);throws([]{Presence p(-.5,0);});throws([]{Presence p(0,-.5);});});
 test("two-second absence",[]{Presence p;for(int i=0;i<4;i++)ensure(!p.update(false,i*.5));ensure(p.update(false,2)==Flag(false));});
 test("five-second configurable absence",[]{Presence p(5,2);for(int i=0;i<10;i++)ensure(!p.update(false,i*.5));ensure(p.update(false,5)==Flag(false));});
 test("return confirmation",[]{Presence p;for(int i=0;i<4;i++)ensure(!p.update(true,i*.5));ensure(p.update(true,2)==Flag(true));});
 test("short misses",[]{Presence p;for(int i=0;i<=4;i++)p.update(true,i*.5);p.update(false,2.5);p.update(false,3);p.update(true,3.5);ensure(p.state()==Flag(true));});
 test("unknown resets",[]{Presence p;for(int i=0;i<=4;i++)p.update(true,i*.5);p.update({},2.5);ensure(!p.state());});
 test("gap resets",[]{Presence p;for(int i=0;i<=4;i++)p.update(true,i*.5);p.update(false,4);ensure(!p.state());});
 test("frozen placeholder never triggers two-second absence",[]{CameraEvidence c;for(int i=0;i<=4;i++)c.sample(i*.5,std::to_string(i),.9);c.sample(2.5,"stopped",.1);for(int i=6;i<11;i++)ensure(!c.sample(i*.5,"stopped",.1).confirmed);throws([&]{c.sample(5.5,"stopped",.1);});});
 test("round trip and no repeated writes",[]{Fixture f;f.set(false);f.c.tick();f.c.tick();f.set(true);f.c.tick();f.c.tick();ensure(f.api.ops==std::vector<std::string>{"mute","b","g","unmute"});ensure(f.c.recoverable());});
 test("preserve original mute",[]{Fixture f(true);f.set(false);f.c.tick();f.set(true);f.c.tick();ensure(f.api.ops==std::vector<std::string>{"b","g"});ensure(f.api.state.muted);});
 test("stale evidence",[]{Fixture f;f.now=12;throws([&]{f.c.tick();});ensure(f.api.ops.empty()&&f.c.recoverable());});
 test("manual scene adoption",[]{Fixture f;f.api.state.scene="other";f.c.tick();f.set(false);f.c.tick();f.set(true);f.c.tick();ensure(f.api.ops==std::vector<std::string>{"mute","b","other","unmute"}&&f.c.recoverable());});
 test("manual mute survives departure",[]{Fixture f;f.api.state.muted=true;f.c.tick();f.set(false);f.c.tick();f.set(true);f.c.tick();ensure(f.api.ops==std::vector<std::string>{"b","g"}&&f.api.state.muted);});
 test("manual unmute adopted in normal scene",[]{Fixture f(true);f.api.state.muted=false;f.c.tick();f.set(false);f.c.tick();f.set(true);f.c.tick();ensure(f.api.ops==std::vector<std::string>{"mute","b","g","unmute"});});
 test("manual BRB not owned",[]{Fixture f;f.api.state={"b",true};f.set(false);f.c.tick();f.set(true);f.c.tick();ensure(f.api.ops.empty()&&!f.c.away());f.api.state={"other",true};f.c.tick();f.c.tick();f.set(false);f.c.tick();f.set(true);f.c.tick();ensure(f.api.ops==std::vector<std::string>{"b","other"});});
 test("manual scene during auto BRB relinquishes",[]{Fixture f;f.set(false);f.c.tick();f.api.state.scene="other";f.c.tick();f.c.tick();ensure(f.api.ops.size()==2&&!f.c.away());f.set(true);f.c.tick();f.set(false);f.c.tick();f.set(true);f.c.tick();ensure(f.api.ops==std::vector<std::string>{"mute","b","unmute","mute","b","other","unmute"}&&!f.api.state.muted);});
 test("scene override preserves preexisting mute",[]{Fixture f(true);f.set(false);f.c.tick();f.api.state.scene="other";f.c.tick();f.set(true);f.c.tick();ensure(f.api.ops==std::vector<std::string>{"b"}&&f.api.state.muted);});
 test("scene override then manual mic unmute",[]{Fixture f;f.set(false);f.c.tick();f.api.state.scene="other";f.c.tick();ensure(!f.c.recoverable());f.api.state.muted=false;f.c.tick();f.set(true);f.c.tick();ensure(f.api.ops==std::vector<std::string>{"mute","b"}&&!f.api.state.muted&&f.c.recoverable());});
 test("scene override then microphone unavailable",[]{Fixture f;f.set(false);f.c.tick();f.api.state.scene="other";f.c.tick();f.api.missing=true;f.c.tick();f.api.missing=false;f.set(true);f.c.tick();f.c.tick();ensure(f.api.ops==std::vector<std::string>{"mute","b"}&&f.api.state.muted);});
 test("scene changes while absent do not fight",[]{Fixture f;f.api.state.scene="other";f.set(false);f.c.tick();f.c.tick();ensure(f.api.ops.empty());f.set(true);f.c.tick();f.set(false);f.c.tick();ensure(f.api.ops.size()==2);});
 test("read-only scene race retries",[]{Fixture f;f.api.race=true;f.c.tick();ensure(f.api.ops.empty());f.set(false);f.c.tick();ensure(f.api.ops.size()==2);});
 test("manual unmute while away",[]{Fixture f;f.set(false);f.c.tick();f.api.state.muted=false;f.set(true);f.c.tick();f.c.tick();ensure(f.api.ops.size()==2&&!f.c.away()&&!f.api.state.muted);});
 test("lost acknowledgement never replayed",[]{Fixture f;f.api.lost=true;f.set(false);throws([&]{f.c.tick();});throws([&]{f.c.tick();});ensure(f.api.ops.size()==1&&!f.c.recoverable());});
 test("missing mic holds and resumes",[]{Fixture f;f.api.missing=true;f.set(false);f.c.tick();ensure(f.api.ops.empty());f.api.missing=false;f.api.state.scene="other";f.c.tick();f.c.tick();ensure(f.api.ops.empty());f.set(true);f.c.tick();f.set(false);f.c.tick();f.set(true);f.c.tick();ensure(f.api.ops==std::vector<std::string>{"mute","b","other","unmute"});});
 test("missing mic after dispatched scene remains uncertain",[]{Fixture f;f.api.after_scene=[&]{f.api.missing=true;};f.set(false);throws([&]{f.c.tick();});ensure(f.api.ops.size()==2&&!f.c.recoverable());});
 test("unconfirmed absence",[]{Fixture f;f.e={10,false,true};f.c.tick();ensure(f.api.ops.empty());});
 test("unknown while away",[]{Fixture f;f.set(false);f.c.tick();f.e={10,{},{}};f.c.tick();ensure(f.api.ops.size()==2&&!f.c.recoverable());});
 test("presence changes before unmute",[]{Fixture f;f.set(false);f.c.tick();f.set(true);f.api.after_scene=[&]{f.set(false);};throws([&]{f.c.tick();});ensure(f.api.state.muted&&f.api.ops.size()==3);});
 test("write verification fails closed",[]{Fixture f;f.api.ignore=true;f.set(false);throws([&]{f.c.tick();});ensure(f.api.ops.size()==1&&!f.c.recoverable());});
 test("pause leaves state unchanged",[]{Fixture f;f.set(false);f.c.pause();throws([&]{f.c.tick();});ensure(f.api.ops.empty()&&!f.c.recoverable());});
 test("12-hour presence timing at 2 FPS",[]{
  CameraEvidence c(2.,2.);int changes=0;Flag last;
  for(int i=0;i<86400;++i){
   const double t=i*.5,phase=std::fmod(t,600.);
   const bool present=phase<120.||phase>=180.;
   auto e=c.sample(t,std::to_string(i),present?.95:.05);
   ensure(e.raw==Flag(present));
   if(e.confirmed&&e.confirmed!=last){++changes;last=e.confirmed;}
   if((phase>=2.5&&phase<120.)||(phase>=122.5&&phase<180.)||phase>=182.5)
    ensure(e.confirmed==Flag(present));
  }
  ensure(changes==145&&last==Flag(true));
 });
 if(argc!=2)return 2;
 for(int k=1;k<=2;k++){test(k==1?"synthetic 1 score replay":"synthetic 2 score replay",[&]{std::ifstream file(std::string(argv[1])+"/synthetic"+std::to_string(k)+"_scores.csv");ensure(bool(file));std::string line;std::getline(file,line);Presence p(5,2);std::vector<std::pair<double,bool>> changes;int count=0;while(std::getline(file,line)){std::istringstream s(line);std::string a,b;std::getline(s,a,',');std::getline(s,b,',');double t=std::stod(a);auto change=p.update(std::stod(b)>=.35,t);if(change)changes.emplace_back(t,*change);++count;}ensure(count>50);for(auto [t,v]:changes)std::cout<<"  "<<t<<"s "<<(v?"PRESENT":"ABSENT")<<'\n';ensure(changes.size()==2&&changes[0].second==(k==2)&&changes[1].second==(k==1));ensure(std::abs(changes[1].first-(k==1?13.5:29.))<=.5);});}
 std::cout<<n<<" checks passed\n";
}
