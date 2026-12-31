module dnc.engine.graphics;
import std;
import dnc.vendor.spirv_cross;
import dnc.vendor.sdl;
import dnc.vendor.gl;
import dnc.engine.core.type;
import dnc.engine.core.math;
import dnc.engine.graphics.shader;
import dnc.engine.graphics.skin;

namespace ranges = std::ranges;

namespace engine::graphics {
namespace {
using namespace gl;
using namespace detail;

// FBO row zero is the top of the logical canvas. Only the window uses the native bottom origin.
constexpr std::string_view scene    = R"glsl(
layout(std140) uniform Scene {
 mat4 projection, model_view;
 uvec4 control;
 vec4 fog_color, options, pixel_scale, hdr_params, hdr_balance, inv_tex_size;
};
)glsl";
constexpr std::string_view vertex   = R"glsl(
layout(std140) uniform Skin {
 vec4 lightDirection, materialAmbient, materialDiffuse, fogRange;
 mat3x4 bones[80];
 mat4 viewProj;
};
layout(location=0) in vec3 position;
layout(location=1) in vec2 uv;
layout(location=2) in vec4 tint;
layout(location=3) in vec3 anchor;
layout(location=4) in vec4 rect;
layout(location=5) in float kind;
layout(location=6) in vec4 bottomTint;
uniform int stream;
uniform float flip;
uniform float dncDepthClamp;
out vec2 coord;
out vec4 color;
out float fog;
flat out uint mode;
flat out vec4 bounds;
void main(){
 int id=gl_VertexID;
 vec2 t=vec2(id==1 || id>=4,id==2 || id==3 || id==5);
 vec3 p=position;
 color=tint.bgra;
 coord=uv;
 mode=control.x;
 bounds=hdr_params;
 if(stream==1){
   uint m=uint(kind);
   if(m==4u){
     vec2 a=t.x!=0.0?vec2(p.z,uv.x):p.xy;
     vec2 b=t.x!=0.0?anchor.yz:vec2(uv.y,anchor.x);
     p=vec3(t.y!=0.0?b:a,0.0);
   }else{
     vec2 d=t*uv-anchor.xy;
     float s=sin(anchor.z),c=cos(anchor.z);
     p.xy+=mat2(c,s,-s,c)*d;
     if(m==3u)color=mix(color,bottomTint.bgra,t.y);
     mode=m;
   }
   coord=mix(rect.xy,rect.zw,t);
   bounds=vec4(min(rect.xy,rect.zw),max(rect.xy,rect.zw));
 }
 vec4 eye=model_view*vec4(p,1.0);
 fog=eye.z;
 vec4 clip=projection*(stream==2?eye:vec4(p,1.0));
 if(stream==4){
   vec4 weights=vec4(tint.xyz,1.0-dot(tint.xyz,vec3(1.0)));
   vec3 world=vec3(0.0),normal=vec3(0.0);
   for(int i=0;i<4;++i){
     mat3x4 bone=bones[clamp(int(rect[i]),0,79)];
     world+=weights[i]*(vec4(p,1.0)*bone);
     normal+=weights[i]*(vec4(anchor,0.0)*bone);
   }
   clip=vec4(world,1.0)*viewProj;
   float diffuse=max(0.0,dot(normalize(normal),lightDirection.xyz));
   color=vec4(materialAmbient.rgb+diffuse*materialDiffuse.rgb,materialAmbient.a*materialDiffuse.a);
   fog=fogRange.y<=fogRange.x?step(fogRange.y,clip.z):(clip.z-fogRange.x)/(fogRange.y-fogRange.x);
 }
 if(stream==3){
   coord=t;
   clip=vec4(t.x*2.0-1.0,1.0-2.0*t.y,0.0,1.0);
 }
 float clip_z=dncDepthClamp>0.5?clamp(clip.z,0.0,clip.w):clip.z;
 gl_Position=vec4(clip.x,clip.y*flip,clip_z*2.0-clip.w,clip.w);
}
)glsl";
constexpr std::string_view fragment = R"glsl(
in vec2 coord;
in vec4 color;
in float fog;
flat in uint mode;
flat in vec4 bounds;
uniform sampler2D atlas;
uniform int stream;
out vec4 outputColor;
bool passes(float a){
 uint op=(control.w>>1u)&15u;
 float x=round(clamp(a,0.0,1.0)*255.0), y=round(options.z*255.0);
 return op==0u||op==8u||(op==2u&&x<y)||(op==3u&&x==y)||(op==4u&&x<=y)||
        (op==5u&&x>y)||(op==6u&&x!=y)||(op==7u&&x>=y);
}
vec4 cubic(float t){
 float t2=t*t,t3=t2*t;
 return vec4(-t+2.0*t2-t3,2.0-5.0*t2+3.0*t3,t+4.0*t2-3.0*t3,t3-t2)*0.5;
}
vec4 filtered(vec2 at,vec2 scale,uint filterMode,vec4 edges){
 vec2 size=vec2(textureSize(atlas,0)), p=at*size;
 vec2 lo=edges.xy+0.5/size, hi=edges.zw-0.5/size;
 bool crop=all(greaterThanEqual(hi,lo));
 if(filterMode==2u)p=floor(p)+clamp((fract(p)-0.5)*max(scale,vec2(1.0))+0.5,0.0,1.0);
 if(filterMode<=2u)return texture(atlas,crop?clamp(p/size,lo,hi):p/size);
 vec2 base=floor(p-0.5)+0.5, t=p-base;
 vec4 x=cubic(t.x), y=cubic(t.y), sum=vec4(0);
 for(int i=0;i<4;++i) for(int j=0;j<4;++j){
   vec2 q=(base+vec2(i-1,j-1))/size;
   sum+=x[i]*y[j]*textureLod(atlas,crop?clamp(q,lo,hi):q,0.0);
 }
 return sum;
}
vec3 linear_light(vec3 c){
 c=max(c,0.0);
 return pow(min(c,1.0),vec3(2.2))+max(c-1.0,0.0)*2.2;
}
vec3 encode_light(vec3 light,uint output_mode){
 if(output_mode==1u)return light;
 mat3 wide=mat3(0.627404,0.069097,0.016391,0.329283,0.919540,0.088013,0.043313,0.011363,0.895596);
 vec3 p=pow(clamp((wide*light)*(80.0/10000.0),0.0,1.0),vec3(2610.0/16384.0));
 return clamp(pow((3424.0/4096.0+2413.0/128.0*p)/(1.0+2392.0/128.0*p),vec3(2523.0/32.0)),0.0,1.0);
}
vec3 balance(vec3 c){
 float paper=hdr_params.x,headroom=hdr_params.y/paper;
 float style=hdr_balance.x,sat=hdr_params.w;
 vec3 light=linear_light(c);
 float mx=max(light.r,max(light.g,light.b));
 float knee=1.0,limit=headroom;
 if(style==2.0){
   float lift=smoothstep(0.75,1.5,mx);
   float room=(headroom-1.0)/headroom;
   light*=mix(0.97,1.0,smoothstep(0.0,0.12,mx))*(1.0+0.35*lift*room);
   sat*=1.0+0.08*lift*room;
 }else if(style==3.0){
   knee=0.75;
   limit=min(headroom,1.0+0.45*(headroom-1.0));
 }
 if(sat!=1.0){
   float neutral=dot(light,vec3(1.0/3.0));
   float minimum=min(light.r,min(light.g,light.b));
   float safe=min(sat,neutral/max(neutral-minimum,1e-6));
   light=max(vec3(0),neutral+(light-neutral)*safe);
 }
 float peak=max(light.r,max(light.g,light.b));
 if(peak>knee){
   float over=peak-knee,room=limit-knee;
   light*=(knee+room*over/max(room+over,1e-6))/peak;
 }
 vec3 nits=max(light*paper,0.0);
 float floor_light=hdr_params.z,cap=hdr_params.y;
 if(floor_light>0.0)nits=floor_light+nits*max(cap-floor_light,0.0)/max(cap,1e-4);
 return min(nits,cap);
}
vec4 linear_sample(vec2 uv){return textureLod(atlas,uv,0.0);}
vec4 point_sample(vec2 uv,vec2 size){
 return texelFetch(atlas,ivec2(clamp(floor(uv*size),vec2(0),size-1.0)),0);
}
// Each cross contributes a gradient and its consistency along both axes.
vec3 easu_cross(float top,float left,float center,float right,float bottom){
 vec2 a=vec2(left,top),b=vec2(right,bottom);
 vec2 gradient=b-a;
 vec2 ratio=clamp(abs(gradient)/max(max(abs(b-center),abs(center-a)),1e-6),0.0,1.0);
 return vec3(gradient,0.5*dot(ratio,ratio));
}
vec4 easu_tap(vec3 color,vec2 offset,vec2 dir,vec2 axes,float lobe){
 vec2 v=vec2(dot(offset,dir),dot(offset,vec2(-dir.y,dir.x)))*axes;
 float d2=min(dot(v,v),1.0/lobe);
 // Polynomial Lanczos2 approximation, truncated at the second zero.
 float window=1.0-lobe*d2;
 float kernel=0.4*d2-1.0;
 float weight=(1.5625*kernel*kernel-0.5625)*window*window;
 return vec4(color,1)*weight;
}
vec3 easu_fetch(vec2 center,vec2 offset,vec2 size){
 return point_sample((center+offset)/size,size).rgb;
}
float easu_luma(vec3 rgb){return dot(rgb,vec3(0.5,1,0.5));}
vec4 easu(vec2 uv,vec2 size){
 vec2 p=uv*size-0.5,base=floor(p),subpixel=p-base,center=base+0.5;
 //      b c
 //    e f g h
 //    i j k l
 //      n o
 vec3 b=easu_fetch(center,vec2(0,-1),size);
 vec3 c=easu_fetch(center,vec2(1,-1),size);
 vec3 e=easu_fetch(center,vec2(-1,0),size);
 vec3 f=easu_fetch(center,vec2(0,0),size);
 vec3 g=easu_fetch(center,vec2(1,0),size);
 vec3 h=easu_fetch(center,vec2(2,0),size);
 vec3 i=easu_fetch(center,vec2(-1,1),size);
 vec3 j=easu_fetch(center,vec2(0,1),size);
 vec3 k=easu_fetch(center,vec2(1,1),size);
 vec3 l=easu_fetch(center,vec2(2,1),size);
 vec3 n=easu_fetch(center,vec2(0,2),size);
 vec3 o=easu_fetch(center,vec2(1,2),size);
 float lf=easu_luma(f),lg=easu_luma(g),lj=easu_luma(j),lk=easu_luma(k);
 vec3 grad=mix(
   mix(easu_cross(easu_luma(b),easu_luma(e),lf,lg,lj),easu_cross(easu_luma(c),lf,lg,easu_luma(h),lk),subpixel.x),
   mix(easu_cross(lf,easu_luma(i),lj,lk,easu_luma(n)),easu_cross(lg,lj,lk,easu_luma(l),easu_luma(o)),subpixel.x),
   subpixel.y);
 float norm2=dot(grad.xy,grad.xy);
 vec2 dir=norm2<1.0/32768.0?vec2(1,0):grad.xy*inversesqrt(max(norm2,1e-8));
 float len=norm2<1.0/32768.0?0.0:grad.z*grad.z;
 float stretch=1.0/max(abs(dir.x),abs(dir.y));
 vec2 axes=mix(vec2(1,1),vec2(stretch,0.5),len);
 float lobe=mix(0.5,0.21,len);
 vec4 sum=vec4(0);
 sum+=easu_tap(b,vec2(0,-1)-subpixel,dir,axes,lobe);
 sum+=easu_tap(c,vec2(1,-1)-subpixel,dir,axes,lobe);
 sum+=easu_tap(e,vec2(-1,0)-subpixel,dir,axes,lobe);
 sum+=easu_tap(f,vec2(0,0)-subpixel,dir,axes,lobe);
 sum+=easu_tap(g,vec2(1,0)-subpixel,dir,axes,lobe);
 sum+=easu_tap(h,vec2(2,0)-subpixel,dir,axes,lobe);
 sum+=easu_tap(i,vec2(-1,1)-subpixel,dir,axes,lobe);
 sum+=easu_tap(j,vec2(0,1)-subpixel,dir,axes,lobe);
 sum+=easu_tap(k,vec2(1,1)-subpixel,dir,axes,lobe);
 sum+=easu_tap(l,vec2(2,1)-subpixel,dir,axes,lobe);
 sum+=easu_tap(n,vec2(0,2)-subpixel,dir,axes,lobe);
 sum+=easu_tap(o,vec2(1,2)-subpixel,dir,axes,lobe);
 vec3 lo=min(min(f,g),min(j,k)),hi=max(max(f,g),max(j,k));
 return vec4(clamp(sum.rgb/max(sum.w,1e-6),lo,hi),linear_sample(uv).a);
}

