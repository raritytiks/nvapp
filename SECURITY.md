# Security

Please report security problems privately, with **[Report a vulnerability](https://github.com/raritytiks/nvapp/security/advisories/new)**
on the Security page, not in a public issue. Only the newest version on `main` gets fixes. This is a free-time project, so
an answer can take some days.

These parts matter most:

- `helper/` runs as root, through polkit or at every start of the computer.
- `layer/` and `cuda/` are loaded into games and CUDA programs.
- `run/` starts games with changed environment variables.

nvapp has no accounts, collects nothing and has no server.
