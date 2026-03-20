#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

enum class AccessType {
    Read,
    Write,
};

enum class ReplacementPolicy {
    LRU,
    FIFO,
    Random,
};

enum class WriteHitPolicy {
    WriteBack,
    WriteThrough,
};

enum class WriteMissPolicy {
    WriteAllocate,
    NoWriteAllocate,
};

struct Access {
    AccessType type = AccessType::Read;
    std::uint64_t address = 0;
};

struct CacheConfig {
    std::size_t cacheSizeBytes = 16 * 1024;
    std::size_t blockSizeBytes = 64;
    std::size_t associativity = 1;
    ReplacementPolicy replacementPolicy = ReplacementPolicy::LRU;
    WriteHitPolicy writeHitPolicy = WriteHitPolicy::WriteBack;
    WriteMissPolicy writeMissPolicy = WriteMissPolicy::WriteAllocate;
    std::uint32_t randomSeed = 42;
};

struct CacheStats {
    std::uint64_t accesses = 0;
    std::uint64_t reads = 0;
    std::uint64_t writes = 0;

    std::uint64_t hits = 0;
    std::uint64_t misses = 0;
    std::uint64_t readHits = 0;
    std::uint64_t readMisses = 0;
    std::uint64_t writeHits = 0;
    std::uint64_t writeMisses = 0;

    std::uint64_t memoryReads = 0;
    std::uint64_t memoryWrites = 0;
    std::uint64_t writeBacks = 0;
};

struct CacheLine {
    bool valid = false;
    bool dirty = false;
    std::uint64_t tag = 0;
    std::uint64_t lastUsedTick = 0;
    std::uint64_t insertedTick = 0;
};

bool isPowerOfTwo(std::size_t value) {
    return value > 0 && ((value & (value - 1)) == 0);
}

std::string trim(const std::string& input) {
    std::size_t first = 0;
    while (first < input.size() && std::isspace(static_cast<unsigned char>(input[first])) != 0) {
        ++first;
    }
    std::size_t last = input.size();
    while (last > first && std::isspace(static_cast<unsigned char>(input[last - 1])) != 0) {
        --last;
    }
    return input.substr(first, last - first);
}

std::string toLower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

std::uint64_t parseAddress(const std::string& raw) {
    std::string s = raw;
    if (!s.empty() && s.back() == ',') {
        s.pop_back();
    }
    std::size_t idx = 0;
    const std::uint64_t address = std::stoull(s, &idx, 0);
    if (idx != s.size()) {
        throw std::runtime_error("Invalid address token: " + raw);
    }
    return address;
}

ReplacementPolicy parseReplacementPolicy(const std::string& raw) {
    const std::string value = toLower(raw);
    if (value == "lru") {
        return ReplacementPolicy::LRU;
    }
    if (value == "fifo") {
        return ReplacementPolicy::FIFO;
    }
    if (value == "random") {
        return ReplacementPolicy::Random;
    }
    throw std::runtime_error("Invalid replacement policy: " + raw);
}

WriteHitPolicy parseWriteHitPolicy(const std::string& raw) {
    const std::string value = toLower(raw);
    if (value == "wb" || value == "writeback" || value == "write-back") {
        return WriteHitPolicy::WriteBack;
    }
    if (value == "wt" || value == "writethrough" || value == "write-through") {
        return WriteHitPolicy::WriteThrough;
    }
    throw std::runtime_error("Invalid write-hit policy: " + raw);
}

WriteMissPolicy parseWriteMissPolicy(const std::string& raw) {
    const std::string value = toLower(raw);
    if (value == "wa" || value == "writeallocate" || value == "write-allocate") {
        return WriteMissPolicy::WriteAllocate;
    }
    if (value == "nwa" || value == "nowriteallocate" || value == "no-write-allocate") {
        return WriteMissPolicy::NoWriteAllocate;
    }
    throw std::runtime_error("Invalid write-miss policy: " + raw);
}

std::string toString(ReplacementPolicy value) {
    switch (value) {
    case ReplacementPolicy::LRU:
        return "LRU";
    case ReplacementPolicy::FIFO:
        return "FIFO";
    case ReplacementPolicy::Random:
        return "Random";
    }
    return "Unknown";
}

std::string toString(WriteHitPolicy value) {
    switch (value) {
    case WriteHitPolicy::WriteBack:
        return "Write-Back";
    case WriteHitPolicy::WriteThrough:
        return "Write-Through";
    }
    return "Unknown";
}

