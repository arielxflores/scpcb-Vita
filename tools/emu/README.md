# Running the Vita build in Vita3K

Used for the shader bank (`tools/bake_shaders.sh`), the profile (`tools/clang_pgo.sh`) and automated tests
(`scp_run.sh`). The emulator's speed says nothing about the Vita's; what runs and what is drawn does.

The tools were used with [Vita3K](https://github.com/Vita3K/Vita3K) commit `a01f2b1` on Linux (Ubuntu 24.04),
headless under Xvfb with the OpenGL renderer (llvmpipe), with `vita3k-a01f2b1-local.patch` applied: file writes
are flushed (a game that brings the emulator down still leaves its whole log), and a fault prints the guest's
registers (`v3k_gdb.sh` runs a Debug build under gdb for that).

Setup:

```
sudo apt-get install -y xvfb imagemagick libgl1-mesa-dri
mkdir -p ~/.config/Vita3K ~/.local/share/Vita3K/Vita3K/ux0/user/00
cp tools/emu/config.yml ~/.config/Vita3K/          # then set pref-path in it to your Vita3K data folder
cp tools/emu/user.xml ~/.local/share/Vita3K/Vita3K/ux0/user/00/
```

and in `tools/local.env`:

```
V3K=/path/to/Vita3K                    # the binary
SCP_DATA=/path/to/the/unpacked/data    # the scpcb/data folder of scpcb-Vita-data.zip, unpacked
LIBSHACCCG=/path/to/libshacccg.suprx   # from your own Vita (for the shader compiler)
```

Then `tools/emu/scp_run.sh scp-vita-1.vpk 600 test bench` runs the benchmark tour for up to 600 seconds and leaves
the log and a screenshot every 10 seconds in `emu-results/test-1/`.

Notes: pass the VPK as a relative path or let the script copy it (Vita3K takes arguments starting with `/` as
options); console mode (`-z`) does not work for this game, Xvfb does; the Vulkan renderer on lavapipe does not.
