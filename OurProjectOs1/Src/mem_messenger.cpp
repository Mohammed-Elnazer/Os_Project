#include <windows.h>
#include <commctrl.h>
#include <string>
#include <thread>
#include <atomic>
#include <mutex>
#include <shellapi.h>

#pragma comment(lib, "comctl32.lib")

// Custom messages
const UINT MSG_LOG_APPEND = WM_USER + 20;
const UINT MSG_STATUS_UPDATE = WM_USER + 21;

// Colors
const COLORREF C_BG = RGB(18, 24, 45);
const COLORREF C_PANEL = RGB(32, 40, 65);
const COLORREF C_HIGHLIGHT = RGB(75, 123, 236);
const COLORREF C_SUCCESS = RGB(52, 211, 153);
const COLORREF C_TEXT = RGB(235, 242, 255);
const COLORREF C_BORDER = RGB(55, 70, 105);

// Control IDs
enum {
    ID_SIDE_LEFT = 3100,
    ID_SIDE_RIGHT,
    ID_TXT_ROOM,
    ID_BTN_LAUNCH,
    ID_BTN_SHUTDOWN,
    ID_EDIT_HISTORY,
    ID_EDIT_INPUT,
    ID_BTN_TRANSMIT
};

// Shared data structures
const size_t QUEUE_SIZE = 48;
const size_t TEXT_LIMIT = 280;

struct QueueItem {
    DWORD timestamp;
    wchar_t content[TEXT_LIMIT];
};

struct SharedData {
    LONG writeIdxLeft;
    LONG writeIdxRight;
    QueueItem leftToRight[QUEUE_SIZE];
    QueueItem rightToLeft[QUEUE_SIZE];
};

enum Side { LEFT, RIGHT };

struct MemState {
    HWND window;
    HWND lblTitle, rdLeft, rdRight, txtRoom, btnLaunch, btnShut;
    HWND editHistory, editInput, btnTransmit;
    HFONT fntTitle, fntRegular, fntButton, fntMono;
    
    std::atomic<bool> operational;
    HANDLE mappingHandle;
    SharedData* sharedRegion;
    HANDLE semReceive;
    HANDLE semSend;
    std::thread listenThread;
    
    Side mySide;
    long readIndex;
    std::mutex transmitMutex;
};

HFONT BuildFont(int height, bool isBold, const wchar_t* family = L"Calibri") {
    return CreateFontW(height, 0, 0, 0, isBold ? FW_BOLD : FW_NORMAL,
                       0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, family);
}

std::wstring FetchText(HWND ctrl) {
    int length = GetWindowTextLengthW(ctrl);
    if (length == 0) return L"";
    std::wstring buffer(length + 1, L'\0');
    GetWindowTextW(ctrl, &buffer[0], length + 1);
    buffer.resize(length);
    return buffer;
}

void AppendToLog(HWND log, const std::wstring& text) {
    int pos = GetWindowTextLengthW(log);
    SendMessageW(log, EM_SETSEL, pos, pos);
    SendMessageW(log, EM_REPLACESEL, FALSE, (LPARAM)text.c_str());
}

void SendLogUpdate(HWND target, const std::wstring& msg) {
    std::wstring* payload = new std::wstring(msg);
    PostMessageW(target, MSG_LOG_APPEND, 0, (LPARAM)payload);
}

void SendStatusUpdate(HWND target, const std::wstring& msg) {
    std::wstring* payload = new std::wstring(msg);
    PostMessageW(target, MSG_STATUS_UPDATE, 0, (LPARAM)payload);
}

void ReleaseHandles(MemState* ms) {
    if (ms->semReceive) { CloseHandle(ms->semReceive); ms->semReceive = nullptr; }
    if (ms->semSend) { CloseHandle(ms->semSend); ms->semSend = nullptr; }
    if (ms->sharedRegion) { UnmapViewOfFile(ms->sharedRegion); ms->sharedRegion = nullptr; }
    if (ms->mappingHandle) { CloseHandle(ms->mappingHandle); ms->mappingHandle = nullptr; }
}

