# The case

Making the shell for the pet. Two tools, both free and open source, both
installed without root:

| Tool | Version | Role |
| --- | --- | --- |
| **FreeCAD** | 26.3 (AppImage, `~/Applications/FreeCAD.AppImage`) | the GUI: open a model, sketch, measure, tweak by hand |
| **build123d** | 0.14 (Python, `~/cad/venv`) | the design itself: a Python program that emits the STLs |

`trimesh` lives in the same venv, only to check that the meshes are watertight.

## Update: SOMA is now the primary tool

The CAD work moved to **SOMA 1.1.0** (`~/Applications/SOMA`), a desktop app
where an agent writes CadQuery and SOMA builds, shows and exports it. It brings
its own Python, CadQuery, CalculiX and Git, has an MCP server so an agent can
drive it, and can verify printability with numbers:

```
soma analyze thickness   Body: 1.99 mm to 71.32 mm, nothing below 1.20 mm
soma analyze overhang    Body: 0.0 deg, nothing above 45.0 deg
```

The project lives in `~/tamagotchi-cad`, with the workflow written down in
`docs/WORKFLOW.md` there.

That makes the FreeCAD + build123d pair below the *second* opinion rather than
the main tool. It is still worth keeping for one job: re-measuring SOMA's
exports from outside. Reading a SOMA-built STEP back with build123d is how the
parameter change from 60 to 63 mm was confirmed as 63.00 x 40.00 x 27.00 mm -
an independent check that the export really carries the geometry.

## Why this pair

FreeCAD 26.3 is the current release (checked against the GitHub releases API, not
memory - the project stopped using `1.0`-style numbers). The two things that used
to make FreeCAD painful for this kind of work are fixed in the 1.x line: the
**topological naming problem** (a fillet no longer breaks when an earlier
dimension changes) and a built-in **Assembly** workbench.

build123d is the modern code-CAD library: it drives **OpenCascade**, the same
B-rep kernel behind FreeCAD, so models are exact geometry rather than meshes and
export as STEP for FreeCAD or any other CAD system.

The reason to put the design in code rather than clicks is the reason this file
exists at all: a case that is a program can be **regenerated, diffed and
reviewed**, and a change of one number (wall thickness, screen spacing) reruns
in seconds. A community comment on Hacker News put it well - parametric CAD is
less a concept sketchpad and more *"a programming language that can be compiled
to gcode"*.

## Installed with no root

There is no passwordless `sudo` on this machine, and Ubuntu 24.04 refuses
`pip install --user` (PEP 668). So:

```bash
# GUI: an AppImage needs no install at all
mkdir -p ~/Applications
curl -L -o ~/Applications/FreeCAD.AppImage \
  https://github.com/FreeCAD/FreeCAD/releases/download/26.3/FreeCAD_26.3-Linux-x86_64.AppImage
chmod +x ~/Applications/FreeCAD.AppImage
~/Applications/FreeCAD.AppImage --console --version   # -> FreeCAD 26.3.0

# code CAD: a venv, so nothing outside ~/cad is touched
python3 -m venv ~/cad/venv
~/cad/venv/bin/pip install build123d trimesh
```

A launcher was added at `~/.local/share/applications/freecad.desktop`, so FreeCAD
appears in the application menu. Note `--version` on its own prints nothing;
`--console --version` is the one that answers.

## Generating the case

```bash
~/cad/venv/bin/python tools/case/enclosure.py --out build/case --svg
```

```
base: 110.00 x 80.00 x 22.00 mm, volume 34.3 cm3, valid True
lid: 110.00 x 80.00 x 3.60 mm, volume 21.4 cm3, valid True
wrote build/case/base.stl and build/case/lid.stl
wrote build/case/base-iso.svg
wrote build/case/lid-iso.svg
base.stl watertight=True faces=3680 volume=34.26 cm3
lid.stl watertight=True faces=6220 volume=21.40 cm3
```

`--csv` prints the numbers without building anything, which is the quickest way
to check a dimension. The previews are committed as
[base-iso.svg](case/base-iso.svg) and [lid-iso.svg](case/lid-iso.svg).

`build/` is ignored by git: the STLs are output, the script is the design.

## What the parameters mean

| Name | Default | Notes |
| --- | --- | --- |
| `width`, `depth`, `height` | 110, 80, 22 mm | outer size |
| `wall` | 2.0 mm | two perimeters at 0.4 mm, plenty for a handheld |
| `floor` | 2.0 mm | |
| `lid_t` | 2.0 mm | face plate thickness |
| `lip` | 1.6 mm | the rim that drops inside the base and keeps the plate located |
| `clearance` | 0.25 mm | per side, between lip and wall |
| `corner` | 4.0 mm | outer corner radius |
| `screws` | True | four M2.5 self-tappers into printed bosses |
| `screw_hole` | 2.4 mm | pilot for M2.5 thread-forming screws |
| `boss_d` | 6.4 mm | boss outer diameter |

Openings are `Window` (rectangle), `Hole` (circle) and `Port` (a cut in a side
wall), all placed in millimetres from the centre of the face.

## Measure before trusting the openings

The windows default to **active display areas**, so each module's bezel hides
behind the face plate:

- 1.8" 128×160 TFT: active area about **28.0 × 35.0 mm** (the module PCB behind
  it is 35 × 50 mm - see [screens.md](screens.md))
- 0.96" 128×64 OLED: about **21.7 × 10.9 mm**

Measure yours. A window 0.5 mm too small hides pixels; 1 mm too large shows the
bezel edge.

## Printing

- **Orient the base open-side up**, no supports. The lid prints face-down, also
  without supports; the lip is 1.6 mm and bridges fine.
- 0.2 mm layers, 3 perimeters, 20-25 % infill. PETG if the case will live in a
  pocket or a hot car; PLA is fine indoors and prints sharper edges.
- The two protrusions to watch are the **bosses**: they are 6.4 mm across and
  reach up to the lid, so check them in the slicer preview.
- Screws are M2.5 self-tapping, 8-10 mm. If they strip, the pilot is 2.4 mm;
  drop it to 2.2 mm in the parameters.

## A bug worth remembering

The first lid came out **non-manifold** - 24,092 faces and `watertight=False`,
even though OpenCascade reported the solid as valid. The cause was filleting
*every* edge of the box used to cut the window: rounding its top and bottom rims
too left tangential contacts, and the slicer would have had to repair it. The
fix is one line - fillet only the vertical edges:

```python
cutter = fillet(cutter.edges().filter_by(Axis.Z), win.corner)
```

The tool now checks watertightness with trimesh after exporting, so this cannot
come back silently.

## Also considered

- **OpenSCAD** - same idea as build123d (code, parametric) but its own CSG
  language and no B-rep kernel, so no STEP export and fillets are painful.
- **CadQuery** - build123d's predecessor, same kernel; build123d has the nicer
  builder API and both speak Python.
- **Blender + CAD Sketcher** - great for art, wrong tool for tolerances.
- **Fusion 360 / Onshape** - excellent, but not open source; Onshape is
  browser-only and Fusion needs an account.
- **Text-to-CAD services** (Zoo and similar) exist and claim free tiers, but
  every one of them failed to load from this machine, so nothing here is based
  on them. The code-CAD route above needs no service at all.

Reddit was also unreachable for automated reading: the classic search returns a
login wall, `.json` and `.rss` both 403, and the public mirrors rate-limit. The
practitioner opinion quoted above came from Hacker News instead, which does
serve its API.
