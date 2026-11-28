#pragma once
#include <string>
#include <vector>
#include <cstddef>
namespace sp {
struct Device { int index; std::wstring name,identity; };
enum class DeviceMatch { missing, unique, ambiguous };
struct DeviceResolution { DeviceMatch match; std::size_t position=0; };
inline DeviceResolution resolve_device(const std::vector<Device>& devices, const std::wstring& pinned) {
 DeviceResolution r{DeviceMatch::missing};
 for(std::size_t i=0;i<devices.size();++i){
  if(devices[i].identity.empty()||(!pinned.empty()&&devices[i].identity!=pinned))continue;
  if(r.match==DeviceMatch::unique)return {DeviceMatch::ambiguous};
  r={DeviceMatch::unique,i};
 }
 return r;
}
}
