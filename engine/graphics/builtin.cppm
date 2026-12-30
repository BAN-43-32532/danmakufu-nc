export module dnc.engine.graphics.builtin;
import std;

export namespace engine::graphics::builtin {
inline std::string const no_cache{};

struct Bytecode {
  std::array<std::span<std::byte const>, 4>          vertices{};
  std::span<std::byte const>                         pixel{}, skin{}, present{};
  long                                               status{};
  static constexpr unsigned                          path_count{3};
  std::array<std::span<std::byte const>, path_count> specialized{};

  [[nodiscard]] auto select(unsigned path) const noexcept -> std::span<std::byte const> {
    return path && path <= path_count && !specialized[path - 1].empty() ? specialized[path - 1] : pixel;
  }
};

// Device-independent SM5 code is immutable for the lifetime of the executable.
[[nodiscard]] auto bytecode(std::string const& directory = no_cache) -> Bytecode const&;

// The original library remains the fallback for effects and legacy constant buffers.
[[nodiscard]] auto optimized(std::string const& directory = no_cache) -> Bytecode const&;

inline constexpr std::string_view source = R"(
cbuffer Scene : register(b0) {
 row_major float4x4 projection;
 row_major float4x4 model_view;
 uint4 control;
 float4 fog_color;
 float4 options;
 float4 pixel_scale;
 float4 hdr_params;
 float4 hdr_balance;
#ifdef DNC_PATH
 float4 inv_tex_size;
#endif
};
Texture2D atlas : register(t0);
Texture2D backdrop : register(t1);
SamplerState point_clamp : register(s8);
SamplerState linear_clamp : register(s9);
SamplerState anisotropic_wrap : register(s10);
SamplerState point_wrap : register(s11);
SamplerState linear_wrap : register(s12);
SamplerState anisotropic_base : register(s13);

struct Vertex {
 float4 position : SV_Position;
 float2 uv : TEXCOORD;
 float4 color : COLOR;
 nointerpolation uint mode : TEXCOORD1;
 float fog : TEXCOORD2;
 nointerpolation float4 bounds : TEXCOORD3;
};
float fog_amount(float z){
 if(options.w==0)return 0;
 return options.y==0 ? (z>=options.x ? 1.0 : 0.0) : saturate((z-options.x)*options.y);
}
Vertex vs_main(float3 pos:POSITION,float2 uv:TEXCOORD,float4 color:COLOR){
 Vertex v;
 v.position=mul(float4(pos,1),projection);
 v.uv=uv;
 v.color=color;
 v.mode=control.x;
 v.fog=0;
 v.bounds=hdr_params;
 if(options.w>0){float4 eye=mul(float4(pos,1),model_view);v.fog=eye.z;}
 return v;
}
float2 corner(uint id){
 return float2(id==1 || id>=4,id==2 || id==3 || id==5);
}
Vertex vs_sprite(uint id:SV_VertexID,float3 pos:POSITION,float2 size:TEXCOORD0,float3 anchor:TEXCOORD1,
 float4 rect:TEXCOORD2,float4 color:COLOR0,uint mode:TEXCOORD3,float4 bottom:COLOR1){
 float2 t=corner(id);
 // Four transformed corners in strip order. Select exact CPU results (including
 // UV endpoints), so rotation, camera and the half-pixel bias are rounded once.
 if(mode==4){
   float2 a=t.x!=0?float2(pos.z,size.x):pos.xy;
   float2 b=t.x!=0?anchor.yz:float2(size.y,anchor.x);
   float2 uv=float2(t.x!=0?rect.z:rect.x,t.y!=0?rect.w:rect.y);
   Vertex v=vs_main(float3(t.y!=0?b:a,0),uv,color);
   v.bounds=float4(min(rect.xy,rect.zw),max(rect.xy,rect.zw));
   return v;
 }
 float2 d=t*size-anchor.xy;
 float s,c;
 sincos(anchor.z,s,c);
 pos.xy+=float2(c*d.x-s*d.y,s*d.x+c*d.y);
 Vertex v=vs_main(pos,lerp(rect.xy,rect.zw,t),mode==3?lerp(color,bottom,t.y):color);
 v.bounds=float4(min(rect.xy,rect.zw),max(rect.xy,rect.zw));
 v.mode=mode;
 return v;
}
Vertex vs_mesh(float3 pos:POSITION,float2 uv:TEXCOORD,float4 color:COLOR){
 float4 eye=mul(float4(pos,1),model_view);
 Vertex v=vs_main(pos,uv,color);
 v.position=mul(eye,projection);
 v.fog=eye.z;
 return v;
}
float4 cubic(float t){
 float t2=t*t,t3=t*t2;
 return float4(-t+2*t2-t3,2-5*t2+3*t3,t+4*t2-3*t3,-t2+t3)*0.5;
}
void cubic_axis(float p,out float3 positions,out float3 weights){
 float4 w=cubic(frac(p-0.5));
 weights=float3(w.x,w.y+w.z,w.w);
 positions=floor(p-0.5)+float3(-0.5,0.5+w.z/max(weights.y,1e-6),2.5);
}
float4 covered_texel(float2 uv){
 float4 c=atlas.SampleLevel(point_wrap,uv,0);
 c.rgb*=c.a;
 return c;
}
float4 straight_color(float4 sum){
 sum.a=saturate(sum.a);
 sum.rgb=sum.a>1e-5?max(sum.rgb,0)/sum.a:0;
 return sum;
}
// A hardware linear tap mixes hidden RGB before alpha can be applied.
// Reconstruct mixed coverage from point samples, leaving solid interiors cheap.
float4 filtered(float2 uv,float2 size,bool straight,bool tile,float2 lo,float2 hi){
 float4 color=atlas.SampleLevel(linear_wrap,uv,0);
 [branch] if(straight && color.a>0 && color.a<1){
   float2 p=uv*size-0.5,base=floor(p)+0.5,t=frac(p);
   float2 q=base/size;
   float4 a=covered_texel(tile?clamp(q,lo,hi):q);
   q=(base+float2(1,0))/size;
   float4 b=covered_texel(tile?clamp(q,lo,hi):q);
   q=(base+float2(0,1))/size;
   float4 c=covered_texel(tile?clamp(q,lo,hi):q);
   q=(base+1)/size;
   float4 d=covered_texel(tile?clamp(q,lo,hi):q);
   color=straight_color(lerp(lerp(a,b,t.x),lerp(c,d,t.x),t.y));
 }
 return color;
}
float4 cubic_linear(float2 p,float2 size,bool tile,float2 lo,float2 hi,bool limit_coverage,bool refine){
 float3 px,py,wx,wy;
 cubic_axis(p.x,px,wx);
 cubic_axis(p.y,py,wy);
 float4 sum=0;
 float4 center=0;
 float4 low=1,high=0;
 [unroll] for(int y=0;y<3;++y)
 [unroll] for(int x=0;x<3;++x){
   float2 q=float2(px[x],py[y])/size;
   float4 c=atlas.SampleLevel(linear_wrap,tile?clamp(q,lo,hi):q,0);
   if(x==1 && y==1)center=c;
   low=min(low,c);
   high=max(high,c);
   sum+=c*wx[x]*wy[y];
 }
 // Some UNORM samplers round each interpolation axis to eight bits.
 // Catmull-Rom amplifies center error by up to (9/8)^2. Refine high
 // contrast kernels and reuse their four point taps for coverage.
 static const float contrast_limit=0.25; // quarter range at 8 fractional bits
 bool contrast=any(high-low>contrast_limit);
 [branch] if((refine && contrast) || (limit_coverage && sum.a>center.a)){
   float2 base=floor(p-0.5)+0.5;
   float coverage=0;
   float4 exact=0;
   float2 t=float2(px.y,py.y)-base;
   [unroll] for(int j=0;j<2;++j)
   [unroll] for(int i=0;i<2;++i){
     float2 q=(base+float2(i,j))/size;
     float4 c=atlas.SampleLevel(point_wrap,tile?clamp(q,lo,hi):q,0);
     coverage=max(coverage,c.a);
     exact+=c*(i==0?1-t.x:t.x)*(j==0?1-t.y:t.y);
   }
   sum+=(exact-center)*wx.y*wy.y;
   if(limit_coverage)sum.a=min(sum.a,coverage);
 }
 sum=saturate(sum);
 return sum;
}
float4 bicubic(float2 uv,float2 size,bool tile,float2 lo,float2 hi,uint mode){
 float2 p=uv*size;
 float2 fw=max(abs(ddx(p)),abs(ddy(p)));
 bool straight=mode<2 && (control.z==0 || control.z==4);
 float4 sum=0;
 if(max(fw.x,fw.y)>=1)sum=filtered(tile?clamp(uv,lo,hi):uv,size,straight,tile,lo,hi);
 else if(straight){
   // Weight each texel before combining the middle two taps on either axis.
   float2 base=floor(p-0.5)-0.5;
#ifdef DNC_PATH
   // Midpoints cover four disjoint 2x2 blocks. At a texel-aligned tile
   // edge, clamping a midpoint duplicates the same endpoint as both taps.
   // Fractional atlas edges and signed floating targets need point sampling.
   bool empty=false,solid=false;
   float4 edges=float4(lo,hi)*size.xyxy-0.5;
   bool aligned=all(edges==round(edges));
   bool interior=all(base>=lo*size) && all(base+3<=hi*size);
   [branch] if((control.w&64)!=0 && (!tile || aligned || interior)){
     float2 a=(base+0.5)/size,b=(base+2.5)/size;
     if(tile){a=clamp(a,lo,hi);b=clamp(b,lo,hi);}
     float4 alpha=float4(atlas.SampleLevel(linear_wrap,a,0).a,
                         atlas.SampleLevel(linear_wrap,float2(b.x,a.y),0).a,
                         atlas.SampleLevel(linear_wrap,float2(a.x,b.y),0).a,
                         atlas.SampleLevel(linear_wrap,b,0).a);
     empty=all(alpha<=0);
     solid=all(alpha>=1);
   }
   [branch] if(solid)sum=float4(cubic_linear(p,size,tile,lo,hi,false,true).rgb,1);
   else [branch] if(!empty)
#endif
   {
     float4 wx=cubic(frac(p.x-0.5)),wy=cubic(frac(p.y-0.5));
     float coverage=0;
     [unroll] for(int y=0;y<4;++y)
     [unroll] for(int x=0;x<4;++x){
       float2 q=(base+float2(x,y))/size;
       float4 c=covered_texel(tile?clamp(q,lo,hi):q);
       if(x>=1 && x<=2 && y>=1 && y<=2)coverage=max(coverage,c.a);
       sum+=c*wx[x]*wy[y];
     }
     // Two negative lobes must not paint a positive dot across a transparent corner.
     sum.a=min(sum.a,coverage);
     sum.rgb=clamp(sum.rgb,0,saturate(sum.a));
     sum=straight_color(sum);
   }
 }else{
   sum=cubic_linear(p,size,tile,lo,hi,(control.w&128)!=0,(control.w&128)!=0);
   if(mode<2 && control.z==1)sum.rgb=min(sum.rgb,sum.a);
 }
 return sum;
}
float4 sample_atlas(float2 uv,float4 bounds,uint mode) {
#ifdef DNC_PATH
 float2 size=inv_tex_size.zw,inv_size=inv_tex_size.xy;
 [branch] if(inv_tex_size.z<=0){
#endif
   uint w,h;
   atlas.GetDimensions(w,h);
#ifdef DNC_PATH
   size=float2(w,h);
   inv_size=1/size;
 }
#else
 float2 size=float2(w,h),inv_size=1/size;
#endif
 // Keep a single initialized result across FXC's derivative-sensitive branches.
 // Coverage masks bypass both sharp and bicubic filtering.
 float4 color=0;
 if(mode>=2 && (control.y==5 || control.y==6))color=atlas.Sample(linear_clamp,uv);
 else
#if !defined(DNC_PATH) || DNC_PATH == 1
 if(control.y==0)color=atlas.Sample(point_clamp,uv);
 else if(control.y==1 && (mode>=2 || (control.z!=0 && control.z!=4)))color=atlas.Sample(linear_clamp,uv);
 else if(control.y==3){
   // A fragment exactly on a texel boundary can interpolate a few ULPs below it.
   // Resolve ties toward the positive texel before the hardware nearest lookup.
   float2 texel=floor((frac(uv)+2.3841858e-7)*size);
   color=atlas.SampleLevel(point_wrap,(texel+0.5)/size,0);
 }
 else
#endif
#if !defined(DNC_PATH) || DNC_PATH == 3
 if(control.y==2)color=atlas.Sample(anisotropic_wrap,uv);
 else if(control.y>=64){
   float2 p=uv*size;
   float2 dx=ddx(p),dy=ddy(p);
   float lod=0.5*log2(max(1e-12,max(dot(dx,dx),dot(dy,dy))));
   float bits=float(control.y-64);
   float mip=floor(bits/16);
   float spatial=floor(frac(bits*(lod>0?0.25:0.0625))*4);
   float level=mip==0?0:(mip==1?floor(lod+0.5):lod);
   if(spatial==3 && mip==0)color=atlas.SampleGrad(anisotropic_base,uv,ddx(uv),ddy(uv));
   else if(spatial==3)color=atlas.SampleGrad(anisotropic_wrap,uv,ddx(uv),ddy(uv));
   else if(spatial>=2)color=atlas.SampleLevel(linear_wrap,uv,level);
   else {
     float lo=floor(max(level,0.0));
     color=atlas.SampleLevel(point_wrap,uv,lo);
     if(mip>=2)color=lerp(color,atlas.SampleLevel(point_wrap,uv,lo+1),frac(max(level,0.0)));
   }
 }
#ifndef DNC_PATH
 else
#endif
#endif
#if !defined(DNC_PATH) || DNC_PATH != 3
 {
   float2 eps=0.25*inv_size;
   // Check the whole UV rectangle: a scrolling span must wrap even near its first tile.
   bool tile=all(bounds.zw>bounds.xy)&&all(bounds.zw-bounds.xy<=1.0001)
          &&all(bounds.xy>=-0.0001)&&all(bounds.zw<=1.0001)
          &&all(uv>=bounds.xy-eps)&&all(uv<=bounds.zw+eps);
   float2 mid=(bounds.xy+bounds.zw)*0.5;
   float2 lo=min(mid,bounds.xy+0.5/size),hi=max(mid,bounds.zw-0.5/size);
#if !defined(DNC_PATH) || DNC_PATH == 2
   if(control.y==6)color=bicubic(uv,size,tile,lo,hi,mode);
#ifndef DNC_PATH
   else
#endif
#endif
#if !defined(DNC_PATH) || DNC_PATH == 1
   {
     if(control.y==1){tile=true;lo=0.5/size;hi=1-lo;uv=clamp(uv,lo,hi);}
     if(control.y==5){
       float2 p=uv*size;
       float2 dpx=ddx(p),dpy=ddy(p);
       float2 fw=sqrt(dpx*dpx+dpy*dpy);
       float2 inv_scale=clamp(fw,1.0/64.0,1.0);
       float2 delta=frac(p)-0.5;
       float2 edge=0.5-0.5*inv_scale;
       uv=(floor(p)+0.5+(delta-clamp(delta,-edge,edge))/inv_scale)/size;
     }
     color=filtered(tile?clamp(uv,lo,hi):uv,size,mode<2 && (control.z==0 || control.z==4),tile,lo,hi);
   }
#endif
 }
#endif
 return color;
}
bool passes_alpha(float alpha) {
 // Compare in place. Shifting a masked field emits SM5 UBFE on FXC.
 uint op=control.w&30;
 if(op==0 || op==16)return true;
 float a=round(saturate(alpha)*255), ref=round(options.z*255);
 if(op==4)return a<ref;
 if(op==6)return a==ref;
 if(op==8)return a<=ref;
 if(op==10)return a>ref;
 if(op==12)return a!=ref;
 if(op==14)return a>=ref;
 return false;
}
float3 linear_light(float3 c){
 c=max(c,0);
 return pow(min(c,1),2.2)+max(c-1,0)*2.2;
}
float3 encode_light(float3 light,uint output_mode){
 if(output_mode==1)return light;
 float3 wide=mul(float3x3(0.627404,0.329283,0.043313,
                           0.069097,0.919540,0.011363,
                           0.016391,0.088013,0.895596),light);
 float3 p=pow(saturate(wide*(80.0/10000)),2610.0/16384);
 return saturate(pow((3424.0/4096+2413.0/128*p)/(1+2392.0/128*p),2523.0/32));
}
float3 balance(float3 c){
 float paper=hdr_params.x,headroom=hdr_params.y/paper;
 float style=hdr_balance.x,sat=hdr_params.w;
 float3 light=linear_light(c);
 float mx=max(light.r,max(light.g,light.b));
 float knee=1,limit=headroom;
 if(style==2){
   float lift=smoothstep(0.75,1.5,mx);
   float room=(headroom-1)/headroom;
   light*=lerp(0.97,1,smoothstep(0,0.12,mx))*(1+0.35*lift*room);
   sat*=1+0.08*lift*room;
 }else if(style==3){
   knee=0.75;
   limit=min(headroom,1+0.45*(headroom-1));
 }
 if(sat!=1){
   // Scale chroma about neutral without driving the darkest channel negative.
   float neutral=(light.r+light.g+light.b)/3;
   float minimum=min(light.r,min(light.g,light.b));
   float safe=min(sat,neutral/max(neutral-minimum,1e-6));
   light=max(0,neutral+(light-neutral)*safe);
 }
 // A shared shoulder factor preserves hue even for saturated additive peaks.
 float peak=max(light.r,max(light.g,light.b));
 if(peak>knee){
   float over=peak-knee,room=limit-knee;
   light*=(knee+room*over/max(room+over,1e-6))/peak;
 }
 float3 nits=max(light*paper,0);
 float floor_light=hdr_params.z,cap=hdr_params.y;
 if(floor_light>0)nits=floor_light+nits*max(cap-floor_light,0)/max(cap,1e-4);
 return min(nits,cap);
}
float4 finish_draw(float4 result,float2 position){
 float gain=abs(hdr_balance.x);
 if(gain>1.0){
   float3 eff=hdr_balance.x<0 && (control.w&128)==0?result.rgb*saturate(result.a):result.rgb;
   float peak=max(eff.r,max(eff.g,eff.b));
   float core=smoothstep(0.35,0.90,peak);
   result.rgb*=lerp(1.0,gain,core);
 }
 if(hdr_balance.w>0){
   uint w,h;
   backdrop.GetDimensions(w,h);
   float4 dst=backdrop.SampleLevel(point_clamp,position/float2(w,h),0);
   float3 src=saturate(result.rgb),base=saturate(dst.rgb),excess=max(dst.rgb-1,0);
   result.rgb=src*(1-base)+base*(1-src)+excess*(1-src);
   result.a=saturate(result.a*(1-saturate(dst.a))+saturate(dst.a)*(1-result.a));
 }
 result.rgb=max(result.rgb,0);
 return result;
}
float4 ps_main(Vertex v):SV_Target{
 float4 result=v.color;
 if(v.mode!=0){
 if(v.color.a<=0 && (control.z!=2 || v.mode>=2) && !passes_alpha(0))discard;
 float4 texel=sample_atlas(v.uv,v.bounds,v.mode);
 if(v.mode>=2) result.a*=texel.r;
 else {
 if(control.z==4)texel.rgb=1.0-texel.rgb;
 if(control.z==2)result.a=1;
 if((control.w&128)!=0)texel.rgb*=result.a;
 else if(control.z==1)texel.rgb=texel.a>0?texel.rgb/texel.a:0;
 result*=texel;
 }
 }
 if((control.w&32)!=0 && hdr_balance.w<=0 && result.a<=0 && passes_alpha(0))discard;
 if(options.w>0 && (control.z!=1 || result.a>0))result.rgb=lerp(result.rgb,fog_color.rgb,fog_amount(v.fog));
 if((control.w&129)==1)result.rgb*=result.a;
 if(!passes_alpha(result.a))discard;
 result=finish_draw(result,v.position.xy);
 if(hdr_balance.z>0){
   // UI encoding is nonlinear. Apply coverage after encoding for SRC_ALPHA draws.
   bool weighted=(control.w&129)==128;
   float3 rgb=weighted && result.a>0?result.rgb/result.a:result.rgb;
   result.rgb=encode_light(linear_light(rgb)*hdr_balance.y,(uint)hdr_balance.z);
   if(weighted)result.rgb*=result.a;
 }
 return result;
}

struct SkinOutput {float4 position:SV_Position;float4 diffuse:COLOR;float2 uv:TEXCOORD0;float fog:FOG;};
float4 ps_skin(SkinOutput v):SV_Target{
 float4 result=v.diffuse;
 if(control.x!=0){
   float4 texel=sample_atlas(v.uv,0,1);
   if(control.z==4)texel.rgb=1.0-texel.rgb;
   if(control.z==2)result.a=1;
   if(control.z==1)texel.rgb=texel.a>0?texel.rgb/texel.a:0;
   result*=texel;
 }
 if(control.z!=1 || result.a>0)result.rgb=lerp(result.rgb,fog_color.rgb,saturate(1-v.fog)*options.w);
 if((control.w&1)!=0)result.rgb*=result.a;
 if(!passes_alpha(result.a))discard;
 result=finish_draw(result,v.position.xy);
 if(hdr_balance.z>0)result.rgb=encode_light(linear_light(result.rgb)*hdr_balance.y,(uint)hdr_balance.z);
 return result;
}
struct Screen {float4 position:SV_Position;float2 uv:TEXCOORD;};
Screen vs_present(uint id:SV_VertexID){
 Screen v;
 v.uv=corner(id);
 v.position=float4(v.uv*float2(2,-2)+float2(-1,1),0,1);
 return v;
}
float4 linear_sample(float2 uv){return atlas.SampleLevel(linear_clamp,uv,0);}
// Each cross contributes a gradient and its consistency along both axes.
float3 easu_cross(float top,float left,float center,float right,float bottom){
 float2 a=float2(left,top),b=float2(right,bottom);
 float2 gradient=b-a;
 float2 ratio=saturate(abs(gradient)/max(max(abs(b-center),abs(center-a)),1e-6));
 return float3(gradient,0.5*dot(ratio,ratio));
}
float4 easu_tap(float3 color,float2 offset,float2 dir,float2 axes,float lobe){
 float2 v=float2(dot(offset,dir),dot(offset,float2(-dir.y,dir.x)))*axes;
 float d2=min(dot(v,v),1/lobe);
 // Polynomial Lanczos2 approximation, truncated at the second zero.
 float window=1-lobe*d2;
 float kernel=0.4*d2-1;
 float weight=(1.5625*kernel*kernel-0.5625)*window*window;
 return float4(color,1)*weight;
}
float3 easu_fetch(float2 center,float2 offset,float2 size){
 return atlas.SampleLevel(point_clamp,(center+offset)/size,0).rgb;
}
float easu_luma(float3 rgb){return dot(rgb,float3(0.5,1,0.5));}
float4 easu(float2 uv,float2 size){
 float2 p=uv*size-0.5,base=floor(p),subpixel=p-base,center=base+0.5;
 //      b c
 //    e f g h
 //    i j k l
 //      n o
 float3 b=easu_fetch(center,float2(0,-1),size);
 float3 c=easu_fetch(center,float2(1,-1),size);
 float3 e=easu_fetch(center,float2(-1,0),size);
 float3 f=easu_fetch(center,float2(0,0),size);
 float3 g=easu_fetch(center,float2(1,0),size);
 float3 h=easu_fetch(center,float2(2,0),size);
 float3 i=easu_fetch(center,float2(-1,1),size);
 float3 j=easu_fetch(center,float2(0,1),size);
 float3 k=easu_fetch(center,float2(1,1),size);
 float3 l=easu_fetch(center,float2(2,1),size);
 float3 n=easu_fetch(center,float2(0,2),size);
 float3 o=easu_fetch(center,float2(1,2),size);
 float lf=easu_luma(f),lg=easu_luma(g),lj=easu_luma(j),lk=easu_luma(k);
 float3 grad=lerp(
   lerp(easu_cross(easu_luma(b),easu_luma(e),lf,lg,lj),easu_cross(easu_luma(c),lf,lg,easu_luma(h),lk),subpixel.x),
   lerp(easu_cross(lf,easu_luma(i),lj,lk,easu_luma(n)),easu_cross(lg,lj,lk,easu_luma(l),easu_luma(o)),subpixel.x),
   subpixel.y);
 float norm2=dot(grad.xy,grad.xy);
 float2 dir=norm2<1.0/32768.0?float2(1,0):grad.xy*rsqrt(max(norm2,1e-8));
 float len=norm2<1.0/32768.0?0:grad.z*grad.z;
 float stretch=1/max(abs(dir.x),abs(dir.y));
 float2 axes=lerp(float2(1,1),float2(stretch,0.5),len);
 float lobe=lerp(0.5,0.21,len);
 float4 sum=0;
 sum+=easu_tap(b,float2(0,-1)-subpixel,dir,axes,lobe);
 sum+=easu_tap(c,float2(1,-1)-subpixel,dir,axes,lobe);
 sum+=easu_tap(e,float2(-1,0)-subpixel,dir,axes,lobe);
 sum+=easu_tap(f,float2(0,0)-subpixel,dir,axes,lobe);
 sum+=easu_tap(g,float2(1,0)-subpixel,dir,axes,lobe);
 sum+=easu_tap(h,float2(2,0)-subpixel,dir,axes,lobe);
 sum+=easu_tap(i,float2(-1,1)-subpixel,dir,axes,lobe);
 sum+=easu_tap(j,float2(0,1)-subpixel,dir,axes,lobe);
 sum+=easu_tap(k,float2(1,1)-subpixel,dir,axes,lobe);
 sum+=easu_tap(l,float2(2,1)-subpixel,dir,axes,lobe);
 sum+=easu_tap(n,float2(0,2)-subpixel,dir,axes,lobe);
 sum+=easu_tap(o,float2(1,2)-subpixel,dir,axes,lobe);
 float3 lo=min(min(f,g),min(j,k)),hi=max(max(f,g),max(j,k));
 return float4(clamp(sum.rgb/max(sum.w,1e-6),lo,hi),linear_sample(uv).a);
}
float4 resample(float2 uv,float2 size){
 float4 color=0;
 float2 p=uv*size;
 [branch] if(abs(options.x-1.0)<1e-4 && abs(options.y-1.0)<1e-4)color=atlas.SampleLevel(point_clamp,uv,0);
 else if(control.x==0)color=linear_sample(uv);
 else if(control.x==1)color=atlas.SampleLevel(point_clamp,uv,0);
 else if(control.x==2){
   float2 delta=frac(p)-0.5;
   float2 scale=max(1,options.xy);
   float2 edge=0.5-0.5/scale;
   color=linear_sample((floor(p)+0.5+(delta-clamp(delta,-edge,edge))*scale)/size);
 }else if(control.x==4)color=easu(uv,size);
 else{
   p-=0.5;
   float4 wx=cubic(frac(p.x)),wy=cubic(frac(p.y)),sum=0;
   float3 lo=65504,hi=0;
   [unroll] for(int y=0;y<4;++y)
   [unroll] for(int x=0;x<4;++x){
     float4 tap=linear_sample((floor(p)+float2(x,y)-0.5)/size);
     sum+=wx[x]*wy[y]*tap;
     if(x>=1 && x<=2 && y>=1 && y<=2){lo=min(lo,tap.rgb);hi=max(hi,tap.rgb);}
   }
   // As in EASU, bound HDR ringing by the central four samples, not SDR white.
   color=control.w!=0?float4(clamp(sum.rgb,max(lo,0),hi),max(sum.a,0)):saturate(sum);
 }
 return color;
}
float luma(float3 c){return dot(c,float3(0.299,0.587,0.114));}
float3 perceptual(float3 c){
 if(control.w==0)return c;
 return saturate(c);
}
float3 antialias(float2 uv,float2 step_uv,float3 center){
 float nw=luma(perceptual(linear_sample(uv-step_uv).rgb));
 float ne=luma(perceptual(linear_sample(uv+step_uv*float2(1,-1)).rgb));
 float sw=luma(perceptual(linear_sample(uv+step_uv*float2(-1,1)).rgb));
 float se=luma(perceptual(linear_sample(uv+step_uv).rgb));
 float lo=min(luma(center),min(min(nw,ne),min(sw,se)));
 float hi=max(luma(center),max(max(nw,ne),max(sw,se)));
 if(hi-lo<max(0.0312,hi*0.125))return center;
 float2 dir=float2(sw+se-nw-ne,nw+sw-ne-se);
 float norm=min(abs(dir.x),abs(dir.y))+max((nw+ne+sw+se)/32,1.0/128);
 dir=clamp(dir/norm,-8,8)*step_uv;
 float3 a=(perceptual(linear_sample(uv-dir/6).rgb)+perceptual(linear_sample(uv+dir/6).rgb))*0.5;
 float3 b=a*0.5+(perceptual(linear_sample(uv-dir*0.5).rgb)+perceptual(linear_sample(uv+dir*0.5).rgb))*0.25;
 return luma(b)<lo || luma(b)>hi?a:b;
}
// FidelityFX CAS cross kernel, with a per-channel contrast limit.
float3 sharpen(float2 uv,float2 step_uv,float3 center){
 float3 n=perceptual(linear_sample(uv-float2(0,step_uv.y)).rgb);
 float3 s=perceptual(linear_sample(uv+float2(0,step_uv.y)).rgb);
 float3 e=perceptual(linear_sample(uv+float2(step_uv.x,0)).rgb);
 float3 w=perceptual(linear_sample(uv-float2(step_uv.x,0)).rgb);
 float3 lo=min(center,min(min(n,s),min(e,w)));
 float3 hi=max(center,max(max(n,s),max(e,w)));
 float3 amp=sqrt(saturate(min(lo,1-hi)/max(hi,0.00001)));
 float3 weight=-amp/lerp(8,5,options.z);
 return saturate((center+weight*(n+s+e+w))/(1+4*weight));
}
float4 ps_present(Screen v):SV_Target{
 if(pixel_scale.w<0)return 0;
 uint w,h;
 atlas.GetDimensions(w,h);
 float2 size=float2(w,h);
 float4 color=resample(v.uv,size);
 float3 excess=control.w!=0?max(color.rgb-1,0):0;
 if(control.w!=0)color.rgb=saturate(color.rgb);
 if(control.y!=0)color.rgb=lerp(color.rgb,antialias(v.uv,1/size,color.rgb),saturate(options.w));
 // CAS neighbours are adjacent source texels even on a supersampled canvas.
 if(control.z!=0)color.rgb=sharpen(v.uv,1/size,color.rgb);
 if(control.w!=0)color.rgb+=excess;
 if(pixel_scale.w>0){
   float bg=0,white=12.0/80,black=hdr_params.z;
   if(pixel_scale.w==2){
     if(any(abs(v.uv-0.5)>0.38))return float4(encode_light(float3(0.5,0.5,0.5)/80,control.w),1);
     bg=10000.0/80;
     white=hdr_balance.z;
     black=18.0/80;
   }else if(pixel_scale.w==3){
     bg=v.uv.x<0.5?hdr_balance.w:hdr_params.x;
     if(floor(v.uv.x*size.x)==floor(size.x*0.5))bg=0;
     white=hdr_balance.y;
     black=0.08*hdr_params.x;
   }
   float level=bg+color.r*(white-bg)+color.g*(black-bg);
   return float4(encode_light(max(level,0).xxx,control.w),1);
 }
 if(control.w!=0){
   if(all(color.rgb<1e-4))color.rgb=0;
   return float4(encode_light(balance(color.rgb),control.w),1);
 }
 return color;
}
)";
}  // namespace engine::graphics::builtin

namespace engine::graphics::builtin {
auto compile_stage(
  std::string const&      directory,
  char const*             entry,
  char const*             target,
  unsigned                path,
  std::vector<std::byte>& storage
) -> long;
}  // namespace engine::graphics::builtin
