#include <cstdio>

#include "common/protocol.h"

int main() {
    std::printf("leech: protocol v%u, port %u\n", proto::kVersion, proto::kDefaultPort);
}
