#include "core.hpp"
#include "preview_geometry.hpp"
#include "preview_gate.hpp"
#include <iostream>
#include <vector>
using namespace sp;
void check(bool b){if(!b)throw std::runtime_error("polish assertion failed");}
int main(){
 std::vector<std::uint8_t> frame(320*180*3,0);
 check(preview_bounds(frame.data(),320,180,960)==Bounds{0,0,320,180});
 for(int y=60;y<120;++y)for(int x=120;x<200;++x)frame[(y*320+x)*3+1]=100;
 auto b=preview_bounds(frame.data(),320,180,960);check(b==Bounds{120,60,80,60});check(fit_preview(b.w,b.h)==Bounds{40,0,240,180});
 frame[0]=100;check(preview_bounds(frame.data(),320,180,960)==Bounds{0,0,320,180});
 check(fit_preview(1920,1080)==Bounds{0,0,320,180});check(fit_preview(640,480)==Bounds{40,0,240,180});
 CameraEvidence camera;check(!camera.sample(0,"a",.9).confirmed);check(!camera.sample(1,"b",.9).confirmed);check(camera.sample(2,"c",.9).confirmed==Flag(true));
 check(!camera.sample(3,"d",.1).raw.value());check(camera.sample(4,"e",.1).confirmed==Flag(true));check(camera.sample(5,"f",.1).confirmed==Flag(false));
 check(!camera.sample(6,"f",.1).confirmed);check(!camera.sample(7,"f",.1).confirmed);bool frozen=false;try{camera.sample(8,"f",.1);}catch(const Temporary&){frozen=true;}check(frozen);
 PreviewGate g;g.reset(false);auto id=g.invalidate();g.publish(id,1);check(g.current(id,2));g.invalidate();check(!g.current(id,2));
 check(camera_sample_interval==.5);
 CameraEvidence faster;
 for(int i=0;i<4;++i)check(!faster.sample(i*camera_sample_interval,std::to_string(i),.9).confirmed);
 check(faster.sample(2.,"present",.9).confirmed==Flag(true));
 for(int i=5;i<9;++i)check(faster.sample(i*camera_sample_interval,std::to_string(i),.1).confirmed==Flag(true));
 check(faster.sample(4.5,"away",.1).confirmed==Flag(false));
 std::cout<<"PASS preview geometry, one- and two-Hz timers, frozen frames and stale preview retirement\n";
}
