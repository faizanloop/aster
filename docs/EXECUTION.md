# Running and recovering programs

Press **F4** and run `py print(19*23)` in Core, Studio or Developer. Aster starts a fresh MicroPython process and the Terminal should display `437`. In Studio or Developer, `cc int main(void){return 27;}` runs TinyCC and then the compiled program. The Terminal should display `Exit status 27`.

## What the kernel checks

1. The [runner](../kernel/runner.c) prepares one job at a time. Hosted programs use private scratch files in `/work` and `/tmp`. Project inputs are copies. A successful project may return a requested new text file to Home.
2. The [ELF loader](../kernel/memory.c) checks the entire x86-64 program table before allocating the address space. It rejects overlapping load pages, out-of-bounds segments, a requested executable stack and an entry outside executable file bytes. It checks locally compiled programs again when they start.
3. Code runs in ring 3 with separate page tables and a guard below the main stack. A code page cannot gain write permission, even after its access is temporarily removed. A data page cannot gain execute permission. Hosted `mmap` denies executable anonymous memory and writable scratch files. The experimental Rust toolchain's musl loader has a narrow exception for executable mappings from its read-only `/rust/` pack.
4. When a program faults, Aster stops the job and reports a cause such as `Program stopped (invalid instruction).` The kernel keeps room for a stop message even if the program fills its output buffer. You can run another command immediately. If a job is waiting for input, **Ctrl+C** stops it.

This policy excludes JIT compilers that turn writable buffers into executable code. It cannot establish that an accepted binary behaves safely. Use disposable virtual machines and keep private data outside the guest. See [Security](../SECURITY.md).

## Verify the behavior

Run the host checks with GCC and Python. The guest checks also need a Studio or Developer build and QEMU.

```sh
python3 tests/test_execution.py
python3 tests/runtime.py --execution-on media/workshop-studio --evidence ./execution-evidence
```

The host test exercises the loader and memory policy with simulated physical frames. The guest test compiles C samples, checks mapping restrictions and invalid buffer handling, then verifies a controlled program stop and a subsequent JavaScript result on the desktop. It compares the disposable Home disk before and after shutdown.