void ShutdownSession(MemState* ms) {
    ms->operational = false;
    if (ms->semReceive) ReleaseSemaphore(ms->semReceive, 1, nullptr);
    if (ms->listenThread.joinable()) ms->listenThread.join();
    
    ReleaseHandles(ms);
    
    SendStatusUpdate(ms->window, L"Memory Messenger - Inactive");
    EnableWindow(ms->rdLeft, TRUE);
    EnableWindow(ms->rdRight, TRUE);
    EnableWindow(ms->btnLaunch, TRUE);
    EnableWindow(ms->btnShut, FALSE);
    EnableWindow(ms->btnTransmit, FALSE);
}

void ListenForMessages(MemState* ms) {
    while (ms->operational) {
        DWORD result = WaitForSingleObject(ms->semReceive, 250);
        if (!ms->operational) break;
        
        if (result == WAIT_OBJECT_0) {
            long currentIdx = ms->readIndex++;
            size_t slot = (size_t)(currentIdx % QUEUE_SIZE);
            
            const QueueItem* item = (ms->mySide == LEFT)
                ? &ms->sharedRegion->rightToLeft[slot]
                : &ms->sharedRegion->leftToRight[slot];
            
            std::wstring sender = (ms->mySide == LEFT) ? L"[IN][Right] " : L"[IN][Left] ";
            SendLogUpdate(ms->window, sender + std::wstring(item->content) + L"\r\n");
        }
    }
}

void ActivateSession(MemState* ms) {
    if (ms->operational) {
        SendLogUpdate(ms->window, L"[!] Session already active\r\n");
        return;
    }
    
    ms->mySide = (SendMessageW(ms->rdLeft, BM_GETCHECK, 0, 0) == BST_CHECKED) ? LEFT : RIGHT;
    
    std::wstring room = FetchText(ms->txtRoom);
    if (room.empty()) room = L"default";
    
    std::wstring prefix = L"Local\\MemMessenger_" + room;
    std::wstring mapName = prefix + L"_map";
    std::wstring semLR = prefix + L"_LeftToRight";
    std::wstring semRL = prefix + L"_RightToLeft";
    
    ms->mappingHandle = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                            0, sizeof(SharedData), mapName.c_str());
    bool existed = (GetLastError() == ERROR_ALREADY_EXISTS);
    
    if (!ms->mappingHandle) {
        SendLogUpdate(ms->window, L"[ERROR] Failed to create memory mapping\r\n");
        return;
    }
    
    ms->sharedRegion = (SharedData*)MapViewOfFile(ms->mappingHandle, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SharedData));
    if (!ms->sharedRegion) {
        SendLogUpdate(ms->window, L"[ERROR] Failed to map memory view\r\n");
        ReleaseHandles(ms);
        return;
    }
    
    if (!existed) {
        ZeroMemory(ms->sharedRegion, sizeof(SharedData));
    }
    
    std::wstring mySemRcv = (ms->mySide == LEFT) ? semRL : semLR;
    std::wstring mySemSnd = (ms->mySide == LEFT) ? semLR : semRL;
    
    ms->semReceive = CreateSemaphoreW(nullptr, 0, 2048, mySemRcv.c_str());
    ms->semSend = CreateSemaphoreW(nullptr, 0, 2048, mySemSnd.c_str());
    
    if (!ms->semReceive || !ms->semSend) {
        SendLogUpdate(ms->window, L"[ERROR] Failed to create semaphores\r\n");
        ReleaseHandles(ms);
        return;
    }
    
    ms->readIndex = 0;
    ms->operational = true;
    
    EnableWindow(ms->rdLeft, FALSE);
    EnableWindow(ms->rdRight, FALSE);
    EnableWindow(ms->btnLaunch, FALSE);
    EnableWindow(ms->btnShut, TRUE);
    
    std::wstring sideStr = (ms->mySide == LEFT) ? L"Left" : L"Right";
    SendStatusUpdate(ms->window, L"Connected to \"" + room + L"\" as " + sideStr);
    SendLogUpdate(ms->window, L"[INFO] Session initialized\r\n");
    
    EnableWindow(ms->btnTransmit, TRUE);
    ms->listenThread = std::thread(ListenForMessages, ms);
}

