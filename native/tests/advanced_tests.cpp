#include "core.hpp"
#include "status_presentation.hpp"
#include <iostream>
using namespace sp;
void check(bool b){if(!b)throw std::runtime_error("advanced settings regression");}
struct Sim:Api{
 Snapshot s{"g",false};int writes=0;
 Snapshot snapshot(const std::string&)override{return s;}
 void mute(const std::string&,bool v)override{++writes;s.muted=v;}
 void scene(const std::string& id)override{++writes;s.scene=id;}
};
int main(){try{
 check(present_status("Active - normal stream").tone==StatusTone::normal);check(present_status("Active - BRB, microphone muted").tone==StatusTone::brb);check(present_status("Manual override - waiting for confirmed presence").tone==StatusTone::manual);check(present_status("Paused").tone==StatusTone::idle);check(present_status("Paused: command failed").tone==StatusTone::warning);check(present_status("Open Streamlabs Desktop and click Refresh. Connection refused").detail.find("Connection refused")!=std::string::npos);
 check(confirm_decision(ConfirmChoice::dismiss,false).proceed&&confirm_decision(ConfirmChoice::dismiss,false).remember);check(!confirm_decision(ConfirmChoice::dismiss,true).proceed&&confirm_decision(ConfirmChoice::dismiss,true).remember);check(!confirm_decision(ConfirmChoice::cancel,false).proceed&&!confirm_decision(ConfirmChoice::cancel,false).remember);check(confirm_decision(ConfirmChoice::proceed,true).proceed&&!confirm_decision(ConfirmChoice::proceed,true).remember);
 Advanced a;check(a.fps==2&&a.confidence==35&&a.boxes&&a.notifications&&a.indicators&&a.logging&&a.hotkey==0&&a.excluded.empty());
 for(int fps=1;fps<=5;++fps){a.fps=fps;CameraEvidence e(2,2,.35);for(int i=0;i<2*fps;++i)check(!e.sample(double(i)/fps,std::to_string(i),.9).confirmed);check(e.sample(2,"present",.9).confirmed==Flag(true));}
 CameraEvidence sensitive(2,2,.7);check(sensitive.sample(0,"a",.6).raw==Flag(false));check(sensitive.sample(1,"b",.8).raw==Flag(true));
 a.fps=9;a.confidence=0;a.hotkey=9;a.normalize();check(a.fps==5&&a.confidence==15&&a.hotkey==5);
 float d[32];for(int i=0;i<32;++i)d[i]=(i%8==3)?20.f:-20.f;auto box=decode_person(d,26*13+13,16,416,234,1920,1080);check(box.valid());auto projected=project_box(box,0,0,1920,1080,0,0,320,180);check(projected.valid()&&projected.x0>=0&&projected.x1<=320);
 auto cropped=project_box({120,60,200,120},120,60,80,60,40,0,240,180);check(cropped.x0==40&&cropped.y0==0&&cropped.x1==280&&cropped.y1==180);
 Sim api;Evidence ev{0,true,true};a.excluded={"x"};Controller controller(api,[&]{return ev;},[]{return 0.;},[]{}, "m",api.s,"b",{},a);controller.arm();
 api.s.scene="x";controller.tick();ev={0,false,false};controller.tick();check(api.writes==0&&controller.status().find("Excluded scene")!=std::string::npos);
 api.s.scene="g";controller.tick();controller.tick();check(api.writes==0);ev={0,true,true};controller.tick();ev={0,false,false};controller.tick();check(api.writes==2);ev={0,true,true};controller.tick();check(api.writes==4&&!api.s.muted);
 LiveAdvanced live(Advanced{});Advanced new_settings;new_settings.fps=5;new_settings.confidence=70;new_settings.boxes=false;new_settings.excluded={"g"};
 live.request(new_settings);check(live.read().value.fps==2&&live.read().revision==0);
 live.apply();check(live.read().value.fps==5&&!live.read().value.boxes&&live.read().revision==1&&live.read().value.excludes("g"));
 new_settings.boxes=true;live.request(new_settings);live.apply();check(live.read().revision==1);
 CameraEvidence changing(2,2,.35);changing.sample(0,"0",.6);changing.sample(1,"1",.6);check(changing.sample(2,"2",.6).confirmed==Flag(true));changing.threshold(.7,2.1);check(!changing.sample(2.1,"3",.6).confirmed);changing.sample(3.1,"4",.6);check(changing.sample(4.2,"5",.6).confirmed==Flag(false));
 Sim dynamic;Evidence dyn{0,true,true};Controller c(dynamic,[&]{return dyn;},[]{return 0.;},[]{}, "m",dynamic.s,"b");c.arm();c.set_advanced(new_settings);dyn={0,false,false};c.tick();check(dynamic.writes==0);c.set_advanced(Advanced{});dyn={0,true,true};c.tick();dyn={0,false,false};c.tick();check(dynamic.writes==2);dyn={0,true,true};c.tick();check(dynamic.writes==4);
 CameraEvidence live_timing(2,2,.35);check(!live_timing.sample(0,"a",.9).confirmed);live_timing.delays(0,0,.5);check(live_timing.sample(.5,"b",.9).confirmed==Flag(true));check(live_timing.sample(1,"c",.1).confirmed==Flag(false));live_timing.delays(2,2,1.5);check(!live_timing.sample(1.5,"d",.9).confirmed);check(!live_timing.sample(2.5,"e",.9).confirmed);check(live_timing.sample(3.5,"f",.9).confirmed==Flag(true));check(!live_timing.sample(4,"f",.1).confirmed);
 new_settings.away=1.;new_settings.back=2.;live.request(new_settings);live.apply();check(live.read().revision==2&&live.read().value.away==1.);
 std::cout<<"PASS live settings, confidence reset and live exclusions\\n";
 std::cout<<"PASS advanced defaults, 1-5 FPS timing, sensitivity, person box geometry and excluded scenes\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
