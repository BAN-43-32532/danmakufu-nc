#ifndef __DIRECTX_UTILITY__
#define __DIRECTX_UTILITY__

#include "DxConstant.hpp"

namespace directx {

/**********************************************************
//ColorAccess
**********************************************************/
class ColorAccess {
public:
	enum {
		BIT_ALPHA = 24,
		BIT_RED = 16,
		BIT_GREEN = 8,
		BIT_BLUE = 0,
	};
	static int GetColorA(D3DCOLOR& color);
	static D3DCOLOR& SetColorA(D3DCOLOR& color, int alpha);
	static int GetColorR(D3DCOLOR color);
	static D3DCOLOR& SetColorR(D3DCOLOR& color, int red);
	static int GetColorG(D3DCOLOR& color);
	static D3DCOLOR& SetColorG(D3DCOLOR& color, int green);
	static int GetColorB(D3DCOLOR& color);
	static D3DCOLOR& SetColorB(D3DCOLOR& color, int blue);

	static D3DCOLORVALUE SetColor(D3DCOLORVALUE value, D3DCOLOR color);
	static Material SetColor(Material mat, D3DCOLOR color);
	static D3DCOLOR& ApplyAlpha(D3DCOLOR& color, double alpha);

	static D3DCOLOR& SetColorHSV(D3DCOLOR& color, int hue, int saturation, int value);
};

/**********************************************************
//衝突判定用図形
**********************************************************/
class DxCircle {
public:
	DxCircle()
	{
		x_ = 0;
		y_ = 0;
		r_ = 0;
	}
	DxCircle(double x, double y, double r)
	{
		x_ = x;
		y_ = y;
		r_ = r;
	}
	virtual ~DxCircle() {}
	double GetX() { return x_; }
	void SetX(float x) { x_ = x; }
	double GetY() { return y_; }
	void SetY(float y) { y_ = y; }
	double GetR() { return r_; }
	void SetR(float r) { r_ = r; }

private:
	double x_;
	double y_;
	double r_;
};

class DxWidthLine {
	//幅のある線分
public:
	DxWidthLine()
	{
		posX1_ = 0;
		posY1_ = 0;
		posX2_ = 0;
		posY2_ = 0;
		width_ = 0;
	}
	DxWidthLine(double x1, double y1, double x2, double y2, double width)
	{
		posX1_ = x1;
		posY1_ = y1;
		posX2_ = x2;
		posY2_ = y2;
		width_ = width;
	}
	virtual ~DxWidthLine() {}
	double GetX1() { return posX1_; }
	double GetY1() { return posY1_; }
	double GetX2() { return posX2_; }
	double GetY2() { return posY2_; }
	double GetWidth() { return width_; }

private:
	double posX1_;
	double posY1_;
	double posX2_;
	double posY2_;
	double width_;
};

class DxLine3D {
public:
	DxLine3D(){};
	DxLine3D(const woo::Vec3& p1, const woo::Vec3& p2)
	{
		vertex_[0] = p1;
		vertex_[1] = p2;
	}

	woo::Vec3& GetPosition(int index) { return vertex_[index]; }
	woo::Vec3& GetPosition1() { return vertex_[0]; }
	woo::Vec3& GetPosition2() { return vertex_[1]; }

private:
	woo::Vec3 vertex_[2];
};

class DxTriangle {
public:
	DxTriangle() {}
	DxTriangle(const woo::Vec3& p1, const woo::Vec3& p2, const woo::Vec3& p3)
	{
		vertex_[0] = p1;
		vertex_[1] = p2;
		vertex_[2] = p3;
		_Compute();
	}

	woo::Vec3& GetPosition(int index) { return vertex_[index]; }
	woo::Vec3& GetPosition1() { return vertex_[0]; }
	woo::Vec3& GetPosition2() { return vertex_[1]; }
	woo::Vec3& GetPosition3() { return vertex_[2]; }

private:
	woo::Vec3 vertex_[3];
	woo::Vec3 normal_;

	void _Compute()
	{
		woo::Vec3 lv[3];
		lv[0] = vertex_[1] - vertex_[0];
		woo::unit(&lv[0], &lv[0]);

		lv[1] = vertex_[2] - vertex_[1];
		woo::unit(&lv[1], &lv[1]);

		lv[2] = vertex_[0] - vertex_[2];
		woo::unit(&lv[2], &lv[2]);

		woo::Vec3 cross;
		woo::normal(&cross, &lv[0], &lv[1]);
		woo::unit(&normal_, &cross);
	}
};

/**********************************************************
//DxMath
**********************************************************/
class DxMath {
public:
	static woo::Vec2 Normalize(const woo::Vec2& v)
	{
		woo::Vec2 result;
		return *woo::unit(&result, &v);
	}
	static woo::Vec3 Normalize(const woo::Vec3& v)
	{
		woo::Vec3 result;
		return *woo::unit(&result, &v);
	}
	static float DotProduct(const woo::Vec2& v1, const woo::Vec2& v2)
	{
		return woo::product(&v1, &v2);
	}
	static float DotProduct(const woo::Vec3& v1, const woo::Vec3& v2)
	{
		return woo::product(&v1, &v2);
	}
	static float CrossProduct(const woo::Vec2& v1, const woo::Vec2& v2)
	{
		return woo::ccw(&v1, &v2);
	}
	static woo::Vec3 CrossProduct(const woo::Vec3& v1, const woo::Vec3& v2)
	{
		woo::Vec3 result;
		return *woo::normal(&result, &v1, &v2);
	}

	//ベクトルと行列の積
	static woo::Vec4 VectMatMulti(woo::Vec4 v, woo::Mat4& mat);

	//衝突判定：点－多角形
	static bool IsIntersected(woo::Vec2& pos, std::vector<woo::Vec2>& list);

	//衝突判定：円-円
	static bool IsIntersected(DxCircle& circle1, DxCircle& circle2);

	//衝突判定：円-直線
	static bool IsIntersected(DxCircle& circle, DxWidthLine& line);

	//衝突判定：直線-直線
	static bool IsIntersected(DxWidthLine& line1, DxWidthLine& line2);

	//衝突判定：直線：三角
	static bool IsIntersected(DxLine3D& line, std::vector<DxTriangle>& triangles, std::vector<woo::Vec3>& out);
};

struct RECT_D {
	double left;
	double top;
	double right;
	double bottom;
};

inline RECT_D GetRectD(const RECT& rect)
{
	RECT_D res = { (double)rect.left, (double)rect.top, (double)rect.right, (double)rect.bottom };
	return res;
}

inline void SetRectD(RECT_D* rect, double left, double top, double right, double bottom)
{
	rect->left = left;
	rect->top = top;
	rect->right = right;
	rect->bottom = bottom;
}

} // namespace directx

#endif
