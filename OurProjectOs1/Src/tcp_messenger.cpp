#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <commctrl.h>
#include <string>
#include <thread>
#include <atomic>
#include <mutex>
#include <vector>
#include <shellapi.h>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "comctl32.lib")

// Custom messages
const UINT MSG_ADD_LOG = WM_USER + 10;
const UINT MSG_CONN_STATE = WM_USER + 11;

// Colors
const COLORREF C_BG = RGB(18, 24, 45);
const COLORREF C_SURFACE = RGB(35, 42, 68);
const COLORREF C_ACCENT1 = RGB(255, 107, 53);
const COLORREF C_ACCENT2 = RGB(75, 123, 236);
const COLORREF C_TXT = RGB(240, 245, 250);
const COLORREF C_LINE = RGB(60, 75, 110);

// IDs
enum {
    ID_MODE_HOST = 2100,
    ID_MODE_GUEST,
    ID_TXT_ADDR,
    ID_TXT_PORT,
    ID_BTN_CONNECT,
    ID_BTN_DISCONNECT,
    ID_EDIT_LOG,
    ID_EDIT_MSG,
    ID_BTN_SEND
};

struct TcpState {
    HWND window;
    HWND lblStatus, rdHost, rdGuest, txtAddr, txtPort;
    HWND btnConn, btnDisc, editLog, editMsg, btnSend;
    HFONT fntLarge, fntMed, fntSmall, fntCode;
    
    std::atomic<bool> active;
    std::atomic<bool> linked;
    SOCKET listenSocket;
    SOCKET commSocket;
    std::thread workerThr;
    std::thread recvThr;
    
    bool isHost;
    std::mutex writeLock;
};

HFONT MakeCustomFont(int sz, bool bold, const wchar_t* name = L"Tahoma") {
    return CreateFontW(sz, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL,
                       0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, name);
}

std::wstring GetCtrlText(HWND ctrl) {
    int len = GetWindowTextLengthW(ctrl);
    if (len == 0) return L"";
    std::wstring txt(len + 1, L'\0');
    GetWindowTextW(ctrl, &txt[0], len + 1);
    txt.resize(len);
    return txt;
}

void AddLogLine(HWND hLog, const std::wstring& line) {
    int len = GetWindowTextLengthW(hLog);
    SendMessageW(hLog, EM_SETSEL, len, len);
    SendMessageW(hLog, EM_REPLACESEL, FALSE, (LPARAM)line.c_str());
}

void PostLogMsg(HWND wnd, const std::wstring& text) {
    std::wstring* p = new std::wstring(text);
    PostMessageW(wnd, MSG_ADD_LOG, 0, (LPARAM)p);
}

void PostConnState(HWND wnd, bool connected) {
    PostMessageW(wnd, MSG_CONN_STATE, connected ? 1 : 0, 0);
}

std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(), nullptr, 0, nullptr, nullptr);
    std::string result(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(), &result[0], len, nullptr, nullptr);
    return result;
}

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), nullptr, 0);
    std::wstring result(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), &result[0], len);
    return result;
}

void SafeCloseSocket(SOCKET& sock) {
    if (sock != INVALID_SOCKET) {
        closesocket(sock);
        sock = INVALID_SOCKET;
    }
}

void RecvThreadFunc(TcpState* st) {
    char buffer[2048];
    while (st->active && st->commSocket != INVALID_SOCKET) {
        int received = recv(st->commSocket, buffer, sizeof(buffer) - 1, 0);
        if (received <= 0) {
            PostLogMsg(st->window, L"[!] Connection lost\r\n");
            st->linked = false;
            PostConnState(st->window, false);
            break;
        }
        buffer[received] = '\0';
        std::wstring prefix = st->isHost ? L"<< Guest: " : L"<< Host: ";
        PostLogMsg(st->window, prefix + Utf8ToWide(std::string(buffer, received)) + L"\r\n");
    }
}

