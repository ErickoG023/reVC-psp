// Native Win32 GUI Installer & Asset Converter for reVC-psp (opt-render)
// Single-file executable embedding compiled EBOOT.PBP and opt-render pspconv.

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <windows.h>
#include <commctrl.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <stdio.h>
#include <string>
#include <vector>
#include <algorithm>

#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")

#define IDR_EBOOT_PBP 101
#define IDR_README_EN 102
#define IDR_README_ES 103

#define IDC_EDIT_INPUT   1001
#define IDC_BTN_BROWSE_I 1002
#define IDC_EDIT_OUTPUT  1003
#define IDC_BTN_BROWSE_O 1004
#define IDC_BTN_INSTALL  1005
#define IDC_PROGRESS     1006
#define IDC_EDIT_LOG     1007
#define IDC_LBL_STATUS   1008

#define WM_APP_PROGRESS  (WM_APP + 1)
#define WM_APP_DONE      (WM_APP + 2)

typedef void (*PspConvProgressFn)(int percent, const char *status, void *user);
int pspconvRun(const char *srcDir, const char *dstDir, PspConvProgressFn progressCb, void *user, std::string &summaryOut);

struct ProgressMsg {
	int percent;
	std::wstring text;
	bool appendLog;
};

struct DoneMsg {
	bool ok;
	std::wstring title;
	std::wstring body;
};

struct WorkerArgs {
	HWND hwnd;
	std::wstring srcDir;
	std::wstring outBaseDir;
};

static HWND gHwndMain = NULL;
static HWND gEditInput = NULL;
static HWND gEditOutput = NULL;
static HWND gBtnBrowseIn = NULL;
static HWND gBtnBrowseOut = NULL;
static HWND gBtnInstall = NULL;
static HWND gProgress = NULL;
static HWND gEditLog = NULL;
static HWND gLblStatus = NULL;
static HFONT gFontTitle = NULL;
static HFONT gFontNormal = NULL;
static HFONT gFontBold = NULL;
static bool gBusy = false;

static std::string
wideToAnsi(const std::wstring &w)
{
	if(w.empty()) return std::string();
	int n = WideCharToMultiByte(CP_ACP, 0, w.c_str(), (int)w.size(), NULL, 0, NULL, NULL);
	if(n <= 0) return std::string();
	std::string s((size_t)n, '\0');
	WideCharToMultiByte(CP_ACP, 0, w.c_str(), (int)w.size(), &s[0], n, NULL, NULL);
	return s;
}

static std::wstring
ansiToWide(const std::string &s)
{
	if(s.empty()) return std::wstring();
	int n = MultiByteToWideChar(CP_ACP, 0, s.c_str(), (int)s.size(), NULL, 0);
	if(n <= 0) return std::wstring();
	std::wstring w((size_t)n, L'\0');
	MultiByteToWideChar(CP_ACP, 0, s.c_str(), (int)s.size(), &w[0], n);
	return w;
}

