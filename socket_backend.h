#pragma once
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <vector>
#include <string>
#include <algorithm>
#include <utility>
#include "common.h"

#pragma comment(lib, "ws2_32.lib")

class SocketChatEngine {
private:
    SOCKET mainSock = INVALID_SOCKET;
    std::vector<SOCKET> clients;
    CRITICAL_SECTION clientsLock;
    bool running = false;
    bool isServerMode = false;
    std::string username;
    MessageCallback onMessage;

    static DWORD WINAPI AcceptThread(LPVOID param) {
        auto* self = static_cast<SocketChatEngine*>(param);
        while (self->running) {
            SOCKET clientSock = accept(self->mainSock, nullptr, nullptr);
            if (clientSock == INVALID_SOCKET) break;

            EnterCriticalSection(&self->clientsLock);
            self->clients.push_back(clientSock);
            LeaveCriticalSection(&self->clientsLock);

            auto* args = new std::pair<SocketChatEngine*, SOCKET>(self, clientSock);
            HANDLE hThread = CreateThread(nullptr, 0, ClientHandlerThread, args, 0, nullptr);
            if (hThread) CloseHandle(hThread);
        }
        return 0;
    }

    static DWORD WINAPI ClientHandlerThread(LPVOID param) {
        auto* args = static_cast<std::pair<SocketChatEngine*, SOCKET>*>(param);
        SocketChatEngine* self = args->first;
        SOCKET clientSock = args->second;
        delete args;

        char buffer[1024];
        while (self->running) {
            int bytes = recv(clientSock, buffer, sizeof(buffer) - 1, 0);
            if (bytes <= 0) break;
            buffer[bytes] = '\0';

            std::string raw(buffer);
            size_t sep = raw.find('|');
            ChatMessage msg;
            if (sep != std::string::npos) {
                msg.sender = raw.substr(0, sep);
                msg.text = raw.substr(sep + 1);
            } else {
                msg.sender = "Peer";
                msg.text = raw;
            }
            msg.timestamp = getCurrentTimeStr();

            if (self->onMessage) self->onMessage(msg);
            self->broadcastRaw(raw, clientSock);
        }

        EnterCriticalSection(&self->clientsLock);
        self->clients.erase(std::remove(self->clients.begin(), self->clients.end(), clientSock), self->clients.end());
        LeaveCriticalSection(&self->clientsLock);
        closesocket(clientSock);
        return 0;
    }

    static DWORD WINAPI ClientReceiveThread(LPVOID param) {
        auto* self = static_cast<SocketChatEngine*>(param);
        char buffer[1024];
        while (self->running) {
            int bytes = recv(self->mainSock, buffer, sizeof(buffer) - 1, 0);
            if (bytes <= 0) break;
            buffer[bytes] = '\0';

            std::string raw(buffer);
            size_t sep = raw.find('|');
            ChatMessage msg;
            if (sep != std::string::npos) {
                msg.sender = raw.substr(0, sep);
                msg.text = raw.substr(sep + 1);
            } else {
                msg.sender = "Server";
                msg.text = raw;
            }
            msg.timestamp = getCurrentTimeStr();
            if (self->onMessage) self->onMessage(msg);
        }
        return 0;
    }

    void broadcastRaw(const std::string& raw, SOCKET excludeSock) {
        EnterCriticalSection(&clientsLock);
        for (SOCKET s : clients) {
            if (s != excludeSock) {
                send(s, raw.c_str(), (int)raw.size(), 0);
            }
        }
        LeaveCriticalSection(&clientsLock);
    }

public:
    SocketChatEngine() {
        InitializeCriticalSection(&clientsLock);
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
    }

    ~SocketChatEngine() {
        stop();
        DeleteCriticalSection(&clientsLock);
        WSACleanup();
    }

    bool startServer(int port, const std::string& user, MessageCallback cb) {
        stop();
        username = user;
        onMessage = cb;
        isServerMode = true;

        mainSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (mainSock == INVALID_SOCKET) return false;

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = INADDR_ANY;
        addr.sin_port = htons(port);

        if (bind(mainSock, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR) return false;
        if (listen(mainSock, SOMAXCONN) == SOCKET_ERROR) return false;

        running = true;
        HANDLE hThread = CreateThread(nullptr, 0, AcceptThread, this, 0, nullptr);
        if (hThread) CloseHandle(hThread);
        return true;
    }

    bool startClient(const std::string& ip, int port, const std::string& user, MessageCallback cb) {
        stop();
        username = user;
        onMessage = cb;
        isServerMode = false;

        mainSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (mainSock == INVALID_SOCKET) return false;

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        inet_pton(AF_INET, ip.c_str(), &addr.sin_addr);

        if (connect(mainSock, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR) return false;

        running = true;
        HANDLE hThread = CreateThread(nullptr, 0, ClientReceiveThread, this, 0, nullptr);
        if (hThread) CloseHandle(hThread);
        return true;
    }

    void sendMessage(const std::string& text) {
        if (!running || text.empty()) return;
        std::string payload = username + "|" + text;
        if (isServerMode) {
            broadcastRaw(payload, INVALID_SOCKET);
        } else {
            send(mainSock, payload.c_str(), (int)payload.size(), 0);
        }
    }

    void stop() {
        running = false;
        if (mainSock != INVALID_SOCKET) {
            closesocket(mainSock);
            mainSock = INVALID_SOCKET;
        }
        EnterCriticalSection(&clientsLock);
        for (SOCKET s : clients) closesocket(s);
        clients.clear();
        LeaveCriticalSection(&clientsLock);
    }
};