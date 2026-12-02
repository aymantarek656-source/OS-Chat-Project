#pragma once
#include <windows.h>
#include <string>
#include <cstring>
#include "common.h"

struct ShmSlot {
    char sender[64];
    char text[512];
    char timestamp[16];
};

struct SharedChatBlock {
    LONG writeIndex;
    ShmSlot slots[32];
};

class SharedMemoryChatEngine {
private:
    HANDLE hMapFile = nullptr;
    HANDLE hMutexSem = nullptr;
    HANDLE hNotifySem = nullptr;
    SharedChatBlock* pBuf = nullptr;
    bool running = false;
    LONG localReadIndex = 0;
    std::string username;
    MessageCallback onMessage;

    static DWORD WINAPI ReaderThread(LPVOID param) {
        auto* self = static_cast<SharedMemoryChatEngine*>(param);
        while (self->running) {
            DWORD waitRes = WaitForSingleObject(self->hNotifySem, 200);
            if (!self->running) break;

            if (waitRes == WAIT_OBJECT_0 || self->localReadIndex < self->pBuf->writeIndex) {
                WaitForSingleObject(self->hMutexSem, INFINITE);
                while (self->localReadIndex < self->pBuf->writeIndex) {
                    LONG idx = self->localReadIndex % 32;
                    ChatMessage msg;
                    msg.sender = self->pBuf->slots[idx].sender;
                    msg.text = self->pBuf->slots[idx].text;
                    msg.timestamp = self->pBuf->slots[idx].timestamp;
                    self->localReadIndex++;

                    if (msg.sender != self->username && self->onMessage) {
                        self->onMessage(msg);
                    }
                }
                ReleaseSemaphore(self->hMutexSem, 1, nullptr);
            }
        }
        return 0;
    }

public:
    ~SharedMemoryChatEngine() {
        stop();
    }

    bool start(const std::string& user, MessageCallback cb) {
        stop();
        username = user;
        onMessage = cb;

        hMapFile = CreateFileMappingA(
            INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
            sizeof(SharedChatBlock), "Local\\OS_Chat_SharedMem_2026"
        );
        if (!hMapFile) return false;

        bool isCreator = (GetLastError() != ERROR_ALREADY_EXISTS);

        pBuf = static_cast<SharedChatBlock*>(
            MapViewOfFile(hMapFile, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(SharedChatBlock))
        );
        if (!pBuf) return false;

        hMutexSem = CreateSemaphoreA(nullptr, 1, 1, "Local\\OS_Chat_MutexSem_2026");
        hNotifySem = CreateSemaphoreA(nullptr, 0, 1000, "Local\\OS_Chat_NotifySem_2026");

        if (!hMutexSem || !hNotifySem) return false;

        WaitForSingleObject(hMutexSem, INFINITE);
        if (isCreator) {
            ZeroMemory(pBuf, sizeof(SharedChatBlock));
        }
        localReadIndex = pBuf->writeIndex;
        ReleaseSemaphore(hMutexSem, 1, nullptr);

        running = true;
        HANDLE hThread = CreateThread(nullptr, 0, ReaderThread, this, 0, nullptr);
        if (hThread) CloseHandle(hThread);
        return true;
    }

    void sendMessage(const std::string& text) {
        if (!running || !pBuf || text.empty()) return;

        WaitForSingleObject(hMutexSem, INFINITE);
        LONG idx = pBuf->writeIndex % 32;
        strncpy_s(pBuf->slots[idx].sender, username.c_str(), _TRUNCATE);
        strncpy_s(pBuf->slots[idx].text, text.c_str(), _TRUNCATE);
        strncpy_s(pBuf->slots[idx].timestamp, getCurrentTimeStr().c_str(), _TRUNCATE);
        pBuf->writeIndex++;
        ReleaseSemaphore(hMutexSem, 1, nullptr);

        ReleaseSemaphore(hNotifySem, 1, nullptr);
    }

    void stop() {
        running = false;
        if (pBuf) { UnmapViewOfFile(pBuf); pBuf = nullptr; }
        if (hMapFile) { CloseHandle(hMapFile); hMapFile = nullptr; }
        if (hMutexSem) { CloseHandle(hMutexSem); hMutexSem = nullptr; }
        if (hNotifySem) { CloseHandle(hNotifySem); hNotifySem = nullptr; }
    }
};