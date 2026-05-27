# Lean Framework Documentation

This document provides a comprehensive guide to the workings of every element of the Lean framework, including the C++ API, Python bindings, and the Command Line Interface (CLI).

---

## 1. Core Concept & Function

The Lean framework is built on the principle of **Zero-Copy Inter-Process Communication (IPC)** for local Linux systems. Instead of passing serialized messages over network sockets like many traditional robotics middleware frameworks, Lean directly maps memory structures to POSIX Shared Memory (`/dev/shm`). 

### How it works:
1. **Shared Memory:** Every topic is represented by a shared memory block in `/dev/shm/`.
2. **Plain Old Data (POD):** All messages in Lean must be POD structures. This means they are essentially raw byte arrays with a strict layout, allowing them to be copied instantly and read by different languages (C++, Python) without serialization.
3. **SeqLock & Futex Synchronization:** Publishers and subscribers do not use traditional heavy mutexes. They use a Sequence Lock mechanism. The sequence counter is odd when a publisher is writing, and even when idle. Subscribers wait efficiently using the Linux `futex` syscall, which puts the thread to sleep in the kernel until the publisher wakes it up, avoiding spin-locking and CPU waste.

---

## 2. Folder Structure

Lean uses a strict, localized folder structure for workspaces to ensure clean build isolation and tooling compatibility.

```text
my_workspace/
├── .lean_workspace        # Marker file for the CLI
├── CMakeLists.txt         # Workspace root CMake configuration
└── src/
    └── my_pkg/
        ├── CMakeLists.txt # Package CMake configuration
        ├── config/        # TOML configuration files for parameters
        ├── launch/        # Python launch scripts
        ├── msg/           # .msg message definition files
        └── nodes/         # C++ and Python node source code
```

---

## 3. CMake Structure

Lean provides specialized CMake macros to simplify building zero-copy packages.

### Workspace Root (`CMakeLists.txt`)
The root `CMakeLists.txt` handles finding the Lean framework, discovering packages in `src/`, and generating the workspace-specific CLI executable (`lean_cli`) which maps topics and schemas.

```cmake
cmake_minimum_required(VERSION 3.16)
project(my_workspace)

# Find the Lean framework
find_package(lean REQUIRED)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED True)

# Note: For strict build order (e.g. package B depends on package A's messages), 
# avoid GLOB and add packages individually in order:
# add_subdirectory(src/core_msgs_pkg)
# add_subdirectory(src/logic_pkg)

# Discover and build all packages (unordered)
file(GLOB PKG_DIRS src/*)
foreach(PKG_DIR ${PKG_DIRS})
    if(IS_DIRECTORY ${PKG_DIR})
        add_subdirectory(${PKG_DIR})
    endif()
endforeach()

# Generate the global CLI tool for this workspace
lean_generate_cli(lean_cli)
```

### Package (`src/my_pkg/CMakeLists.txt`)
Inside a package, you use macros to auto-generate C++ headers and Python bindings for your messages and parameters, and then link them to your nodes.

```cmake
project(my_pkg)

# Generate messages and parameters
lean_generate_messages(${PROJECT_NAME})
lean_generate_parameters(${PROJECT_NAME})

# Build a C++ node
add_executable(my_node nodes/my_node.cpp)
target_link_libraries(my_node PRIVATE 
    lean::core 
    ${PROJECT_NAME}_messages 
    ${PROJECT_NAME}_parameters
)
```

---

## 4. Messages

Because Lean achieves zero-copy by mapping memory directly, all message types must be strictly Plain Old Data (POD). Pointers, dynamic strings, or standard vectors are not allowed.

**Supported Primitives:**
`bool`, `int8`, `uint8`, `int16`, `uint16`, `int32`, `uint32`, `int64`, `uint64`, `float32`, `float64`.

Messages are defined in `.msg` files inside the `msg/` directory.

**Example (`msg/SteeringCmd.msg`):**
```msg
# Primitives
uint64 timestamp_ms
float32 steering_angle_rad
float32 target_velocity_mps

# Bounded Arrays (Syntax: type[MAX_SIZE] name)
float32[10] wheel_slip_ratios
```

When `lean_generate_messages` is run, this file is converted into a C++ `struct` with a `std::array` (or custom `BoundedVector`) and a Python `ctypes.Structure` wrapper. The exact schema is embedded in the generated code for runtime CLI reflection and MCAP bagging.

---

## 5. Parameters

Parameters are managed via TOML files placed in the `config/` directory. 

**Example (`config/mpc_a.toml`):**
```toml
[mpc_control.mpc_a]
horizon = 40
dt = 0.05
q_matrix = [10.0, 10.0, 1.0]
```

When `lean_generate_parameters` is run, Lean parses the TOML files to generate strongly-typed C++ configuration structs, providing type-safe parameter access at runtime without string lookups.

