#include "preview_gate.hpp"
#include <iostream>
#include <stdexcept>
using namespace sp;
void check(bool v){if(!v)throw std::runtime_error("preview assertion failed");}
int main(){try{
 PreviewGate gate;
 gate.reset(false);auto first=gate.invalidate();check(!gate.can_approve(first,1.)&&!gate.approve(first,1.));check(gate.publish(first,1.)&&gate.approve(first,1.1)&&gate.approved());std::cout<<"PASS explicit fresh preview approval\n";
 gate.reset(false);first=gate.invalidate();gate.publish(first,1.);auto second=gate.invalidate();check(!gate.publish(first,1.1)&&!gate.approve(first,1.2));check(gate.publish(second,1.2)&&!gate.approve(first,1.3)&&gate.approve(second,1.3));std::cout<<"PASS stale preview cannot authorize replacement capture\n";
 gate.reset(false);first=gate.invalidate();gate.publish(first,1.);check(!gate.can_approve(first,3.)&&!gate.approve(first,3.));std::cout<<"PASS timed out preview cannot authorize\n";
 gate.reset(true);first=gate.invalidate();check(gate.approved()&&!gate.can_approve(first,1.));std::cout<<"PASS saved approval survives normal capture recovery\n";
 gate.reset(false);check(!gate.approved()&&!gate.publish(first,2.));std::cout<<"PASS new session clears previous approval and frames\n";
 return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
