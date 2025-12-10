#include <windows.h>
#include <commctrl.h>
#include <string>
#include <vector>

using namespace std;

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdi32.lib")

// Forward declarations
int LaunchTcpMode(HINSTANCE hInst, int nShow, LPCWSTR args);
int LaunchMemMode(HINSTANCE hInst, int nShow, LPCWSTR args);

// Control IDs
constexpr int BTN_TCP_ID = 1001;
constexpr int BTN_MEM_ID = 1002;

// Global theme colors
const COLORREF CLR_BG_DARK = RGB(18, 24, 45);
const COLORREF CLR_PANEL = RGB(28, 35, 60);
const COLORREF CLR_PRIMARY = RGB(255, 107, 53);
const COLORREF CLR_SECONDARY = RGB(75, 123, 236);
const COLORREF CLR_TEXT_LIGHT = RGB(245, 248, 252);
const COLORREF CLR_BORDER = RGB(65, 80, 115);

struct MainWndData {
    HWND hWnd;
    HWND hTitleText;
    HWND hDescText;
    HWND hBtnTcp;
    HWND hBtnMem;
    HFONT hFontTitle;
    HFONT hFontNormal;
    HFONT hFontBtn;
    int selectedMode; // 0=none, 1=tcp, 2=mem
};

HFONT MakeFont(int height, bool isBold, const wchar_t* family = L"Arial") {
    return CreateFontW(height, 0, 0, 0, isBold ? FW_BOLD : FW_NORMAL,
                       FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, family);
}

void DrawRoundedRect(HDC hdc, const RECT& rect, int radius, COLORREF fill, COLORREF border) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pn = CreatePen(PS_SOLID, 2, border);
    HBRUSH oldBr = (HBRUSH)SelectObject(hdc, br);
    HPEN oldPn = (HPEN)SelectObject(hdc, pn);
    
    RoundRect(hdc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
    
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPn);
    DeleteObject(br);
    DeleteObject(pn);
}

void OnPaintMain(HWND hWnd, MainWndData* data) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hWnd, &ps);
    
    RECT clientRect;
    GetClientRect(hWnd, &clientRect);
    
    // Background gradient
    HBRUSH bgBrush = CreateSolidBrush(CLR_BG_DARK);
    FillRect(hdc, &clientRect, bgBrush);
    DeleteObject(bgBrush);
    
    // Draw accent bar at top
    RECT topBar = {0, 0, clientRect.right, 5};
    HBRUSH accentBrush = CreateSolidBrush(CLR_PRIMARY);
    FillRect(hdc, &topBar, accentBrush);
    DeleteObject(accentBrush);
    
    EndPaint(hWnd, &ps);
}

