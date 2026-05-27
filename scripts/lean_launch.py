#!/usr/bin/env python3
import os
import subprocess
import threading
import time
import sys

class LeanLauncher:
    def __init__(self, cli_args=None):
        self.nodes = []
        self.running_processes = {}
        self.is_shutting_down = False
        self.print_lock = threading.Lock()
        self.global_overrides = []
        
        if cli_args:
            i = 1
            while i < len(cli_args):
                if cli_args[i] == "--set" and i + 1 < len(cli_args):
                    self.global_overrides.extend(["--set", cli_args[i+1]])
                    i += 2
                else:
                    i += 1

    def _find_workspace_root(self):
        try:
            current_dir = os.path.abspath(os.path.dirname(sys.argv[0]))
        except:
            current_dir = os.path.abspath(os.getcwd())
            
        while True:
            if os.path.exists(os.path.join(current_dir, ".lean_workspace")):
                return current_dir
            parent = os.path.dirname(current_dir)
            if parent == current_dir:
                break
            current_dir = parent
        
        return os.path.abspath(os.getcwd())

    def _resolve_executable(self, pkg_name, node_name):
        ws_root = self._find_workspace_root()
        
        possible_paths = [
            os.path.join(ws_root, "build", "src", pkg_name, node_name),
            os.path.join(ws_root, "build", pkg_name, node_name),
            os.path.join(ws_root, "build", node_name),
            os.path.join(ws_root, "install", "bin", node_name)
        ]
        
        for p in possible_paths:
            if os.path.exists(p):
                return p
                
        print(f"\033[33m[WARNING]\033[0m Could not find executable for {pkg_name}/{node_name} in workspace {ws_root}. Relying on system PATH.")
        return node_name

    def sweep_shm(self):
        with self.print_lock:
            print("\033[36m[LAUNCHER]\033[0m Sweeping /dev/shm...")
        os.system("rm -f /dev/shm/lean_*")

    def add_node(self, pkg_name, node_name, args=None, core=None, color="0", respawn=False):
        if args is None:
            args = []
            
        cmd_args = args + self.global_overrides
        
        cmd = self._resolve_executable(pkg_name, node_name)
        
        full_cmd = []
        if core is not None:
            full_cmd.extend(["taskset", "-c", str(core)])
        full_cmd.append(cmd)
        full_cmd.extend(cmd_args)

        self.nodes.append({
            "name": node_name,
            "cmd": full_cmd,
            "color": color,
            "respawn": respawn
        })

    def _stream_reader(self, pipe, name, color, is_error):
        prefix = f"[\033[{color}m{name}\033[0m]"
        # To avoid color bleed, reset at the end of the prefix, and print the raw line
        for line in iter(pipe.readline, b''):
            decoded_line = line.decode('utf-8', errors='replace').rstrip()
            with self.print_lock:
                if is_error:
                    # Highlight the entire line in red if it's stderr, but keep prefix its own color
                    print(f"{prefix} \033[31m{decoded_line}\033[0m", flush=True)
                else:
                    print(f"{prefix} {decoded_line}", flush=True)

    def _spawn_node(self, node_config):
        cmd = node_config["cmd"]
        name = node_config["name"]
        color = node_config["color"]
        
        print(f"\033[36m[LAUNCHER]\033[0m Spawning {name}: {' '.join(cmd)}")
        
        # We use unbuffered output so python threads don't block
        env = os.environ.copy()
        env["PYTHONUNBUFFERED"] = "1"
        
        ws_root = self._find_workspace_root()
        generated_path = os.path.join(ws_root, "build", "generated")
        lean_pkg_path = os.path.dirname(os.path.abspath(__file__))
        
        paths_to_add = f"{generated_path}:{lean_pkg_path}"
        if "PYTHONPATH" in env:
            env["PYTHONPATH"] = f"{paths_to_add}:{env['PYTHONPATH']}"
        else:
            env["PYTHONPATH"] = paths_to_add
        
        proc = subprocess.Popen(
            cmd,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            env=env
        )

        out_thread = threading.Thread(target=self._stream_reader, args=(proc.stdout, name, color, False), daemon=True)
        err_thread = threading.Thread(target=self._stream_reader, args=(proc.stderr, name, color, True), daemon=True)
        
        out_thread.start()
        err_thread.start()

        self.running_processes[name] = {
            "process": proc,
            "config": node_config,
            "out_thread": out_thread,
            "err_thread": err_thread
        }

    def _respawn_worker(self, node_config):
        name = node_config["name"]
        print(f"\033[33m[WATCHDOG]\033[0m Node '{name}' died. Cooldown 1.0s...")
        time.sleep(1.0)
        if not self.is_shutting_down:
            print(f"\033[33m[WATCHDOG]\033[0m Respawning '{name}'...")
            self._spawn_node(node_config)

    def spin(self):
        for node in self.nodes:
            self._spawn_node(node)

        print("\033[36m[LAUNCHER]\033[0m All nodes spawned. Spin loop active.")

        try:
            while True:
                time.sleep(0.1) # 10Hz Watchdog

                for name, pdata in list(self.running_processes.items()):
                    proc = pdata["process"]
                    config = pdata["config"]
                    
                    retcode = proc.poll()
                    if retcode is not None:
                        del self.running_processes[name]
                        if not self.is_shutting_down:
                            if config["respawn"]:
                                # Start respawn worker in background to handle cooldown without blocking watchdog
                                threading.Thread(target=self._respawn_worker, args=(config,), daemon=True).start()
                            else:
                                print(f"\033[31m[WATCHDOG]\033[0m Node '{name}' exited with code {retcode}. No respawn requested.")
        
        except KeyboardInterrupt:
            print("\n\033[36m[LAUNCHER]\033[0m Caught KeyboardInterrupt. Shutting down...")
            self.is_shutting_down = True
            
            for name, pdata in self.running_processes.items():
                print(f"\033[36m[LAUNCHER]\033[0m Terminating {name}...")
                proc = pdata["process"]
                proc.terminate()
            
            # Wait for graceful shutdown
            for name, pdata in self.running_processes.items():
                try:
                    pdata["process"].wait(timeout=2.0)
                except subprocess.TimeoutExpired:
                    print(f"\033[31m[LAUNCHER]\033[0m {name} did not terminate. Killing...")
                    pdata["process"].kill()

            self.sweep_shm()
            print("\033[36m[LAUNCHER]\033[0m Shutdown complete.")