vec4 resample(vec2 uv,vec2 size){
 if(all(lessThan(abs(options.xy-1.0),vec2(1e-4)))||control.x==1u)return point_sample(uv,size);
 if(control.x==0u)return linear_sample(uv);
 vec2 p=uv*size;
 if(control.x==2u){
   vec2 delta=fract(p)-0.5;
   vec2 scale=max(vec2(1),options.xy);
   vec2 edge=0.5-0.5/scale;
   return linear_sample((floor(p)+0.5+(delta-clamp(delta,-edge,edge))*scale)/size);
 }
 if(control.x==4u)return easu(uv,size);
 p-=0.5;
 vec4 wx=cubic(fract(p.x)),wy=cubic(fract(p.y)),sum=vec4(0);
 vec3 lo=vec3(65504.0),hi=vec3(0);
 for(int y=0;y<4;++y)for(int x=0;x<4;++x){
   vec4 tap=linear_sample((floor(p)+vec2(x,y)-0.5)/size);
   sum+=wx[x]*wy[y]*tap;
   if(x>=1&&x<=2&&y>=1&&y<=2){lo=min(lo,tap.rgb);hi=max(hi,tap.rgb);}
 }
 return control.w!=0u?vec4(clamp(sum.rgb,max(lo,0.0),hi),max(sum.a,0.0)):clamp(sum,0.0,1.0);
}
float luma(vec3 c){return dot(c,vec3(0.299,0.587,0.114));}
vec3 perceptual(vec3 c){
 if(control.w==0u)return c;
 return clamp(c,0.0,1.0);
}
vec3 antialias(vec2 uv,vec2 step_uv,vec3 center){
 float nw=luma(perceptual(linear_sample(uv-step_uv).rgb));
 float ne=luma(perceptual(linear_sample(uv+step_uv*vec2(1,-1)).rgb));
 float sw=luma(perceptual(linear_sample(uv+step_uv*vec2(-1,1)).rgb));
 float se=luma(perceptual(linear_sample(uv+step_uv).rgb));
 float lo=min(luma(center),min(min(nw,ne),min(sw,se)));
 float hi=max(luma(center),max(max(nw,ne),max(sw,se)));
 if(hi-lo<max(0.0312,hi*0.125))return center;
 vec2 dir=vec2(sw+se-nw-ne,nw+sw-ne-se);
 float norm=min(abs(dir.x),abs(dir.y))+max((nw+ne+sw+se)/32.0,1.0/128.0);
 dir=clamp(dir/norm,-8.0,8.0)*step_uv;
 vec3 a=(perceptual(linear_sample(uv-dir/6.0).rgb)+perceptual(linear_sample(uv+dir/6.0).rgb))*0.5;
 vec3 b=a*0.5+(perceptual(linear_sample(uv-dir*0.5).rgb)+perceptual(linear_sample(uv+dir*0.5).rgb))*0.25;
 return luma(b)<lo || luma(b)>hi?a:b;
}
// FidelityFX CAS cross kernel, with a per-channel contrast limit.
vec3 sharpen(vec2 uv,vec2 step_uv,vec3 center){
 vec3 n=perceptual(linear_sample(uv-vec2(0,step_uv.y)).rgb);
 vec3 s=perceptual(linear_sample(uv+vec2(0,step_uv.y)).rgb);
 vec3 e=perceptual(linear_sample(uv+vec2(step_uv.x,0)).rgb);
 vec3 w=perceptual(linear_sample(uv-vec2(step_uv.x,0)).rgb);
 vec3 lo=min(center,min(min(n,s),min(e,w)));
 vec3 hi=max(center,max(max(n,s),max(e,w)));
 vec3 amp=sqrt(clamp(min(lo,1.0-hi)/max(hi,0.00001),0.0,1.0));
 vec3 weight=-amp/mix(8.0,5.0,options.z);
 return clamp((center+weight*(n+s+e+w))/(1.0+4.0*weight),0.0,1.0);
}

vec4 present(){
 if(pixel_scale.w<0.0)return vec4(0);
 vec2 size=vec2(textureSize(atlas,0));
 vec4 c=resample(coord,size);
 vec3 excess=control.w!=0u?max(c.rgb-1.0,0.0):vec3(0);
 if(control.w!=0u)c.rgb=clamp(c.rgb,0.0,1.0);
 if(control.y!=0u)c.rgb=mix(c.rgb,antialias(coord,1.0/size,c.rgb),clamp(options.w,0.0,1.0));
 if(control.z!=0u)c.rgb=sharpen(coord,1.0/size,c.rgb);
 c.rgb+=excess;
 if(pixel_scale.w>0.0){
   float bg=0.0,white=12.0/80.0,black=hdr_params.z;
   if(pixel_scale.w==2.0){
     if(any(greaterThan(abs(coord-0.5),vec2(0.38))))return vec4(encode_light(vec3(0.5/80.0),control.w),1);
     bg=10000.0/80.0;white=hdr_balance.z;black=18.0/80.0;
   }else if(pixel_scale.w==3.0){
     bg=coord.x<0.5?hdr_balance.w:hdr_params.x;
     if(floor(coord.x*size.x)==floor(size.x*0.5))bg=0.0;
     white=hdr_balance.y;black=0.08*hdr_params.x;
   }
   float level=bg+c.r*(white-bg)+c.g*(black-bg);
   return vec4(encode_light(vec3(max(level,0.0)),control.w),1);
 }
 if(control.w!=0u){
   if(all(lessThan(c.rgb,vec3(1e-4))))c.rgb=vec3(0);
   return vec4(encode_light(balance(c.rgb),control.w),1);
 }
 return c;
}
void main(){
 if(stream==3){outputColor=present();return;}
 vec4 c=color;
 if(mode!=0u){
   vec2 scale=1.0/max(fwidth(coord)*vec2(textureSize(atlas,0)),vec2(0.00001));
   vec4 texel=filtered(coord,scale,mode>=2u?0u:control.y==5u?2u:control.y==6u?3u:0u,bounds);
   if(mode>=2u)c.a*=texel.r;
   else{
     if(control.z==4u)texel.rgb=1.0-texel.rgb;
     if(control.z==2u)c.a=1.0;
     if(control.z==1u)texel.rgb=texel.a>0.0?texel.rgb/texel.a:vec3(0);
     c*=texel;
   }
 }
 if(options.w>0.0&&(control.z!=1u||c.a>0.0)){
   float f=options.y==0.0?step(options.x,fog):clamp((fog-options.x)*options.y,0.0,1.0);
   c.rgb=mix(c.rgb,fog_color.rgb,stream==4?clamp(fog,0.0,1.0)*options.w:f);
 }
 if((control.w&1u)!=0u)c.rgb*=c.a;
 if(!passes(c.a))discard;
 float gain=abs(hdr_balance.x);
 if(gain>1.0){
   vec3 eff=hdr_balance.x<0.0?c.rgb*clamp(c.a,0.0,1.0):c.rgb;
   c.rgb*=mix(1.0,gain,smoothstep(0.35,0.9,max(eff.r,max(eff.g,eff.b))));
 }
 c.rgb=max(c.rgb,0.0);
 if(hdr_balance.z>0.0)c.rgb=encode_light(linear_light(c.rgb)*hdr_balance.y,uint(hdr_balance.z));
 outputColor=c;
}
)glsl";

