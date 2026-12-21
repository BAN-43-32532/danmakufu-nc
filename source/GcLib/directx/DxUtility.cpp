#include "DxUtility.hpp"
import std;
import dnc.engine.session.render_objects;
using namespace directx;
namespace rs=engine::session;
namespace hit=engine::collision;

int ColorAccess::GetColorA(D3DCOLOR& color) {return rs::get_color_a(color);}
D3DCOLOR& ColorAccess::SetColorA(D3DCOLOR& color,int value) {return color=rs::set_color_a(color,value);}
int ColorAccess::GetColorR(D3DCOLOR color) {return rs::get_color_r(color);}
D3DCOLOR& ColorAccess::SetColorR(D3DCOLOR& color,int value) {return color=rs::set_color_r(color,value);}
int ColorAccess::GetColorG(D3DCOLOR& color) {return rs::get_color_g(color);}
D3DCOLOR& ColorAccess::SetColorG(D3DCOLOR& color,int value) {return color=rs::set_color_g(color,value);}
int ColorAccess::GetColorB(D3DCOLOR& color) {return rs::get_color_b(color);}
D3DCOLOR& ColorAccess::SetColorB(D3DCOLOR& color,int value) {return color=rs::set_color_b(color,value);}
D3DCOLORVALUE ColorAccess::SetColor(D3DCOLORVALUE value,D3DCOLOR color) {return rs::tint(value,color);}
Material ColorAccess::SetColor(Material value,D3DCOLOR color) {return rs::tint(value,color);}
D3DCOLOR& ColorAccess::ApplyAlpha(D3DCOLOR& color,double alpha) {return color=rs::fade_color(color,{alpha});}
D3DCOLOR& ColorAccess::SetColorHSV(D3DCOLOR& color,int h,int s,int v) {return color=rs::hsv(color,{h,s,v});}

woo::Vec4 DxMath::VectMatMulti(woo::Vec4 v,woo::Mat4& m) {return rs::transform_point(v,m);}
bool DxMath::IsIntersected(woo::Vec2& p,std::vector<woo::Vec2>& points) {return rs::inside(p,points);}
namespace {
constexpr auto circle=[](DxCircle& c){return hit::Circle{c.GetX(),c.GetY(),c.GetR()};};
constexpr auto segment=[](DxWidthLine& l){return hit::Segment{{l.GetX1(),l.GetY1()},{l.GetX2(),l.GetY2()},l.GetWidth()};};
}
bool DxMath::IsIntersected(DxCircle& a,DxCircle& b) {return hit::intersect(circle(a),circle(b));}
bool DxMath::IsIntersected(DxCircle& c,DxWidthLine& l) {return hit::intersect(circle(c),segment(l));}
bool DxMath::IsIntersected(DxWidthLine& a,DxWidthLine& b) {return hit::intersect(segment(a),segment(b));}
bool DxMath::IsIntersected(DxLine3D& line,std::vector<DxTriangle>& triangles,std::vector<woo::Vec3>& out) {
  out.clear();
  rs::Ray ray{line.GetPosition(0),line.GetPosition(1)};
  for(auto& t:triangles)
    if(auto hit_point=rs::crossing(ray,{t.GetPosition1(),t.GetPosition2(),t.GetPosition3()}))out.push_back(*hit_point);
  return !out.empty();
}