**Usage Example in C++:**
```cpp
#include "demo_pkg/params/mpc_a.hpp"

// Inside your main function or node class
auto params = demo_pkg::params::load_mpc_a(node.config());
std::cout << "MPC Horizon: " << params.horizon << std::endl;
std::cout << "Q Matrix [0]: " << params.q_matrix[0] << std::endl;
```

---

## 6. C++ Framework

The C++ API is the most performant way to use Lean. It provides type-safe publishers and subscribers using templates.

### `lean::Node`
The `Node` class is the entry point for your application. It holds the manifest, reads configuration, and manages the lifecycle of publishers and subscribers.

**Usage Example:**
```cpp
#include "lean/node.hpp"

int main(int argc, char** argv) {
    lean::Node node(argc, argv, "my_node");
    return 0;
}
```

### `lean::Publisher<T>`
Creates a publisher for a specific POD message type. 

**Function:** 
Maps the shared memory for the topic and initializes the mailbox. Calling `.publish()` writes the data and increments the sequence lock twice (odd then even), subsequently waking up sleeping subscribers via a `FUTEX_WAKE` syscall.

**Usage Example:**
```cpp
#include "demo_pkg/msg/SensorData.hpp" // Auto-generated

auto pub = node.create_publisher<demo_pkg::msg::SensorData>("sensor_topic");

demo_pkg::msg::SensorData data;
data.id = 1;
data.temperature = 25.5;

pub->publish(data);
```

### `lean::Subscriber<T>`
Creates an event-driven subscriber that executes a callback whenever a new message is published.