void BroadcastMessage(MemState* ms) {
    if (!ms->operational || !ms->sharedRegion) {
        SendLogUpdate(ms->window, L"[!] Not connected\r\n");
        return;
    }
    
    std::wstring text = FetchText(ms->editInput);
    if (text.empty()) return;
    if (text.size() >= TEXT_LIMIT) text.resize(TEXT_LIMIT - 1);
    
    LONG newIdx;
    QueueItem* destination;
    
    if (ms->mySide == LEFT) {
        newIdx = InterlockedIncrement(&ms->sharedRegion->writeIdxLeft);
        size_t slot = (size_t)((newIdx - 1) % QUEUE_SIZE);
        destination = &ms->sharedRegion->leftToRight[slot];
    } else {
        newIdx = InterlockedIncrement(&ms->sharedRegion->writeIdxRight);
        size_t slot = (size_t)((newIdx - 1) % QUEUE_SIZE);
        destination = &ms->sharedRegion->rightToLeft[slot];
    }
    
    destination->timestamp = GetTickCount();
    wcsncpy_s(destination->content, text.c_str(), TEXT_LIMIT - 1);
    
    ReleaseSemaphore(ms->semSend, 1, nullptr);
    
    std::wstring label = (ms->mySide == LEFT) ? L"[OUT][Left] " : L"[OUT][Right] ";
    SendLogUpdate(ms->window, label + text + L"\r\n");
    SetWindowTextW(ms->editInput, L"");
}

void ArrangeLayout(MemState* ms, int width, int height) {
    int margin = 18;
    int topArea = 95;
    int inputArea = 45;
    
    MoveWindow(ms->lblTitle, margin, margin + 5, width - margin * 2, 32, TRUE);
    
    int controlY = topArea + margin;
    MoveWindow(ms->rdLeft, margin, controlY, 80, 26, TRUE);
    MoveWindow(ms->rdRight, margin + 90, controlY, 80, 26, TRUE);
    MoveWindow(ms->txtRoom, margin + 190, controlY, 200, 26, TRUE);
    MoveWindow(ms->btnLaunch, margin + 400, controlY, 130, 30, TRUE);
    MoveWindow(ms->btnShut, margin + 540, controlY, 100, 30, TRUE);
    
    int logY = controlY + 50;
    int logHeight = height - logY - inputArea - margin * 2;
    MoveWindow(ms->editHistory, margin, logY, width - margin * 2, logHeight, TRUE);
    
    int inputY = logY + logHeight + margin;
    MoveWindow(ms->editInput, margin, inputY, width - margin * 3 - 120, inputArea, TRUE);
    MoveWindow(ms->btnTransmit, width - margin - 120, inputY, 120, inputArea, TRUE);
}

