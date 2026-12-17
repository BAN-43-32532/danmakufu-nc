#pragma once

namespace engine::graphics::builtin {
inline constexpr char source[] = R"(
cbuffer Scene : register(b0) {
 row_major float4x4 projection;
 row_major float4x4 model_view;
 uint4 control;
 float4 fog_color;
 float4 options;
};
Texture2D atlas : register(t0);
SamplerState point_clamp : register(s8);
SamplerState linear_clamp : register(s9);
SamplerState anisotropic_wrap : register(s10);
SamplerState point_wrap : register(s11);
SamplerState linear_wrap : register(s12);

struct Vertex {
 float4 position : SV_Position;
 float2 uv : TEXCOORD;
 float4 color : COLOR;
 nointerpolation uint mode : TEXCOORD1;
 float fog : TEXCOORD2;
};
Vertex vs_main(float3 pos:POSITION,float2 uv:TEXCOORD,float4 color:COLOR){
 Vertex v;
 v.position=mul(float4(pos,1),projection);
 v.uv=uv;
 v.color=color.bgra;
 v.mode=control.x;
 v.fog=0;
 if(options.w>0){float4 eye=mul(float4(pos,1),model_view);v.fog=saturate((eye.z-options.x)*options.y);}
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
   return vs_main(float3(t.y!=0?b:a,0),uv,color);
 }
 float2 d=t*size-anchor.xy;
 float s,c;
 sincos(anchor.z,s,c);
 pos.xy+=float2(c*d.x-s*d.y,s*d.x+c*d.y);
 Vertex v=vs_main(pos,lerp(rect.xy,rect.zw,t),mode==3?lerp(color,bottom,t.y):color);
 v.mode=mode;
 return v;
}
Vertex vs_mesh(float3 pos:POSITION,float2 uv:TEXCOORD,float4 color:COLOR){
 float4 eye=mul(float4(pos,1),model_view);
 Vertex v=vs_main(pos,uv,color);
 v.position=mul(eye,projection);
 v.fog=saturate((eye.z-options.x)*options.y);
 return v;
}
float4 sample_atlas(float2 uv) {
 if(control.y==0) return atlas.Sample(point_clamp,uv);
 if(control.y==1) return atlas.Sample(linear_clamp,uv);
 if(control.y==3) return atlas.Sample(point_wrap,uv);
 if(control.y==4) return atlas.Sample(linear_wrap,uv);
 return atlas.Sample(anisotropic_wrap,uv);
}
bool passes_alpha(float alpha) {
 uint op=control.w>>1;
 if(op==0 || op==8)return true;
 float a=round(saturate(alpha)*255), ref=round(options.z*255);
 if(op==2)return a<ref;
 if(op==3)return a==ref;
 if(op==4)return a<=ref;
 if(op==5)return a>ref;
 if(op==6)return a!=ref;
 if(op==7)return a>=ref;
 return false;
}
float4 ps_main(Vertex v):SV_Target{
 float4 result=v.color;
 if(v.mode!=0){
 float4 texel=sample_atlas(v.uv);
 if(v.mode>=2) result.a*=texel.r;
 else {
 if(control.z==2)result.a=1;
 if(control.z==1)texel.rgb=texel.a>0?texel.rgb/texel.a:0;
 result*=texel;
 }
 }
 result.rgb=lerp(result.rgb,fog_color.rgb,v.fog);
 if((control.w&1)!=0)result.rgb*=result.a;
 if(!passes_alpha(result.a))discard;
 return result;
}

struct SkinOutput {float4 position:SV_Position;float4 diffuse:COLOR;float2 uv:TEXCOORD0;float fog:FOG;};
float4 ps_skin(SkinOutput v):SV_Target{
 float4 result=v.diffuse;
 if(control.x!=0)result*=sample_atlas(v.uv);
 if(!passes_alpha(result.a))discard;
 result.rgb=lerp(result.rgb,fog_color.rgb,saturate(1-v.fog)*options.w);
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
float4 cubic(float t){
 float t2=t*t,t3=t*t2;
 return float4(-t+2*t2-t3,2-5*t2+3*t3,t+4*t2-3*t3,-t2+t3)*0.5;
}
float4 resample(float2 uv,float2 size){
 if(control.x==0)return linear_sample(uv);
 if(control.x==1)return atlas.SampleLevel(point_clamp,uv,0);
 float2 p=uv*size;
 if(control.x==2){
 float2 delta=frac(p)-0.5;
 float2 scale=max(1,options.xy);
 float2 edge=0.5-0.5/scale;
 return linear_sample((floor(p)+0.5+(delta-clamp(delta,-edge,edge))*scale)/size);
 }
 p-=0.5;
 float4 wx=cubic(frac(p.x)),wy=cubic(frac(p.y)),sum=0;
 [unroll] for(int y=0;y<4;++y)
 [unroll] for(int x=0;x<4;++x)
 sum+=wx[x]*wy[y]*linear_sample((floor(p)+float2(x,y)-0.5)/size);
 return saturate(sum);
}
float luma(float3 c){return dot(c,float3(0.299,0.587,0.114));}
float3 antialias(float2 uv,float2 step_uv,float3 center){
 float nw=luma(linear_sample(uv-step_uv).rgb);
 float ne=luma(linear_sample(uv+step_uv*float2(1,-1)).rgb);
 float sw=luma(linear_sample(uv+step_uv*float2(-1,1)).rgb);
 float se=luma(linear_sample(uv+step_uv).rgb);
 float lo=min(luma(center),min(min(nw,ne),min(sw,se)));
 float hi=max(luma(center),max(max(nw,ne),max(sw,se)));
 if(hi-lo<max(0.0312,hi*0.125))return center;
 float2 dir=float2(sw+se-nw-ne,nw+sw-ne-se);
 float norm=min(abs(dir.x),abs(dir.y))+max((nw+ne+sw+se)/32,1.0/128);
 dir=clamp(dir/norm,-8,8)*step_uv;
 float3 a=(linear_sample(uv-dir/6).rgb+linear_sample(uv+dir/6).rgb)*0.5;
 float3 b=a*0.5+(linear_sample(uv-dir*0.5).rgb+linear_sample(uv+dir*0.5).rgb)*0.25;
 return luma(b)<lo || luma(b)>hi?a:b;
}
// FidelityFX CAS cross kernel, with a per-channel contrast limit.
float3 sharpen(float2 uv,float2 step_uv,float3 center){
 float3 n=linear_sample(uv-float2(0,step_uv.y)).rgb;
 float3 s=linear_sample(uv+float2(0,step_uv.y)).rgb;
 float3 e=linear_sample(uv+float2(step_uv.x,0)).rgb;
 float3 w=linear_sample(uv-float2(step_uv.x,0)).rgb;
 float3 lo=min(center,min(min(n,s),min(e,w)));
 float3 hi=max(center,max(max(n,s),max(e,w)));
 float3 amp=sqrt(saturate(min(lo,1-hi)/max(hi,0.00001)));
 float3 weight=-amp/lerp(8,5,options.z);
 return saturate((center+weight*(n+s+e+w))/(1+4*weight));
}
float4 ps_present(Screen v):SV_Target{
 uint w,h;
 atlas.GetDimensions(w,h);
 float2 size=float2(w,h);
 float4 color=resample(v.uv,size);
 if(control.y!=0)color.rgb=antialias(v.uv,1/size,color.rgb);
 if(control.z!=0)color.rgb=sharpen(v.uv,1/size,color.rgb);
 return color;
}
)";
}  // namespace engine::graphics::builtin