std::string toString(WriteMissPolicy value) {
    switch (value) {
    case WriteMissPolicy::WriteAllocate:
        return "Write-Allocate";
    case WriteMissPolicy::NoWriteAllocate:
        return "No-Write-Allocate";
    }
    return "Unknown";
}

class CacheSimulator {
public:
    explicit CacheSimulator(CacheConfig config)
        : config_(config),
          setCount_(config.cacheSizeBytes / (config.blockSizeBytes * config.associativity)),
          sets_(setCount_, std::vector<CacheLine>(config.associativity)),
          rng_(config.randomSeed) {
        validateConfig();
    }

    void processAccess(const Access& access) {
        ++stats_.accesses;
        ++tick_;

        if (access.type == AccessType::Read) {
            ++stats_.reads;
        } else {
            ++stats_.writes;
        }

        const std::uint64_t blockAddress = access.address / config_.blockSizeBytes;
        const std::size_t setIndex = static_cast<std::size_t>(blockAddress % setCount_);
        const std::uint64_t tag = blockAddress / setCount_;

        auto& set = sets_[setIndex];
        const std::size_t hitIndex = findTagInSet(set, tag);
        const bool hit = (hitIndex != npos_);

        if (hit) {
            handleHit(set[hitIndex], access);
            return;
        }

        handleMiss(set, tag, access);
    }

    const CacheStats& stats() const {
        return stats_;
    }

    std::size_t setCount() const {
        return setCount_;
    }

private:
    void validateConfig() const {
        if (config_.cacheSizeBytes == 0 || config_.blockSizeBytes == 0 || config_.associativity == 0) {
            throw std::runtime_error("cache-size, block-size, assoc must all be > 0");
        }
        if ((config_.cacheSizeBytes % config_.blockSizeBytes) != 0) {
            throw std::runtime_error("cache-size must be divisible by block-size");
        }
        if ((config_.cacheSizeBytes % (config_.blockSizeBytes * config_.associativity)) != 0) {
            throw std::runtime_error("cache-size must be divisible by (block-size * assoc)");
        }
        if (!isPowerOfTwo(config_.blockSizeBytes)) {
            throw std::runtime_error("block-size should be power of 2 for classic address split");
        }
        if (!isPowerOfTwo(setCount_)) {
            throw std::runtime_error("number of sets should be power of 2 for classic address split");
        }
    }

    std::size_t findTagInSet(const std::vector<CacheLine>& set, std::uint64_t tag) const {
        for (std::size_t i = 0; i < set.size(); ++i) {
            if (set[i].valid && set[i].tag == tag) {
                return i;
            }
        }
        return npos_;
    }

    std::size_t selectVictimIndex(const std::vector<CacheLine>& set) {
        for (std::size_t i = 0; i < set.size(); ++i) {
            if (!set[i].valid) {
                return i;
            }
        }

        if (config_.replacementPolicy == ReplacementPolicy::Random) {
            std::uniform_int_distribution<std::size_t> dist(0, set.size() - 1);
            return dist(rng_);
        }

        std::size_t victim = 0;
        std::uint64_t bestTick = (config_.replacementPolicy == ReplacementPolicy::LRU)
                                     ? std::numeric_limits<std::uint64_t>::max()
                                     : std::numeric_limits<std::uint64_t>::max();
        for (std::size_t i = 0; i < set.size(); ++i) {
            const std::uint64_t value = (config_.replacementPolicy == ReplacementPolicy::LRU)
                                            ? set[i].lastUsedTick
                                            : set[i].insertedTick;
            if (value < bestTick) {
                bestTick = value;
                victim = i;
            }
        }
        return victim;
    }

    void writeBackIfNeeded(const CacheLine& victim) {
        if (victim.valid && victim.dirty && config_.writeHitPolicy == WriteHitPolicy::WriteBack) {
            ++stats_.memoryWrites;
            ++stats_.writeBacks;
        }
    }

    void handleHit(CacheLine& line, const Access& access) {
        ++stats_.hits;
        line.lastUsedTick = tick_;

        if (access.type == AccessType::Read) {
            ++stats_.readHits;
            return;
        }

        ++stats_.writeHits;
        if (config_.writeHitPolicy == WriteHitPolicy::WriteBack) {
            line.dirty = true;
        } else {
            ++stats_.memoryWrites;
            line.dirty = false;
        }
    }

    void installLine(std::vector<CacheLine>& set, std::uint64_t tag, bool dirtyAfterInstall) {
        const std::size_t victimIndex = selectVictimIndex(set);
        writeBackIfNeeded(set[victimIndex]);

        set[victimIndex].valid = true;
        set[victimIndex].dirty = dirtyAfterInstall;
        set[victimIndex].tag = tag;
        set[victimIndex].lastUsedTick = tick_;
        set[victimIndex].insertedTick = tick_;
    }

