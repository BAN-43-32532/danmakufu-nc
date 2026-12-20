#include "Common.hpp"
import std;

KeyCodeList::KeyCodeList()
{
	static constexpr struct { int code; LPCWSTR label; } keys[]{
		{DIK_ESCAPE, L"Esc"}, {DIK_1, L"1"}, {DIK_2, L"2"},
		{DIK_3, L"3"}, {DIK_4, L"4"}, {DIK_5, L"5"},
		{DIK_6, L"6"}, {DIK_7, L"7"}, {DIK_8, L"8"},
		{DIK_9, L"9"}, {DIK_0, L"0"}, {DIK_MINUS, L"-"},
		{DIK_EQUALS, L"="}, {DIK_BACK, L"Back Space "}, {DIK_TAB, L"Tab"},
		{DIK_Q, L"Q"}, {DIK_W, L"W"}, {DIK_E, L"E"},
		{DIK_R, L"R"}, {DIK_T, L"T"}, {DIK_Y, L"Y"},
		{DIK_U, L"U"}, {DIK_I, L"I"}, {DIK_O, L"O"},
		{DIK_P, L"P"}, {DIK_LBRACKET, L"["}, {DIK_RBRACKET, L"]"},
		{DIK_RETURN, L"Enter"}, {DIK_LCONTROL, L"Ctrl (Left)"}, {DIK_A, L"A"},
		{DIK_S, L"S"}, {DIK_D, L"D"}, {DIK_F, L"F"},
		{DIK_G, L"G"}, {DIK_H, L"H"}, {DIK_J, L"J"},
		{DIK_K, L"K"}, {DIK_L, L"L"}, {DIK_SEMICOLON, L";"},
		{DIK_APOSTROPHE, L"'"}, {DIK_GRAVE, L"`"}, {DIK_LSHIFT, L"Shift (Left)"},
		{DIK_BACKSLASH, L"\\"}, {DIK_Z, L"Z"}, {DIK_X, L"X"},
		{DIK_C, L"C"}, {DIK_V, L"V"}, {DIK_B, L"B"},
		{DIK_N, L"N"}, {DIK_M, L"M"}, {DIK_COMMA, L","},
		{DIK_PERIOD, L"."}, {DIK_SLASH, L"/"}, {DIK_RSHIFT, L"Shift (Right)"},
		{DIK_MULTIPLY, L"* (Numpad)"}, {DIK_LMENU, L"Alt (Left)"}, {DIK_SPACE, L"Space"},
		{DIK_CAPITAL, L"Caps Lock"}, {DIK_F1, L"F1"}, {DIK_F2, L"F2"},
		{DIK_F3, L"F3"}, {DIK_F4, L"F4"}, {DIK_F5, L"F5"},
		{DIK_F6, L"F6"}, {DIK_F7, L"F7"}, {DIK_F8, L"F8"},
		{DIK_F9, L"F9"}, {DIK_F10, L"F10"}, {DIK_NUMLOCK, L"Num Lock"},
		{DIK_SCROLL, L"Scroll Lock"}, {DIK_NUMPAD7, L"7 (Numpad)"}, {DIK_NUMPAD8, L"8 (Numpad)"},
		{DIK_NUMPAD9, L"9 (Numpad)"}, {DIK_SUBTRACT, L"- (Numpad)"}, {DIK_NUMPAD4, L"4 (Numpad)"},
		{DIK_NUMPAD5, L"5 (Numpad)"}, {DIK_NUMPAD6, L"6 (Numpad)"}, {DIK_ADD, L"+ (Numpad)"},
		{DIK_NUMPAD1, L"1 (Numpad)"}, {DIK_NUMPAD2, L"2 (Numpad)"}, {DIK_NUMPAD3, L"3 (Numpad)"},
		{DIK_NUMPAD0, L"0 (Numpad)"}, {DIK_DECIMAL, L". (Numpad)"}, {DIK_F11, L"F11"},
		{DIK_F12, L"F12"}, {DIK_F13, L"F13"}, {DIK_F14, L"F14"},
		{DIK_F15, L"F15"}, {DIK_KANA, L"カナ"}, {DIK_CONVERT, L"変換"},
		{DIK_NOCONVERT, L"無変換"}, {DIK_YEN, L"\\"}, {DIK_NUMPADEQUALS, L"(Numpad)"},
		{DIK_CIRCUMFLEX, L"^"}, {DIK_AT, L"@"}, {DIK_COLON, L":"},
		{DIK_UNDERLINE, L"_"}, {DIK_KANJI, L"漢字"}, {DIK_STOP, L"Stop"},
		{DIK_AX, L"(Japan AX)"}, {DIK_UNLABELED, L"(J3100)"}, {DIK_NUMPADENTER, L"Enter (Numpad)"},
		{DIK_RCONTROL, L"Ctrl (Right)"}, {DIK_NUMPADCOMMA, L", (Numpad)"}, {DIK_DIVIDE, L"/ (Numpad)"},
		{DIK_SYSRQ, L"Sys Rq"}, {DIK_RMENU, L"Alt (Right)"}, {DIK_PAUSE, L"Pause"},
		{DIK_HOME, L"Home"}, {DIK_UP, L"↑"}, {DIK_PRIOR, L"Page Up"},
		{DIK_LEFT, L"←"}, {DIK_RIGHT, L"→"}, {DIK_END, L"End"},
		{DIK_DOWN, L"↓"}, {DIK_NEXT, L"Page Down"}, {DIK_INSERT, L"Insert"},
		{DIK_DELETE, L"Delete"}, {DIK_LWIN, L"Windows (Left)"}, {DIK_RWIN, L"Windows (Right)"},
		{DIK_APPS, L"Menu"}, {DIK_POWER, L"Power"}, {DIK_SLEEP, L"Sleep"},
	};
	for (auto [code, label] : keys) mapText_[code] = label;
	for (int code : std::views::keys(mapText_)) listValidCode_.push_back(code);
}
KeyCodeList::~KeyCodeList() {}
bool KeyCodeList::IsValidCode(int code) { return mapText_.contains(code); }
std::wstring KeyCodeList::GetCodeText(int code)
{
	auto it = mapText_.find(code);
	return it == mapText_.end() ? L"" : it->second;
}
