#include "lean/node.hpp"
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdexcept>
#include <iostream>
#include <vector>

namespace lean {

static void merge_tables(toml::table& target, const toml::table& source) {
    for (auto it = source.begin(); it != source.end(); ++it) {
        if (it->second.is_table() && target.contains(it->first) && target[it->first].is_table()) {
            merge_tables(*target[it->first].as_table(), *it->second.as_table());
        } else {
            target.insert_or_assign(it->first, it->second);
        }
    }
}

Node::Node(int argc, char** argv, const std::string& node_name)
    : node_name_(node_name) {
    
    // Parse arguments
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-p" && i + 1 < argc) {
            std::string filepath = argv[++i];
            try {
                toml::table tbl = toml::parse_file(filepath);
                merge_tables(config_tree_, tbl);
            } catch (const toml::parse_error& err) {
                std::cerr << "Failed to parse TOML file: " << filepath << "\n" << err << "\n";
            }
        } else if (arg == "--set" && i + 1 < argc) {
            std::string expression = argv[++i];
            try {
                toml::table tbl = toml::parse(expression);
                merge_tables(config_tree_, tbl);
            } catch (const toml::parse_error& err) {
                std::cerr << "Failed to parse --set expression: " << expression << "\n" << err << "\n";
            }
        }
    }

    std::string clean_name = node_name;
    if (clean_name.front() == '/') clean_name = clean_name.substr(1);
    
    std::string shm_name = "/lean_sys_node_" + clean_name;
    
    manifest_fd_ = shm_open(shm_name.c_str(), O_CREAT | O_RDWR | O_TRUNC, 0666);
    if (manifest_fd_ == -1) {
        std::cerr << "Warning: Failed to create manifest for node " << node_name << "\n";
        return;
    }

    if (ftruncate(manifest_fd_, sizeof(NodeManifest)) == -1) {
        close(manifest_fd_);
        manifest_fd_ = -1;
        std::cerr << "Warning: Failed to ftruncate manifest for node " << node_name << "\n";
        return;
    }

    void* ptr = mmap(NULL, sizeof(NodeManifest), PROT_READ | PROT_WRITE, MAP_SHARED, manifest_fd_, 0);
    if (ptr == MAP_FAILED) {
        close(manifest_fd_);
        manifest_fd_ = -1;
        std::cerr << "Warning: Failed to map manifest for node " << node_name << "\n";
        return;
    }

    manifest_ = static_cast<NodeManifest*>(ptr);
    
    // Initialize the memory completely to zero first to avoid junk
    std::memset(manifest_, 0, sizeof(NodeManifest));
    
    manifest_->os_process_id = getpid();
    std::strncpy(manifest_->node_name, clean_name.c_str(), MAX_TOPIC_LEN - 1);
}

Node::~Node() {
    if (manifest_) {
        munmap(manifest_, sizeof(NodeManifest));
        manifest_ = nullptr;
    }
    
    if (manifest_fd_ != -1) {
        close(manifest_fd_);
        
        std::string clean_name = node_name_;
        if (clean_name.front() == '/') clean_name = clean_name.substr(1);
        std::string shm_name = "/lean_sys_node_" + clean_name;
        
        shm_unlink(shm_name.c_str());
        manifest_fd_ = -1;
    }
}

} // namespace lean
