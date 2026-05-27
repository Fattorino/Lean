# Lean Framework

Lean is a high-performance, zero-copy pub/sub framework designed for local inter-process communication on Linux. Built with a focus on simplicity, speed, and minimal overhead, Lean provides a modern alternative to traditional robotics middleware like ROS2 for purely local deployments.

## The Lean Philosophy

While frameworks like ROS2 offer incredible flexibility for distributed systems over networks (via DDS), this comes at the cost of significant serialization/deserialization overhead, complex discovery mechanisms, and heavy middleware layers. 

**Lean is different.** It is designed strictly for **local, single-machine communication**. By trading network capabilities for raw performance, Lean achieves:
- **Zero-Copy Architecture:** Messages are passed via POSIX shared memory (`/dev/shm`).
- **Lock-Free Synchronization:** Fast read/write access using a SeqLock pattern and Linux `futex` for efficient thread blocking and waking.
- **POD Constraints:** All messages are strictly Plain Old Data (POD), eliminating serialization overhead completely.
- **No Middleware Daemons:** No central master or background discovery daemons are required. Topics are just memory-mapped files.

## Lean vs ROS2

| Feature | Lean | ROS2 |
| :--- | :--- | :--- |
| **Use Case** | Single-machine, ultra-fast IPC | Distributed, multi-machine systems |
| **Transport** | POSIX Shared Memory | DDS (UDP/TCP) |
| **Serialization** | None (Zero-copy POD) | CDR (Protobuf/Fast-RTPS) |
| **Broker/Daemon**| None | DDS Discovery / ROS2 Daemon |
| **Dependencies** | Minimal (C++17, Linux) | Heavy (DDS Vendors, Python/C++ libs) |
| **Message Types**| Generated C++ structs / Python ctypes | Generated C++/Python classes |

## Getting Started

### 1. Install the Framework
Clone the repository and install the framework globally on your system.

```bash
git clone https://github.com/Fattorino/Lean.git
cd Lean
cmake -B build -S .
cmake --build build -j$(nproc)
sudo cmake --install build
```

### 2. Create Your First Workspace
Lean uses a workspace-based structure. Use the `lean` CLI tool to scaffold your first workspace.

```bash
lean create workspace my_workspace
cd my_workspace
```

### 3. Create a Package
Inside your workspace, scaffold a new package. This will automatically generate the directory structure, `CMakeLists.txt`, and a sample node.

```bash
lean create pkg my_pkg
```

### 4. Build the Workspace
Compile the generated package natively using CMake.

```bash
cmake -B build -S .
cmake --build build -j$(nproc)
```

## Introduction to Structure

Lean provides a workspace-based structure similar to `colcon`, but much simpler:
- **Workspaces:** Created with `lean create workspace <name>`.
- **Packages:** Created with `lean create pkg <name>` inside a workspace.
- **Messages:** Defined in a custom format and generated into C++ headers and Python wrappers automatically.
- **Nodes:** The fundamental execution unit, grouping publishers and subscribers.

## Basic Usage Examples

### C++ Node Example

```cpp
#include "lean/node.hpp"
#include "demo_pkg/msg/StringMsg.hpp" // Auto-generated message

int main(int argc, char** argv) {
    lean::Node node(argc, argv, "demo_node");

    // Create a publisher
    auto pub = node.create_publisher<demo_pkg::msg::StringMsg>("my_topic");

    // Publish a message
    demo_pkg::msg::StringMsg msg;
    std::strncpy(msg.data, "Hello from Lean!", sizeof(msg.data));
    pub->publish(msg);

    return 0;
}
```

### Python Node Example

```python
import time
from lean import Node
from demo_pkg.msg import StringMsg # Auto-generated message

def main():
    node = Node("demo_python_node")
    
    def callback(msg):
        print(f"Received: {msg.data.decode('utf-8')}")
        
    sub = node.create_subscriber("my_topic", StringMsg, callback)
    
    # Keep the node running
    node.spin()

if __name__ == "__main__":
    main()
```

### Command Line Interface (CLI)

Lean comes with a powerful, fast CLI to inspect and interact with your system:

```bash
# Scaffold a new workspace
lean create workspace my_ws
cd my_ws

# Scaffold a new package
lean create pkg my_pkg

# Launch a node
lean launch my_pkg my_launch.py

# Publish a message from the terminal
lean topic pub /my_topic my_pkg/StringMsg '{"data": "Hello World!"}'

# Record a bag of topic data
lean bag record /my_topic
```

For more in-depth information, check out the [Full Documentation](docs/documentation.md).
