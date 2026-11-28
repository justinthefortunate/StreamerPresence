#include "win_camera.hpp"
#include "preview_geometry.hpp"
#include <windows.h>
#include <dshow.h>
#include <cwctype>
#include <algorithm>
#include <memory>
namespace sp {
namespace {template<class T> struct Release {void operator()(T* p)const{if(p)p->Release();}};template<class T>using Com=std::unique_ptr<T,Release<T>>;
struct Apartment{HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);~Apartment(){if(SUCCEEDED(hr))CoUninitialize();}};
using Clock=std::chrono::steady_clock;
double now(){return std::chrono::duration<double>(Clock::now().time_since_epoch()).count();}
}
std::vector<Device> virtual_devices(){Apartment apt;if(FAILED(apt.hr)&&apt.hr!=RPC_E_CHANGED_MODE)throw Fault("Cannot enumerate Windows cameras");
 ICreateDevEnum* raw=nullptr;if(FAILED(CoCreateInstance(CLSID_SystemDeviceEnum,nullptr,CLSCTX_INPROC_SERVER,IID_ICreateDevEnum,reinterpret_cast<void**>(&raw))))throw Fault("Camera enumeration failed");Com<ICreateDevEnum> dev(raw);
 IEnumMoniker* eraw=nullptr;if(dev->CreateClassEnumerator(CLSID_VideoInputDeviceCategory,&eraw,0)!=S_OK)return {};Com<IEnumMoniker> en(eraw);std::vector<Device> found;IMoniker* mr=nullptr;int index=0;
 while(en->Next(1,&mr,nullptr)==S_OK){Com<IMoniker> m(mr);IPropertyBag* braw=nullptr;std::wstring name,id;
 if(SUCCEEDED(m->BindToStorage(nullptr,nullptr,IID_IPropertyBag,reinterpret_cast<void**>(&braw)))){Com<IPropertyBag> bag(braw);VARIANT v;VariantInit(&v);if(SUCCEEDED(bag->Read(L"FriendlyName",&v,nullptr))&&v.vt==VT_BSTR)name=v.bstrVal;VariantClear(&v);}
 IBindCtx* ctxraw=nullptr;if(SUCCEEDED(CreateBindCtx(0,&ctxraw))){Com<IBindCtx> ctx(ctxraw);LPOLESTR p=nullptr;if(SUCCEEDED(m->GetDisplayName(ctx.get(),nullptr,&p))&&p){id=p;CoTaskMemFree(p);}}
 auto lower=name;for(auto& c:lower)c=std::towlower(c);
 if(!id.empty()&&(lower==L"obs virtual camera"||lower==L"streamlabs desktop"||lower==L"streamlabs desktop virtual webcam"||lower==L"streamlabs virtual webcam"||lower==L"streamlabs virtual camera"))found.push_back({index,name,id});++index;
 }
 return found;
}
CameraFeed::CameraFeed(const Settings& s,const Device& d,const std::string& model,std::function<void(const cv::Mat&,float)> preview):live_(s.live),capture_started_(now()),preview_(std::move(preview)){
 worker_=std::jthread([this,s,d,model](std::stop_token stop){try{
  auto list=virtual_devices();auto chosen=resolve_device(list,d.identity);
  if(chosen.match==DeviceMatch::missing)throw Temporary("Selected virtual camera not found");
  if(chosen.match!=DeviceMatch::unique)throw Fault("Selected virtual camera identity is ambiguous");
  Detector detector(model);cv::VideoCapture cap(list.at(chosen.position).index,cv::CAP_DSHOW);if(!cap.isOpened())throw Temporary("Virtual camera not available");
  CameraEvidence timer(s.away,s.back,s.advanced.threshold());cv::Mat frame,thumbnailFrame,display;double last_sample=-10.;
  while(!stop.stop_requested()){
   if(!cap.read(frame)||frame.empty())throw Temporary("Virtual camera stopped supplying frames");double t=now();auto view=s.live?s.live->read():LiveAdvanced::View{s.advanced,0};
   if(t-last_sample<view.value.interval())continue;last_sample=t;
   if(s.live)timer.delays(view.value.away,view.value.back,t);timer.threshold(view.value.threshold(),t);
   cv::resize(frame,thumbnailFrame,{160,90},0,0,cv::INTER_AREA);if(!thumbnailFrame.isContinuous())thumbnailFrame=thumbnailFrame.clone();std::string sig(reinterpret_cast<const char*>(thumbnailFrame.data),thumbnailFrame.total()*thumbnailFrame.elemSize());float score=detector.score(frame);if(now()-t>1.)throw Temporary("Camera processing too slow");auto e=timer.sample(t,sig,score);
   {std::lock_guard lock(mutex_);latest_=e;revision_=view.revision;}auto bounds=preview_bounds(frame.data,frame.cols,frame.rows,frame.step);
   auto fit=fit_preview(bounds.w,bounds.h);display=cv::Mat::zeros(180,320,CV_8UC3);cv::Mat resized;
   cv::resize(frame(cv::Rect(bounds.x,bounds.y,bounds.w,bounds.h)),resized,{fit.w,fit.h},0,0,cv::INTER_LINEAR);
   cv::cvtColor(resized,resized,cv::COLOR_BGR2RGB);resized.copyTo(display(cv::Rect(fit.x,fit.y,fit.w,fit.h)));
   if(view.value.boxes&&e.raw==Flag(true)){
    auto b=project_box(detector.box(),bounds.x,bounds.y,bounds.w,bounds.h,fit.x,fit.y,fit.w,fit.h);
    if(b.valid()&&b.x1-b.x0>=2&&b.y1-b.y0>=2){
     int x0=std::clamp(int(b.x0),0,319),y0=std::clamp(int(b.y0),0,179),x1=std::clamp(int(b.x1),0,319),y1=std::clamp(int(b.y1),0,179);
     cv::Scalar color=e.confirmed==Flag(true)?cv::Scalar(70,230,115):cv::Scalar(255,200,65);
     cv::rectangle(display,{x0,y0},{x1,y1},color,1);
     std::string label="Person "+std::to_string(int(score*100+.5))+"%";
     int baseline=0;auto size=cv::getTextSize(label,cv::FONT_HERSHEY_SIMPLEX,.42,1,&baseline);
     int lx=std::clamp(x0,0,std::max(0,320-size.width-6)),ly=std::max(size.height+5,y0);
     cv::rectangle(display,{lx,ly-size.height-5},{lx+size.width+5,ly+2},color,cv::FILLED);
     cv::putText(display,label,{lx+2,ly-2},cv::FONT_HERSHEY_SIMPLEX,.42,{12,25,18},1,cv::LINE_AA);
    }
   }
   preview_(display,score);
  }
 }catch(const Temporary& e){std::lock_guard lock(mutex_);error_=e.what();latest_.reset();}catch(const std::exception& e){std::lock_guard lock(mutex_);hard_=true;error_=e.what();latest_.reset();}});
}
CameraFeed::~CameraFeed(){worker_.request_stop();if(worker_.joinable())worker_.join();}
Evidence CameraFeed::current(){std::lock_guard lock(mutex_);if(!error_.empty()){if(hard_)throw Fault(error_);throw CameraInterrupted(error_);}if(!latest_){
 if(now()-capture_started_>=60.)throw CameraInterrupted("Camera has not produced detection evidence for one minute");
 return {now(),{}, {}};
 }if(now()-latest_->time>1.5)throw CameraInterrupted("Camera data stale");
 if(live_&&live_->read().revision!=revision_)return {now(),{}, {}};return *latest_;}
}