void HostThreadFunc(TcpState* st, int port) {
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    
    st->listenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (st->listenSocket == INVALID_SOCKET) {
        PostLogMsg(st->window, L"[ERROR] Socket creation failed\r\n");
        WSACleanup();
        return;
    }
    
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((u_short)port);
    addr.sin_addr.s_addr = INADDR_ANY;
    
    if (bind(st->listenSocket, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR) {
        PostLogMsg(st->window, L"[ERROR] Bind failed - port may be in use\r\n");
        SafeCloseSocket(st->listenSocket);
        WSACleanup();
        return;
    }
    
    listen(st->listenSocket, 5);
    PostLogMsg(st->window, L"[HOST] Listening on port " + std::to_wstring(port) + L"\r\n");
    PostLogMsg(st->window, L"[HOST] Awaiting guest connection...\r\n");
    
    sockaddr_in guest;
    int guestSize = sizeof(guest);
    st->commSocket = accept(st->listenSocket, (sockaddr*)&guest, &guestSize);
    
    if (st->commSocket == INVALID_SOCKET) {
        if (st->active) PostLogMsg(st->window, L"[ERROR] Accept failed\r\n");
        SafeCloseSocket(st->listenSocket);
        WSACleanup();
        return;
    }
    
    wchar_t ipBuf[64], portBuf[16];
    ZeroMemory(ipBuf, sizeof(ipBuf));
    ZeroMemory(portBuf, sizeof(portBuf));
    GetNameInfoW((sockaddr*)&guest, sizeof(guest), ipBuf, 64, portBuf, 16, NI_NUMERICHOST | NI_NUMERICSERV);
    
    PostLogMsg(st->window, L"[HOST] Guest connected from " + std::wstring(ipBuf) + L":" + std::wstring(portBuf) + L"\r\n");
    st->linked = true;
    PostConnState(st->window, true);
    
    st->recvThr = std::thread(RecvThreadFunc, st);
    st->recvThr.join();
    
    SafeCloseSocket(st->commSocket);
    SafeCloseSocket(st->listenSocket);
    st->active = false;
    PostConnState(st->window, false);
    WSACleanup();
}

void GuestThreadFunc(TcpState* st, const std::wstring& host, int port) {
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    
    st->commSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (st->commSocket == INVALID_SOCKET) {
        PostLogMsg(st->window, L"[ERROR] Socket creation failed\r\n");
        WSACleanup();
        return;
    }
    
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((u_short)port);
    
    std::string hostUtf8 = WideToUtf8(host);
    inet_pton(AF_INET, hostUtf8.c_str(), &addr.sin_addr);
    
    PostLogMsg(st->window, L"[GUEST] Connecting to " + host + L":" + std::to_wstring(port) + L"...\r\n");
    
    if (connect(st->commSocket, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR) {
        PostLogMsg(st->window, L"[ERROR] Connection refused - check host/port\r\n");
        SafeCloseSocket(st->commSocket);
        st->active = false;
        WSACleanup();
        return;
    }
    
    PostLogMsg(st->window, L"[GUEST] Connected successfully!\r\n");
    st->linked = true;
    PostConnState(st->window, true);
    
    st->recvThr = std::thread(RecvThreadFunc, st);
    st->recvThr.join();
    
    SafeCloseSocket(st->commSocket);
    st->active = false;
    PostConnState(st->window, false);
    WSACleanup();
}

void InitiateConnection(TcpState* st) {
    if (st->active) {
        PostLogMsg(st->window, L"[!] Already active\r\n");
        return;
    }
    
    st->active = true;
    st->isHost = (SendMessageW(st->rdHost, BM_GETCHECK, 0, 0) == BST_CHECKED);
    
    std::wstring portTxt = GetCtrlText(st->txtPort);
    int port = _wtoi(portTxt.c_str());
    if (port <= 0) port = 54000;
    
    if (st->isHost) {
        st->workerThr = std::thread(HostThreadFunc, st, port);
    } else {
        std::wstring host = GetCtrlText(st->txtAddr);
        if (host.empty()) host = L"127.0.0.1";
        st->workerThr = std::thread(GuestThreadFunc, st, host, port);
    }
}

void TerminateConnection(TcpState* st) {
    st->active = false;
    SafeCloseSocket(st->listenSocket);
    SafeCloseSocket(st->commSocket);
    if (st->workerThr.joinable()) st->workerThr.join();
    if (st->recvThr.joinable()) st->recvThr.join();
    if (st->linked.exchange(false)) {
        PostConnState(st->window, false);
    }
}

void TransmitMessage(TcpState* st) {
    if (!st->linked || st->commSocket == INVALID_SOCKET) {
        PostLogMsg(st->window, L"[!] Not connected\r\n");
        return;
    }
    
    std::wstring msg = GetCtrlText(st->editMsg);
    if (msg.empty()) return;
    
    std::string data = WideToUtf8(msg);
    std::lock_guard<std::mutex> lock(st->writeLock);
    send(st->commSocket, data.c_str(), (int)data.size(), 0);
    
    std::wstring prefix = st->isHost ? L">> Host: " : L">> Guest: ";
    PostLogMsg(st->window, prefix + msg + L"\r\n");
    SetWindowTextW(st->editMsg, L"");
}

void LayoutControls(TcpState* st, int w, int h) {
    int m = 20;
    int topH = 100;
    int inputH = 42;
    
    MoveWindow(st->lblStatus, m, m, w - m * 2, 35, TRUE);
    
    int rowY = topH + m;
    MoveWindow(st->rdHost, m, rowY, 100, 28, TRUE);
    MoveWindow(st->rdGuest, m + 110, rowY, 100, 28, TRUE);
    MoveWindow(st->txtAddr, m + 230, rowY, 180, 28, TRUE);
    MoveWindow(st->txtPort, m + 420, rowY, 90, 28, TRUE);
    MoveWindow(st->btnConn, m + 520, rowY, 140, 32, TRUE);
    MoveWindow(st->btnDisc, m + 670, rowY, 110, 32, TRUE);
    
    int logY = rowY + 55;
    int logH = h - logY - inputH - m * 2;
    MoveWindow(st->editLog, m, logY, w - m * 2, logH, TRUE);
    
    int inputY = logY + logH + m;
    MoveWindow(st->editMsg, m, inputY, w - m * 3 - 130, inputH, TRUE);
    MoveWindow(st->btnSend, w - m - 130, inputY, 130, inputH, TRUE);
}

void CreateControls(TcpState* st) {
    st->fntLarge = MakeCustomFont(28, true, L"Trebuchet MS");
    st->fntMed = MakeCustomFont(19, true, L"Tahoma");
    st->fntSmall = MakeCustomFont(17, false, L"Tahoma");
    st->fntCode = MakeCustomFont(16, false, L"Consolas");
    
    st->lblStatus = CreateWindowExW(0, L"STATIC", L"TCP Messenger - Offline",
        WS_CHILD | WS_VISIBLE | SS_CENTER, 0, 0, 0, 0, st->window, (HMENU)2000, nullptr, nullptr);
    SendMessageW(st->lblStatus, WM_SETFONT, (WPARAM)st->fntLarge, TRUE);
    
    st->rdHost = CreateWindowExW(0, L"BUTTON", L"Host",
        WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON | WS_GROUP, 0, 0, 0, 0,
        st->window, (HMENU)ID_MODE_HOST, nullptr, nullptr);
    SendMessageW(st->rdHost, WM_SETFONT, (WPARAM)st->fntMed, TRUE);
    SendMessageW(st->rdHost, BM_SETCHECK, BST_CHECKED, 0);
    
    st->rdGuest = CreateWindowExW(0, L"BUTTON", L"Guest",
        WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON, 0, 0, 0, 0,
        st->window, (HMENU)ID_MODE_GUEST, nullptr, nullptr);
    SendMessageW(st->rdGuest, WM_SETFONT, (WPARAM)st->fntMed, TRUE);
    
    st->txtAddr = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"127.0.0.1",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 0, 0,
        st->window, (HMENU)ID_TXT_ADDR, nullptr, nullptr);
    SendMessageW(st->txtAddr, WM_SETFONT, (WPARAM)st->fntSmall, TRUE);
    
    st->txtPort = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"54000",
        WS_CHILD | WS_VISIBLE | ES_NUMBER | ES_AUTOHSCROLL, 0, 0, 0, 0,
        st->window, (HMENU)ID_TXT_PORT, nullptr, nullptr);
    SendMessageW(st->txtPort, WM_SETFONT, (WPARAM)st->fntSmall, TRUE);
    
    st->btnConn = CreateWindowExW(0, L"BUTTON", L"Connect",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0,
        st->window, (HMENU)ID_BTN_CONNECT, nullptr, nullptr);
    SendMessageW(st->btnConn, WM_SETFONT, (WPARAM)st->fntMed, TRUE);
    
    st->btnDisc = CreateWindowExW(0, L"BUTTON", L"Stop",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0,
        st->window, (HMENU)ID_BTN_DISCONNECT, nullptr, nullptr);
    SendMessageW(st->btnDisc, WM_SETFONT, (WPARAM)st->fntMed, TRUE);
    
    st->editLog = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL,
        0, 0, 0, 0, st->window, (HMENU)ID_EDIT_LOG, nullptr, nullptr);
    SendMessageW(st->editLog, WM_SETFONT, (WPARAM)st->fntCode, TRUE);
    
    st->editMsg = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 0, 0,
        st->window, (HMENU)ID_EDIT_MSG, nullptr, nullptr);
    SendMessageW(st->editMsg, WM_SETFONT, (WPARAM)st->fntSmall, TRUE);
    
    st->btnSend = CreateWindowExW(0, L"BUTTON", L"Send",
        WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 0, 0, 0, 0,
        st->window, (HMENU)ID_BTN_SEND, nullptr, nullptr);
    SendMessageW(st->btnSend, WM_SETFONT, (WPARAM)st->fntMed, TRUE);
    
    EnableWindow(st->btnSend, FALSE);
}

