#include "updater.hpp"
#include "update_version.hpp"
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <objbase.h>
#include <chrono>
#include <fstream>
#include <vector>
#include <memory>
#include <cwctype>
namespace sp::updates {
namespace {
struct Internet {
 HINTERNET h=nullptr;explicit Internet(HINTERNET v):h(v){if(!h)throw std::runtime_error("HTTPS connection failed");}
 ~Internet(){WinHttpCloseHandle(h);}Internet(const Internet&)=delete;Internet& operator=(const Internet&)=delete;
};
struct Response {DWORD status;std::wstring location;std::vector<unsigned char> body;};
std::wstring wide(const std::string& s){return std::wstring(s.begin(),s.end());}
void require(bool v,const char* m){if(!v)throw std::runtime_error(m);}
Response request(const std::wstring& url,std::size_t limit,std::stop_token stop,bool release_asset){
 URL_COMPONENTS c{};c.dwStructSize=sizeof(c);c.dwHostNameLength=c.dwUrlPathLength=c.dwExtraInfoLength=c.dwUserNameLength=c.dwPasswordLength=DWORD(-1);
 require(WinHttpCrackUrl(url.c_str(),0,0,&c),"Invalid HTTPS URL");
 std::wstring host(c.lpszHostName,c.dwHostNameLength),path(c.lpszUrlPath,c.dwUrlPathLength);
 if(c.dwExtraInfoLength)path.append(c.lpszExtraInfo,c.dwExtraInfoLength);
 require(c.nScheme==INTERNET_SCHEME_HTTPS&&c.nPort==443&&!c.dwUserNameLength&&!c.dwPasswordLength,"Unsafe update URL");
 if(release_asset)require(host==L"github.com"||host==L"release-assets.githubusercontent.com"||host==L"objects.githubusercontent.com","Unexpected update download host");
 else require(host==L"api.github.com","Unexpected update API host");
 require(!stop.stop_requested(),"Update cancelled");
 Internet session(WinHttpOpen(L"StreamerPresence",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0));
 require(WinHttpSetTimeouts(session.h,5000,5000,10000,10000),"Cannot configure update timeouts");
 Internet connection(WinHttpConnect(session.h,host.c_str(),443,0));
 Internet req(WinHttpOpenRequest(connection.h,L"GET",path.c_str(),nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE));
 DWORD policy=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;require(WinHttpSetOption(req.h,WINHTTP_OPTION_REDIRECT_POLICY,&policy,sizeof(policy)),"Cannot enforce HTTPS policy");
 if(!release_asset)require(WinHttpAddRequestHeaders(req.h,L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n",DWORD(-1),WINHTTP_ADDREQ_FLAG_ADD),"Update headers rejected");
 require(WinHttpSendRequest(req.h,WINHTTP_NO_ADDITIONAL_HEADERS,0,WINHTTP_NO_REQUEST_DATA,0,0,0)&&WinHttpReceiveResponse(req.h,nullptr),"Update request failed");
 DWORD status=0,n=sizeof(status);require(WinHttpQueryHeaders(req.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,WINHTTP_HEADER_NAME_BY_INDEX,&status,&n,WINHTTP_NO_HEADER_INDEX),"No update response");
 Response result{status,{},{}};
 if(status>=300&&status<400){n=0;WinHttpQueryHeaders(req.h,WINHTTP_QUERY_LOCATION,WINHTTP_HEADER_NAME_BY_INDEX,nullptr,&n,WINHTTP_NO_HEADER_INDEX);
 require(n>0&&n<65536,"Invalid download redirect");std::vector<wchar_t> loc(n/sizeof(wchar_t)+1);require(WinHttpQueryHeaders(req.h,WINHTTP_QUERY_LOCATION,WINHTTP_HEADER_NAME_BY_INDEX,loc.data(),&n,WINHTTP_NO_HEADER_INDEX),"Invalid redirect");result.location=loc.data();return result;}
 if(status!=200)return result;
 auto deadline=std::chrono::steady_clock::now()+std::chrono::minutes(2);unsigned char chunk[65536];
 while(true){require(!stop.stop_requested()&&std::chrono::steady_clock::now()<deadline,"Update download cancelled or timed out");DWORD got=0;require(WinHttpReadData(req.h,chunk,sizeof(chunk),&got),"Update download interrupted");if(!got)break;require(result.body.size()+got<=limit,"Update exceeds expected size");result.body.insert(result.body.end(),chunk,chunk+got);}
 return result;
}
std::string sha256(std::vector<unsigned char>& bytes){
 BCRYPT_ALG_HANDLE alg=nullptr;require(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0,"SHA-256 unavailable");
 unsigned char digest[32]{};auto status=BCryptHash(alg,nullptr,0,bytes.data(),static_cast<ULONG>(bytes.size()),digest,sizeof(digest));BCryptCloseAlgorithmProvider(alg,0);require(status>=0,"SHA-256 calculation failed");
 std::string result="sha256:";constexpr char hex[]="0123456789abcdef";for(auto b:digest){result+=hex[b>>4];result+=hex[b&15];}return result;
}
}
std::optional<Release> check(std::stop_token stop){
 auto r=request(L"https://api.github.com/repos/justinthefortunate/StreamerPresence/releases/latest",1024*1024,stop,false);
 if(r.status==404)return {}; // no publicly accessible stable release yet
 require(r.status==200,"GitHub update check unavailable");
 return parse_release(boost::json::parse(std::string(r.body.begin(),r.body.end())),SP_VERSION);
}
std::filesystem::path download(const Release& release,std::stop_token stop){
 std::wstring url=wide(release.url);Response r{};
 for(int i=0;i<5;++i){r=request(url,release.size,stop,true);if(r.status==200)break;require(r.status>=300&&r.status<400&&!r.location.empty(),"Installer download failed");url=r.location;}
 require(r.status==200&&r.body.size()==release.size&&sha256(r.body)==release.digest,"Update installer failed SHA-256 verification");
 require(!stop.stop_requested(),"Update cancelled");
 GUID guid{};require(CoCreateGuid(&guid)>=0,"Cannot allocate update location");wchar_t id[40]{};require(StringFromGUID2(guid,id,40)>0,"Cannot allocate update location");
 auto dir=std::filesystem::temp_directory_path()/(std::wstring(L"StreamerPresence-")+id);
 require(std::filesystem::create_directory(dir),"Cannot create update directory");auto file=dir/L"StreamerPresence-Setup-x64.exe";
 try{std::ofstream stream(file,std::ios::binary);stream.write(reinterpret_cast<const char*>(r.body.data()),r.body.size());stream.close();require(bool(stream),"Cannot write installer");return file;}
 catch(...){std::error_code ec;std::filesystem::remove_all(dir,ec);throw;}
}
}
