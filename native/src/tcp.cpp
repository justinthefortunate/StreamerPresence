#include "tcp.hpp"
#include <boost/asio.hpp>
#include <chrono>
#include <thread>
#include <algorithm>
namespace sp {
namespace asio=boost::asio; using asio::ip::tcp; using namespace std::chrono_literals;
struct Tcp::Impl {
 asio::io_context io; tcp::socket socket{io}; asio::steady_timer timer{io}; std::string buffer; unsigned id=0; bool failed=false;
 void close(){failed=true;boost::system::error_code ec;socket.close(ec);}
 template<class Start> void bounded(Start start,std::chrono::steady_clock::time_point deadline){
   if(failed)throw Temporary("Connection unavailable");
   io.restart(); bool timed=false; boost::system::error_code result=asio::error::would_block;
   timer.expires_at(deadline); timer.async_wait([&](auto ec){if(!ec){timed=true;close();}});
   start([&](auto ec){result=ec;timer.cancel();}); io.run();
   if(timed||result){close();throw Temporary(timed?"Streamlabs connection timed out":"Streamlabs connection unavailable");}
 }
};
Tcp::Tcp(unsigned short port):impl_(std::make_unique<Impl>()){
 auto& p=*impl_; p.bounded([&](auto done){p.socket.async_connect({asio::ip::address_v4::loopback(),port},done);},std::chrono::steady_clock::now()+5s);
}
Tcp::~Tcp()=default;
j::value Tcp::call(const std::string& resource,const std::string& method,j::array args){
 auto& p=*impl_; if(p.failed)throw Temporary("Connection unavailable");
 auto id=++p.id; auto wire=j::serialize(j::object{{"jsonrpc","2.0"},{"id",id},{"method",method},{"params",j::object{{"resource",resource},{"args",std::move(args)}}}})+"\n";
 auto deadline=std::chrono::steady_clock::now()+5s;
 try {
  p.bounded([&](auto done){asio::async_write(p.socket,asio::buffer(wire),[done](auto ec,auto){done(ec);});},deadline);
  while(std::chrono::steady_clock::now()<deadline){
   auto pos=p.buffer.find('\n');
   if(pos==std::string::npos){p.bounded([&](auto done){asio::async_read_until(p.socket,asio::dynamic_buffer(p.buffer,4000000),'\n',[done](auto ec,auto){done(ec);});},deadline);continue;}
   auto line=p.buffer.substr(0,pos);p.buffer.erase(0,pos+1);if(line.find_first_not_of(" \r\t")==std::string::npos)continue;
   auto msg=j::parse(line).as_object(); auto rid=msg.if_contains("id");auto err=msg.if_contains("error");
   if((!rid||rid->is_null())&&err&&!err->is_null())throw Fault("Streamlabs rejected request");
   if(!rid||!rid->is_int64()||rid->as_int64()!=id)continue;
   if(err&&!err->is_null())throw Fault("Streamlabs rejected "+resource+"."+method);
   auto result=msg.if_contains("result");return result?*result:j::value(nullptr);
  }
  throw Temporary("Streamlabs response deadline exceeded");
 }catch(...){p.close();throw;}
}
static std::string str(const j::value& v){if(!v.is_string())throw Fault("Unexpected API text value");return std::string(v.as_string());}
static bool boolean(const j::object& o,const char* k){auto v=o.if_contains(k);if(!v||!v->is_bool())throw Fault(std::string("Unknown API state: ")+k);return v->as_bool();}
static std::vector<Item> list(const j::value& v,const char* id,bool video=false){
 if(!v.is_array())throw Fault("Unexpected source list");std::vector<Item> out;
 for(auto& row:v.as_array()){if(!row.is_object())continue;auto& o=row.as_object();auto i=o.if_contains(id),n=o.if_contains("name");if(!i||!n||!i->is_string()||!n->is_string())continue;
 if(video){auto p=o.if_contains("video"),t=o.if_contains("type");if(!p||!p->is_bool()||!p->as_bool()||(t&&t->is_string()&&t->as_string()=="scene"))continue;}
 out.push_back({str(*i),str(*n)});}
 return out;
}
static constexpr auto webcam="VirtualWebcamService";
CameraState Streamlabs::camera(){auto o=rpc_.call(webcam,"state").as_object();auto t=o.if_contains("outputType"),s=o.if_contains("outputSelection");if(!t)throw Fault("Unknown camera output mode");return {boolean(o,"running"),t->is_string()?str(*t):j::serialize(*t),s&&s->is_string()?str(*s):""};}
std::string Streamlabs::installed(){return str(rpc_.call(webcam,"getInstallStatus"));}
std::string Streamlabs::active(){return str(rpc_.call("ScenesService","activeSceneId"));}
Discovery Streamlabs::discover(){auto a=active();Discovery d{a,list(rpc_.call("ScenesService","getScenes"),"id"),list(rpc_.call("AudioService","getSourcesForCurrentScene"),"sourceId"),list(rpc_.call("SourcesService","getSources"),"sourceId",true),camera(),installed()};if(active()!=a)throw ManualRead("Scene changed during discovery");return d;}
Snapshot Streamlabs::snapshot(const std::string& mic){
 verify_camera();auto a=active();auto rows=rpc_.call("AudioService","getSourcesForCurrentScene");if(!rows.is_array())throw Fault("Unknown audio state");
 std::optional<bool> muted;
 for(auto& row:rows.as_array()){auto& o=row.as_object();auto id=o.if_contains("sourceId");if(id&&id->is_string()&&str(*id)==mic){if(muted.has_value())throw Fault("Selected microphone identity is ambiguous");muted=boolean(o,"muted");}}
 if(active()!=a)throw ManualRead("Scene changed during status check");
 if(!muted.has_value())throw MissingMic(a);
 return {a,*muted};
}
void Streamlabs::mute(const std::string& mic,bool b){rpc_.call("SourcesService","setMuted",{mic,b});}
void Streamlabs::scene(const std::string& id){rpc_.call("ScenesService","makeSceneActive",{id});}
void Streamlabs::verify_camera(){if(camera_.empty())return;auto s=camera();if(s.type!="2"||s.source!=camera_)throw Fault("Virtual webcam output changed");if(!s.running)throw CameraInterrupted("Virtual webcam stopped");}
void Streamlabs::prepare(const std::string& source,const std::string& mic,const Snapshot& expected,bool allow_configure,const std::string& previous_source){
 camera_.clear();if(snapshot(mic)!=expected)throw ManualRead("Scene or microphone changed during setup");auto d=discover();
 if(d.install!="installed")throw Fault("Install the official virtual webcam in Streamlabs Settings > Virtual Webcam, then retry");
 if(!std::any_of(d.video.begin(),d.video.end(),[&](auto& x){return x.id==source;}))throw Fault("Selected video source missing");
 auto s=d.camera; auto wanted=[&](const CameraState& c){return c.type=="2"&&c.source==source;};
 if(!wanted(s)){
  if(!allow_configure)throw Fault("Virtual webcam output differs; stop the virtual webcam and confirm setup again");
  if(s.running){
   if(previous_source.empty()||s.type!="2"||s.source!=previous_source)throw Fault("Virtual webcam output changed outside Streamer Presence; check camera settings");
   if(snapshot(mic)!=expected||camera()!=s)throw ManualRead("Streamlabs changed before camera reconfiguration");
   try{
    rpc_.call(webcam,"stop");bool stopped=false;
    for(int i=0;i<10;i++){s=camera();if(s.type!="2"||s.source!=previous_source)throw Fault("Camera output changed while stopping");if(!s.running){stopped=true;break;}std::this_thread::sleep_for(300ms);}
    if(!stopped)throw Fault("Camera stop not verified");
   }catch(...){throw Fault("Virtual webcam stop uncertain; check Streamlabs before retrying");}
  }
  if(snapshot(mic)!=expected||camera()!=s)throw ManualRead("Streamlabs changed during setup");
  try{rpc_.call(webcam,"update",{2,source});for(int i=0;i<10;i++){s=camera();if(s.running)throw Fault("Unexpected camera startup");if(wanted(s))break;std::this_thread::sleep_for(300ms);}if(!wanted(s))throw Fault("Source selection not verified");}catch(...){throw Fault("Virtual webcam selection uncertain; check Streamlabs before retrying");}
 }
 if(!s.running){if(snapshot(mic)!=expected||camera()!=s)throw ManualRead("Streamlabs changed before camera startup");try{rpc_.call(webcam,"start");for(int i=0;i<10;i++){s=camera();if(!wanted(s))throw Fault("Camera selection changed");if(s.running)break;std::this_thread::sleep_for(500ms);}if(!s.running)throw Fault("Camera start not verified");}catch(...){throw Fault("Virtual webcam startup uncertain; check Streamlabs before retrying");}}
 camera_=source;verify_camera();if(snapshot(mic)!=expected)throw ManualRead("Stream state changed during setup");
}
}
