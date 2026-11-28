#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cmath>
namespace sp {
struct Bounds {int x,y,w,h; bool operator==(const Bounds&)const=default;};
inline Bounds preview_bounds(const std::uint8_t* data,int w,int h,std::size_t stride){
 Bounds full{0,0,w,h};if(!data||w<16||h<16)return full;
 int left=w,top=h,right=-1,bottom=-1;
 for(int y=0;y<h;++y){auto p=data+y*stride;for(int x=0;x<w;++x,p+=3){if(p[0]>12||p[1]>12||p[2]>12){left=std::min(left,x);right=std::max(right,x);top=std::min(top,y);bottom=std::max(bottom,y);}}}
 if(right<left||bottom<top)return full;
 int r=w-1-right,b=h-1-bottom;
 bool cropx=left>=w/12&&r>=w/12&&std::abs(left-r)<=w/8&&right-left+1>=w/8;
 bool cropy=top>=h/12&&b>=h/12&&std::abs(top-b)<=h/8&&bottom-top+1>=h/8;
 return {cropx?left:0,cropy?top:0,cropx?right-left+1:w,cropy?bottom-top+1:h};
}
inline Bounds fit_preview(int w,int h,int target_w=320,int target_h=180){
 if(w<=0||h<=0)return {0,0,target_w,target_h};
 double scale=std::min(double(target_w)/w,double(target_h)/h);
 int fw=std::clamp(int(std::lround(w*scale)),1,target_w),fh=std::clamp(int(std::lround(h*scale)),1,target_h);
 return {(target_w-fw)/2,(target_h-fh)/2,fw,fh};
}
}
