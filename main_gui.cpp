#include <windows.h>
#include <string>
#include <vector>
#include <queue>
#include <cstdlib>
#include <cstring>
#include "common.h"
#include "socket_backend.h"
#include "shm_backend.h"

#define WM_NEW_MSG (WM_USER + 101)

#define ID_COMBO_MODE   101
#define ID_EDIT_USER    102
#define ID_EDIT_IP      103
#define ID_EDIT_PORT    104
#define ID_BTN_CONNECT  105
#define ID_LIST_CHAT    106
#define ID_EDIT_INPUT   107
#define ID_BTN_SEND     108

const COLORREF CLR_BG_MAIN      = RGB(18, 22, 31);
const COLORREF CLR_BG_CARD      = RGB(28, 34, 48);
const COLORREF CLR_BG_INPUT     = RGB(36, 44, 61);
const COLORREF CLR_ACCENT_BLUE  = RGB(59, 130, 246);
const COLORREF CLR_ACCENT_GREEN = RGB(16, 185, 129);
const COLORREF CLR_TEXT_LIGHT   = RGB(241, 245, 249);
const COLORREF CLR_TEXT_MUTED   = RGB(148, 163, 184);

HBRUSH hBrBgMain, hBrBgCard, hBrBgInput;
HFONT hFontTitle, hFontSub, hFontNormal, hFontBold;

HWND hMainWnd, hComboMode, hEditUser, hEditIp, hEditPort, hBtnConnect, hListChat, hEditInput, hBtnSend;
WNDPROC origInputProc;

SocketChatEngine socketEngine;
SharedMemoryChatEngine shmEngine;

std::queue<ChatMessage> incomingQueue;
CRITICAL_SECTION queueLock;
bool isConnected = false;
std::string statusBannerText = "DISCONNECTED - Select Mode & Click Start";
int activeModeIndex = 0;

void pushIncomingMessage(const ChatMessage& msg) {
    EnterCriticalSection(&queueLock);
    incomingQueue.push(msg);
    LeaveCriticalSection(&queueLock);
    if (hMainWnd) PostMessage(hMainWnd, WM_NEW_MSG, 0, 0);
}

void appendChatToUI(const std::string& sender, const std::string& text, const std::string& timeStr, bool isSelf) {
    std::string prefix = isSelf ? "[YOU]" : ("[" + sender + "]");
    std::string line = " " + timeStr + "  " + prefix + ":  " + text;
    int idx = (int)SendMessageA(hListChat, LB_ADDSTRING, 0, (LPARAM)line.c_str());
    SendMessageA(hListChat, LB_SETTOPINDEX, idx, 0);
}

void handleSendAction() {
    char buf[512];
    GetWindowTextA(hEditInput, buf, sizeof(buf));
    std::string msgText(buf);
    if (msgText.empty()) return;

    if (!isConnected) {
        appendChatToUI("SYSTEM", "Please start/connect a mode first!", getCurrentTimeStr(), false);
        return;
    }

    char userBuf[64];
    GetWindowTextA(hEditUser, userBuf, sizeof(userBuf));
    std::string user(userBuf);
    if (user.empty()) user = "User";

    if (activeModeIndex == 0 || activeModeIndex == 1) {
        socketEngine.sendMessage(msgText);
    } else {
        shmEngine.sendMessage(msgText);
    }

    appendChatToUI(user, msgText, getCurrentTimeStr(), true);
    SetWindowTextA(hEditInput, "");
    SetFocus(hEditInput);
}

