# HemoPulse Verified Environment

## Platform
- **OS:** Ubuntu 24.04.5 LTS (WSL2)
- **Kernel:** `6.18.58.1-microsoft-standard-WSL2`
- **Virtual env:** `hemo`
- **Verified branch:** `docs/contract-v1.2.1`

## Core Build & Embedded Toolchain
| Tool | Version |
| :--- | :--- |
| Git | `2.43.0` |
| GNU Make | `4.3` |
| Host GCC | `13.3.0` (`gcc (Ubuntu 13.3.0-6ubuntu2~24.04.2)`) |
| ARM GCC | `13.2.1 20231009` (`arm-none-eabi-gcc 15:13.2.rel1-2`) |
| Binutils (`size`, `objdump`, `nm`) | `GNU 2.42` (`2.42-1ubuntu1+23`) |
| QEMU ARM | `8.2.2` (`Debian 1:8.2.2+ds-0ubuntu1.20`) |

## Analysis & Python Tooling
| Tool | Version |
| :--- | :--- |
| Python | `3.12.3` |
| Bear | `3.1.3` |
| cppcheck | `2.13.0` |
| pytest | `9.2.0` |
| ruff | `0.17.8` |

## Pinned `third_party/` Commits (Read-Only)
| Dependency | Version | Commit SHA |
| :--- | :--- | :--- |
| FreeRTOS-Kernel | `V11.3.0` | `9b777ae5c5b8e9e456065a00294d1e5f5f9facf5` |
| Unity | `v2.7.0` | `b6763fbd9cedfacaa89e2ad9fd00d615a234e355` |

## Verification Commands
Run inside WSL2 at `~/hemopulse`:
- `./scripts/verify_env.sh`
- `./scripts/smoke.sh`