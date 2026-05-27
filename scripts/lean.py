import os
import ctypes
import mmap
from dataclasses import dataclass

# Setup libc futex bindings
libc = ctypes.CDLL("libc.so.6")
SYS_futex = 202  # Linux syscall number for x86_64
FUTEX_WAIT = 0
FUTEX_WAKE = 1
INT_MAX = 2147483647

def futex_wait(addr, val):
    libc.syscall(SYS_futex, addr, FUTEX_WAIT, val, None, None, 0)

def futex_wake(addr):
    libc.syscall(SYS_futex, addr, FUTEX_WAKE, INT_MAX, None, None, 0)

class MailboxHeader(ctypes.Structure):
    _pack_ = 64  # alignas(64)
    _fields_ = [
        ("type_name", ctypes.c_char * 64),
        ("sequence", ctypes.c_uint32),
        ("_padding", ctypes.c_char * 60)
    ]

class Publisher:
    def __init__(self, topic_name: str, msg_cls):
        self.msg_cls = msg_cls
        clean_name = topic_name.replace('/', '__')
        self.shm_name = f"lean_topic_{clean_name}"
        
        # Total size is header + msg size
        self.total_size = ctypes.sizeof(MailboxHeader) + ctypes.sizeof(msg_cls)
        
        # Try to open existing, or create new shm block
        self.fd = os.open(f"/dev/shm/{self.shm_name}", os.O_CREAT | os.O_RDWR, 0o666)
        os.ftruncate(self.fd, self.total_size)
        
        self.mm = mmap.mmap(self.fd, self.total_size, flags=mmap.MAP_SHARED, prot=mmap.PROT_READ | mmap.PROT_WRITE)
        
        # Map header and write type_name
        self.header = MailboxHeader.from_buffer(self.mm)
        self.header.type_name = msg_cls.get_type_name().encode('utf-8')
        
        # Map payload exactly after header
        self.payload = msg_cls.from_buffer(self.mm, ctypes.sizeof(MailboxHeader))
        self.seq_addr = ctypes.addressof(self.header) + MailboxHeader.sequence.offset

    def publish(self, msg_instance):
        # Python assignment using ctypes
        ctypes.memmove(ctypes.addressof(self.payload), ctypes.addressof(msg_instance), ctypes.sizeof(self.msg_cls))
        
        # Atomic sequence updates (simplified for GIL)
        seq = self.header.sequence
        self.header.sequence = seq + 2
        
        # Wake subscribers
        futex_wake(self.seq_addr)

    def close(self):
        del self.payload
        del self.header
        self.mm.close()
        os.close(self.fd)

class Subscriber:
    def __init__(self, topic_name: str, msg_cls, callback=None):
        self.msg_cls = msg_cls
        clean_name = topic_name.replace('/', '__')
        self.shm_name = f"lean_topic_{clean_name}"
        
        self.total_size = ctypes.sizeof(MailboxHeader) + ctypes.sizeof(msg_cls)
        while True:
            try:
                self.fd = os.open(f"/dev/shm/{self.shm_name}", os.O_RDWR)
                break
            except FileNotFoundError:
                import time
                time.sleep(0.01)
                
        self.mm = mmap.mmap(self.fd, self.total_size, flags=mmap.MAP_SHARED, prot=mmap.PROT_READ | mmap.PROT_WRITE)
        
        self.header = MailboxHeader.from_buffer(self.mm)
        self.payload = msg_cls.from_buffer(self.mm, ctypes.sizeof(MailboxHeader))
        self.seq_addr = ctypes.addressof(self.header) + MailboxHeader.sequence.offset
        
        self.last_seq = self.header.sequence
        if self.last_seq % 2 != 0:
            self.last_seq -= 1
            
        self.running = True
        self.callback = callback
        self.worker = None
        
        if self.callback:
            import threading
            self.worker = threading.Thread(target=self._listen, daemon=True)
            self.worker.start()

    def _listen(self):
        while self.running:
            try:
                msg = self.wait_for_message()
                if self.running and msg is not None:
                    self.callback(msg)
            except Exception as e:
                if self.running:
                    print(f"[Subscriber] Callback error: {e}")

    def wait_for_message(self):
        while self.running:
            seq1 = self.header.sequence
            if seq1 % 2 != 0 or seq1 == self.last_seq:
                futex_wait(self.seq_addr, seq1)
                continue
            
            seq2 = self.header.sequence
            if seq1 == seq2:
                self.last_seq = seq1
                # Copy into a standalone python object before returning
                msg_copy = self.msg_cls()
                ctypes.memmove(ctypes.addressof(msg_copy), ctypes.addressof(self.payload), ctypes.sizeof(self.msg_cls))
                return msg_copy
        return None
                
    def close(self):
        self.running = False
        futex_wake(self.seq_addr)
        if self.worker:
            self.worker.join()
        del self.payload
        del self.header
        self.mm.close()
        os.close(self.fd)

class Node:
    def __init__(self, node_name: str):
        self.node_name = node_name
        self.publishers = []
        self.subscribers = []
        
    def create_publisher(self, topic_name: str, msg_cls):
        pub = Publisher(topic_name, msg_cls)
        self.publishers.append(pub)
        return pub
        
    def create_subscriber(self, topic_name: str, msg_cls, callback=None):
        sub = Subscriber(topic_name, msg_cls, callback)
        self.subscribers.append(sub)
        return sub
        
    def spin(self):
        import time
        while True:
            try:
                time.sleep(0.1)
            except KeyboardInterrupt:
                break
                
    def close(self):
        for sub in self.subscribers:
            sub.close()
        for pub in self.publishers:
            pub.close()
