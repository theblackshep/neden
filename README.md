# Neden

![Neden listing leftover packages](docs/screenshot.png)

*Neden* is Turkish for *why*. It says why each package and file on an
[Omarchy](https://omarchy.org) or Arch Linux computer is there, and which ones were left behind.

- **Packages** lists the ones nothing needs any more, the ones only optional features use, and the
  ones added on purpose beyond Omarchy's own. `A` lists every other package too, with what brought it
  in, and opening one lists the files it installed.
- **Leftover files** lists what nothing installed explains: settings of removed packages, folders of
  programs that aren't there, downloads pacman never finished, and system files no package owns.
- **All files** goes through the whole disk, largest first, with the reason for each file and folder.

Neden needs no password and never deletes anything for good. `Delete` moves a leftover in your home
folder to the trash, after asking. For a package, or a leftover only root can remove, it shows the
command to run yourself, and it offers nothing for a system file it can't explain. Folders only root can read are counted, not explained.

The reasons come from pacman's database and log, from where a file is, and from its name. A folder
matched by its name can be wrong, so look inside before deleting one.

## Shortcuts

| Key | Action |
| --- | --- |
| `1` `2` `3` | Packages, leftover files, all files |
| `↑` `↓` `PgUp` `PgDn` | Move through the list |
| `Space` or `Enter` | Open the folder, or list the package's files |
| `Backspace` | Back |
| `A` | All packages, or only possible leftovers |
| `/` | Search; `Esc` clears it |
| `Delete` | Move the leftover to the trash |
| `C` | Copy the command that removes the package or leftover |
| `O` | Show in the file manager |
| `R` | Scan again, as the button beside the search does |
| `?` | Show every shortcut |
| `Q` | Quit |

## Building

On Omarchy everything it needs is already there. On another Arch system, install it first:

```bash
sudo pacman -S --needed base-devel cmake qt6-base qt6-declarative qt6-svg qt6-wayland
```

Then build it, and install it for your user so it shows up in the app launcher:

```bash
bin/build
bin/test
cmake --install build --prefix ~/.local
```

`NEDEN_ROOT=/mnt neden` looks at another system mounted under `/mnt`.

To remove it again:

```bash
xargs rm < build/install_manifest.txt
```

## License

MIT