static bool
dirExistsW(const std::wstring &p)
{
	DWORD a = GetFileAttributesW(p.c_str());
	return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

static bool
fileExistsW(const std::wstring &p)
{
	DWORD a = GetFileAttributesW(p.c_str());
	return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

static void
ensureDirRecursiveW(const std::wstring &dir)
{
	if(dir.empty() || dirExistsW(dir)) return;
	size_t pos = dir.find_last_of(L"\\/");
	if(pos != std::wstring::npos && pos > 2)
		ensureDirRecursiveW(dir.substr(0, pos));
	CreateDirectoryW(dir.c_str(), NULL);
}

static std::wstring
trimTrailingSlash(std::wstring p)
{
	while(p.size() > 3 && (p.back() == L'\\' || p.back() == L'/'))
		p.pop_back();
	return p;
}

static bool
endsWithI(const std::wstring &s, const wchar_t *suf)
{
	size_t sl = wcslen(suf);
	if(s.size() < sl) return false;
	return _wcsicmp(s.c_str() + s.size() - sl, suf) == 0;
}

static void
postProgress(HWND hwnd, int percent, const std::wstring &text, bool appendLog)
{
	ProgressMsg *m = new ProgressMsg();
	m->percent = percent;
	m->text = text;
	m->appendLog = appendLog;
	PostMessageW(hwnd, WM_APP_PROGRESS, 0, (LPARAM)m);
}

static void
validatePcVcFolder(const std::wstring &dir, bool &ok, std::wstring &errMsg)
{
	std::wstring d = trimTrailingSlash(dir);
	if(d.empty() || !dirExistsW(d)){
		ok = false;
		errMsg = L"Selected input folder does not exist.";
		return;
	}
	bool hasImg = fileExistsW(d + L"\\models\\gta3.img") && fileExistsW(d + L"\\models\\gta3.dir");
	bool hasAudio = dirExistsW(d + L"\\AUDIO") || dirExistsW(d + L"\\Audio");
	bool hasData = dirExistsW(d + L"\\data");
	bool hasText = dirExistsW(d + L"\\TEXT") || dirExistsW(d + L"\\text");
	if(!hasImg || !hasAudio || !hasData || !hasText){
		ok = false;
		errMsg = L"This folder does not appear to be a valid PC GTA: Vice City 1.0 installation.\r\n\r\n"
		         L"Expected files/folders:\r\n"
		         L"  - models\\gta3.img & models\\gta3.dir\r\n"
		         L"  - AUDIO\\\r\n"
		         L"  - data\\\r\n"
		         L"  - TEXT\\\r\n"
		         L"  - gta-vc.exe (PC 1.0 root folder)";
		return;
	}
	ok = true;
	errMsg.clear();
}

static bool
copyTreeFiltered(const std::wstring &srcRoot, const std::wstring &dstRoot, bool skipTxdAndImg, int &copiedCount)
{
	ensureDirRecursiveW(dstRoot);
	WIN32_FIND_DATAW fd;
	HANDLE h = FindFirstFileW((srcRoot + L"\\*").c_str(), &fd);
	if(h == INVALID_HANDLE_VALUE)
		return true;
	do {
		if(wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
			continue;
		std::wstring name = fd.cFileName;
		std::wstring sp = srcRoot + L"\\" + name;
		std::wstring dp = dstRoot + L"\\" + name;
		if(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY){
			if(!copyTreeFiltered(sp, dp, skipTxdAndImg, copiedCount)) {
				FindClose(h);
				return false;
			}
		}else{
			if(skipTxdAndImg){
				if(endsWithI(name, L".txd") || _wcsicmp(name.c_str(), L"gta3.img") == 0 || _wcsicmp(name.c_str(), L"gta3.dir") == 0)
					continue;
			}
			if(!CopyFileW(sp.c_str(), dp.c_str(), FALSE)){
				FindClose(h);
				return false;
			}
			copiedCount++;
		}
	} while(FindNextFileW(h, &fd));
	FindClose(h);
	return true;
}

static bool
extractEmbeddedResource(int resId, const std::wstring &dstPath, const wchar_t *label, std::wstring &errOut)
{
	HRSRC res = FindResourceW(NULL, MAKEINTRESOURCEW(resId), RT_RCDATA);
	if(!res){
		errOut = std::wstring(L"Internal error: embedded resource not found: ") + label;
		return false;
	}
	DWORD sz = SizeofResource(NULL, res);
	HGLOBAL hMem = LoadResource(NULL, res);
	if(!hMem || sz == 0){
		errOut = std::wstring(L"Internal error: failed to load embedded resource: ") + label;
		return false;
	}
	const void *ptr = LockResource(hMem);
	if(!ptr){
		errOut = std::wstring(L"Internal error: failed to lock embedded resource: ") + label;
		return false;
	}
	HANDLE hf = CreateFileW(dstPath.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if(hf == INVALID_HANDLE_VALUE){
		errOut = std::wstring(L"Could not write file to destination folder: ") + label;
		return false;
	}
	DWORD written = 0;
	BOOL ok = WriteFile(hf, ptr, sz, &written, NULL);
	CloseHandle(hf);
	if(!ok || written != sz){
		errOut = std::wstring(L"Short write while writing file (check free disk space): ") + label;
		return false;
	}
	return true;
}

static bool
extractEmbeddedEboot(const std::wstring &dstPath, std::wstring &errOut)
{
	return extractEmbeddedResource(IDR_EBOOT_PBP, dstPath, L"EBOOT.PBP", errOut);
}

static void
pspconvProgressBridge(int percent, const char *status, void *user)
{
	HWND hwnd = (HWND)user;
	static int lastLoggedPct = -10;
	bool logIt = (percent >= lastLoggedPct + 5) || (percent <= 30 && percent != lastLoggedPct);
	if(logIt) lastLoggedPct = percent;
	postProgress(hwnd, percent, ansiToWide(status ? status : ""), logIt);
}

static DWORD WINAPI
installWorkerThread(LPVOID param)
{
	WorkerArgs *args = (WorkerArgs*)param;
	HWND hwnd = args->hwnd;
	std::wstring srcDir = trimTrailingSlash(args->srcDir);
	std::wstring outBase = trimTrailingSlash(args->outBaseDir);
	delete args;

	std::wstring dstRevc = outBase + L"\\reVC";
	ensureDirRecursiveW(dstRevc);

	postProgress(hwnd, 2, L"Destination: " + dstRevc, true);
	postProgress(hwnd, 4, L"Copying base PC Vice City assets (anim, AUDIO, data, TEXT, models)...", true);

	int copied = 0;
	const wchar_t *folders[] = { L"anim", L"AUDIO", L"data", L"TEXT", L"models" };
	const int pcts[] = { 7, 13, 16, 18, 20 };
	for(int i = 0; i < 5; i++){
		std::wstring sf = srcDir + L"\\" + folders[i];
		if(!dirExistsW(sf)) continue;
		std::wstring df = dstRevc + L"\\" + folders[i];
		bool skipTxd = (_wcsicmp(folders[i], L"models") == 0);
		postProgress(hwnd, pcts[i] - 2, std::wstring(L"Copying ") + folders[i] + L"\\ ...", true);
		if(!copyTreeFiltered(sf, df, skipTxd, copied)){
			DoneMsg *d = new DoneMsg();
			d->ok = false;
			d->title = L"Copy Error";
			d->body = std::wstring(L"Failed while copying folder: ") + folders[i] + L"\r\nCheck free space and write permissions.";
			PostMessageW(hwnd, WM_APP_DONE, 0, (LPARAM)d);
			return 1;
		}
		postProgress(hwnd, pcts[i], std::wstring(L"Copied ") + folders[i] + L"\\.", false);
	}

	postProgress(hwnd, 20, L"Starting opt-render PSP texture & gta3.img conversion (this takes 1-2 minutes)...", true);

	std::string srcAnsi = wideToAnsi(srcDir);
	std::string dstAnsi = wideToAnsi(dstRevc);
	std::string summary;
	int rc = pspconvRun(srcAnsi.c_str(), dstAnsi.c_str(), pspconvProgressBridge, hwnd, summary);
	if(rc != 0){
		DoneMsg *d = new DoneMsg();
		d->ok = false;
		d->title = L"Conversion Failed";
		d->body = ansiToWide(summary);
		PostMessageW(hwnd, WM_APP_DONE, 0, (LPARAM)d);
		return 1;
	}
	postProgress(hwnd, 95, ansiToWide(summary), true);

	postProgress(hwnd, 97, L"Writing embedded EBOOT.PBP and bilingual READMEs (opt-render PSP-2000/3000)...", true);
	std::wstring ebootErr;
	if(!extractEmbeddedEboot(dstRevc + L"\\EBOOT.PBP", ebootErr)){
		DoneMsg *d = new DoneMsg();
		d->ok = false;
		d->title = L"EBOOT.PBP Write Error";
		d->body = ebootErr;
		PostMessageW(hwnd, WM_APP_DONE, 0, (LPARAM)d);
		return 1;
	}
	extractEmbeddedResource(IDR_README_EN, dstRevc + L"\\README_en.md", L"README_en.md", ebootErr);
	extractEmbeddedResource(IDR_README_ES, dstRevc + L"\\README_es.md", L"README_es.md", ebootErr);

	postProgress(hwnd, 100, L"Installation complete! Ready to play on PSP-2000 / 3000 / Go / Street.", true);
	DoneMsg *d = new DoneMsg();
	d->ok = true;
	d->title = L"Installation Complete";
	d->body = L"reVC-PSP (opt-render) has been converted and installed successfully!\r\n\r\n"
	          L"Output folder:\r\n  " + dstRevc + L"\r\n\r\n"
	          L"Summary:\r\n  " + ansiToWide(summary) + L"\r\n\r\n"
	          L"If you didn't output directly to your PSP Memory Stick, copy the entire 'reVC' folder into:\r\n"
	          L"  ms0:/PSP/GAME/reVC/";
	PostMessageW(hwnd, WM_APP_DONE, 0, (LPARAM)d);
	return 0;
}

static bool
pickFolderModern(HWND owner, const wchar_t *title, std::wstring &outPath)
{
	bool picked = false;
	IFileOpenDialog *dlg = NULL;
	HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg));
	if(SUCCEEDED(hr) && dlg){
		DWORD opts = 0;
		dlg->GetOptions(&opts);
		dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
		dlg->SetTitle(title);
		if(SUCCEEDED(dlg->Show(owner))){
			IShellItem *item = NULL;
			if(SUCCEEDED(dlg->GetResult(&item)) && item){
				PWSTR path = NULL;
				if(SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path){
					outPath = path;
					CoTaskMemFree(path);
					picked = true;
				}
				item->Release();
			}
		}
		dlg->Release();
	}
	return picked;
}

static void
appendLogLine(const std::wstring &line)
{
	if(!gEditLog) return;
	int len = GetWindowTextLengthW(gEditLog);
	SendMessageW(gEditLog, EM_SETSEL, (WPARAM)len, (LPARAM)len);
	std::wstring s = line + L"\r\n";
	SendMessageW(gEditLog, EM_REPLACESEL, FALSE, (LPARAM)s.c_str());
	SendMessageW(gEditLog, EM_SCROLLCARET, 0, 0);
}

static void
setControlsEnabled(bool enabled)
{
	EnableWindow(gEditInput, enabled);
	EnableWindow(gEditOutput, enabled);
	EnableWindow(gBtnBrowseIn, enabled);
	EnableWindow(gBtnBrowseOut, enabled);
	EnableWindow(gBtnInstall, enabled);
}

static LRESULT CALLBACK
wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
	switch(msg){
	case WM_CREATE:{
		gFontTitle  = CreateFontW(-19, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
		gFontBold   = CreateFontW(-13, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
		gFontNormal = CreateFontW(-13, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

		HWND hTitle = CreateWindowExW(0, L"STATIC", L"GTA: Vice City PSP (opt-render) — Installer & Asset Converter",
			WS_CHILD | WS_VISIBLE, 16, 12, 560, 26, hwnd, NULL, NULL, NULL);
		SendMessageW(hTitle, WM_SETFONT, (WPARAM)gFontTitle, TRUE);

		HWND hReq = CreateWindowExW(0, L"STATIC",
			L"Hardware: PSP-2000 / 3000 / Go / Street (64 MB RAM). NOT designed or tested on PSP-1000 (32 MB RAM).",
			WS_CHILD | WS_VISIBLE, 16, 40, 560, 20, hwnd, NULL, NULL, NULL);
		SendMessageW(hReq, WM_SETFONT, (WPARAM)gFontBold, TRUE);

		HWND hInLbl = CreateWindowExW(0, L"STATIC", L"1. PC GTA: Vice City 1.0 Folder (contains gta-vc.exe, models\\gta3.img, AUDIO\\):",
			WS_CHILD | WS_VISIBLE, 16, 72, 560, 18, hwnd, NULL, NULL, NULL);
		SendMessageW(hInLbl, WM_SETFONT, (WPARAM)gFontNormal, TRUE);

		gEditInput = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
			WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 16, 94, 466, 24, hwnd, (HMENU)IDC_EDIT_INPUT, NULL, NULL);
		SendMessageW(gEditInput, WM_SETFONT, (WPARAM)gFontNormal, TRUE);

		gBtnBrowseIn = CreateWindowExW(0, L"BUTTON", L"Browse...",
			WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 490, 93, 86, 26, hwnd, (HMENU)IDC_BTN_BROWSE_I, NULL, NULL);
		SendMessageW(gBtnBrowseIn, WM_SETFONT, (WPARAM)gFontNormal, TRUE);

		HWND hOutLbl = CreateWindowExW(0, L"STATIC", L"2. Output Folder (e.g., E:\\PSP\\GAME or a PC folder — creates '<Output>\\reVC\\'):",
			WS_CHILD | WS_VISIBLE, 16, 130, 560, 18, hwnd, NULL, NULL, NULL);
		SendMessageW(hOutLbl, WM_SETFONT, (WPARAM)gFontNormal, TRUE);

		gEditOutput = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
			WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 16, 152, 466, 24, hwnd, (HMENU)IDC_EDIT_OUTPUT, NULL, NULL);
		SendMessageW(gEditOutput, WM_SETFONT, (WPARAM)gFontNormal, TRUE);

		gBtnBrowseOut = CreateWindowExW(0, L"BUTTON", L"Browse...",
			WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 490, 151, 86, 26, hwnd, (HMENU)IDC_BTN_BROWSE_O, NULL, NULL);
		SendMessageW(gBtnBrowseOut, WM_SETFONT, (WPARAM)gFontNormal, TRUE);

		gBtnInstall = CreateWindowExW(0, L"BUTTON", L"Convert && Install to reVC\\",
			WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 16, 190, 560, 34, hwnd, (HMENU)IDC_BTN_INSTALL, NULL, NULL);
		SendMessageW(gBtnInstall, WM_SETFONT, (WPARAM)gFontBold, TRUE);

		gLblStatus = CreateWindowExW(0, L"STATIC", L"Ready. Select your PC GTA: Vice City 1.0 folder and an output folder.",
			WS_CHILD | WS_VISIBLE | SS_PATHELLIPSIS, 16, 234, 560, 18, hwnd, (HMENU)IDC_LBL_STATUS, NULL, NULL);
		SendMessageW(gLblStatus, WM_SETFONT, (WPARAM)gFontNormal, TRUE);

		gProgress = CreateWindowExW(0, PROGRESS_CLASSW, NULL,
			WS_CHILD | WS_VISIBLE | PBS_SMOOTH, 16, 256, 560, 20, hwnd, (HMENU)IDC_PROGRESS, NULL, NULL);
		SendMessageW(gProgress, PBM_SETRANGE, 0, MAKELPARAM(0, 100));

		gEditLog = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
			WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
			16, 286, 560, 160, hwnd, (HMENU)IDC_EDIT_LOG, NULL, NULL);
		SendMessageW(gEditLog, WM_SETFONT, (WPARAM)gFontNormal, TRUE);
		return 0;
	}
	case WM_COMMAND:{
		int id = LOWORD(wp);
		if(id == IDC_BTN_BROWSE_I && !gBusy){
			std::wstring path;
			if(pickFolderModern(hwnd, L"Select PC GTA: Vice City 1.0 Folder", path)){
				SetWindowTextW(gEditInput, path.c_str());
				bool valid = false;
				std::wstring err;
				validatePcVcFolder(path, valid, err);
				if(!valid){
					MessageBoxW(hwnd, err.c_str(), L"Invalid GTA: Vice City Folder", MB_ICONWARNING | MB_OK);
					SetWindowTextW(gLblStatus, L"Invalid input folder selected. Please pick your PC GTA: Vice City 1.0 folder.");
				}else{
					SetWindowTextW(gLblStatus, L"Valid PC GTA: Vice City 1.0 folder detected.");
					appendLogLine(L"Input verified: " + path);
				}
			}
		}else if(id == IDC_BTN_BROWSE_O && !gBusy){
			std::wstring path;
			if(pickFolderModern(hwnd, L"Select Output Folder (e.g. PSP\\GAME)", path)){
				SetWindowTextW(gEditOutput, path.c_str());
				appendLogLine(L"Output base folder: " + path + L"\\reVC\\");
			}
		}else if(id == IDC_BTN_INSTALL && !gBusy){
			wchar_t inBuf[1024] = {0}, outBuf[1024] = {0};
			GetWindowTextW(gEditInput, inBuf, 1024);
			GetWindowTextW(gEditOutput, outBuf, 1024);
			std::wstring src = trimTrailingSlash(inBuf);
			std::wstring dst = trimTrailingSlash(outBuf);

			bool valid = false;
			std::wstring err;
			validatePcVcFolder(src, valid, err);
			if(!valid){
				MessageBoxW(hwnd, err.c_str(), L"Invalid Input Folder", MB_ICONERROR | MB_OK);
				return 0;
			}
			if(dst.empty()){
				MessageBoxW(hwnd, L"Please select an Output Folder first.", L"Output Folder Required", MB_ICONWARNING | MB_OK);
				return 0;
			}
			gBusy = true;
			setControlsEnabled(false);
			SendMessageW(gProgress, PBM_SETPOS, 0, 0);
			SetWindowTextW(gEditLog, L"");

			WorkerArgs *wa = new WorkerArgs();
			wa->hwnd = hwnd;
			wa->srcDir = src;
			wa->outBaseDir = dst;
			HANDLE th = CreateThread(NULL, 0, installWorkerThread, wa, 0, NULL);
			if(th) CloseHandle(th);
			else {
				delete wa;
				gBusy = false;
				setControlsEnabled(true);
				MessageBoxW(hwnd, L"Failed to start worker thread.", L"Error", MB_ICONERROR | MB_OK);
			}
		}
		return 0;
	}
	case WM_APP_PROGRESS:{
		ProgressMsg *m = (ProgressMsg*)lp;
		if(m){
			SendMessageW(gProgress, PBM_SETPOS, (WPARAM)m->percent, 0);
			SetWindowTextW(gLblStatus, m->text.c_str());
			if(m->appendLog && !m->text.empty())
				appendLogLine(m->text);
			delete m;
		}
		return 0;
	}
	case WM_APP_DONE:{
		DoneMsg *d = (DoneMsg*)lp;
		gBusy = false;
		setControlsEnabled(true);
		if(d){
			MessageBoxW(hwnd, d->body.c_str(), d->title.c_str(), (d->ok ? MB_ICONINFORMATION : MB_ICONERROR) | MB_OK);
			delete d;
		}
		return 0;
	}
	case WM_CLOSE:
		if(gBusy){
			MessageBoxW(hwnd, L"Conversion is currently running. Please wait for it to finish.", L"Busy", MB_ICONINFORMATION | MB_OK);
			return 0;
		}
		DestroyWindow(hwnd);
		return 0;
	case WM_DESTROY:
		if(gFontTitle) DeleteObject(gFontTitle);
		if(gFontBold) DeleteObject(gFontBold);
		if(gFontNormal) DeleteObject(gFontNormal);
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI
wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow)
{
	CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
	INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES };
	InitCommonControlsEx(&icc);

	WNDCLASSEXW wc = { sizeof(wc) };
	wc.lpfnWndProc = wndProc;
	wc.hInstance = hInst;
	wc.hCursor = LoadCursor(NULL, IDC_ARROW);
	wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
	wc.lpszClassName = L"ReVcPspOptRenderInstaller";
	RegisterClassExW(&wc);

	DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
	RECT r = { 0, 0, 592, 462 };
	AdjustWindowRectEx(&r, style, FALSE, 0);
	int w = r.right - r.left, h = r.bottom - r.top;
	int x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
	int y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;

	gHwndMain = CreateWindowExW(0, wc.lpszClassName, L"reVC-PSP (opt-render) Installer",
		style, x, y, w, h, NULL, NULL, hInst, NULL);
	ShowWindow(gHwndMain, nCmdShow);
	UpdateWindow(gHwndMain);

	MSG m;
	while(GetMessageW(&m, NULL, 0, 0) > 0){
		TranslateMessage(&m);
		DispatchMessageW(&m);
	}
	CoUninitialize();
	return 0;
}