auto build_program(std::string_view vert = {}, std::string_view frag = {}) -> unsigned {
  auto const compile = [](unsigned type, std::string_view source) {
    auto const stage = glCreateShader(type);
    std::array parts{gl::version, scene.data(), source.data()};
    if (source.starts_with("#version")) glShaderSource(stage, 1, parts.data() + 2, nullptr);
    else glShaderSource(stage, 3, parts.data(), nullptr);
    glCompileShader(stage);
    int ok{};
    glGetShaderiv(stage, gl::k_compile_status, &ok);
    if (ok) return stage;
    std::array<char, 4096> log{};
    glGetShaderInfoLog(stage, static_cast<int>(log.size()), nullptr, log.data());
    SDL_Log("dnc GLSL: %s", log.data());
    glDeleteShader(stage);
    return 0u;
  };
  auto vs      = compile(gl::k_vertex_shader, vert.empty() ? vertex : vert),
       fs      = compile(gl::k_fragment_shader, frag.empty() ? fragment : frag);
  auto program = glCreateProgram();
  if (vs) glAttachShader(program, vs);
  if (fs) glAttachShader(program, fs);
  glLinkProgram(program);
  glDeleteShader(vs);
  glDeleteShader(fs);
  int ok{};
  glGetProgramiv(program, gl::k_link_status, &ok);
  if (ok && vs && fs) return program;
  std::array<char, 4096> log{};
  glGetProgramInfoLog(program, static_cast<int>(log.size()), nullptr, log.data());
  SDL_Log("dnc GL link: %s", log.data());
  glDeleteProgram(program);
  return 0u;
}

constexpr auto graphics_api = gl::es ? "WebGL 2" : "OpenGL 3.3";

struct EffectPass {
  unsigned    program{};
  int         flip{}, stream{}, height{}, depth_clamp{};
  std::size_t user_block_size{};
  bool        builtin_pixel{};

  struct Unit {
    unsigned texture{}, state{};
  };

  std::array<unsigned, 18> sampler{};
  std::vector<Unit>        units;

  std::array<int, 9> levels{};

  auto release() -> void {
    glDeleteProgram(program);
    glDeleteSamplers(18, sampler.data());
  }
};

auto replace_token(std::string& text, std::string_view from, std::string_view to) -> void {
  for (auto pos = text.find(from); pos != text.npos; pos = text.find(from, pos + to.size())) {
    text.replace(pos, from.size(), to);
  }
}

auto source_for(shader::bytecode const& bytes, bool vs) -> std::expected<std::string, std::string> {
  if (bytes.empty()) {
    auto text = std::string{gl::version} + scene.data() + (vs ? vertex.data() : fragment.data());
    if (vs) {
      replace_token(text, "out vec2 coord;", "out vec2 coord;\nout vec2 dncV0;\nout vec4 dncV8;");
      text.insert(text.rfind('}'), "dncV0=coord;dncV8=color;\n");
    } else {
      replace_token(text, "in vec2 coord;", "in vec2 dncV0;\n#define coord dncV0");
      replace_token(text, "in vec4 color;", "in vec4 dncV8;\n#define color dncV8");
      replace_token(text, "in float fog;", "const float fog=0.;");
      replace_token(text, "flat in uint mode;", "#define mode control.x");
      replace_token(text, "flat in vec4 bounds;", "#define bounds hdr_params");
    }
    return text;
  }
  auto module = shader::translate_dxbc(bytes);
  if (!module)
    return std::unexpected(
      std::format("DXBC opcode {} at {}: {}", module.error().opcode, module.error().word_offset, module.error().message)
    );
  if (auto valid = shader::validate_spirv(module->words); !valid) return std::unexpected(valid.error().message);
  if (vs != (module->stage == shader::ShaderStage::vertex)) return std::unexpected("Incorrect effect stage");
  auto code = cross::spirv_to_glsl(module->words, gl::es ? cross::GlslTarget::es_300 : cross::GlslTarget::desktop_330);
  if (!code) return code;
  auto& text = *code;
  auto  main = text.find("void main(");
  if (main == text.npos) return std::unexpected("Missing GLSL entry point");
  if (vs) {
    for (auto const& field: module->interfaces) {
      if (!field.input || field.builtin != std::numeric_limits<unsigned>::max()) continue;
      auto const name    = std::format("dncIn{}", field.location);
      auto const name_at = text.find(name + ";");
      if (name_at == text.npos) continue;
      auto const at = text.rfind("layout(location = ", name_at);
      if (at == text.npos) return std::unexpected("Missing vertex location: " + name);
      auto const color_input = field.semantic == "COLOR";
      auto const loc         = field.semantic == "POSITION" ? 0
                             : field.semantic == "TEXCOORD" ? 1
                             : color_input                  ? 2
                             : field.semantic == "NORMAL"   ? 3
                                                            : -1;
      if (loc < 0 || field.index) return std::unexpected("Unsupported vertex input: " + field.semantic);
      text.replace(at, text.find(')', at) - at, std::format("layout(location = {}", loc));
      if (color_input) {
        auto const start = text.find("void main(");
        auto       body  = text.substr(start);
        replace_token(body, name, name + (field.mask == 15 ? ".bgra" : ".bgr"));
        text.resize(start);
        text += body;
      }
    }
    main = text.find("void main(");
    if (main == text.npos) return std::unexpected("Missing GLSL entry point");
    text.replace(main, std::string_view{"void main("}.size(), "void dnc_vs_main(");
    text.insert(main, "uniform float flip;\nuniform float dncDepthClamp;\n");
    text += "\nvoid main(){\n"
            "  dnc_vs_main();\n"
            "  if(dncDepthClamp>0.5)gl_Position.z=clamp(gl_Position.z,-gl_Position.w,gl_Position.w);\n"
            "  gl_Position.y*=flip;\n"
            "}\n";
  } else {
    replace_token(text, "gl_FragCoord", "dncFragCoord");
    text.insert(main, "uniform float dncScreenHeight;\nvec4 dncFragCoord;\n");
    text.insert(
      text.find('{', text.find("void main(")) + 1,
      "\ndncFragCoord=gl_FragCoord;if(dncScreenHeight>0.)dncFragCoord.y=dncScreenHeight-gl_FragCoord.y;\n"
    );
  }
  return code;
}

// Sampler objects handle repeat, mirror and clamp. GLES lacks mirror-once and
// transparent border, so lower those axes at the sampling instruction.
auto address_edges(std::string& source, shader::Program const& input, bool vs) -> void {
  std::string functions;
  for (unsigned i{}; i < 8; ++i) {
    auto const& state = input.samplers[i];
    if (state.u < shader::address_mode::border && state.v < shader::address_mode::border) continue;
    for (unsigned t{}; t < 8; ++t) {
      auto const texture = std::format("dncT{}S{}", t, i);
      if (!source.contains(texture)) continue;
      for (auto op: {"texture", "textureLod", "textureGrad"}) {
        auto const call = std::format("{}({},", op, texture);
        if (!source.contains(call)) continue;
        auto const name = "dncFetch" + texture + op;
        replace_token(source, call, name + "(");
        auto const implicit = std::string_view{op} == "texture";
        auto const grad     = std::string_view{op} == "textureGrad";
        for (int bias = 0; bias <= (implicit && !vs ? 1 : 0); ++bias) {
          auto params = grad ? ",vec2 dx,vec2 dy" : implicit && !bias ? "" : ",float lod";
          auto args   = grad ? ",dx,dy" : implicit && !bias ? "" : ",lod";
          functions  += std::format("vec4 {}(vec2 p{}){{\n", name, params);
          for (auto axis: {"x", "y"}) {
            auto mode = axis[0] == 'x' ? state.u : state.v;
            if (mode == shader::address_mode::mirror_once) functions += std::format("p.{0}=abs(p.{0});\n", axis);
          }
          functions += std::format("vec4 value={}({},p{});\n", op, texture, args);
          if (state.u == shader::address_mode::border || state.v == shader::address_mode::border) {
            functions += std::format("vec2 dims=vec2(textureSize({},0));\n", texture);
            if (grad || (!vs && implicit)) {
              functions += grad ? "vec2 gx=dx*dims,gy=dy*dims;\n" : "vec2 gx=dFdx(p)*dims,gy=dFdy(p)*dims;\n";
              functions += "float level=0.5*log2(max(1e-16,max(dot(gx,gx),dot(gy,gy))))";
              functions += bias ? "+lod;\n" : ";\n";
            } else functions += implicit ? "float level=0.0;\n" : "float level=lod;\n";
            functions += std::format("bool linearFilter=level>0.0?{}:{};\n", state.min_linear, state.mag_linear);
            if (state.mip_enabled) functions += "dims=max(vec2(1.),floor(dims*exp2(-floor(max(0.,level)+0.5))));\n";
            for (auto axis: {"x", "y"}) {
              auto mode = axis[0] == 'x' ? state.u : state.v;
              if (mode == shader::address_mode::border)
                functions += std::format(
                  "value*=linearFilter?clamp(0.5+min(p.{0},1.0-p.{0})*dims.{0},0.0,1.0):float(p.{0}>=0.0&&p.{0}<1.0);"
                  "\n",
                  axis
                );
            }
          }
          functions += "return value;}\n";
        }
      }
    }
  }
  if (!functions.empty()) {
    auto const entry = source.find("void dnc_vs_main(");
    source.insert(entry != source.npos ? entry : source.find("void main("), functions);
  }
}