void BuildControls(MemState* ms) {
    ms->fntTitle = BuildFont(30, true, L"Verdana");
    ms->fntRegular = BuildFont(18, false, L"Calibri");
    ms->fntButton = BuildFont(19, true, L"Calibri");
    ms->fntMono = BuildFont(17, false, L"Courier New");
    
    ms->lblTitle = CreateWindowExW(0, L"STATIC", L"Memory Messenger - Inactive",
        WS_CHILD | WS_VISIBLE | SS_CENTER, 0, 0, 0, 0, ms->window, (HMENU)3000, nullptr, nullptr);
    SendMessageW(ms->lblTitle, WM_SETFONT, (WPARAM)ms->fntTitle, TRUE);
    
    ms->rdLeft = CreateWindowExW(0, L"BUTTON", L"Left",
        WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON | WS_GROUP, 0, 0, 0, 0,
        ms->window, (HMENU)ID_SIDE_LEFT, nullptr, nullptr);
    SendMessageW(ms->rdLeft, WM_SETFONT, (WPARAM)ms->fntButton, TRUE);
    SendMessageW(ms->rdLeft, BM_SETCHECK, BST_CHECKED, 0);
    
    ms->rdRight = CreateWindowExW(0, L"BUTTON", L"Right",
        WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON, 0, 0, 0, 0,
        ms->window, (HMENU)ID_SIDE_RIGHT, nullptr, nullptr);
    SendMessageW(ms->rdRight, WM_SETFONT, (WPARAM)ms->fntButton, TRUE);
    
    ms->txtRoom = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"default",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 0, 0,
        ms->window, (HMENU)ID_TXT_ROOM, nullptr, nullptr);
    SendMessageW(ms->txtRoom, WM_SETFONT, (WPARAM)ms->fntRegular, TRUE);
    
    ms->btnLaunch = CreateWindowExW(0, L"BUTTON", L"Launch",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0,
        ms->window, (HMENU)ID_BTN_LAUNCH, nullptr, nullptr);
    SendMessageW(ms->btnLaunch, WM_SETFONT, (WPARAM)ms->fntButton, TRUE);
    
    ms->btnShut = CreateWindowExW(0, L"BUTTON", L"Shutdown",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0,
        ms->window, (HMENU)ID_BTN_SHUTDOWN, nullptr, nullptr);
    SendMessageW(ms->btnShut, WM_SETFONT, (WPARAM)ms->fntButton, TRUE);
    
    ms->editHistory = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL,
        0, 0, 0, 0, ms->window, (HMENU)ID_EDIT_HISTORY, nullptr, nullptr);
    SendMessageW(ms->editHistory, WM_SETFONT, (WPARAM)ms->fntMono, TRUE);
    
    ms->editInput = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 0, 0,
        ms->window, (HMENU)ID_EDIT_INPUT, nullptr, nullptr);
    SendMessageW(ms->editInput, WM_SETFONT, (WPARAM)ms->fntRegular, TRUE);
    
    ms->btnTransmit = CreateWindowExW(0, L"BUTTON", L"Transmit",
        WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 0, 0, 0, 0,
        ms->window, (HMENU)ID_BTN_TRANSMIT, nullptr, nullptr);
    SendMessageW(ms->btnTransmit, WM_SETFONT, (WPARAM)ms->fntButton, TRUE);
    
    EnableWindow(ms->btnTransmit, FALSE);
}

void RenderWindow(HWND wnd, MemState* ms) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(wnd, &ps);
    
    RECT area;
    GetClientRect(wnd, &area);
    
    HBRUSH background = CreateSolidBrush(C_BG);
    FillRect(hdc, &area, background);
    DeleteObject(background);
    
    RECT header = {0, 0, area.right, 90};
    HBRUSH panelBrush = CreateSolidBrush(C_PANEL);
    FillRect(hdc, &header, panelBrush);
    DeleteObject(panelBrush);
    
    HPEN highlight = CreatePen(PS_SOLID, 4, C_HIGHLIGHT);
    HPEN prevPen = (HPEN)SelectObject(hdc, highlight);
    MoveToEx(hdc, 0, 87, nullptr);
    LineTo(hdc, area.right, 87);
    SelectObject(hdc, prevPen);
    DeleteObject(highlight);
    
    EndPaint(wnd, &ps);
}

void ParseCmdArgs(MemState* ms, LPCWSTR cmdLine) {
    if (!cmdLine) return;
    int argCount;
    LPWSTR* argList = CommandLineToArgvW(cmdLine, &argCount);
    if (!argList) return;
    
    for (int i = 0; i < argCount; ++i) {
        std::wstring arg = argList[i];
        if (arg == L"--channel" && i + 1 < argCount) {
            SetWindowTextW(ms->txtRoom, argList[++i]);
        } else if (arg == L"--peer" && i + 1 < argCount) {
            std::wstring peer = argList[++i];
            if (peer == L"A" || peer == L"a" || peer == L"left") {
                SendMessageW(ms->rdLeft, BM_SETCHECK, BST_CHECKED, 0);
                SendMessageW(ms->rdRight, BM_SETCHECK, BST_UNCHECKED, 0);
            } else if (peer == L"B" || peer == L"b" || peer == L"right") {
                SendMessageW(ms->rdRight, BM_SETCHECK, BST_CHECKED, 0);
                SendMessageW(ms->rdLeft, BM_SETCHECK, BST_UNCHECKED, 0);
            }
        }
    }
    LocalFree(argList);
}