void PaintWindow(HWND wnd, TcpState* st) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(wnd, &ps);
    
    RECT rc;
    GetClientRect(wnd, &rc);
    
    HBRUSH bg = CreateSolidBrush(C_BG);
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);
    
    RECT strip = {0, 0, rc.right, 85};
    HBRUSH surfBrush = CreateSolidBrush(C_SURFACE);
    FillRect(hdc, &strip, surfBrush);
    DeleteObject(surfBrush);
    
    HPEN line = CreatePen(PS_SOLID, 3, C_ACCENT1);
    HPEN oldPen = (HPEN)SelectObject(hdc, line);
    MoveToEx(hdc, 0, 82, nullptr);
    LineTo(hdc, rc.right, 82);
    SelectObject(hdc, oldPen);
    DeleteObject(line);
    
    EndPaint(wnd, &ps);
}

void ParseArgs(TcpState* st, LPCWSTR args) {
    if (!args) return;
    int argc;
    LPWSTR* argv = CommandLineToArgvW(args, &argc);
    if (!argv) return;
    
    for (int i = 0; i < argc; ++i) {
        std::wstring arg = argv[i];
        if (arg == L"--mode" && i + 1 < argc) {
            std::wstring mode = argv[++i];
            if (mode == L"server" || mode == L"host") {
                SendMessageW(st->rdHost, BM_SETCHECK, BST_CHECKED, 0);
                SendMessageW(st->rdGuest, BM_SETCHECK, BST_UNCHECKED, 0);
            } else if (mode == L"client" || mode == L"guest") {
                SendMessageW(st->rdGuest, BM_SETCHECK, BST_CHECKED, 0);
                SendMessageW(st->rdHost, BM_SETCHECK, BST_UNCHECKED, 0);
            }
        } else if (arg == L"--host" && i + 1 < argc) {
            SetWindowTextW(st->txtAddr, argv[++i]);
        } else if (arg == L"--port" && i + 1 < argc) {
            SetWindowTextW(st->txtPort, argv[++i]);
        }
    }
    LocalFree(argv);
}

