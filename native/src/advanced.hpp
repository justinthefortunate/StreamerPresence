#pragma once
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include <stdexcept>
#include <mutex>
#include <cstdint>
namespace sp {
struct Advanced {
 int fps=2,confidence=35,hotkey=0;
 double away=0.,back=0.;
 bool boxes=true,notifications=true,indicators=true,logging=true;
 std::vector<std::string> excluded;
 void normalize(){
  fps=std::clamp(fps,1,5);confidence=std::clamp(confidence,15,80);hotkey=std::clamp(hotkey,0,5);
 }
 double interval()const{return 1./std::clamp(fps,1,5);}
 double threshold()const{return std::clamp(confidence,15,80)/100.;}
 bool excludes(const std::string& scene)const{return std::find(excluded.begin(),excluded.end(),scene)!=excluded.end();}
};
class LiveAdvanced {
 mutable std::mutex mutex_;
 Advanced requested_, active_;
 std::uint64_t revision_=0;
 bool pending_=false;
public:
 struct View {Advanced value;std::uint64_t revision;};
 explicit LiveAdvanced(Advanced a):requested_(a),active_(std::move(a)){}
 void request(Advanced a){a.normalize();std::lock_guard lock(mutex_);requested_=std::move(a);pending_=true;}
 void apply(){std::lock_guard lock(mutex_);if(!pending_)return;if(active_.confidence!=requested_.confidence||active_.away!=requested_.away||active_.back!=requested_.back)++revision_;active_=requested_;pending_=false;}
 View read()const{std::lock_guard lock(mutex_);return {active_,revision_};}
};
struct PersonBox {double x0=0,y0=0,x1=0,y1=0;bool valid()const{return x1>x0&&y1>y0;}};
// Distribution focal loss: expected distance across eight softmax bins.
inline double distance(const float* values){
 double peak=values[0];for(int i=0;i<8;++i){if(!std::isfinite(values[i]))throw std::runtime_error("invalid box distribution");peak=std::max(peak,double(values[i]));}
 double sum=0,weighted=0;for(int i=0;i<8;++i){double p=std::exp(values[i]-peak);sum+=p;weighted+=i*p;}return weighted/sum;
}
inline PersonBox decode_person(const float* data,int index,int stride,int resized_w,int resized_h,int frame_w,int frame_h){
 if(!data||stride<=0||resized_w<=0||resized_h<=0||frame_w<=0||frame_h<=0)throw std::runtime_error("invalid box geometry");
 int grid=416/stride;double cx=(index%grid)*stride+.5*(stride-1),cy=(index/grid)*stride+.5*(stride-1);
 double pad_x=(416-resized_w)/2,pad_y=(416-resized_h)/2;
 auto x=[&](double v){return std::clamp((v-pad_x)*frame_w/resized_w,0.,double(frame_w));};
 auto y=[&](double v){return std::clamp((v-pad_y)*frame_h/resized_h,0.,double(frame_h));};
 return {x(cx-distance(data)*stride),y(cy-distance(data+8)*stride),x(cx+distance(data+16)*stride),y(cy+distance(data+24)*stride)};
}
inline PersonBox project_box(PersonBox b,int x,int y,int w,int h,int dx,int dy,int dw,int dh){
 if(w<=0||h<=0||!b.valid())return {};
 auto px=[&](double n){return dx+std::clamp((n-x)/w,0.,1.)*dw;};auto py=[&](double n){return dy+std::clamp((n-y)/h,0.,1.)*dh;};
 return {px(b.x0),py(b.y0),px(b.x1),py(b.y1)};
}
}
