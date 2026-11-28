#pragma once
#include <boost/json.hpp>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <stdexcept>
namespace sp::updates {
inline constexpr std::string_view repo="justinthefortunate/StreamerPresence";
inline constexpr std::string_view asset="StreamerPresence-Setup-x64.exe";
inline constexpr std::size_t max_installer=64*1024*1024;
struct Release {std::string version,url,digest;std::size_t size;};
inline bool should_offer(bool available,bool checking,bool offered,bool pending,bool closing){
 return available&&!checking&&!offered&&!pending&&!closing;
}
inline std::optional<std::array<unsigned,3>> version(std::string_view s){
 std::array<unsigned,3> out{};
 for(int i=0;i<3;++i){auto end=s.find('.');if((i==2)!=(end==s.npos))return {};
 auto part=s.substr(0,end);if(part.empty()||part.size()>5||(part.size()>1&&part[0]=='0'))return {};
 unsigned n=0;for(char c:part){if(c<'0'||c>'9')return {};n=n*10+unsigned(c-'0');}if(n>65535)return {};out[i]=n;if(i<2)s.remove_prefix(end+1);}
 return out;
}
inline bool digest_ok(std::string_view s){if(s.size()!=71||s.substr(0,7)!="sha256:")return false;for(char c:s.substr(7))if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return false;return true;}
inline std::optional<Release> parse_release(const boost::json::value& value,std::string_view current){
 auto o=value.as_object();auto tag=std::string(o.at("tag_name").as_string());if(o.at("draft").as_bool()||o.at("prerelease").as_bool())return {};
 auto now=version(current);if(!now)throw std::runtime_error("Invalid installed version");
 auto next=tag.size()>1&&tag[0]=='v'?version(std::string_view(tag).substr(1)):std::nullopt;if(!next||*next<=*now)return {};
 std::optional<Release> result;
 for(auto& v:o.at("assets").as_array()){auto& a=v.as_object();if(a.at("name").as_string()!=asset)continue;
 if(result)throw std::runtime_error("Duplicate update installer");
 auto url=std::string(a.at("browser_download_url").as_string());auto hash=std::string(a.at("digest").as_string());auto size=a.at("size").as_int64();
 if(a.at("state").as_string()!="uploaded"||url!="https://github.com/"+std::string(repo)+"/releases/download/"+tag+"/"+std::string(asset)||!digest_ok(hash)||size<=0||size>max_installer)throw std::runtime_error("Invalid release installer metadata");
 result=Release{tag.substr(1),std::move(url),std::move(hash),static_cast<std::size_t>(size)};
 }
 return result;
}
}