void OnDrawButton(LPDRAWITEMSTRUCT dis, MainWndData* data) {
    bool isTcp = (dis->CtlID == BTN_TCP_ID);
    bool isPressed = (dis->itemState & ODS_SELECTED);
    bool isHover = (dis->itemState & ODS_FOCUS);
    
    COLORREF baseColor = isTcp ? CLR_PRIMARY : CLR_SECONDARY;
    COLORREF fillColor = baseColor;
    
    if (isPressed) {
        fillColor = RGB(
            max(0, GetRValue(baseColor) - 30),
            max(0, GetGValue(baseColor) - 30),
            max(0, GetBValue(baseColor) - 30)
        );
    } else if (isHover) {
        fillColor = RGB(
            min(255, GetRValue(baseColor) + 20),
            min(255, GetGValue(baseColor) + 20),
            min(255, GetBValue(baseColor) + 20)
        );
    }
    
    DrawRoundedRect(dis->hDC, dis->rcItem, 12, fillColor, CLR_BORDER);
    
    // Draw icon area at top
    RECT iconArea = dis->rcItem;
    iconArea.bottom = iconArea.top + 80;
    HBRUSH iconBg = CreateSolidBrush(RGB(
        max(0, GetRValue(fillColor) - 20),
        max(0, GetGValue(fillColor) - 20),
        max(0, GetBValue(fillColor) - 20)
    ));
    RECT iconInner = iconArea;
    InflateRect(&iconInner, -15, -15);
    HBRUSH oldBr = (HBRUSH)SelectObject(dis->hDC, iconBg);
    Ellipse(dis->hDC, iconInner.left, iconInner.top, iconInner.right, iconInner.bottom);
    SelectObject(dis->hDC, oldBr);
    DeleteObject(iconBg);
    
    // Draw text
    SetBkMode(dis->hDC, TRANSPARENT);
    SetTextColor(dis->hDC, CLR_TEXT_LIGHT);
    
    HFONT oldFont = (HFONT)SelectObject(dis->hDC, data->hFontBtn);
    
    std::wstring title = isTcp ? L"TCP Network" : L"Memory Share";
    std::wstring desc = isTcp ? L"Chat over network" : L"Local machine chat";
    
    RECT textRect = dis->rcItem;
    textRect.top += 90;
    textRect.bottom = textRect.top + 30;
    DrawTextW(dis->hDC, title.c_str(), -1, &textRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    
    SelectObject(dis->hDC, data->hFontNormal);
    textRect.top += 35;
    textRect.bottom = textRect.top + 25;
    DrawTextW(dis->hDC, desc.c_str(), -1, &textRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    
    SelectObject(dis->hDC, oldFont);
}

void ArrangeControls(MainWndData* data, int w, int h) {
    int pad = 30;
    int titleY = pad + 20;
    
    MoveWindow(data->hTitleText, pad, titleY, w - pad * 2, 50, TRUE);
    MoveWindow(data->hDescText, pad, titleY + 55, w - pad * 2, 40, TRUE);
    
    int btnW = 280;
    int btnH = 220;
    int btnY = titleY + 130;
    int gap = 40;
    int totalW = btnW * 2 + gap;
    int startX = (w - totalW) / 2;
    
    MoveWindow(data->hBtnTcp, startX, btnY, btnW, btnH, TRUE);
    MoveWindow(data->hBtnMem, startX + btnW + gap, btnY, btnW, btnH, TRUE);
}

LRESULT CALLBACK MainWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    MainWndData* data = (MainWndData*)GetWindowLongPtrW(hWnd, GWLP_USERDATA);
    
    switch (msg) {
        case WM_NCCREATE: {
            auto cs = (CREATESTRUCTW*)lParam;
            data = (MainWndData*)cs->lpCreateParams;
            SetWindowLongPtrW(hWnd, GWLP_USERDATA, (LONG_PTR)data);
            data->hWnd = hWnd;
            return DefWindowProcW(hWnd, msg, wParam, lParam);
        }
        
        case WM_CREATE: {
            data->hFontTitle = MakeFont(36, true, L"Verdana");
            data->hFontNormal = MakeFont(18, false, L"Verdana");
            data->hFontBtn = MakeFont(20, true, L"Verdana");
            
            data->hTitleText = CreateWindowExW(0, L"STATIC", L"Communication Hub",
                WS_CHILD | WS_VISIBLE | SS_CENTER,
                0, 0, 0, 0, hWnd, nullptr, nullptr, nullptr);
            SendMessageW(data->hTitleText, WM_SETFONT, (WPARAM)data->hFontTitle, TRUE);
            
            data->hDescText = CreateWindowExW(0, L"STATIC", 
                L"Select your preferred communication method",
                WS_CHILD | WS_VISIBLE | SS_CENTER,
                0, 0, 0, 0, hWnd, nullptr, nullptr, nullptr);
            SendMessageW(data->hDescText, WM_SETFONT, (WPARAM)data->hFontNormal, TRUE);
            
            data->hBtnTcp = CreateWindowExW(0, L"BUTTON", L"",
                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                0, 0, 0, 0, hWnd, (HMENU)BTN_TCP_ID, nullptr, nullptr);
            
            data->hBtnMem = CreateWindowExW(0, L"BUTTON", L"",
                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                0, 0, 0, 0, hWnd, (HMENU)BTN_MEM_ID, nullptr, nullptr);
            
            data->selectedMode = 0;
            return 0;
        }
        
        case WM_SIZE: {
            ArrangeControls(data, LOWORD(lParam), HIWORD(lParam));
            return 0;
        }
        
        case WM_COMMAND: {
            if (HIWORD(wParam) == BN_CLICKED) {
                int id = LOWORD(wParam);
                if (id == BTN_TCP_ID) {
                    data->selectedMode = 1;
                    DestroyWindow(hWnd);
                } else if (id == BTN_MEM_ID) {
                    data->selectedMode = 2;
                    DestroyWindow(hWnd);
                }
            }
            return 0;
        }
        
        case WM_DRAWITEM: {
            auto dis = (LPDRAWITEMSTRUCT)lParam;
            OnDrawButton(dis, data);
            return TRUE;
        }
        
        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wParam;
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, CLR_TEXT_LIGHT);
            return (LRESULT)GetStockObject(NULL_BRUSH);
        }
        
        case WM_PAINT: {
            OnPaintMain(hWnd, data);
            return 0;
        }
        
        case WM_DESTROY: {
            if (data->hFontTitle) DeleteObject(data->hFontTitle);
            if (data->hFontNormal) DeleteObject(data->hFontNormal);
            if (data->hFontBtn) DeleteObject(data->hFontBtn);
            PostQuitMessage(0);
            return 0;
        }
    }
    
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nShow) {
    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_WIN95_CLASSES;
    InitCommonControlsEx(&icc);
    
    MainWndData data = {};
    
    WNDCLASSW wc = {};
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"CommHubMainClass";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(CLR_BG_DARK);
    
    RegisterClassW(&wc);
    
    HWND hWnd = CreateWindowExW(0, wc.lpszClassName, L"Communication Hub",
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, 950, 620,
        nullptr, nullptr, hInst, &data);
    
    if (!hWnd) {
        MessageBoxW(nullptr, L"Window creation failed!", L"Error", MB_ICONERROR);
        return -1;
    }
    
    ShowWindow(hWnd, nShow);
    UpdateWindow(hWnd);
    
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    
    if (data.selectedMode == 1) {
        return LaunchTcpMode(hInst, SW_SHOW, nullptr);
    } else if (data.selectedMode == 2) {
        return LaunchMemMode(hInst, SW_SHOW, nullptr);
    }
    
    return 0;
}