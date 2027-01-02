# GoldenGate

Runs macOS for Apple silicon directly on x86-64 Windows, without a hypervisor or virtual machine.
Pure C23, Windows APIs only, no third-party libraries. Needs an Arrow Lake processor.

- Mac programs are ordinary Windows processes with their memory mapped at its original addresses.
- arm64 code is translated to x86-64. Translations of Apple's system libraries are shared by all processes and kept between runs.
- XNU system calls, Mach messages and IOKit are reimplemented on top of Windows. Process 1 is Apple's own `launchd`.

## Build

Needs Visual Studio Build Tools with the Clang component and a Windows SDK.

```
build.cmd
```

## Use

Installing needs Developer Mode, for symbolic links, and about 40 GB of free space on an NTFS drive.

```
goldengate install <macos.ipsw> <root>
goldengate boot <root>
```

| Command | Purpose |
| --- | --- |
| `goldengate run <root> <program> [arguments]` | run a Mac program as the logged-in user |
| `goldengate sudo <root> <program> [arguments]` | run it as root |
| `goldengate ps <root>` | list processes and what each thread is waiting in |
| `goldengate stop <root>` | stop everything |

Set `GOLDENGATE_TRACE=1` to log system calls.

You supply your own copy of macOS, and Apple's licence terms apply to it. None of it is included here.