auto link_effect(EffectPass& out, shader::Pass const& pass, shader::Program const& input) -> bool {
  auto vs = source_for(pass.vertex, true), ps = source_for(pass.pixel, false);
  if (!vs || !ps) {
    SDL_Log("dnc %s: %s", graphics_api, (!vs ? vs.error() : ps.error()).c_str());
    return false;
  }
  if (pass.vertex.empty() && ps->contains("in vec4 dncV0;")) {
    replace_token(*vs, "out vec2 dncV0;", "out vec4 dncV0;");
    replace_token(*vs, "dncV0=coord;", "dncV0=vec4(coord,0.0,1.0);");
  }
  if (pass.pixel.empty()) {
    if (vs->contains("out vec4 dncV0;"))
      replace_token(*ps, "in vec2 dncV0;\n#define coord dncV0", "in vec4 dncV0;\n#define coord dncV0.xy");
    if (!vs->contains("out vec4 dncV8;"))
      replace_token(*ps, "in vec4 dncV8;\n#define color dncV8", "const vec4 color=vec4(1.0);");
  }
  address_edges(*vs, input, true);
  address_edges(*ps, input, false);
  auto const id = build_program(*vs, *ps);
  if (!id) return false;
  out.program       = id;
  out.builtin_pixel = pass.pixel.empty();
  glUseProgram(id);
  out.flip        = glGetUniformLocation(id, "flip");
  out.stream      = glGetUniformLocation(id, "stream");
  out.height      = glGetUniformLocation(id, "dncScreenHeight");
  out.depth_clamp = glGetUniformLocation(id, "dncDepthClamp");
  for (auto name: {"Skin", "Scene", "DncSceneVS", "DncScenePS", "UserParamsVS", "UserParamsPS"}) {
    auto const block = glGetUniformBlockIndex(id, name);
    if (block != std::numeric_limits<unsigned>::max()) {
      glUniformBlockBinding(id, block, std::string_view{name} == "Skin" ? 2u : name[0] == 'U' ? 1u : 0u);
      if (name[0] == 'U') {
        int block_size{};
        glGetActiveUniformBlockiv(id, block, gl::k_uniform_block_data_size, &block_size);
        if (block_size > 0) out.user_block_size = ranges::max(out.user_block_size, static_cast<std::size_t>(block_size));
      }
    }
  }
  glGenSamplers(18, out.sampler.data());
  for (unsigned i{}; i < 9; ++i) {
    out.levels[i] = glGetUniformLocation(id, std::format("dncLevels{}", i).c_str());
    bool needed{};
    for (unsigned t{}; t < 9; ++t) {
      auto const base     = std::format("dncT{}S{}", t, i);
      auto const loc      = glGetUniformLocation(id, base.c_str());
      auto const size_loc = glGetUniformLocation(id, (base + "Size").c_str());
      auto const builtin  = pass.pixel.empty() && !i && !t;
      if (loc < 0 && size_loc < 0 && !builtin) continue;
      auto const unit = static_cast<int>(out.units.size());
      if (loc >= 0) glUniform1i(loc, unit);
      if (size_loc >= 0) glUniform1i(size_loc, unit);
      out.units.push_back({t, i});
      needed = true;
    }
    if (!needed) continue;
    auto const s = i < 8 ? input.samplers[i]
                         : shader::Sampler{shader::address_mode::clamp, shader::address_mode::clamp, false, false};
    auto const address = [](shader::address_mode mode) {
      using enum shader::address_mode;
      return static_cast<int>(
        mode == mirror ? gl::k_mirrored_repeat
        : mode == wrap ? gl::k_repeat
                       : gl::k_clamp_to_edge
      );
    };
    for (auto mip: {false, true}) {
      auto const sampler = out.sampler[i + (mip ? 9u : 0u)];
      glSamplerParameteri(sampler, gl::k_texture_wrap_s, address(s.u));
      glSamplerParameteri(sampler, gl::k_texture_wrap_t, address(s.v));
      auto const filter     = s.min_linear ? gl::k_linear : gl::k_nearest;
      auto const mip_filter = s.mip_linear
                              ? (s.min_linear ? gl::k_linear_mipmap_linear : gl::k_nearest_mipmap_linear)
                              : (s.min_linear ? gl::k_linear_mipmap_nearest : gl::k_nearest_mipmap_nearest);
      glSamplerParameteri(
        sampler, gl::k_texture_min_filter, static_cast<int>(mip && s.mip_enabled ? mip_filter : filter)
      );
      glSamplerParameteri(
        sampler, gl::k_texture_mag_filter, static_cast<int>(s.mag_linear ? gl::k_linear : gl::k_nearest)
      );
      if (s.anisotropic && gl::anisotropy()) glSamplerParameteri(sampler, gl::k_anisotropy, gl::anisotropy());
    }
  }
  if (auto error_code = glGetError()) {
    SDL_Log("dnc %s: effect sampler or uniform binding failed (GL error %u)", graphics_api, error_code);
    return false;
  }
  return true;
}

auto blend(blend_mode mode, blend_profile profile) -> void {
  constexpr std::array factors{
    gl::k_zero,
    gl::k_one,
    gl::k_src_alpha,
    gl::k_one_minus_src_alpha,
    gl::k_src_color,
    gl::k_one_minus_src_color,
    gl::k_one_minus_dst_color,
    gl::k_dst_alpha,
    gl::k_one_minus_dst_alpha
  };
  constexpr std::array ops{gl::k_func_add, gl::k_func_subtract, gl::k_func_reverse_subtract, gl::k_min, gl::k_max};
  auto const           b = blend_spec(mode, profile);
  glBlendFuncSeparate(
    factors[std::to_underlying(b.color_src)],
    factors[std::to_underlying(b.color_dst)],
    factors[std::to_underlying(b.alpha_src)],
    factors[std::to_underlying(b.alpha_dst)]
  );
  glBlendEquationSeparate(ops[std::to_underlying(b.color_op)], ops[std::to_underlying(b.alpha_op)]);
}

struct Surface {
  unsigned     name{}, generation{}, fbo{}, resolve{}, color{}, depth{};
  int          width{}, height{};
  pixel_format format{};
  unsigned     samples{1}, levels{1};

  auto output() const noexcept -> Surface const& { return *this; }

  auto release() -> void {
    glDeleteFramebuffers(1, &fbo);
    glDeleteFramebuffers(1, &resolve);
    glDeleteRenderbuffers(1, &depth);
    glDeleteRenderbuffers(1, &color);
    glDeleteTextures(1, &name);
    *this = {};
  }

  auto finish() const -> void {
    if (!resolve) return;
    glDisable(gl::k_scissor_test);
    glBindFramebuffer(gl::k_read_framebuffer, fbo);
    glBindFramebuffer(gl::k_draw_framebuffer, resolve);
    glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, gl::k_color_buffer_bit, gl::k_nearest);
  }
};

struct Mesh {
  unsigned generation{}, vbo{}, ibo{};
  int      count{};

  auto release() -> void {
    glDeleteBuffers(1, &vbo);
    glDeleteBuffers(1, &ibo);
    *this = {};
  }
};

auto intern(pixel_format format) -> unsigned {
  switch (format) {
  case pixel_format::r8_unorm     : return gl::k_r8;
  case pixel_format::rgba16_float : return gl::k_rgba16f;
  case pixel_format::rgb10a2_unorm: return gl::k_rgb10_a2;
  default                         : return gl::k_rgba8;
  }
}

auto
attr(unsigned slot, int count, int stride, std::uintptr_t offset, unsigned divisor = 0, unsigned type = gl::k_float)
  -> void {
  glEnableVertexAttribArray(slot);
  glVertexAttribPointer(
    slot,
    count,
    type,
    static_cast<unsigned char>(type == gl::k_unsigned_byte && count == 4),
    stride,
    reinterpret_cast<void const*>(offset)
  );
  glVertexAttribDivisor(slot, divisor);
}

auto bind_vertex(int stream) -> void {
  for (unsigned i = 0; i < 7; ++i) glDisableVertexAttribArray(i);
  if (stream == 3) return;
  if (stream == 4) {
    constexpr int stride = sizeof(SkinVertex);
    attr(0, 3, stride, 0);
    attr(1, 2, stride, 56);
    attr(2, 4, stride, 12);
    attr(3, 3, stride, 44);
    attr(4, 4, stride, 28);
  } else if (stream == 1) {
    constexpr int stride = sizeof(SpriteInstance);
    static_assert(sizeof(SpriteInstance) == 60);
    attr(0, 3, stride, 0, 1);
    attr(1, 2, stride, 12, 1);
    attr(2, 4, stride, 48, 1, gl::k_unsigned_byte);
    attr(3, 3, stride, 20, 1);
    attr(4, 4, stride, 32, 1);
    attr(5, 1, stride, 52, 1, gl::k_unsigned_byte);
    attr(6, 4, stride, 56, 1, gl::k_unsigned_byte);
  } else {
    int const stride = stream == 2 ? sizeof(Vertex3d) : sizeof(Vertex2d);
    attr(0, 3, stride, 0);
    attr(1, 2, stride, stream == 2 ? 24 : 12);
    attr(2, 4, stride, stream == 2 ? 32 : 20, 0, gl::k_unsigned_byte);
    if (stream == 2) attr(3, 3, stride, 12);
  }
}

auto upload(unsigned type, unsigned name, auto const& data, unsigned hint = gl::k_stream_draw) -> void {
  glBindBuffer(type, name);
  glBufferData(type, static_cast<std::ptrdiff_t>(std::as_bytes(std::span{data}).size()), data.data(), hint);
}
}  // namespace

struct GlBackend::Impl {
  bool                 immediate{};
  SDL_Window*          window{};
  SDL_GLContext        context{};
  bool                 owns{};
  unsigned                 program{}, vao{}, vbo{}, ibo{}, ubo{}, palette{}, user_buffer{}, serial{}, empty_texture{};
  int                      stream{}, flip{}, depth_clamp{};
  std::array<unsigned, 4>  builtin_samplers{};
  std::vector<std::byte>   user_scratch;
  Surface                  screen, feedback_copy;
  bool                     scissor_enabled{};
  std::vector<Surface> surfaces;
  std::vector<Mesh>    meshes;