    void handleMiss(std::vector<CacheLine>& set, std::uint64_t tag, const Access& access) {
        ++stats_.misses;

        if (access.type == AccessType::Read) {
            ++stats_.readMisses;
            ++stats_.memoryReads;
            installLine(set, tag, false);
            return;
        }

        ++stats_.writeMisses;

        if (config_.writeMissPolicy == WriteMissPolicy::NoWriteAllocate) {
            ++stats_.memoryWrites;
            return;
        }

        ++stats_.memoryReads;
        const bool dirty = (config_.writeHitPolicy == WriteHitPolicy::WriteBack);
        installLine(set, tag, dirty);
        if (config_.writeHitPolicy == WriteHitPolicy::WriteThrough) {
            ++stats_.memoryWrites;
        }
    }

    CacheConfig config_;
    std::size_t setCount_;
    std::vector<std::vector<CacheLine>> sets_;
    CacheStats stats_;
    std::uint64_t tick_ = 0;
    std::mt19937 rng_;

    static constexpr std::size_t npos_ = static_cast<std::size_t>(-1);
};

void printUsage(const char* programName) {
    std::cout << "Usage: " << programName << " [options]\n\n"
              << "Options:\n"
              << "  --cache-size <bytes>       Total cache size in bytes (default: 16384)\n"
              << "  --block-size <bytes>       Cache block size in bytes (default: 64)\n"
              << "  --assoc <n>                Associativity (1 = direct-mapped, default: 1)\n"
              << "  --replacement <policy>     lru | fifo | random (default: lru)\n"
              << "  --write-hit <policy>       wb | wt (default: wb)\n"
              << "  --write-miss <policy>      wa | nwa (default: wa)\n"
              << "  --trace <file>             Trace file path, each line: R|W <address>\n"
              << "  --max-access <n>           Stop after first n accesses from trace\n"
              << "  --seed <n>                 Seed for random replacement (default: 42)\n"
              << "  --help                     Show this message\n\n"
              << "If --trace is omitted, a built-in demo trace is used.\n";
}

std::vector<Access> builtInTrace() {
    return {
        {AccessType::Read, 0x0000},
        {AccessType::Read, 0x0040},
        {AccessType::Read, 0x0080},
        {AccessType::Write, 0x0000},
        {AccessType::Read, 0x1000},
        {AccessType::Write, 0x1040},
        {AccessType::Read, 0x0000},
        {AccessType::Write, 0x2040},
        {AccessType::Read, 0x0040},
        {AccessType::Write, 0x3040},
        {AccessType::Read, 0x4040},
        {AccessType::Read, 0x0000},
        {AccessType::Write, 0x0000},
        {AccessType::Read, 0x1040},
        {AccessType::Read, 0x0040},
        {AccessType::Write, 0x0080},
    };
}

std::vector<Access> loadTraceFromFile(const std::string& path, std::size_t maxAccesses) {
    std::ifstream input(path);
    if (!input) {
        throw std::runtime_error("Failed to open trace file: " + path);
    }

    std::vector<Access> accesses;
    std::string line;
    std::size_t lineNo = 0;
    while (std::getline(input, line)) {
        ++lineNo;
        const std::string clean = trim(line);
        if (clean.empty() || clean[0] == '#') {
            continue;
        }

        std::istringstream iss(clean);
        std::string opToken;
        std::string addrToken;
        if (!(iss >> opToken >> addrToken)) {
            throw std::runtime_error("Trace parse error at line " + std::to_string(lineNo) + ": " + clean);
        }

        const std::string opLower = toLower(opToken);
        Access access;
        if (opLower == "r" || opLower == "read" || opLower == "l" || opLower == "load") {
            access.type = AccessType::Read;
        } else if (opLower == "w" || opLower == "write" || opLower == "s" || opLower == "store") {
            access.type = AccessType::Write;
        } else {
            throw std::runtime_error("Unknown op at line " + std::to_string(lineNo) + ": " + opToken);
        }

        access.address = parseAddress(addrToken);
        accesses.push_back(access);

        if (maxAccesses != 0 && accesses.size() >= maxAccesses) {
            break;
        }
    }
    return accesses;
}

double safeRatio(std::uint64_t numerator, std::uint64_t denominator) {
    if (denominator == 0) {
        return 0.0;
    }
    return static_cast<double>(numerator) / static_cast<double>(denominator);
}

