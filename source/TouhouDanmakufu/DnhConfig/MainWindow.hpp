#ifndef __TOUHOUDANMAKUFU_CONFIG_MAINWINDOW__
#define __TOUHOUDANMAKUFU_CONFIG_MAINWINDOW__

#include "Common.hpp"
#include "Constant.hpp"
#include "CacheAction.hpp"

class DevicePanel;
class GraphicsPanel;
class KeyPanel;
class OptionPanel;
class MainWindow : public WindowBase, public gstd::Singleton<MainWindow> {
public:
	MainWindow();
	~MainWindow();
	bool Initialize();
	bool StartUp();

	bool Save();

	void UpdateKeyAssign();


	void ReadConfiguration();
	void WriteConfiguration();

protected:
	int language{};
	void _RunExecutor();
	virtual LRESULT _WindowProcedure(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

	ref_count_ptr<WTabControll> wndTab_;
	ref_count_ptr<DevicePanel> panelDevice_;
	ref_count_ptr<GraphicsPanel> panelGraphics_;
	ref_count_ptr<KeyPanel> panelKey_;
	ref_count_ptr<OptionPanel> panelOption_;
};

class DevicePanel : public WPanel {
	WComboBox comboWindowSize_;
public:
	bool Initialize(HWND parent);
	void ReadConfiguration(DnhConfiguration& config);
	void WriteConfiguration(DnhConfiguration& config);
};

class KeyPanel : public WPanel {
	class KeyListView;

protected:
	enum {
		COL_ACTION,
		COL_KEY_ASSIGN,
		COL_PAD_ASSIGN,
	};

public:
	bool Initialize(HWND hParent);
	bool StartUp();
	void UpdateKeyAssign();

	void ReadConfiguration(DnhConfiguration& config);
	void WriteConfiguration(DnhConfiguration& config);

protected:
	WComboBox comboPadIndex_;
	ref_count_ptr<KeyListView> viewKey_;
	KeyCodeList listKeyCode_;
	void LocateParts() override;
	void _UpdateText(int row, DnhConfiguration& config);
};

class KeyPanel::KeyListView : public WListView {
public:
	int pressed = -1;
protected:
	virtual LRESULT _WindowProcedure(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
};

class OptionPanel : public WPanel {
protected:
	enum {
		ROW_LOG_WINDOW,
		ROW_LOG_FILE,
		ROW_MOUSE_UNVISIBLE, ROW_AUTO_UPDATE,
	};

public:
	bool busy() const { return cache_.busy(); }
	bool Initialize(HWND hParent);

	void ReadConfiguration(DnhConfiguration& config);
	void WriteConfiguration(DnhConfiguration& config);

	void display(int index) { language_ = index; SetDlgItemTextW(hWnd_, IDC_CACHE_STATUS, result_.status[index].c_str()); }
private:
	int page() const {
		auto const selected = SendDlgItemMessageW(hWnd_, IDC_CODEPAGE, CB_GETCURSEL, 0, 0);
		return selected == CB_ERR ? 0 : static_cast<int>(selected);
	}
	CacheJob cache_;
	CacheResult result_;
	int language_{};
	ref_count_ptr<WListView> viewOption_;
	void LocateParts() override;

	virtual LRESULT _WindowProcedure(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
};

#endif