  struct Effect {
    shader::Program                      program;
    unsigned                             generation{};
    std::vector<std::vector<EffectPass>> passes{};

    auto release() -> void {
      for (auto& tech: passes)
        for (auto& p: tech) p.release();
    }
  };

  std::vector<Effect>        effects{};
  FrameTelemetry             stats{};
  std::vector<std::uint32_t> indices;

  struct Timer {
    gl::Elapsed    elapsed{};
    GpuSample::Tag tag{};
  };

  // Keep scene and text pairs for three in-flight frames.
  std::array<Timer, 6> timers{};
  std::size_t          timer_index{};

  gl::Completion completion;

  ~Impl() {
    if (context) {
      if (SDL_GL_MakeCurrent(window, context)) {
        completion.release();
        for (auto& timer: timers) timer.elapsed.release();
        for (auto& e: effects) e.release();
        for (auto& s: surfaces) s.release();
        for (auto& m: meshes) m.release();
        feedback_copy.release();
        glDeleteSamplers(static_cast<int>(builtin_samplers.size()), builtin_samplers.data());
        glDeleteBuffers(1, &vbo);
        glDeleteBuffers(1, &ibo);
        glDeleteBuffers(1, &user_buffer);
        glDeleteBuffers(1, &palette);
        glDeleteBuffers(1, &ubo);
        glDeleteVertexArrays(1, &vao);
        glDeleteTextures(1, &empty_texture);
        glDeleteProgram(program);
      }
      SDL_GL_DestroyContext(context);
    }
    if (owns && window) SDL_DestroyWindow(window);
    if (owns) SDL_QuitSubSystem(sdl::init_video);
  }

  auto activate() const -> bool { return context && SDL_GL_MakeCurrent(window, context); }

  auto next() -> unsigned {
    if (++serial == 0) ++serial;
    return serial;
  }

  template<class Entry>
  auto insert(std::vector<Entry>& records, Entry value) -> unsigned {
    auto       it    = ranges::find(records, 0u, &Entry::generation);
    auto const index = static_cast<unsigned>(it - records.begin());
    if (it == records.end()) records.push_back(std::move(value));
    else *it = std::move(value);
    return index;
  }

  auto find(TextureHandle h) -> Surface* {
    if (!h.generation || h.index >= surfaces.size()) return nullptr;
    auto& s = surfaces[h.index];
    return s.generation == h.generation ? &s : nullptr;
  }

  auto find(RenderTargetHandle h) -> Surface* {
    auto* s = find(TextureHandle{h.index, h.generation});
    return s && s->fbo ? s : nullptr;
  }

  auto destination(RenderTargetHandle h) -> Surface* { return h == RenderTargetHandle{} ? &screen : find(h); }

  auto valid_mesh(MeshHandle h) const -> bool {
    return h.generation && h.index < meshes.size() && meshes[h.index].generation == h.generation;
  }

  auto valid_shader(ShaderHandle h) const -> bool {
    return h.generation && h.index < effects.size() && effects[h.index].generation == h.generation;
  }

  auto prepare(PipelineKey const& key, ShaderBinding const& binding = {}) const -> bool {
    if (!binding.shader.generation) return !key.skin;
    auto const& effect = effects[binding.shader.index];
    if (effect.passes.empty()) return key.skin;
    return !key.skin || effect.program.techniques[binding.technique].passes[binding.pass].skin;
  }

  Surface const*    current{};
  TextureHandle     backdrop{};
  EffectPass const* custom{};

  auto restore() -> void {
    if (!custom) return;
    for (unsigned i{}; i < custom->units.size(); ++i) {
      glActiveTexture(gl::k_texture0 + i);
      glBindTexture(gl::k_texture_2d, 0);
      glBindSampler(i, 0);
    }
    glActiveTexture(gl::k_texture0);
    glUseProgram(program);
    custom = nullptr;
  }

  auto select(Surface const& s) -> void {
    glBindFramebuffer(gl::k_framebuffer, s.fbo);
    current = &s;
    glUniform1f(flip, s.fbo ? -1.f : 1.f);
    glFrontFace(s.fbo ? gl::k_ccw : gl::k_cw);
    glDisable(gl::k_scissor_test);
    scissor_enabled = false;
  }

  auto clip(Region r, Surface const& s) -> void {
    glEnable(gl::k_scissor_test);
    scissor_enabled = true;
    glScissor(r.left, s.fbo ? r.top : s.height - r.bottom, r.right - r.left, r.bottom - r.top);
  }

  auto avoid_feedback(Surface const* surface, unsigned fallback) -> unsigned {
    if (!surface) return fallback;
    if (!current || !current->fbo || surface->name != current->name) return surface->name;
    if (
      !feedback_copy.fbo
      || feedback_copy.width != current->width
      || feedback_copy.height != current->height
      || feedback_copy.format != current->format
    ) {
      feedback_copy.release();
      feedback_copy.width  = current->width;
      feedback_copy.height = current->height;
      feedback_copy.format = current->format;
      glGenTextures(1, &feedback_copy.name);
      glBindTexture(gl::k_texture_2d, feedback_copy.name);
      auto const type = current->format == pixel_format::rgba16_float  ? gl::k_half_float
                      : current->format == pixel_format::rgb10a2_unorm ? gl::k_unsigned_int_2_10_10_10_rev
                                                                       : gl::k_unsigned_byte;
      glTexImage2D(
        gl::k_texture_2d,
        0,
        static_cast<int>(intern(current->format)),
        current->width,
        current->height,
        0,
        gl::k_rgba,
        type,
        nullptr
      );
      glGenFramebuffers(1, &feedback_copy.fbo);
      glBindFramebuffer(gl::k_framebuffer, feedback_copy.fbo);
      glFramebufferTexture2D(
        gl::k_framebuffer, gl::k_color_attachment0, gl::k_texture_2d, feedback_copy.name, 0
      );
    }
    if (scissor_enabled) glDisable(gl::k_scissor_test);
    glBindFramebuffer(gl::k_read_framebuffer, current->fbo);
    glBindFramebuffer(gl::k_draw_framebuffer, feedback_copy.fbo);
    glBlitFramebuffer(
      0, 0, current->width, current->height, 0, 0, current->width, current->height, gl::k_color_buffer_bit, gl::k_nearest
    );
    glBindFramebuffer(gl::k_framebuffer, current->fbo);
    if (scissor_enabled) glEnable(gl::k_scissor_test);
    return feedback_copy.name;
  }

  auto bind(
    int                  kind,
    Constants const&     values,
    TextureHandle        handle,
    sampler_mode         sampler,
    ShaderBinding const* binding   = nullptr,
    bool                 projected = false
  ) -> void {
    if (binding && binding->shader.generation) {
      auto const& effect = effects[binding->shader.index];
      if (!effect.passes.empty()) {
        custom = &effect.passes[binding->technique][binding->pass];
        glUseProgram(custom->program);
        if (custom->stream >= 0) glUniform1i(custom->stream, kind);
        if (custom->flip >= 0) glUniform1f(custom->flip, current->fbo ? -1.f : 1.f);
        if (custom->height >= 0) glUniform1f(custom->height, current->fbo ? 0.f : static_cast<float>(current->height));
        if (custom->depth_clamp >= 0) glUniform1f(custom->depth_clamp, projected ? 0.f : 1.f);
        auto scene_values = values;
        bind_atlas(scene_values, PipelineKey{}, sampled_texture(*binding, handle, 0), surfaces);
        upload(gl::k_uniform_buffer, ubo, std::span{&scene_values, 1});
        auto const needed = ranges::max(binding->cbuffer_bytes.size(), custom->user_block_size);
        if (needed) {
          if (binding->cbuffer_bytes.size() >= needed) {
            upload(gl::k_uniform_buffer, user_buffer, binding->cbuffer_bytes);
          } else {
            user_scratch.assign(needed, std::byte{});
            ranges::copy(binding->cbuffer_bytes, user_scratch.begin());
            upload(gl::k_uniform_buffer, user_buffer, user_scratch);
          }
        }
        auto const image = [&](unsigned slot) {
          return find(slot == 8 ? backdrop : sampled_texture(*binding, handle, slot));
        };
        for (unsigned i{}; i < 9; ++i)
          if (custom->levels[i] >= 0) {
            auto const* surface = image(i);
            glUniform1ui(custom->levels[i], surface ? surface->levels : 0u);
          }
        auto const point = sampler == sampler_mode::point_wrap || sampler == sampler_mode::point_clamp;
        auto const wrap  = sampler > sampler_mode::linear_clamp;
        for (unsigned i{}; i < custom->units.size(); ++i) {
          auto const  unit    = custom->units[i];
          auto const* surface = image(unit.texture);
          glActiveTexture(gl::k_texture0 + i);
          glBindTexture(gl::k_texture_2d, avoid_feedback(surface, empty_texture));
          auto const sampler_id = custom->builtin_pixel && !unit.texture && !unit.state
                                ? builtin_samplers[(wrap ? 2u : 0u) + (point ? 0u : 1u)]
                                : custom->sampler[unit.state + (surface && surface->levels > 1 ? 9u : 0u)];
          glBindSampler(i, sampler_id);
        }
        bind_vertex(kind);
        return;
      }
    }
    glUniform1i(stream, kind);
    if (depth_clamp >= 0) glUniform1f(depth_clamp, projected ? 0.f : 1.f);
    upload(gl::k_uniform_buffer, ubo, std::span{&values, 1});
    if (auto* texture = find(handle)) {
      glBindTexture(gl::k_texture_2d, avoid_feedback(texture, 0));
      auto const filter =
        sampler == sampler_mode::point_wrap || sampler == sampler_mode::point_clamp ? gl::k_nearest : gl::k_linear;
      auto const wrap = sampler > sampler_mode::linear_clamp ? gl::k_repeat : gl::k_clamp_to_edge;
      glTexParameteri(gl::k_texture_2d, gl::k_texture_min_filter, static_cast<int>(filter));
      glTexParameteri(gl::k_texture_2d, gl::k_texture_mag_filter, static_cast<int>(filter));
      glTexParameteri(gl::k_texture_2d, gl::k_texture_wrap_s, static_cast<int>(wrap));
      glTexParameteri(gl::k_texture_2d, gl::k_texture_wrap_t, static_cast<int>(wrap));
    } else glBindTexture(gl::k_texture_2d, 0);
    bind_vertex(kind);
  }