LRESULT CALLBACK MemWndProc(HWND wnd, UINT message, WPARAM wp, LPARAM lp) {
    MemState* ms = (MemState*)GetWindowLongPtrW(wnd, GWLP_USERDATA);
    
    switch (message) {
        case WM_NCCREATE: {
            auto cs = (CREATESTRUCTW*)lp;
            ms = (MemState*)cs->lpCreateParams;
            SetWindowLongPtrW(wnd, GWLP_USERDATA, (LONG_PTR)ms);
            ms->window = wnd;
            return DefWindowProcW(wnd, message, wp, lp);
        }
        
        case WM_CREATE: {
            BuildControls(ms);
            ms->operational = false;
            ms->mappingHandle = nullptr;
            ms->sharedRegion = nullptr;
            ms->semReceive = nullptr;
            ms->semSend = nullptr;
            ParseCmdArgs(ms, GetCommandLineW());
            return 0;
        }
        
        case WM_SIZE: {
            ArrangeLayout(ms, LOWORD(lp), HIWORD(lp));
            return 0;
        }
        
        case WM_COMMAND: {
            int id = LOWORD(wp);
            if (id == ID_BTN_LAUNCH && HIWORD(wp) == BN_CLICKED) {
                ActivateSession(ms);
            } else if (id == ID_BTN_SHUTDOWN && HIWORD(wp) == BN_CLICKED) {
                ShutdownSession(ms);
            } else if (id == ID_BTN_TRANSMIT && HIWORD(wp) == BN_CLICKED) {
                BroadcastMessage(ms);
            }
            return 0;
        }
        
        case MSG_LOG_APPEND: {
            std::wstring* msg = (std::wstring*)lp;
            if (msg) {
                AppendToLog(ms->editHistory, *msg);
                delete msg;
            }
            return 0;
        }
        
        case MSG_STATUS_UPDATE: {
            std::wstring* status = (std::wstring*)lp;
            if (status) {
                SetWindowTextW(ms->lblTitle, status->c_str());
                delete status;
            }
            return 0;
        }
        
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC: {
            HDC hdc = (HDC)wp;
            SetBkColor(hdc, C_PANEL);
            SetTextColor(hdc, C_TEXT);
            return (LRESULT)CreateSolidBrush(C_PANEL);
        }
        
        case WM_PAINT: {
            RenderWindow(wnd, ms);
            return 0;
        }
        
        case WM_DESTROY: {
            ShutdownSession(ms);
            if (ms->fntTitle) DeleteObject(ms->fntTitle);
            if (ms->fntRegular) DeleteObject(ms->fntRegular);
            if (ms->fntButton) DeleteObject(ms->fntButton);
            if (ms->fntMono) DeleteObject(ms->fntMono);
            PostQuitMessage(0);
            return 0;
        }
    }
    
    return DefWindowProcW(wnd, message, wp, lp);
}

int LaunchMemMode(HINSTANCE hInst, int nShow, LPCWSTR args) {
    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_WIN95_CLASSES;
    InitCommonControlsEx(&icc);
    
    MemState state = {};
    
    WNDCLASSW wc = {};
    wc.lpfnWndProc = MemWndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"MemMessengerClass";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(C_BG);
    
    RegisterClassW(&wc);
    
    HWND wnd = CreateWindowExW(0, wc.lpszClassName, L"Memory Messenger",
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, 880, 650,
        nullptr, nullptr, hInst, &state);
    
    if (!wnd) {
        MessageBoxW(nullptr, L"Failed to create Memory window", L"Error", MB_ICONERROR);
        return -1;
    }
    
    ShowWindow(wnd, nShow);
    UpdateWindow(wnd);
    
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    
    ShutdownSession(&state);
    return 0;
}