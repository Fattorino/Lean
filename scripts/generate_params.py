#!/usr/bin/env python3
import sys
import argparse
import tomllib
import os
from jinja2 import Environment, FileSystemLoader

def infer_cpp_type(value):
    if isinstance(value, bool): return "bool"
    elif isinstance(value, float): return "double"
    elif isinstance(value, int): return "int"
    elif isinstance(value, str): return "std::string"
    elif isinstance(value, list):
        if len(value) == 0:
            raise ValueError("Empty lists are not supported because type cannot be inferred.")
        element_type = infer_cpp_type(value[0])
        return f"std::array<{element_type}, {len(value)}>"
    else:
        raise ValueError(f"Unsupported type: {type(value)}")

def build_metadata_tree(toml_dict):
    tree = {}
    for key, value in toml_dict.items():
        if isinstance(value, dict):
            tree[key] = {
                "is_struct": True,
                "fields": build_metadata_tree(value)
            }
        else:
            tree[key] = {
                "is_struct": False,
                "type": infer_cpp_type(value),
                "default": str(value).lower() if isinstance(value, bool) else f'"{value}"' if isinstance(value, str) else str(value)
            }
            if isinstance(value, list):
                elements = ", ".join(str(x).lower() if isinstance(x, bool) else f'"{x}"' if isinstance(x, str) else str(x) for x in value)
                tree[key]["default"] = f"{{{elements}}}"
    return tree

def camelcase(s):
    return s.replace("_", " ").title().replace(" ", "")

def unwrap_toml_redundancy(data_dict, path_history=None):
    if path_history is None:
        path_history = []
        
    keys = list(data_dict.keys())
    if len(keys) == 1 and isinstance(data_dict[keys[0]], dict):
        path_history.append(keys[0])
        return unwrap_toml_redundancy(data_dict[keys[0]], path_history)
        
    return data_dict, path_history

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--pkg", required=True)
    parser.add_argument("--template-dir", required=True)
    args = parser.parse_args()

    with open(args.input, "rb") as f:
        toml_dict = tomllib.load(f)

    core_payload, toml_path_keys = unwrap_toml_redundancy(toml_dict)
    metadata = build_metadata_tree(core_payload)
    
    basename = os.path.splitext(os.path.basename(args.input))[0]
    struct_name = camelcase(basename)

    env = Environment(loader=FileSystemLoader(args.template_dir))
    env.filters['camelcase'] = camelcase
    template = env.get_template("params.hpp.j2")

    rendered = template.render(
        pkg_name=args.pkg,
        basename=basename,
        struct_name=struct_name,
        tree=metadata,
        toml_path_keys=toml_path_keys
    )

    os.makedirs(os.path.dirname(args.output), exist_ok=True)
    with open(args.output, "w") as f:
        f.write(rendered)

if __name__ == "__main__":
    main()