void printSummary(const CacheConfig& cfg, const CacheStats& stats, std::size_t setCount, std::size_t traceSize, bool useBuiltIn) {
    std::cout << "=== Cache Simulator Summary ===\n";
    std::cout << "Trace source      : " << (useBuiltIn ? "Built-in demo trace" : "External trace file") << "\n";
    std::cout << "Trace accesses    : " << traceSize << "\n";
    std::cout << "Cache size (B)    : " << cfg.cacheSizeBytes << "\n";
    std::cout << "Block size (B)    : " << cfg.blockSizeBytes << "\n";
    std::cout << "Associativity     : " << cfg.associativity << "\n";
    std::cout << "Set count         : " << setCount << "\n";
    std::cout << "Replacement       : " << toString(cfg.replacementPolicy) << "\n";
    std::cout << "Write-hit policy  : " << toString(cfg.writeHitPolicy) << "\n";
    std::cout << "Write-miss policy : " << toString(cfg.writeMissPolicy) << "\n";
    std::cout << "\n";

    std::cout << "Accesses          : " << stats.accesses << " (R=" << stats.reads << ", W=" << stats.writes << ")\n";
    std::cout << "Hits              : " << stats.hits << " (ReadHit=" << stats.readHits << ", WriteHit=" << stats.writeHits << ")\n";
    std::cout << "Misses            : " << stats.misses << " (ReadMiss=" << stats.readMisses << ", WriteMiss=" << stats.writeMisses
              << ")\n";
    std::cout << "Memory reads      : " << stats.memoryReads << "\n";
    std::cout << "Memory writes     : " << stats.memoryWrites << " (WriteBack=" << stats.writeBacks << ")\n";

    std::cout << std::fixed << std::setprecision(2);
    std::cout << "Hit rate          : " << (safeRatio(stats.hits, stats.accesses) * 100.0) << "%\n";
    std::cout << "Miss rate         : " << (safeRatio(stats.misses, stats.accesses) * 100.0) << "%\n";
    std::cout << "Read hit rate     : " << (safeRatio(stats.readHits, stats.reads) * 100.0) << "%\n";
    std::cout << "Write hit rate    : " << (safeRatio(stats.writeHits, stats.writes) * 100.0) << "%\n";
}

} // namespace

int main(int argc, char** argv) {
    try {
        CacheConfig config;
        std::string tracePath;
        std::size_t maxAccesses = 0;

        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            auto requireValue = [&](const std::string& name) -> std::string {
                if (i + 1 >= argc) {
                    throw std::runtime_error("Option requires value: " + name);
                }
                return argv[++i];
            };

            if (arg == "--help" || arg == "-h") {
                printUsage(argv[0]);
                return 0;
            }
            if (arg == "--cache-size") {
                config.cacheSizeBytes = static_cast<std::size_t>(std::stoull(requireValue(arg), nullptr, 0));
                continue;
            }
            if (arg == "--block-size") {
                config.blockSizeBytes = static_cast<std::size_t>(std::stoull(requireValue(arg), nullptr, 0));
                continue;
            }
            if (arg == "--assoc") {
                config.associativity = static_cast<std::size_t>(std::stoull(requireValue(arg), nullptr, 0));
                continue;
            }
            if (arg == "--replacement") {
                config.replacementPolicy = parseReplacementPolicy(requireValue(arg));
                continue;
            }
            if (arg == "--write-hit") {
                config.writeHitPolicy = parseWriteHitPolicy(requireValue(arg));
                continue;
            }
            if (arg == "--write-miss") {
                config.writeMissPolicy = parseWriteMissPolicy(requireValue(arg));
                continue;
            }
            if (arg == "--trace") {
                tracePath = requireValue(arg);
                continue;
            }
            if (arg == "--max-access") {
                maxAccesses = static_cast<std::size_t>(std::stoull(requireValue(arg), nullptr, 0));
                continue;
            }
            if (arg == "--seed") {
                config.randomSeed = static_cast<std::uint32_t>(std::stoul(requireValue(arg), nullptr, 0));
                continue;
            }

            throw std::runtime_error("Unknown option: " + arg);
        }

        const bool useBuiltIn = tracePath.empty();
        std::vector<Access> accesses = useBuiltIn ? builtInTrace() : loadTraceFromFile(tracePath, maxAccesses);
        if (accesses.empty()) {
            throw std::runtime_error("Trace is empty. Please provide at least one access.");
        }

        CacheSimulator simulator(config);
        for (const auto& access : accesses) {
            simulator.processAccess(access);
        }

        printSummary(config, simulator.stats(), simulator.setCount(), accesses.size(), useBuiltIn);
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "[error] " << ex.what() << "\n\n";
        printUsage(argv[0]);
        return 1;
    }
}
