#include "tcp.hpp"
#include <boost/asio.hpp>
#include <iostream>
#include <thread>
using namespace sp; namespace a=boost::asio; using a::ip::tcp;
void ensure(bool b){if(!b)throw std::runtime_error("assertion failed");}
template<class F> void fails(F f){try{f();}catch(const Fault&){return;}throw std::runtime_error("expected fault");}
struct Fake:Rpc{
 std::string active="g",source="",type="3";bool muted=false,running=false,lose=false,missing=false,duplicate=false;int writes=0;
 j::value call(const std::string&,const std::string& m,j::array args)override{
  if(m=="activeSceneId")return j::value(active);
  if(m=="getScenes")return j::array{j::object{{"id","g"},{"name","Gameplay"}},j::object{{"id","b"},{"name","BRB"}}};
  if(m=="getSourcesForCurrentScene"){j::array a;if(!missing)a.push_back(j::object{{"sourceId","mic"},{"name","Mic/Aux"},{"muted",muted}});if(duplicate)a.push_back(a[0]);return a;}
  if(m=="getSources")return j::array{j::object{{"sourceId","v"},{"name","Webcam"},{"video",true},{"type","media"}}};
  if(m=="state")return j::object{{"running",running},{"outputType",std::stoi(type)},{"outputSelection",source}};
  if(m=="getInstallStatus")return j::value("installed");
  ++writes;if(m=="update"){type=std::to_string(args[0].as_int64());source=std::string(args[1].as_string());}
  else if(m=="start"){running=true;if(lose)throw Temporary("lost response");}
  else if(m=="setMuted")muted=args[1].as_bool();else if(m=="makeSceneActive")active=std::string(args[0].as_string());else throw Fault("unexpected request");return nullptr;
 }
};
int main(){int n=0;auto test=[&](const char* name,auto f){f();++n;std::cout<<"PASS "<<name<<'\n';};try{
 test("discover and setup",[]{Fake f;Streamlabs s(f);auto d=s.discover();ensure(d.scenes.size()==2&&d.video.size()==1);s.prepare("v","mic",{"g",false},true);ensure(f.running&&f.type=="2"&&f.writes==2);});
 test("already running needs no writes",[]{Fake f;f.type="2";f.source="v";f.running=true;Streamlabs s(f);s.prepare("v","mic",{"g",false},true);ensure(f.writes==0);});
 test("recovery refuses changed output",[]{Fake f;Streamlabs s(f);fails([&]{s.prepare("v","mic",{"g",false},false);});ensure(f.writes==0);});
 test("recovery starts only camera",[]{Fake f;f.type="2";f.source="v";Streamlabs s(f);s.prepare("v","mic",{"g",false},false);ensure(f.writes==1&&f.running);});
 test("lost startup acknowledgement",[]{Fake f;f.type="2";f.source="v";f.lose=true;Streamlabs s(f);bool hard=false;try{s.prepare("v","mic",{"g",false},false);}catch(const Temporary&){}catch(const Fault&){hard=true;}ensure(hard&&f.writes==1);});
 test("never change running output",[]{Fake f;f.running=true;Streamlabs s(f);fails([&]{s.prepare("v","mic",{"g",false},true);});ensure(f.writes==0);});
 test("changed baseline refuses setup",[]{Fake f;f.muted=true;Streamlabs s(f);fails([&]{s.prepare("v","mic",{"g",false},true);});ensure(f.writes==0);});
 test("missing mic typed read-only condition",[]{Fake f;f.missing=true;Streamlabs s(f);bool hold=false;try{s.snapshot("mic");}catch(const MissingMic& e){hold=e.scene=="g";}ensure(hold&&f.writes==0);});
 test("duplicate microphone identity fails closed",[]{Fake f;f.duplicate=true;Streamlabs s(f);bool hard=false;try{s.snapshot("mic");}catch(const Temporary&){}catch(const Fault&){hard=true;}ensure(hard&&f.writes==0);});
 test("full cycle with native TCP API adapter",[]{Fake f;Streamlabs s(f);s.prepare("v","mic",{"g",false},true);Evidence e{10,true,true};Controller c(s,[&]{return e;},[]{return 10.;},[]{},"mic",{"g",false},"b");c.arm();e={10,false,false};c.tick();ensure(f.active=="b"&&f.muted);e={10,true,true};c.tick();ensure(f.active=="g"&&!f.muted&&f.writes==6);});
 test("real localhost socket framing and persistence",[]{a::io_context io;tcp::acceptor acc(io,{a::ip::address_v4::loopback(),0});auto port=acc.local_endpoint().port();std::exception_ptr server_error;std::thread server([&]{try{tcp::socket sock(io);acc.accept(sock);std::string buf;for(int i=1;i<=121;i++){a::read_until(sock,a::dynamic_buffer(buf),'\n');auto pos=buf.find('\n');auto req=j::parse(buf.substr(0,pos)).as_object();buf.erase(0,pos+1);ensure(req.at("id").as_int64()==i&&req.at("method").as_string()=="state"&&req.at("params").as_object().at("resource").as_string()=="Test");auto wire=j::serialize(j::object{{"jsonrpc","2.0"},{"id",i},{"result",i}})+"\n";if(i==1){std::string extra="{\"jsonrpc\":\"2.0\",\"method\":\"event\"}\n";a::write(sock,a::buffer(extra));}a::write(sock,a::buffer(wire.data(),wire.size()/2));a::write(sock,a::buffer(wire.data()+wire.size()/2,wire.size()-wire.size()/2));}}catch(...){server_error=std::current_exception();}});try{Tcp client(port);for(int i=1;i<=121;i++)ensure(client.call("Test","state").as_int64()==i);}catch(...){server.join();throw;}server.join();if(server_error)std::rethrow_exception(server_error);});
 std::cout<<n<<" checks passed\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