  static auto states(bool test, bool write, cull_mode cull) -> void {
    if (test || write) glEnable(gl::k_depth_test);
    else glDisable(gl::k_depth_test);
    glDepthFunc(test ? gl::k_lequal : gl::k_always);
    glDepthMask(static_cast<unsigned char>(write));
    if (cull == cull_mode::none) glDisable(gl::k_cull_face);
    else {
      glEnable(gl::k_cull_face);
      glCullFace(cull == cull_mode::front ? gl::k_front : gl::k_back);
    }
  }

  auto sprites(Constants const& values, auto const& draw, std::span<SpriteInstance const> instances) -> void {
    upload(gl::k_array_buffer, vbo, instances);
    bind(1, values, draw.texture, draw.sampler, &draw.shader);
    glDrawArraysInstanced(gl::k_triangles, 0, 6, static_cast<int>(instances.size()));
    restore();
    ++stats.sprite_draws;
    stats.sprite_instances += instances.size();
  }

  auto record(RenderPass const& pass) -> void {
    auto& s = *destination(pass.target);
    select(s);
    backdrop = pass.backdrop;
    if (auto* source = find(pass.copy_source)) {
      glBindFramebuffer(gl::k_read_framebuffer, source->resolve ? source->resolve : source->fbo);
      glBlitFramebuffer(0, 0, s.width, s.height, 0, 0, s.width, s.height, gl::k_color_buffer_bit, gl::k_nearest);
      return;
    }
    Extent const extent{static_cast<unsigned>(s.width), static_cast<unsigned>(s.height)};
    auto const   view = pass_scissor(pass.viewport, extent);
    if (nonempty(pass.clear_rect)) clip(clamp_region(pass.clear_rect, extent), s);
    auto const c = pass.clear.color;
    glClearColor(c.r, c.g, c.b, c.a);
    glDepthMask(1);
    gl::clear_depth(pass.clear_depth.depth);
    auto const clear_mask =
      (pass.clear.enabled ? gl::k_color_buffer_bit : 0u) | (pass.clear_depth.enabled ? gl::k_depth_buffer_bit : 0u);
    if (clear_mask) glClear(clear_mask);
    if (!nonempty(view)) {
      s.finish();
      return;
    }
    glViewport(view.left, s.fbo ? view.top : s.height - view.bottom, view.right - view.left, view.bottom - view.top);
    clip(view, s);
    glEnable(gl::k_blend);
    for (auto const& d: pass.meshes) {
      auto const& m = meshes[d.mesh.index];
      glBindBuffer(gl::k_array_buffer, m.vbo);
      glBindBuffer(gl::k_element_array_buffer, m.ibo);
      Constants values{pass.camera.projection, math::mul(d.world, pass.camera.view)};
      values.control = {
        d.texture.generation != 0,
        static_cast<unsigned>(d.sampler),
        texture_alpha(d.blend, d.profile),
        d.blend == blend_mode::premultiplied_alpha
      };
      if (d.fog_enable && pass.fog.enabled) {
        values.fog     = pass.fog.color;
        values.options = pass.fog.options();
      }
      set_draw_light(values, pass, s.format, d.blend);
      states(d.depth_test, d.depth_write, d.cull);
      blend(d.blend, d.profile);
      bind(2, values, d.texture, d.sampler, nullptr, true);
      glDrawElements(gl::k_triangles, m.count, gl::k_unsigned_int, nullptr);
      ++stats.mesh_draws;
    }
    auto const width = static_cast<float>(s.width), height = static_cast<float>(s.height);
    auto const projection = math::ortho_off_center_lh(
      0,
      pass.logical_width > 0 ? pass.logical_width : width,
      pass.logical_height > 0 ? pass.logical_height : height,
      0,
      0,
      1
    );
    auto const setup = [&](Constants& values, auto const& d, bool glyph) {
      values.pixel_scale = logical_pixel_scale(pass, width, height);
      values.control     = {
        glyph ? 2u : static_cast<unsigned>(d.texture.generation != 0),
        static_cast<unsigned>(d.sampler),
        texture_alpha(d.blend, d.profile, d.scope),
        d.blend == blend_mode::premultiplied_alpha
      };
      if (d.alpha_threshold >= 0) {
        values.options[2]  = d.alpha_threshold;
        values.control[3] |= static_cast<unsigned>(d.comparison) << 1u;
      }
      blend(d.blend, d.profile);
    };
    for (auto const& d: pass.draws) {
      auto const area = draw_scissor(view, d.scissor);
      if (!nonempty(area)) continue;
      clip(area, s);
      states(d.depth_test, d.depth_write, d.cull);
      Constants values{d.projected ? d.camera.projection : projection, d.camera.view};
      if (d.projected && d.fog.enabled) {
        values.fog     = d.fog.color;
        values.options = d.fog.options();
      }
      values.hdr_params = vertex_bounds(d);
      setup(values, d, d.glyph);
      set_draw_light(values, pass, s.format, d.blend, d.pre_encoded);
      if (!d.instances.empty()) {
        sprites(values, d, d.instances);
        continue;
      }
      constexpr std::array primitive{gl::k_triangles, gl::k_triangle_strip, gl::k_lines, gl::k_points};
      auto const           mode = primitive[std::to_underlying(d.primitive)];
      if (!d.skin.empty()) {
        upload(gl::k_uniform_buffer, palette, d.shader.cbuffer_bytes);
        upload(gl::k_array_buffer, vbo, d.skin);
        bind(4, values, sampled_texture(d.shader, d.texture, 0), d.sampler, &d.shader, true);
        glDrawArrays(mode, 0, static_cast<int>(d.skin.size()));
        restore();
        continue;
      }
      upload(gl::k_array_buffer, vbo, d.stream());
      bind(0, values, d.texture, d.sampler, &d.shader, d.projected);
      if (!d.indices.empty()) {
        indices.resize(d.indices.size());
        ranges::transform(d.indices, indices.begin(), [&](auto i) {
          return static_cast<std::uint32_t>(d.base_vertex + i);
        });
        upload(gl::k_element_array_buffer, ibo, indices);
        glDrawElements(mode, static_cast<int>(indices.size()), gl::k_unsigned_int, nullptr);
      } else glDrawArrays(mode, 0, static_cast<int>(d.stream().size()));
      restore();
    }
    clip(view, s);
    states(false, false, cull_mode::none);
    for (auto const& d: pass.sprites) {
      Constants values{projection};
      setup(values, d, false);
      set_draw_light(values, pass, s.format, d.blend);
      sprites(values, d, d.instances);
    }
    s.finish();
  }

  auto record(PresentPass const& pass) -> void {
    auto&       s      = *destination(pass.destination);
    auto const& source = *find(pass.source);
    select(s);
    states(false, false, cull_mode::none);
    glDisable(gl::k_blend);
    glClearColor(0, 0, 0, 1);
    glClear(gl::k_color_buffer_bit);
    Constants  values{};
    auto const vp = present_viewport(
      pass.config,
      static_cast<float>(source.width),
      static_cast<float>(source.height),
      static_cast<float>(s.width),
      static_cast<float>(s.height),
      values
    );
    set_hdr(values, pass.config, s.format, {});
    auto const round = [](float x) { return static_cast<int>(std::round(x)); };
    glViewport(round(vp.x), round(vp.y), round(vp.x + vp.width) - round(vp.x), round(vp.y + vp.height) - round(vp.y));
    bind(
      3,
      values,
      TextureHandle{pass.source.index, pass.source.generation},
      pass.config.filter == present_filter::integer_nearest ? sampler_mode::point_clamp : sampler_mode::linear_clamp,
      nullptr,
      true
    );
    glDrawArrays(gl::k_triangles, 0, 6);
    s.finish();
  }

  template<class T>
  auto read(RenderTargetHandle target, unsigned& w, unsigned& h, std::vector<T>& out) -> status {
    auto* s = find(target);
    if (!s) return std::unexpected(error::invalid_handle);
    if (!activate()) return std::unexpected(error::platform_unavailable);
    w = static_cast<unsigned>(s->width);
    h = static_cast<unsigned>(s->height);
    if (w > out.max_size() / h / 4) return std::unexpected(error::invalid_argument);
    out.resize(4uz * w * h);
    glBindFramebuffer(gl::k_framebuffer, s->resolve ? s->resolve : s->fbo);
    glReadPixels(
      0, 0, s->width, s->height, gl::k_rgba, std::same_as<T, float> ? gl::k_float : gl::k_unsigned_byte, out.data()
    );
    if (glGetError()) return std::unexpected(error::read_failed);
    return {};
  }
};

GlBackend::GlBackend()                                        = default;
GlBackend::~GlBackend()                                       = default;
GlBackend::GlBackend(GlBackend&&) noexcept                    = default;
auto GlBackend::operator=(GlBackend&&) noexcept -> GlBackend& = default;

