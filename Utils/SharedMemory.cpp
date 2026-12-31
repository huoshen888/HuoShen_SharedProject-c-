#include "SharedMemory.h"
#include <algorithm>
#include <cstring>

namespace {
    // Keep mapping handles created by Write alive for the process lifetime so that
    // other processes can still open the named section (e.g. heartbeat UpdateTick).
    // A plain zero-initialized array is used (no C++ global constructors, no locks)
    // so this also works when compiled into manually mapped DLLs.
    struct CachedWriteMapping {
        char name[64];
        HANDLE hMapping;
        void* view;
        DWORD capacity;
    };

    constexpr int kMaxCachedMappings = 16;
    CachedWriteMapping g_writeMappings[kMaxCachedMappings] = {};

    CachedWriteMapping* GetOrCreateWriteMapping(const std::string& name, DWORD requiredSize) {
        if (name.size() >= sizeof(g_writeMappings[0].name)) return nullptr;

        CachedWriteMapping* slot = nullptr;
        for (int i = 0; i < kMaxCachedMappings; ++i) {
            CachedWriteMapping& m = g_writeMappings[i];
            if (m.hMapping == nullptr) {
                if (!slot) slot = &m;
                continue;
            }
            if (std::strcmp(m.name, name.c_str()) == 0) {
                if (m.capacity >= requiredSize) return &m;
                if (m.view) UnmapViewOfFile(m.view);
                CloseHandle(m.hMapping);
                m.hMapping = nullptr;
                m.view = nullptr;
                m.capacity = 0;
                slot = &m;
                break;
            }
        }
        if (!slot) return nullptr;

        DWORD capacity = requiredSize < 4096 ? 4096 : requiredSize;
        HANDLE hMapping = CreateFileMappingA(
            INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, capacity, name.c_str());
        if (!hMapping) return nullptr;

        void* view = MapViewOfFile(hMapping, FILE_MAP_ALL_ACCESS, 0, 0, 0);
        if (!view) {
            CloseHandle(hMapping);
            return nullptr;
        }

        std::memcpy(slot->name, name.c_str(), name.size() + 1);
        slot->hMapping = hMapping;
        slot->view = view;
        slot->capacity = capacity;
        return slot;
    }
}

bool SharedMemory::Write(const std::string& name, const std::vector<uint8_t>& data) {
    if (data.size() > 0xFFFFFFFFull - sizeof(DWORD)) return false;

    DWORD requiredSize = static_cast<DWORD>(data.size() + sizeof(DWORD));
    CachedWriteMapping* mapping = GetOrCreateWriteMapping(name, requiredSize);
    if (!mapping) return false;

    DWORD dataSize = static_cast<DWORD>(data.size());
    memcpy(mapping->view, &dataSize, sizeof(DWORD));
    if (dataSize != 0)
        memcpy(static_cast<uint8_t*>(mapping->view) + sizeof(DWORD), data.data(), dataSize);
    return true;
}

std::vector<uint8_t> SharedMemory::Read(const std::string& name) {
    HANDLE hMapping = nullptr;
    void* view = nullptr;

    try {
        hMapping = CreateOrOpenMapping(name, 0, false);
        if (!hMapping) return {};

        view = MapView(hMapping, FILE_MAP_READ);
        if (!view) {
            Cleanup(hMapping, view);
            return {};
        }

        DWORD dataSize = 0;
        memcpy(&dataSize, view, sizeof(DWORD));

        MEMORY_BASIC_INFORMATION mbi = {};
        if (dataSize == 0 || VirtualQuery(view, &mbi, sizeof(mbi)) == 0 ||
            dataSize > mbi.RegionSize - sizeof(DWORD)) {
            Cleanup(hMapping, view);
            return {};
        }

        std::vector<uint8_t> result(dataSize);
        memcpy(result.data(), static_cast<uint8_t*>(view) + sizeof(DWORD), dataSize);

        Cleanup(hMapping, view);
        return result;

    }
    catch (...) {
        Cleanup(hMapping, view);
        return {};
    }
}

bool SharedMemory::WriteString(const std::string& name, const std::string& str) {
    std::vector<uint8_t> data(str.begin(), str.end());
    return Write(name, data);
}

std::string SharedMemory::ReadString(const std::string& name, const std::string& defaultValue) {
    auto data = Read(name);
    if (data.empty()) return defaultValue;

    return std::string(data.begin(), data.end());
}

bool SharedMemory::Exists(const std::string& name) {
    HANDLE hMapping = OpenFileMappingA(FILE_MAP_READ, FALSE, name.c_str());
    if (hMapping) {
        CloseHandle(hMapping);
        return true;
    }
    return false;
}

size_t SharedMemory::GetSize(const std::string& name) {
    HANDLE hMapping = OpenFileMappingA(FILE_MAP_READ, FALSE, name.c_str());
    if (!hMapping) return 0;

    void* view = MapViewOfFile(hMapping, FILE_MAP_READ, 0, 0, 0);
    if (!view) {
        CloseHandle(hMapping);
        return 0;
    }

    DWORD dataSize = 0;
    memcpy(&dataSize, view, sizeof(DWORD));

    UnmapViewOfFile(view);
    CloseHandle(hMapping);

    return dataSize;
}

HANDLE SharedMemory::CreateOrOpenMapping(const std::string& name, DWORD size, bool create) {
    if (create) {
        return CreateFileMappingA(
            INVALID_HANDLE_VALUE,
            nullptr,
            PAGE_READWRITE,
            0,
            size,
            name.c_str()
        );
    }
    else {
        return OpenFileMappingA(
            FILE_MAP_READ,
            FALSE,
            name.c_str()
        );
    }
}

void* SharedMemory::MapView(HANDLE hMapping, DWORD access) {
    return MapViewOfFile(hMapping, access, 0, 0, 0);
}

void SharedMemory::Cleanup(HANDLE hMapping, void* view) {
    if (view) UnmapViewOfFile(view);
    if (hMapping) CloseHandle(hMapping);
}
