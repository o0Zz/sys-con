# Building from source

Don't download the project as ZIP as it will not copy submodules properly, prefer a git clone:
`git clone --recurse-submodules -j8 https://github.com/o0Zz/sys-con.git`

> **Updating an existing clone?** The submodules moved from `lib/` to `external/`. After
> pulling, run `git submodule sync --recursive && git submodule update --init --recursive`,
> and delete any stale `build/` directory — a CMake cache from before the move still points
> at the old paths and fails with a confusing "not found" error.
> A leftover empty `lib/` directory can be removed by hand.

Like all other switch projects, you will need [devkitA64](https://switchbrew.org/wiki/Setting_up_Development_Environment) set up on your system.

## Setup your environment on windows:
Full procedure here: https://devkitpro.org/wiki/devkitPro_pacman

1) Add these variables to your environment system
```
DEVKITPRO=/opt/devkitpro
DEVKITARM=/opt/devkitpro/devkitARM
DEVKITPPC=/opt/devkitpro/devkitPPC
```

2) Download and install msys64: https://www.msys2.org/#installation
3) Open msys and type:
```
pacman-key --recv BC26F752D25B92CE272E0F44F7FD5492264BB9D0 --keyserver keyserver.ubuntu.com
pacman-key --lsign BC26F752D25B92CE272E0F44F7FD5492264BB9D0
wget https://pkg.devkitpro.org/devkitpro-keyring.pkg.tar.xz
pacman -U devkitpro-keyring.pkg.tar.xz
echo "[dkp-libs]" >> /etc/pacman.conf
echo "Server = https://pkg.devkitpro.org/packages" >> /etc/pacman.conf
echo "[dkp-windows]" >> /etc/pacman.conf
echo "Server = https://pkg.devkitpro.org/packages/windows/$arch/" >> /etc/pacman.conf
pacman -Syu
pacman -S switch-dev
```

## Install extra dependencies for sys-con
Open MSYS2 console from devkitA64 and type below commands:
```
pacman -S make
pacman -S git
pacman -S switch-libjpeg-turbo
pacman -S zip
pacman -S diffutils
make -C external/libnx install
```

## Build the project with Visual Studio Code

You need to select msys as default terminal in VSCode:
```
CTRL+SHIFT+P
Select "Terminal: Select default profile"
Select "msys2"
```

Then build:
```
CTRL+SHIFT+P
Select "Tasks: Run tasks"
Select "Build Release"
```

## Build the project directly from MSYS
Open MSYS console, move to the project root directory and use one of the following commands:
- `make -j8`: Build the project
- `make clean`: Cleans the project files (but not the dependencies).
- `make mrproper`: Cleans the project files and the dependencies.
- `make dist`: Clean, build and package sys-con into a zip (Similar to github release packages)
- `make distclean`: Same as `make dist`, but also cleans the dependencies first

Output folder will be there: `out/`
For an in-depth explanation of how sys-con works, see [ARCHITECTURE.md](ARCHITECTURE.md).

## Debug the application
In order to debug the application, you can directly refer to the logs available there: `/config/sys-con/log.txt`.
