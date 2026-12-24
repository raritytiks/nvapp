# Contributing

Pull requests are welcome. For anything large, please open an issue first.

## Rules

- **Nothing from NVIDIA or from games**: no libraries, headers, documentation, logos or cover pictures. Interfaces are
  described in your own words and code.
- **No binary files**, except PNG pictures in `docs/`, without metadata.
- **Nothing private**: no user names, home folders, host names or Steam IDs, also not in pictures and logs.
- **Say what you tested**, on which card, driver and desktop. "Not tested" is a fine answer.
- `helper/` runs as root, and `layer/`, `cuda/` and `run/` are loaded into other people's games. Changes there should be
  small and easy to read, and every value that comes in must be checked.

By contributing you agree that your work is published under the [MIT license](LICENSE).

## Checks

Every pull request is built and tested on Arch Linux and Debian 13, without an NVIDIA card. You can run the same on your computer:

```sh
bash .github/check-files.sh
bash .github/check-build.sh
```

The second needs the packages listed in `.github/workflows/check.yml`. For a first pull request, a maintainer starts the
checks by hand. Every change is read by a maintainer before it is merged.

## Releases

For maintainers: set the version in `CMakeLists.txt`, `packaging/PKGBUILD` and `data/*.metainfo.xml`, describe it in
`CHANGELOG.md`, and push the tag `v<version>`. GitHub then builds the packages and drafts a release. Install the packages
from the draft before you publish it, a published release cannot be changed any more.