LRESULT CALLBACK TcpWndProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    TcpState* st = (TcpState*)GetWindowLongPtrW(wnd, GWLP_USERDATA);
    
    switch (msg) {
        case WM_NCCREATE: {
            auto cs = (CREATESTRUCTW*)lp;
            st = (TcpState*)cs->lpCreateParams;
            SetWindowLongPtrW(wnd, GWLP_USERDATA, (LONG_PTR)st);
            st->window = wnd;
            return DefWindowProcW(wnd, msg, wp, lp);
        }
        
        case WM_CREATE: {
            CreateControls(st);
            st->active = false;
            st->linked = false;
            st->listenSocket = INVALID_SOCKET;
            st->commSocket = INVALID_SOCKET;
            return 0;
        }
        
        case WM_SIZE: {
            LayoutControls(st, LOWORD(lp), HIWORD(lp));
            return 0;
        }
        
        case WM_COMMAND: {
            int id = LOWORD(wp);
            if (id == ID_BTN_CONNECT && HIWORD(wp) == BN_CLICKED) {
                InitiateConnection(st);
            } else if (id == ID_BTN_DISCONNECT && HIWORD(wp) == BN_CLICKED) {
                TerminateConnection(st);
            } else if (id == ID_BTN_SEND && HIWORD(wp) == BN_CLICKED) {
                TransmitMessage(st);
            }
            return 0;
        }
        
        case MSG_ADD_LOG: {
            std::wstring* txt = (std::wstring*)lp;
            if (txt) {
                AddLogLine(st->editLog, *txt);
                delete txt;
            }
            return 0;
        }
        
        case MSG_CONN_STATE: {
            bool conn = (wp != 0);
            SetWindowTextW(st->lblStatus, conn ? L"TCP Messenger - Connected" : L"TCP Messenger - Offline");
            EnableWindow(st->btnSend, conn ? TRUE : FALSE);
            InvalidateRect(wnd, nullptr, FALSE);
            return 0;
        }
        
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wp;
            SetBkColor(hdc, C_SURFACE);
            SetTextColor(hdc, C_TXT);
            return (LRESULT)CreateSolidBrush(C_SURFACE);
        }
        
        case WM_PAINT: {
            PaintWindow(wnd, st);
            return 0;
        }
        
        case WM_DESTROY: {
            TerminateConnection(st);
            if (st->fntLarge) DeleteObject(st->fntLarge);
            if (st->fntMed) DeleteObject(st->fntMed);
            if (st->fntSmall) DeleteObject(st->fntSmall);
            if (st->fntCode) DeleteObject(st->fntCode);
            PostQuitMessage(0);
            return 0;
        }
    }
    
    return DefWindowProcW(wnd, msg, wp, lp);
}

int LaunchTcpMode(HINSTANCE hInst, int nShow, LPCWSTR args) {
    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_WIN95_CLASSES;
    InitCommonControlsEx(&icc);
    
    TcpState state = {};
    
    WNDCLASSW wc = {};
    wc.lpfnWndProc = TcpWndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"TcpMessengerClass";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(C_BG);
    
    RegisterClassW(&wc);
    
    HWND wnd = CreateWindowExW(0, wc.lpszClassName, L"TCP Messenger",
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, 920, 680,
        nullptr, nullptr, hInst, &state);
    
    if (!wnd) {
        MessageBoxW(nullptr, L"Failed to create TCP window", L"Error", MB_ICONERROR);
        return -1;
    }
    
    ParseArgs(&state, args ? args : GetCommandLineW());
    
    ShowWindow(wnd, nShow);
    UpdateWindow(wnd);
    
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    
    TerminateConnection(&state);
    return 0;
}