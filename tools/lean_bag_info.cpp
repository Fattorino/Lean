#include <iostream>
#include <string>
#include <iomanip>
#include <chrono>

#define MCAP_COMPRESSION_NO_LZ4
#define MCAP_COMPRESSION_NO_ZSTD
#define MCAP_IMPLEMENTATION
#include <mcap/reader.hpp>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: lean_bag_info <file.mcap>\n";
        return 1;
    }

    mcap::McapReader reader;
    auto status = reader.open(argv[1]);
    if (!status.ok()) {
        std::cerr << "Failed to open MCAP file: " << status.message << "\n";
        return 1;
    }

    status = reader.readSummary(mcap::ReadSummaryMethod::AllowFallbackScan);
    if (!status.ok()) {
        std::cerr << "Failed to read summary: " << status.message << "\n";
        return 1;
    }

    auto stats = reader.statistics();
    if (!stats) {
        std::cerr << "No statistics found in file.\n";
        return 1;
    }

    std::cout << "\n=============================================\n";
    std::cout << "               LEAN BAG INFO\n";
    std::cout << "=============================================\n\n";

    std::cout << std::left << std::setw(20) << "File:" << argv[1] << "\n";

    double duration_s = 0;
    if (stats->messageCount > 0) {
        duration_s = (stats->messageEndTime - stats->messageStartTime) / 1e9;
    }
    std::cout << std::left << std::setw(20) << "Duration:" << std::fixed << std::setprecision(2) << duration_s << "s\n";
    std::cout << std::left << std::setw(20) << "Messages:" << stats->messageCount << "\n";
    
    std::cout << "\n---------------------------------------------\n";
    std::cout << "Topics:\n";
    
    auto channels = reader.channels();
    for (const auto& [id, channel] : channels) {
        auto schema = reader.schema(channel->schemaId);
        std::string schema_name = schema ? schema->name : "Unknown";
        
        uint64_t count = 0;
        auto it = stats->channelMessageCounts.find(id);
        if (it != stats->channelMessageCounts.end()) count = it->second;

        std::cout << "  " << std::left << std::setw(25) << channel->topic 
                  << std::setw(15) << (std::to_string(count) + " msgs")
                  << "[" << schema_name << "]\n";
    }
    std::cout << "=============================================\n\n";

    return 0;
}
