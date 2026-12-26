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

Neden only reads. It never deletes or changes anything, and needs no password: for a package that can
go, it shows the `pacman` command to run yourself. Folders only root can read are counted, not explained.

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
| `C` | Copy the command that removes the package |
| `O` | Show in the file manager |
| `R` | Scan again |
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

### An icon in the theme's colors

With Omarchy's Papercraft icons, Neden's icon follows the themes that come with Omarchy. Under any
other theme it keeps its own yellow one. The install above sets this up by adding two files:

- `~/.config/omarchy/hooks/theme-set.d/neden-icon`
- `~/.config/omarchy/icons/papercraft/neden.svg.tpl`

### Removing it

```bash
xargs rm < build/install_manifest.txt
rm -f ~/.config/omarchy/hooks/theme-set.d/neden-icon ~/.config/omarchy/icons/papercraft/neden.svg.tpl
omarchy-theme-set-icons
```

## License

MIT
