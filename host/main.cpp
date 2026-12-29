#include <windows.h>

#include <cstdio>

#include <core/Factory.h>

#include "common/protocol.h"

int main() {
    std::printf("host: protocol v%u, port %u\n", proto::kVersion, proto::kDefaultPort);

    HMODULE amf = LoadLibraryW(AMF_DLL_NAME);
    if (!amf) {
        std::fprintf(stderr, "AMF runtime %s not loaded (error %lu); is the AMD driver installed?\n",
                     AMF_DLL_NAMEA, GetLastError());
        return 1;
    }

    auto query_version = reinterpret_cast<AMFQueryVersion_Fn>(
        reinterpret_cast<void*>(GetProcAddress(amf, AMF_QUERY_VERSION_FUNCTION_NAME)));
    amf_uint64 version = 0;
    if (!query_version || query_version(&version) != AMF_OK) {
        std::fprintf(stderr, "AMF runtime version query failed\n");
        return 1;
    }

    std::printf("AMF: runtime %u.%u.%u, headers %u.%u.%u\n",
                static_cast<unsigned>(AMF_GET_MAJOR_VERSION(version)),
                static_cast<unsigned>(AMF_GET_MINOR_VERSION(version)),
                static_cast<unsigned>(AMF_GET_SUBMINOR_VERSION(version)),
                static_cast<unsigned>(AMF_VERSION_MAJOR), static_cast<unsigned>(AMF_VERSION_MINOR),
                static_cast<unsigned>(AMF_VERSION_RELEASE));
}
