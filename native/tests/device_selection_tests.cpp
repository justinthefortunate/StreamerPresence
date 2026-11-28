#include "device_selection.hpp"
#include <stdexcept>
#include <iostream>
using namespace sp;
void check(bool x){if(!x)throw std::runtime_error("camera selection assertion failed");}
int main(){try{
 const Device a{0,L"OBS Virtual Camera",L"obs-id"}, b{1,L"Streamlabs Desktop",L"sl-id"};
 check(resolve_device({},L"").match==DeviceMatch::missing);
 check(resolve_device({a},L"").match==DeviceMatch::unique);
 check(resolve_device({a,b},L"").match==DeviceMatch::ambiguous);
 auto selected=resolve_device({a,b},b.identity);check(selected.match==DeviceMatch::unique&&selected.position==1);
 auto reordered=resolve_device({{0,b.name,b.identity},{1,a.name,a.identity}},b.identity);check(reordered.match==DeviceMatch::unique&&reordered.position==0);
 check(resolve_device({a},b.identity).match==DeviceMatch::missing);
 check(resolve_device({a,b,{2,b.name,b.identity}},b.identity).match==DeviceMatch::ambiguous);
 std::cout<<"PASS camera choice, stable identity, missing device and duplicate identity checks\n";
 return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
