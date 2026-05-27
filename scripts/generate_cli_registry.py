#!/usr/bin/env python3
import sys
import os
import re

def main():
    if len(sys.argv) < 3:
        print("Usage: generate_cli_registry.py <output_dir> <header1.hpp> ...")
        sys.exit(1)
        
    output_dir = sys.argv[1]
    headers = sys.argv[2:]
    
    os.makedirs(output_dir, exist_ok=True)
    
    hpp_path = os.path.join(output_dir, "lean_cli_registry.hpp")
    with open(hpp_path, "w") as f:
        f.write("#pragma once\n")
        f.write("#include <string>\n")
        f.write("namespace lean_cli {\n")
        f.write("    bool print_payload_as_json(const std::string& type_name, void* payload);\n")
        f.write("    size_t get_payload_size(const std::string& type_name);\n")
        f.write("}\n")
        
    cpp_path = os.path.join(output_dir, "lean_cli_registry.cpp")
    with open(cpp_path, "w") as f:
        f.write("#include \"lean_cli_registry.hpp\"\n")
        f.write("#include <iostream>\n")
        
        types = []
        for header in headers:
            with open(header, "r") as hf:
                content = hf.read()
                match = re.search(r'TYPE_NAME\s*=\s*"([^"]+)"', content)
                if match:
                    type_name = match.group(1)
                    f.write(f'#include "{os.path.abspath(header)}"\n')
                    cpp_type = type_name
                    types.append((type_name, cpp_type))
                    
        f.write("namespace lean_cli {\n")
        
        f.write("    bool print_payload_as_json(const std::string& type_name, void* payload) {\n")
        for type_name, cpp_type in types:
            f.write(f'        if (type_name == "{type_name}") {{\n')
            f.write(f'            auto* msg = static_cast<{cpp_type}*>(payload);\n')
            f.write(f'            std::cout << msg->to_string() << std::endl;\n')
            f.write(f'            return true;\n')
            f.write(f'        }}\n')
        f.write("        return false;\n")
        f.write("    }\n\n")

        f.write("    size_t get_payload_size(const std::string& type_name) {\n")
        for type_name, cpp_type in types:
            f.write(f'        if (type_name == "{type_name}") return sizeof({cpp_type});\n')
        f.write("        return 0;\n")
        f.write("    }\n")
        
        f.write("}\n")

if __name__ == "__main__":
    main()
