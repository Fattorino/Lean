#!/usr/bin/env python3
import sys
import os
import re
from jinja2 import Environment, FileSystemLoader

CPP_TYPE_MAP = {
    'bool': 'bool',
    'int8': 'int8_t',
    'uint8': 'uint8_t',
    'int16': 'int16_t',
    'uint16': 'uint16_t',
    'int32': 'int32_t',
    'uint32': 'uint32_t',
    'int64': 'int64_t',
    'uint64': 'uint64_t',
    'float32': 'float',
    'float64': 'double'
}

CTYPES_MAP = {
    'bool': 'ctypes.c_bool',
    'int8': 'ctypes.c_int8',
    'uint8': 'ctypes.c_uint8',
    'int16': 'ctypes.c_int16',
    'uint16': 'ctypes.c_uint16',
    'int32': 'ctypes.c_int32',
    'uint32': 'ctypes.c_uint32',
    'int64': 'ctypes.c_int64',
    'uint64': 'ctypes.c_uint64',
    'float32': 'ctypes.c_float',
    'float64': 'ctypes.c_double'
}

def parse_msg_file(filepath):
    fields = []
    # Regex to match: type[capacity] name OR type name
    pattern = re.compile(r'^([a-zA-Z0-9_]+)(?:\[(\d+)\])?\s+([a-zA-Z0-9_]+)$')
    
    with open(filepath, 'r') as f:
        for line in f:
            line = line.split('#')[0].strip() # Remove comments and whitespace
            if not line:
                continue
                
            match = pattern.match(line)
            if match:
                msg_type, capacity, name = match.groups()
                
                if msg_type not in CPP_TYPE_MAP:
                    raise ValueError(f"Unknown type: {msg_type} in {filepath}")
                    
                fields.append({
                    'msg_type': msg_type,
                    'name': name,
                    'cpp_type': CPP_TYPE_MAP[msg_type],
                    'ctypes_type': CTYPES_MAP[msg_type],
                    'is_array': bool(capacity),
                    'capacity': int(capacity) if capacity else 0
                })
            else:
                raise SyntaxError(f"Invalid syntax in {filepath}: '{line}'")
                
    ALIGN_MAP = {
        'bool': 1, 'int8_t': 1, 'uint8_t': 1,
        'int16_t': 2, 'uint16_t': 2,
        'int32_t': 4, 'uint32_t': 4, 'float': 4,
        'int64_t': 8, 'uint64_t': 8, 'double': 8
    }

    # Sort fields by alignment descending to eliminate padding
    fields.sort(key=lambda f: max(ALIGN_MAP[f['cpp_type']], 4) if f['is_array'] else ALIGN_MAP[f['cpp_type']], reverse=True)
    
    return fields

def generate_ros2msg(fields):
    lines = []
    for f in fields:
        if f['is_array']:
            lines.append(f"{f['msg_type']}[{f['capacity']}] {f['name']}_data")
            lines.append(f"uint32 {f['name']}_size")
        else:
            lines.append(f"{f['msg_type']} {f['name']}")
    return "\\n".join(lines)

def main():
    if len(sys.argv) < 4:
        print("Usage: generate_msgs.py <msg_file> <template_dir> <output_dir> [--namespace <namespace>]")
        sys.exit(1)

    msg_file = sys.argv[1]
    template_dir = sys.argv[2]
    output_dir = sys.argv[3]
    
    namespace_name = 'lean_pubsub'
    if len(sys.argv) == 6 and sys.argv[4] == '--namespace':
        namespace_name = sys.argv[5]

    struct_name = os.path.splitext(os.path.basename(msg_file))[0]
    fields = parse_msg_file(msg_file)

    env = Environment(loader=FileSystemLoader(template_dir))
    template_cpp = env.get_template('message.hpp.j2')
    template_py = env.get_template('message.py.j2')

    ros2msg_schema = generate_ros2msg(fields)

    output_code_cpp = template_cpp.render(
        namespace_name=namespace_name,
        struct_name=struct_name,
        fields=fields,
        ros2msg_schema=ros2msg_schema
    )
    
    output_code_py = template_py.render(
        namespace_name=namespace_name,
        struct_name=struct_name,
        fields=fields
    )

    os.makedirs(output_dir, exist_ok=True)
    output_path_cpp = os.path.join(output_dir, f"{struct_name}.hpp")
    output_path_py = os.path.join(output_dir, f"{struct_name}.py")
    
    with open(output_path_cpp, 'w') as f:
        f.write(output_code_cpp)
        
    with open(output_path_py, 'w') as f:
        f.write(output_code_py)
    
    # Also touch __init__.py so the generated folder is a python package
    open(os.path.join(output_dir, '__init__.py'), 'a').close()
    open(os.path.join(os.path.dirname(output_dir), '__init__.py'), 'a').close()
    
    print(f"Generated {output_path_cpp} and {output_path_py}")

if __name__ == "__main__":
    main()
