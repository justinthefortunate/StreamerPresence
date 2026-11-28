#pragma once
#include "core.hpp"
#include <boost/json.hpp>
#include <memory>
#include <vector>
namespace sp {
namespace j=boost::json;
class Rpc { public: virtual ~Rpc()=default; virtual j::value call(const std::string&,const std::string&,j::array={})=0; };
class Tcp final:public Rpc {
 struct Impl; std::unique_ptr<Impl> impl_;
public: explicit Tcp(unsigned short port=28194); ~Tcp() override; j::value call(const std::string&,const std::string&,j::array={}) override;
};
struct Item { std::string id,name; };
struct CameraState { bool running; std::string type,source; bool operator==(const CameraState&) const=default; };
struct Discovery { std::string active; std::vector<Item> scenes,mics,video; CameraState camera; std::string install; };
class Streamlabs final:public Api {
 Rpc& rpc_; std::string camera_;
public:
 explicit Streamlabs(Rpc& r):rpc_(r){}
 Discovery discover(); CameraState camera(); std::string installed(); std::string active(); Snapshot snapshot(const std::string&) override;
 void mute(const std::string&,bool) override; void scene(const std::string&) override; void verify_camera();
 void prepare(const std::string& source,const std::string& mic,const Snapshot& expected,bool allow_configure,const std::string& previous_source={});
};
}
