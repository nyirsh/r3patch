# Changelog

## 1.1

- PS3HEN support: the installer installs r3patch on PS3HEN too, and it starts each time HEN is enabled. Holding R2 while enabling HEN skips it, as all plugins
- Mamba support: on Mamba the installer adds r3patch to Mamba's own list, mamba_plugins_kernel.txt. Uninstalling removes it from both lists
- PS3HEN and Mamba are not tried on a console yet: please report how it goes
- README: install, uninstall and recovery steps for users first

## 1.0

- First release: rePatch for the PS3. Modded game files in /dev_hdd0/rePatch/<TITLE ID>/ are loaded in place of the game's own
- Runs as a Cobra kernel plugin on 4.91 to 4.93 CEX, from boot, for every game launch
- Installer app (r3patch-installer.pkg): installs, updates and uninstalls the plugin from the XMB, no PC needed
- Checked on 4.93 CEX with Cobra 8.5 and an HDD game; discs, ISOs, JB folders and Mamba are not checked yet