void handleConnectAction() {
    socketEngine.stop();
    shmEngine.stop();
    isConnected = false;

    char userBuf[64], ipBuf[64], portBuf[16];
    GetWindowTextA(hEditUser, userBuf, sizeof(userBuf));
    GetWindowTextA(hEditIp, ipBuf, sizeof(ipBuf));
    GetWindowTextA(hEditPort, portBuf, sizeof(portBuf));

    std::string user = strlen(userBuf) > 0 ? userBuf : "Student";
    std::string ip = strlen(ipBuf) > 0 ? ipBuf : "127.0.0.1";
    int port = atoi(portBuf) > 0 ? atoi(portBuf) : 8080;

    activeModeIndex = (int)SendMessageA(hComboMode, CB_GETCURSEL, 0, 0);

    if (activeModeIndex == 0) {
        if (socketEngine.startServer(port, user, pushIncomingMessage)) {
            isConnected = true;
            statusBannerText = "ACTIVE: Sockets + Multithreading (SERVER on Port " + std::to_string(port) + ")";
            appendChatToUI("SYSTEM", "Socket Server started. Waiting for peers...", getCurrentTimeStr(), false);
        } else {
            statusBannerText = "ERROR: Failed to bind Port " + std::to_string(port);
        }
    } else if (activeModeIndex == 1) {
        if (socketEngine.startClient(ip, port, user, pushIncomingMessage)) {
            isConnected = true;
            statusBannerText = "ACTIVE: Sockets + Multithreading (CLIENT -> " + ip + ":" + std::to_string(port) + ")";
            appendChatToUI("SYSTEM", "Connected to Socket Server successfully!", getCurrentTimeStr(), false);
        } else {
            statusBannerText = "ERROR: Could not connect to Server at " + ip;
        }
    } else {
        if (shmEngine.start(user, pushIncomingMessage)) {
            isConnected = true;
            statusBannerText = "ACTIVE: Shared Memory + Semaphores (IPC Local Sync)";
            appendChatToUI("SYSTEM", "Attached to Shared Memory & Semaphore Sync!", getCurrentTimeStr(), false);
        } else {
            statusBannerText = "ERROR: Failed to initialize Shared Memory";
        }
    }
    InvalidateRect(hMainWnd, nullptr, TRUE);
}

LRESULT CALLBACK InputSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_KEYDOWN && wParam == VK_RETURN) {
        handleSendAction();
        return 0;
    }
    return CallWindowProc(origInputProc, hwnd, msg, wParam, lParam);
}

