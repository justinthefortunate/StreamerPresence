#include "update_policy.hpp"
#include <iostream>
using namespace sp::updates;
namespace j=boost::json;
void require(bool b){if(!b)throw std::runtime_error("update policy assertion");}
int main(){try{
 require(!should_offer(false,false,false,false,false));
 require(!should_offer(true,true,false,false,false));
 require(!should_offer(true,false,true,false,false));
 require(!should_offer(true,false,false,true,false));
 require(!should_offer(true,false,false,false,true));
 require(should_offer(true,false,false,false,false));
 require(version("1.10.0")>version("1.9.9"));require(!version("01.0.0")&&!version("1.2")&&!version("1.2.3-beta")&&!version("99999.0.0"));
 std::string hash="sha256:"+std::string(64,'a');
 j::object a{{"name",std::string(asset)},{"state","uploaded"},{"browser_download_url","https://github.com/justinthefortunate/StreamerPresence/releases/download/v0.2.0/StreamerPresence-Setup-x64.exe"},{"size",1000},{"digest",hash}};
 j::object r{{"tag_name","v0.2.0"},{"draft",false},{"prerelease",false},{"assets",j::array{a}}};
 require(parse_release(r,"0.1.0").has_value());require(!parse_release(r,"0.2.0"));require(!parse_release(r,"0.3.0"));r["prerelease"]=true;require(!parse_release(r,"0.1.0"));r["prerelease"]=false;
 auto rejected=[&](const j::object& invalid){auto copy=r;copy["assets"]=j::array{invalid};try{parse_release(copy,"0.1.0");}catch(const std::exception&){return true;}return false;};
 auto bad=a;bad["browser_download_url"]="https://evil.example/installer.exe";require(rejected(bad));bad=a;bad["digest"]="";require(rejected(bad));bad=a;bad["size"]=max_installer+1;require(rejected(bad));bad=a;bad["state"]="new";require(rejected(bad));
 r["assets"]=j::array{a,a};bool duplicate=false;try{parse_release(r,"0.1.0");}catch(const std::exception&){duplicate=true;}require(duplicate);
 std::cout<<"PASS update version, pinned repository, digest, size and release policy\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