**Function:** 
Spawns a background thread that uses `FUTEX_WAIT` to sleep until the sequence lock is incremented by a publisher. It then safely reads the data using the SeqLock pattern (verifying the sequence hasn't changed mid-read) and fires the callback.

**Usage Example:**
```cpp
#include <iostream>

auto sub = node.create_subscriber<demo_pkg::msg::SensorData>(
    "sensor_topic", 
    [](const demo_pkg::msg::SensorData& msg) {
        std::cout << "Received temp: " << msg.temperature << std::endl;
    }
);
```

**Expected Output:**
```text
Received temp: 25.5
```

---

## 7. Python Bindings

The Python bindings offer an identical API paradigm to C++, but implemented purely in Python using `ctypes` and `mmap` for extreme performance, effectively bypassing serialization overhead commonly found in Python IPC.

### `lean.Node`
Initializes a node context in Python.

**Usage Example:**
```python
from lean import Node
node = Node("my_python_node")
```

### `lean.Publisher`
**Function:** 
Uses `mmap` to link to the `/dev/shm` file and `ctypes.memmove` to blast the Python ctypes structure directly into shared memory. It executes raw `syscall(SYS_futex, ...)` to wake C++ and Python subscribers simultaneously.

**Usage Example:**
```python
from demo_pkg.msg import SensorData # Auto-generated ctypes class

pub = node.create_publisher("sensor_topic", SensorData)

msg = SensorData()
msg.id = 1
msg.temperature = 25.5
pub.publish(msg)
```

### `lean.Subscriber`
**Function:** 
A Python `threading.Thread` uses `ctypes` bindings to `libc.syscall` to achieve `FUTEX_WAIT` from Python. This allows the Python thread to sleep completely without consuming GIL or CPU cycles until a C++ or Python publisher writes to the topic.

**Usage Example:**
```python
def my_callback(msg):
    print(f"Received temp: {msg.temperature}")

sub = node.create_subscriber("sensor_topic", SensorData, my_callback)
node.spin() # Block main thread
```

**Expected Output:**
```text
Received temp: 25.5
```

---

## 8. Command Line Interface (CLI)

The `lean` CLI provides robust, ergonomic tooling for workspace management and introspection. It acts as a central hub, routing to Python utilities for scaffolding and to high-performance C++ binaries for real-time inspection.

---

### `lean create`
Scaffolds boilerplate code for workspaces and packages using built-in Jinja2 templates.

- **Workspace Creation**
  - **Command:** `lean create workspace <name>`
  - **Description:** Generates a new folder named `<name>`, sets up a basic `src/` directory, writes a root `CMakeLists.txt` configured for the Lean registry, and places a `.lean_workspace` marker file.
  - **Example:**
    ```bash
    $ lean create workspace demo_ws
    [SUCCESS] Created workspace 'demo_ws'
    ```

- **Package Creation**
  - **Command:** `lean create pkg <name>`
  - **Description:** Must be executed inside a Lean workspace. Generates a package directory under `src/` with subdirectories for `msg`, `config`, `launch`, and `nodes`. It also auto-generates a package `CMakeLists.txt` and a dummy C++ node template.
  - **Example:**
    ```bash
    $ lean create pkg demo_pkg
    [SUCCESS] Created package 'demo_pkg'
    ```

---

### `lean launch`
Executes Python-based launch files for starting multiple nodes, managing parameters, and directing standard output.

- **Command (By Package):** `lean launch <package> <launch_file.py> [args...]`
- **Command (By Path):** `lean launch <path_to_launch_file.py> [args...]`
- **Description:** Resolves the launch file from the specified package's `launch/` directory, or uses the direct file path, and executes it via Python 3, passing along any trailing arguments.
- **Example:**
    ```bash
    $ lean launch demo_pkg my_launch.py arg1=value
    ```

---

### `lean node`
High-performance C++ tool to inspect the state of active nodes on the system.

- **`lean node list`**
  - **Description:** Reads `/dev/shm` to find all active Node manifests. Prints out the active nodes and their Process IDs (PIDs). It also automatically cleans up "ghost nodes" (manifests left behind by nodes that crashed or died unexpectedly without cleaning up).
  - **Example:**
    ```bash
    $ lean node list
    Active Nodes:
      demo_node [PID: 12345]
    ```

- **`lean node info <node_name>`**
  - **Description:** Inspects the shared memory manifest of a specific node and prints its PID, the total count and names of topics it is currently publishing, and the total count and names of topics it is currently subscribed to.
  - **Example:**
    ```bash
    $ lean node info demo_node
    Node: demo_node
      PID: 12345
      Publishers: (1)
        - /sensor_topic
      Subscribers: (0)
    ```

---

### `lean topic`
High-performance C++ tools to inspect, measure, and interact with the shared memory topics.

- **`lean topic list`**
  - **Description:** Lists all active topics currently mapped in `/dev/shm` along with their message type.
  - **Example:**
    ```bash
    $ lean topic list
    Active Topics:
      /sensor_topic   [demo_pkg::msg::SensorData]
    ```

- **`lean topic echo <topic_name>`**
  - **Description:** Subscribes to the specified topic using `futex` waiting (zero CPU spinning) and prints every new payload as formatted JSON to standard output. Requires the workspace registry to be compiled to map the raw bytes to JSON.
  
- **`lean topic hz <topic_name>`**
  - **Description:** Subscribes to the topic and calculates the publishing rate (Hz) and the exact period (microseconds) between messages in real-time.

- **`lean topic info <topic_name>`**
  - **Description:** Provides detailed information about a topic. It cross-references all active node manifests to show which nodes are currently publishing to and subscribing to this topic.
  - **Example:**
    ```bash
    $ lean topic info /sensor_topic
    Topic: /sensor_topic
    Type:  demo_pkg::msg::SensorData

    Publishers: (1)
      - demo_node

    Subscribers: (0)
    ```

- **`lean topic pub <topic_name> <pkg_name/msg_name> <json_data>`**
  - **Description:** Python utility to inject a single message into a topic from the CLI. It dynamically imports the generated `ctypes` bindings and uses `json` to populate the struct fields, handling nested arrays or bounded vectors, before publishing.
  - **Example:**
    ```bash
    $ lean topic pub /sensor_topic demo_pkg/SensorData '{"id": 2, "temperature": 26.0}'
    Published to /sensor_topic: {"id": 2, "temperature": 26.0}
    ```

---

### `lean bag`
A fast, C++ based data recording and playback system for Lean topics. Data is saved natively to the widely supported MCAP format.

- **`lean bag record <output_file.mcap> [options]`**
  - **Description:** Subscribes to active topics and writes them to disk in MCAP format. The tool extracts the `.msg` schema definitions directly from shared memory and embeds them into the MCAP file for self-contained portability.
  - **Options:**
    - `--regex <pattern>`: Record only topics whose names match the given regular expression (Default: `.*` records all).
    - `-t, --topics <topics...>`: Record only the explicitly specified space-separated list of topics.
  - **Example:**
    ```bash
    $ lean bag record my_recording.mcap --regex "/sensor_.*"
    ```

- **`lean bag play [options] <input_file.mcap>`**
  - **Description:** Reads an MCAP file and plays back the messages into the Lean shared memory system, recreating the topics and retaining the original timing.
  - **Options:**
    - `-r, --rate <multiplier>`: Speed up or slow down playback (Default: `1.0`).
    - `-l, --loop`: Loop the playback indefinitely.
    - `-s, --step`: Manual step mode. Pauses before each message and requires the user to press 'Enter' to advance.
  - **Example:**
    ```bash
    $ lean bag play -l -r 2.0 my_recording.mcap
    ```

- **`lean bag info <file.mcap>`**
  - **Description:** Parses an MCAP file summary block and prints statistics: file name, total duration (in seconds), total message count, and a per-topic breakdown showing message counts and schema names.