void drawModernButton(LPDRAWITEMSTRUCT dis, COLORREF bgColor, const char* label) {
    HBRUSH br = CreateSolidBrush(bgColor);
    FillRect(dis->hDC, &dis->rcItem, br);
    DeleteObject(br);

    SetBkMode(dis->hDC, TRANSPARENT);
    SetTextColor(dis->hDC, CLR_TEXT_LIGHT);
    SelectObject(dis->hDC, hFontBold);
    DrawTextA(dis->hDC, label, -1, &dis->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        hBrBgMain  = CreateSolidBrush(CLR_BG_MAIN);
        hBrBgCard  = CreateSolidBrush(CLR_BG_CARD);
        hBrBgInput = CreateSolidBrush(CLR_BG_INPUT);

        hFontTitle  = CreateFontA(22, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
        hFontSub    = CreateFontA(15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
        hFontNormal = CreateFontA(17, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
        hFontBold   = CreateFontA(16, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");

        hComboMode = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
            20, 82, 235, 120, hwnd, (HMENU)ID_COMBO_MODE, nullptr, nullptr);
        SendMessageA(hComboMode, CB_ADDSTRING, 0, (LPARAM)"1. Sockets + Threads (Server)");
        SendMessageA(hComboMode, CB_ADDSTRING, 0, (LPARAM)"2. Sockets + Threads (Client)");
        SendMessageA(hComboMode, CB_ADDSTRING, 0, (LPARAM)"3. Shared Memory + Semaphores");
        SendMessageA(hComboMode, CB_SETCURSEL, 0, 0);
        SendMessageA(hComboMode, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

        hEditUser = CreateWindowA("EDIT", "Tarek", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
            265, 82, 110, 28, hwnd, (HMENU)ID_EDIT_USER, nullptr, nullptr);
        SendMessageA(hEditUser, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

        hEditIp = CreateWindowA("EDIT", "127.0.0.1", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
            385, 82, 115, 28, hwnd, (HMENU)ID_EDIT_IP, nullptr, nullptr);
        SendMessageA(hEditIp, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

        hEditPort = CreateWindowA("EDIT", "8080", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
            510, 82, 65, 28, hwnd, (HMENU)ID_EDIT_PORT, nullptr, nullptr);
        SendMessageA(hEditPort, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

        hBtnConnect = CreateWindowA("BUTTON", "START", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
            585, 80, 115, 31, hwnd, (HMENU)ID_BTN_CONNECT, nullptr, nullptr);

        hListChat = CreateWindowA("LISTBOX", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOINTEGRALHEIGHT,
            20, 125, 680, 320, hwnd, (HMENU)ID_LIST_CHAT, nullptr, nullptr);
        SendMessageA(hListChat, WM_SETFONT, (WPARAM)hFontNormal, TRUE);

        hEditInput = CreateWindowA("EDIT", "", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
            20, 460, 560, 36, hwnd, (HMENU)ID_EDIT_INPUT, nullptr, nullptr);
        SendMessageA(hEditInput, WM_SETFONT, (WPARAM)hFontNormal, TRUE);
        origInputProc = (WNDPROC)SetWindowLongPtrA(hEditInput, GWLP_WNDPROC, (LONG_PTR)InputSubclassProc);

        hBtnSend = CreateWindowA("BUTTON", "SEND", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
            590, 460, 110, 36, hwnd, (HMENU)ID_BTN_SEND, nullptr, nullptr);
        break;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);

        RECT topBar = {0, 0, 740, 62};
        FillRect(hdc, &topBar, hBrBgCard);

        SetBkMode(hdc, TRANSPARENT);
        SelectObject(hdc, hFontTitle);
        SetTextColor(hdc, CLR_TEXT_LIGHT);
        TextOutA(hdc, 20, 10, "OS MULTI-THREADED & IPC CHAT SYSTEM", 35);

        SelectObject(hdc, hFontSub);
        SetTextColor(hdc, isConnected ? CLR_ACCENT_GREEN : CLR_TEXT_MUTED);
        TextOutA(hdc, 20, 37, statusBannerText.c_str(), (int)statusBannerText.size());

        EndPaint(hwnd, &ps);
        break;
    }
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLOREDIT: {
        HDC hdc = (HDC)wParam;
        SetTextColor(hdc, CLR_TEXT_LIGHT);
        SetBkColor(hdc, CLR_BG_INPUT);
        return (LRESULT)hBrBgInput;
    }
    case WM_DRAWITEM: {
        LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
        if (dis->CtlID == ID_BTN_CONNECT) {
            drawModernButton(dis, isConnected ? CLR_ACCENT_GREEN : CLR_ACCENT_BLUE, isConnected ? "RESTART" : "START");
            return TRUE;
        }
        if (dis->CtlID == ID_BTN_SEND) {
            drawModernButton(dis, CLR_ACCENT_BLUE, "SEND  >");
            return TRUE;
        }
        break;
    }
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == ID_BTN_CONNECT) handleConnectAction();
        if (id == ID_BTN_SEND) handleSendAction();
        break;
    }
    case WM_NEW_MSG: {
        EnterCriticalSection(&queueLock);
        while (!incomingQueue.empty()) {
            ChatMessage m = incomingQueue.front();
            incomingQueue.pop();
            appendChatToUI(m.sender, m.text, m.timestamp, false);
        }
        LeaveCriticalSection(&queueLock);
        break;
    }
    case WM_DESTROY:
        socketEngine.stop();
        shmEngine.stop();
        PostQuitMessage(0);
        break;
    }
    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int nCmdShow) {
    InitializeCriticalSection(&queueLock);

    WNDCLASSA wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hbrBackground = CreateSolidBrush(CLR_BG_MAIN);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = "OSChatProWindow";
    RegisterClassA(&wc);

    hMainWnd = CreateWindowA(
        "OSChatProWindow", "Operating Systems Project - Dual Chat System (Sockets & Shared Memory)",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 735, 550,
        nullptr, nullptr, hInst, nullptr
    );

    ShowWindow(hMainWnd, nCmdShow);
    UpdateWindow(hMainWnd);

    MSG msg;
    while (GetMessage(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    DeleteCriticalSection(&queueLock);
    return 0;
}