auto GlBackend::initialize(DeviceConfig const& cfg) -> status {
  auto g = std::make_unique<Impl>();
  if (!cfg.window) {
    if (!SDL_InitSubSystem(sdl::init_video)) return std::unexpected(error::platform_unavailable);
    g->owns = true;
  }
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, gl::es ? sdl::gl_es : sdl::gl_core);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, gl::es ? 0 : 3);
  g->window = cfg.window ? cfg.window : SDL_CreateWindow("dnc", 1, 1, sdl::window_opengl | sdl::window_hidden);
  if (!g->window || !gl::prepare_window(g->window)) return std::unexpected(error::platform_unavailable);
  g->context = SDL_GL_CreateContext(g->window);
  if (!g->activate()) return std::unexpected(error::platform_unavailable);
  auto const swapped = SDL_GL_SetSwapInterval(cfg.allow_tearing ? 0 : 1);
  g->immediate       = g->owns || (swapped && cfg.allow_tearing);
  g->program         = build_program();
  if (!g->program) return std::unexpected(error::platform_unavailable);
  glGenTextures(1, &g->empty_texture);
  glBindTexture(gl::k_texture_2d, g->empty_texture);
  constexpr std::array<unsigned, 1> zero{};
  glTexImage2D(
    gl::k_texture_2d, 0, static_cast<int>(gl::k_rgba8), 1, 1, 0, gl::k_rgba, gl::k_unsigned_byte, zero.data()
  );
  glGenVertexArrays(1, &g->vao);
  glBindVertexArray(g->vao);
  glGenBuffers(1, &g->vbo);
  glGenBuffers(1, &g->ibo);
  glGenBuffers(1, &g->palette);
  glBindBuffer(gl::k_uniform_buffer, g->palette);
  glBufferData(gl::k_uniform_buffer, 3968, nullptr, gl::k_stream_draw);
  glUniformBlockBinding(g->program, glGetUniformBlockIndex(g->program, "Skin"), 2);
  glBindBufferBase(gl::k_uniform_buffer, 2, g->palette);
  glGenBuffers(1, &g->user_buffer);
  glBindBuffer(gl::k_uniform_buffer, g->user_buffer);
  // Preallocate a zeroed UBO block so WebGL 2 / ANGLE size checks pass before the first custom draw.
  constexpr std::array<std::byte, 256> initial_user_ubo{};
  glBufferData(gl::k_uniform_buffer, initial_user_ubo.size(), initial_user_ubo.data(), gl::k_stream_draw);
  glBindBufferBase(gl::k_uniform_buffer, 1, g->user_buffer);
  glGenSamplers(static_cast<int>(g->builtin_samplers.size()), g->builtin_samplers.data());
  for (unsigned i{}; i < g->builtin_samplers.size(); ++i) {
    auto const filter = static_cast<int>((i & 1u) ? gl::k_linear : gl::k_nearest);
    auto const wrap   = static_cast<int>((i & 2u) ? gl::k_repeat : gl::k_clamp_to_edge);
    glSamplerParameteri(g->builtin_samplers[i], gl::k_texture_min_filter, filter);
    glSamplerParameteri(g->builtin_samplers[i], gl::k_texture_mag_filter, filter);
    glSamplerParameteri(g->builtin_samplers[i], gl::k_texture_wrap_s, wrap);
    glSamplerParameteri(g->builtin_samplers[i], gl::k_texture_wrap_t, wrap);
  }
  glGenBuffers(1, &g->ubo);
  glUniformBlockBinding(g->program, glGetUniformBlockIndex(g->program, "Scene"), 0);
  glBindBufferBase(gl::k_uniform_buffer, 0, g->ubo);
  g->stream      = glGetUniformLocation(g->program, "stream");
  g->flip        = glGetUniformLocation(g->program, "flip");
  g->depth_clamp = glGetUniformLocation(g->program, "dncDepthClamp");
  glPixelStorei(gl::k_unpack_alignment, 1);
  if (glGetError()) return std::unexpected(error::platform_unavailable);
  impl_ = std::move(g);
  return resize(cfg.width ? cfg.width : 1, cfg.height ? cfg.height : 1);
}

auto GlBackend::probe(DeviceConfig const& config) -> bool {
  GlBackend device;
  return device.initialize(config).has_value();
}

auto GlBackend::inspect_capabilities(DeviceConfig const& config, bool) -> BackendStatus {
  return {backend_name, probe(config)};
}

auto GlBackend::supports_gpu(gpu_preference gpu) -> bool { return gpu == gpu_preference::automatic; }

auto GlBackend::resize(unsigned w, unsigned h) -> status {
  if (!impl_ || !w || !h || w > 32768 || h > 32768) return std::unexpected(error::invalid_argument);
  impl_->screen.width  = static_cast<int>(w);
  impl_->screen.height = static_cast<int>(h);
  return {};
}

namespace {
// Khronos registry enums are shared between desktop GL and WebGL extensions.
constexpr auto block_format(pixel_format f) noexcept -> unsigned {
  using enum pixel_format;
  switch (f) {
  case bc1          : return 0x83f1;
  case bc2          : return 0x83f2;
  case bc3          : return 0x83f3;
  case bc1_srgb     : return 0x8c4d;
  case bc2_srgb     : return 0x8c4e;
  case bc3_srgb     : return 0x8c4f;
  case bc4          : return 0x8dbb;
  case bc5          : return 0x8dbd;
  case bc6h_signed  : return 0x8e8e;
  case bc6h_unsigned: return 0x8e8f;
  case bc7          : return 0x8e8c;
  case bc7_srgb     : return 0x8e8d;
  default           : return 0;
  }
}
}  // namespace

auto GlBackend::supports_texture(pixel_format format) const -> bool {
  if (!impl_ || !impl_->activate()) return false;
  using enum pixel_format;
  switch (format) {
  case bc1_srgb:
  case bc2_srgb:
  case bc3_srgb:
    if (gl::es) return gl::extension("WEBGL_compressed_texture_s3tc_srgb");
    [[fallthrough]];
  case bc1:
  case bc2:
  case bc3: return gl::extension("GL_EXT_texture_compression_s3tc") || gl::extension("WEBGL_compressed_texture_s3tc");
  case bc4:
  case bc5:
    return !gl::es || gl::extension("GL_ARB_texture_compression_rgtc") || gl::extension("EXT_texture_compression_rgtc");
  case bc6h_signed  :
  case bc6h_unsigned:
  case bc7          :
  case bc7_srgb:
    return gl::extension("GL_ARB_texture_compression_bptc")
        || gl::extension("GL_EXT_texture_compression_bptc")
        || gl::extension("EXT_texture_compression_bptc");
  default: return format <= rgb10a2_unorm && format != d24_unorm_s8_uint;
  }
}

auto GlBackend::create_textures(std::span<TextureUpload const> uploads) -> result<std::vector<TextureHandle>> {
  return upload_sequence(*this, uploads);
}

auto
GlBackend::create_texture(unsigned w, unsigned h, pixel_format fmt, std::span<std::byte const> bytes, TextureDesc desc)
  -> result<TextureHandle> {
  if (!impl_ || !w || !h || w > 16384 || h > 16384 || fmt == pixel_format::d24_unorm_s8_uint)
    return std::unexpected(error::invalid_argument);
  if (
    (!bytes.empty() || compressed(fmt) || desc.levels != 1)
    && !valid_chain(fmt, w, h, desc.levels, bytes.size(), desc.generate_mipmaps)
  )
    return std::unexpected(error::invalid_argument);
  if (compressed(fmt) && !supports_texture(fmt)) return std::unexpected(error::unsupported_format);
  if (!impl_->activate()) return std::unexpected(error::platform_unavailable);
  Surface s{.generation = impl_->next(), .width = static_cast<int>(w), .height = static_cast<int>(h), .format = fmt};
  glGenTextures(1, &s.name);
  glBindTexture(gl::k_texture_2d, s.name);
  glTexParameteri(gl::k_texture_2d, gl::k_texture_min_filter, static_cast<int>(gl::k_linear));
  auto const             type = fmt == pixel_format::rgba16_float  ? gl::k_half_float
                              : fmt == pixel_format::rgb10a2_unorm ? gl::k_unsigned_int_2_10_10_10_rev
                                                                   : gl::k_unsigned_byte;
  std::vector<std::byte> rgba;
  if (fmt == pixel_format::bgra8_unorm && !bytes.empty()) {
    rgba.assign_range(bytes);
    for (std::size_t i{}; i < rgba.size(); i += 4) ranges::swap(rgba[i], rgba[i + 2]);
    bytes = rgba;
  }
  s.levels = desc.levels;
  if (!desc.generate_mipmaps)
    glTexParameteri(gl::k_texture_2d, gl::k_texture_max_level, static_cast<int>(desc.levels - 1));
  for (unsigned level{}; level < desc.levels; ++level) {
    auto const layout = mip_layout(fmt, w, h);
    auto const lod    = static_cast<int>(level);
    if (compressed(fmt))
      glCompressedTexImage2D(
        gl::k_texture_2d,
        lod,
        block_format(fmt),
        static_cast<int>(w),
        static_cast<int>(h),
        0,
        static_cast<int>(layout.slice_size),
        bytes.data()
      );
    else
      glTexImage2D(
        gl::k_texture_2d,
        lod,
        static_cast<int>(intern(fmt)),
        static_cast<int>(w),
        static_cast<int>(h),
        0,
        fmt == pixel_format::r8_unorm ? gl::k_red : gl::k_rgba,
        type,
        bytes.empty() ? nullptr : bytes.data()
      );
    if (!bytes.empty()) bytes = bytes.subspan(layout.slice_size);
    w = ranges::max(1u, w / 2);
    h = ranges::max(1u, h / 2);
  }
  if (desc.generate_mipmaps) {
    glGenerateMipmap(gl::k_texture_2d);
    s.levels = static_cast<unsigned>(std::bit_width(static_cast<unsigned>(ranges::max(s.width, s.height))));
  }
  if (glGetError()) {
    s.release();
    return std::unexpected(error::unsupported_format);
  }
  ++impl_->stats.texture_uploads;
  return TextureHandle{impl_->insert(impl_->surfaces, s), s.generation};
}

auto GlBackend::create_render_target(RenderTargetDesc desc) -> result<RenderTargetHandle> {
  if (!std::has_single_bit(desc.sample_count)) return std::unexpected(error::invalid_argument);
  auto texture = create_texture(desc.width, desc.height, desc.format, {});
  auto target  = texture.transform([](TextureHandle h) { return RenderTargetHandle{h.index, h.generation}; });
  if (!target) return target;
  auto& s   = *impl_->find(*texture);
  s.samples = desc.sample_count;
  glGenFramebuffers(1, &s.fbo);
  glBindFramebuffer(gl::k_framebuffer, s.fbo);
  glFramebufferTexture2D(gl::k_framebuffer, gl::k_color_attachment0, gl::k_texture_2d, s.name, 0);
  auto const attach = [&](unsigned& buffer, unsigned format, unsigned point) {
    glGenRenderbuffers(1, &buffer);
    glBindRenderbuffer(gl::k_renderbuffer, buffer);
    if (s.samples == 1) glRenderbufferStorage(gl::k_renderbuffer, format, s.width, s.height);
    else glRenderbufferStorageMultisample(gl::k_renderbuffer, static_cast<int>(s.samples), format, s.width, s.height);
    glFramebufferRenderbuffer(gl::k_framebuffer, point, gl::k_renderbuffer, buffer);
  };
  auto complete = glCheckFramebufferStatus(gl::k_framebuffer) == gl::k_framebuffer_complete;
  if (s.samples > 1) {
    s.resolve = s.fbo;
    glGenFramebuffers(1, &s.fbo);
    glBindFramebuffer(gl::k_framebuffer, s.fbo);
    attach(s.color, intern(s.format), gl::k_color_attachment0);
  }
  if (desc.with_depth) attach(s.depth, gl::k_depth24_stencil8, gl::k_depth_stencil_attachment);
  if (glGetError() || !complete || glCheckFramebufferStatus(gl::k_framebuffer) != gl::k_framebuffer_complete) {
    s.release();
    return std::unexpected(error::unsupported_format);
  }
  return target;
}

auto GlBackend::create_render_target(unsigned w, unsigned h) -> result<RenderTargetHandle> {
  return create_render_target({w, h});
}

auto GlBackend::render_target_texture(RenderTargetHandle h) const -> result<TextureHandle> {
  if (!impl_ || !impl_->find(h)) return std::unexpected(error::invalid_handle);
  return TextureHandle{h.index, h.generation};
}

auto GlBackend::destroy_texture(TextureHandle h) -> status {
  auto* s = impl_ ? impl_->find(h) : nullptr;
  if (!s || s->fbo) return std::unexpected(error::invalid_handle);
  if (!impl_->activate()) return std::unexpected(error::platform_unavailable);
  s->release();
  return {};
}

auto GlBackend::destroy_render_target(RenderTargetHandle h) -> status {
  auto* s = impl_ ? impl_->find(h) : nullptr;
  if (!s) return std::unexpected(error::invalid_handle);
  if (!impl_->activate()) return std::unexpected(error::platform_unavailable);
  s->release();
  return {};
}

auto GlBackend::create_mesh(std::span<Vertex3d const> vertices, std::span<std::uint32_t const> indices)
  -> result<MeshHandle> {
  if (
    !impl_
    || vertices.empty()
    || indices.empty()
    || indices.size() % 3
    || indices.size() > std::numeric_limits<int>::max()
    || ranges::any_of(indices, [&](auto i) { return i >= vertices.size(); })
  )
    return std::unexpected(error::invalid_argument);
  if (!impl_->activate()) return std::unexpected(error::platform_unavailable);
  Mesh mesh{.generation = impl_->next(), .count = static_cast<int>(indices.size())};
  glBindVertexArray(impl_->vao);
  glGenBuffers(1, &mesh.vbo);
  glGenBuffers(1, &mesh.ibo);
  upload(gl::k_array_buffer, mesh.vbo, vertices, gl::k_static_draw);
  upload(gl::k_element_array_buffer, mesh.ibo, indices, gl::k_static_draw);
  if (glGetError()) {
    mesh.release();
    return std::unexpected(error::platform_unavailable);
  }
  ++impl_->stats.mesh_uploads;
  return MeshHandle{impl_->insert(impl_->meshes, mesh), mesh.generation};
}

auto GlBackend::destroy_mesh(MeshHandle h) -> status {
  if (!impl_ || !impl_->valid_mesh(h)) return std::unexpected(error::invalid_handle);
  if (!impl_->activate()) return std::unexpected(error::platform_unavailable);
  impl_->meshes[h.index].release();
  return {};
}

auto GlBackend::create_shader(shader::Program const& input) -> result<ShaderHandle> {
  if (!impl_) return std::unexpected(error::platform_unavailable);
  if (auto skin = shader::skin_program(); skin && *skin == input) {
    auto const generation = impl_->next();
    return ShaderHandle{impl_->insert(impl_->effects, Impl::Effect{std::move(*skin), generation}), generation};
  }
  if (!impl_->activate() || input.techniques.empty()) return std::unexpected(error::invalid_argument);
  for (auto const& technique: input.techniques) {
    if (technique.passes.empty()) return std::unexpected(error::invalid_argument);
    for (auto const& pass: technique.passes) {
      if ((pass.vertex.empty() && pass.pixel.empty()) || pass.cbuffer_size > 65536 || pass.cbuffer_size % 16) {
        SDL_Log(
          "dnc %s %s/%s: missing shader stage or invalid b1 size %u",
          graphics_api,
          technique.name.c_str(),
          pass.name.c_str(),
          pass.cbuffer_size
        );
        return std::unexpected(error::invalid_argument);
      }
    }
  }
  Impl::Effect effect{input, impl_->next()};
  for (auto const& tech: input.techniques) {
    auto& out = effect.passes.emplace_back();
    for (auto const& pass: tech.passes)
      if (!link_effect(out.emplace_back(), pass, input)) {
        effect.release();
        glUseProgram(impl_->program);
        SDL_Log("dnc %s failed to create %s/%s", graphics_api, tech.name.c_str(), pass.name.c_str());
        return std::unexpected(error::platform_unavailable);
      }
  }
  glUseProgram(impl_->program);
  auto const serial = effect.generation;
  return ShaderHandle{impl_->insert(impl_->effects, std::move(effect)), serial};
}

auto GlBackend::destroy_shader(ShaderHandle h) -> status {
  if (!impl_ || !impl_->valid_shader(h)) return std::unexpected(error::invalid_handle);
  if (!impl_->activate()) return std::unexpected(error::platform_unavailable);
  impl_->effects[h.index].release();
  impl_->effects[h.index] = {};
  return {};
}

auto GlBackend::submit(RenderFrame const& frame) -> status {
  if (!impl_ || !impl_->activate()) return std::unexpected(error::platform_unavailable);
  auto& g     = *impl_;
  auto  valid = validate_frame(g, frame);
  if (!valid) return std::unexpected(valid.error());
  auto& timer = g.timers[g.timer_index];
  if (frame.samples && !frame.tag.extra)
    for (auto& entry: g.timers) entry.elapsed.prepare();
  double     elapsed{};
  auto const measuring = frame.samples && timer.elapsed.id && (!timer.tag.serial || timer.elapsed.read(elapsed));
  if (measuring) {
    frame.samples->receive(timer.tag, elapsed);
    timer.elapsed.begin();
  }
  glUseProgram(g.program);
  glBindVertexArray(g.vao);
  glActiveTexture(gl::k_texture0);
  for (auto const& pass: frame.passes) g.record(pass);
  for (auto const& pass: frame.presents) g.record(pass);
  if (measuring) {
    timer.elapsed.end();
    timer.tag     = frame.tag;
    g.timer_index = (g.timer_index + 1) % g.timers.size();
  }
  if (!g.immediate && frame.samples) g.completion.submit();
  if (auto err = glGetError()) {
    SDL_Log("dnc OpenGL submission: %u", err);
    ++g.stats.debug_error_count;
    return std::unexpected(error::platform_unavailable);
  }
  return {};
}

auto GlBackend::present() -> status {
  if (!impl_ || !impl_->activate() || !SDL_GL_SwapWindow(impl_->window))
    return std::unexpected(error::platform_unavailable);
  return {};
}

auto GlBackend::extra_ready(bool, bool) noexcept -> bool {
  return impl_ && impl_->activate() && (impl_->immediate || (gl::interval() != 0 && impl_->completion.ready()));
}

auto GlBackend::present_extra() noexcept -> result<bool> {
  if (!impl_ || !impl_->activate()) return std::unexpected(error::platform_unavailable);
  auto const interval = impl_->immediate ? 0 : gl::interval();
  if (interval && !SDL_GL_SetSwapInterval(0)) return false;
  auto const shown = present();
  if (interval && !SDL_GL_SetSwapInterval(interval)) return std::unexpected(error::platform_unavailable);
  if (!shown) return std::unexpected(error::platform_unavailable);
  return true;
}

auto GlBackend::wait_for_frame() -> status { return {}; }

auto GlBackend::retirement_backlog() -> RetirementBacklog { return {}; }

auto GlBackend::pending_retirements() const noexcept -> std::size_t { return 0; }

auto GlBackend::wait_idle() -> status {
  if (!impl_ || !impl_->activate()) return std::unexpected(error::platform_unavailable);
  glFinish();
  return {};
}

auto GlBackend::drain_retired_step() -> bool { return false; }

auto GlBackend::readback_rgba(RenderTargetHandle h, unsigned& w, unsigned& height, std::vector<std::uint8_t>& out)
  -> status {
  if (!impl_) return std::unexpected(error::invalid_handle);
  return impl_->read(h, w, height, out);
}

auto GlBackend::readback_rgba16f(RenderTargetHandle h, unsigned& w, unsigned& height, std::vector<float>& out)
  -> status {
  if (!impl_) return std::unexpected(error::invalid_handle);
  return impl_->read(h, w, height, out);
}

auto GlBackend::telemetry() const -> FrameTelemetry { return impl_ ? impl_->stats : FrameTelemetry{}; }
}  // namespace engine::graphics
