# HewnHome

House plans as detailed as the pro tools, without the learning curve. HewnHome is a desktop app for small contractors and homeowners: draw rooms, and it builds the walls, dimensions and a printable plan for you.

Status: early scaffold (phase 1a). Mac first, Windows later from the same code.

## What works today

- **Starter templates:** File > New from template… starts from a finished plan instead of a blank page: a 3 bed 2 bath ranch (1,568 sq ft), a two-story 3 bed 2.5 bath with a stair (1,664 sq ft), a detached two-car garage with a 16' overhead door, or a 600 sq ft backyard cottage (ADU). Each comes with walls, rooms and floors, doors, windows, kitchen and bath fixtures and a roof, all editable.
- **Room presets and furniture:** the Presets tool (G) drops a ready room in one click: bedrooms, baths, kitchen, living, dining, office, laundry, closets, mudroom and a two-car garage. Each comes with walls, its fixtures and, if "Add furniture" is ticked, beds, sofas, tables, desks and shelves. Cmd+R turns a preset before you place it. Furniture has its own layer, shows in 3D and stays out of the materials list.
- **Trace a sketch:** Sketch > Trace a sketch… puts a phone photo, scan or PDF page of a drawing under the current floor. Click both ends of a line you know the length of and type it (like 40') to set the scale, then draw walls and rooms right over it. Move, turn, fade, hide or remove it from the Sketch menu. The sketch saves with the plan but never prints. (PDFs need Qt's PDF module, which Homebrew's Qt includes.)
- **Site plan:** "Show: Site plan" puts the house on its lot with property lines, setback lines, the roof edge, decks, a driveway from a street-facing garage door, the street, a north arrow, and the distance from the house to every lot line. Floors > Site and lot… takes the lot size, setbacks, where the house sits, north and the street name, and warns when the house breaks a setback. Once the lot is set, the site plan leads the plan set (A-0) and the driveway slab joins the materials list and estimate.
- **Sections and wall details:** View > Sections… shows a building section cut across the house (marked "A" on the floor plans) with footings, slab or crawlspace, floors, walls, openings, ceiling, attic insulation and the roof, plus a typical wall section from footing to roof with every layer called out: footing and rebar, slab or stem wall and sill, plates, studs and insulation, sheathing and wrap, your siding, trusses, sheathing and your roofing, fascia and soffit. Both follow the foundation, wall, roof and finish settings, and they print as a Sections sheet in the plan set.
- **Kitchen and bath elevations:** View > Kitchen and bath elevations… draws every kitchen, bath and laundry wall that has cabinets, appliances or fixtures against it, as seen from inside the room: base and wall cabinets with doors and drawers, counters and backsplash, sink and faucet, range with a hood (vented outside, or under a cabinet), fridge, dishwasher, vanity with mirror, toilet, tub or shower with tile, washer and dryer, outlets and switches, and the room's windows and doors. Widths are dimensioned along the floor and heights at the side, with the wall paint and floor noted. They print six to a sheet in the plan set.
- **Export for CAD (DXF):** File > Export for CAD (DXF)… writes every floor plan, side by side, as an AutoCAD DXF file that AutoCAD, DraftSight, LibreCAD, SketchUp and other CAD programs open. Things are sorted onto standard US National CAD Standard layers (A-WALL, A-DOOR, A-GLAZ, A-AREA-IDEN, A-FLOR-CASE, P-FIXT, E-DEVC, I-FURN, A-ANNO-DIMS and so on), in inches or millimetres to match the plan. For DWG, open the DXF in AutoCAD and save it as DWG; DWG itself is a closed format.
- **Toolbar:** one button per kind of thing (Select, Wall, Room, Door, Window, Stairs, Cabinets, Deck, Annotate), with the active tool's versions on the bar right below it, like CAD wall and door pickers. Tap Space from any tool to go back to Select (hold Space and drag to pan).
- **Dark plan:** the plan draws on a dark background by default, with light walls and symbols, which is easier on the eyes. View > Dark plan (Cmd+Shift+D) switches to white paper. Printing and PDFs always use white paper.
- **Room tool (R):** click two corners. The room gets a name and live square footage, and its outside walls are built for you (turn off "Build walls around rooms" on the options bar to draw just the room). Ready-made rooms (G) are on the same bar.
- **Any-shape rooms (P):** on the Room tool's bar, click corner by corner for L-shaped or angled rooms, with 15° angle snapping and typed side lengths. Click the first corner, double-click or press Return to finish; Backspace removes the last corner.
- **Wall tool (W):** pick the wall type on the options bar: outside wall (2x6 or 2x4), inside wall (I), plumbing wall (2x6 inside) or a 42" half wall. Click to click, walls chain together. Snaps to a 6" grid, wall ends, other walls and 15° angles, with a live dimension while you draw. Esc or double-click stops.
- **Typed lengths:** while drawing a wall, type `12' 6"`, `14` (feet) or `3.5m` and press Return; the wall goes toward the mouse. While drawing a room, type a size such as `12 x 14`.
- **Door (D) and Window (N):** pick a style on the options bar (hinged, double, sliding, pocket, bifold or garage doors; fixed, sliding, casement or double-hung windows), point at a wall to see a live preview with the distances to the wall ends, and click to place it.
- **Rooms share walls:** a room drawn against existing walls only builds the walls that are missing, and an inside wall drawn clean across a room splits it into two rooms.
- **Deck (K):** click two corners (or type a size like `12 x 16`) for a deck or porch. The side against the house gets a ledger and the open sides a railing; boards run along the house. Drag corners to reshape. In Details set its name, height above the ground and railing (it warns when a deck 30" or higher has none). It shows in 3D and elevations, and the materials list adds deck boards, joists, rim and ledger, beams, posts, footings, hangers, ledger fasteners, screws and railing parts. Wall dimensions move out past decks.
- **Dimension (M):** click two points (wall ends and corners snap, or type a length), then move to one side and click to place the line. Drag it nearer or further later; in Details, write your own label such as "Verify in field" or flip it to the other side.
- **Note (T):** click and type a note, on one line or several. Notes scale with the plan, print on the plan set and have their own Notes layer. Drag to move; change the words in Details.
- **Select (V):** drag a corner to reshape walls and rooms together, drag a wall to push it in or out (joined walls stretch to follow), drag a door or window to slide it along its wall. Drag empty space to select an area; Delete removes. Deleting a wall removes its doors and windows.
- Automatic wall dimensions in feet and inches, merged wall outlines at corners.
- **Copy, paste, duplicate (Cmd+C, Cmd+V, Cmd+D), mirror (Edit menu) and rotate 90° (Cmd+R, Shift+Cmd+R):** a selected room brings its walls, doors and windows. Select all and mirror to flip a whole plan. Arrow keys move the selection 6" (Shift: 1').
- **Details panel:** select one wall, room, door or window to change it in plain terms. Walls have type, length, thickness and height; a square-cornered room stays square when you change a wall's length. Rooms have a name, area and perimeter. Doors and windows have a style (hinged, double, sliding patio, pocket or bifold doors; fixed, sliding, casement or double-hung windows), flip swing and flip hinge buttons, width, height, sill and distance from the corner.
- Layers panel (Walls, Doors and windows, Rooms, Dimensions) to show or hide.
- Undo and redo for every change.
- Save and open `.hewn` files (readable JSON).
- **Autosave and recovery:** unsaved work is copied a few seconds after each change (and every minute). If HewnHome quits unexpectedly, the next start offers to recover the plan.
- Export to PDF on 11x17 paper at the largest standard scale that fits (1/4" = 1'-0" for most houses), with a title block.
- **Stairs (S):** click where the bottom step starts, then the way up. Risers and treads are worked out from the floor-to-floor height within the usual code limits (7 3/4" maximum riser, 10 1/2" treads). Switch between straight and L-shaped stairs, change the width or turn them in the Details panel. The floor above gets a stairwell opening wherever a tread would have less than 6'8" headroom, with a 36" guard rail on its open sides (not along walls or where you step off). The plan shows the hole, the guard and the rest of the stair dashed with DN; the 3D view cuts the hole and adds the rail; the materials list adds doubled header joists, guard rail and balusters.
- **Automatic roof:** click Roof… and pick hip or gable, a slope from 3 in 12 to 12 in 12, and the overhang. The roof sits on the top floor's outside walls and rebuilds itself as you change them. L, T and other square-cornered shapes get proper hips, valleys and gables; houses with angled walls get a hip roof over their outer outline. The plan shows the eaves dashed with ridges, hips and valleys, and the 3D view shows the roof with fascia and gable walls.
- **Materials list:** File > Materials and costs… (the Costs button) works out studs, plates, headers, sheathing, house wrap, insulation, drywall, mud and tape, primer and paint, flooring per room, baseboard and casings, doors and windows by size, stair stringers and treads, and roofing (sheathing, shingle bundles, underlayment, drip edge, ridge cap). Save it as a spreadsheet (CSV) or a printable PDF.
- **Cost estimates:** every item in the materials list gets a typical US price (lumber by size and length, windows by size and style, cabinets by width), scaled for your region. Type your supplier's price into any Unit price cell and it is kept with the plan. Labour is added per trade, plus installed allowances for what the plan doesn't draw yet (foundation, plumbing rough-in, heating and cooling, wiring, permits), then sales tax, overhead and profit, and contingency. You get a total and a cost per square foot, and can save it as a spreadsheet or PDF. It is a budget figure, not a bid.
- **Foundation plans:** Floors > Foundation… picks a slab on grade or a crawlspace on stem walls and sets footing width and thickness, frost depth, stem wall height and slab thickness. "Show: Foundation plan" draws it from the first floor's outside walls: slab and thickened edge or stem wall and footing, girders on piers with the joist direction for a crawlspace, anchor bolts, overall dimensions and plain-language notes. It is sheet S-1 of the plan set, and the materials list and cost estimate include the concrete, rebar, vapor barrier, gravel, bolts, sill and, for a crawlspace, the girders, joists and subfloor.
- **Framing plans:** "Show: Framing plan" draws the active floor's framing: every stud at 16" on centre, king and jack studs and a sized header at each door and window (two-ply lumber from a span table, LVL past 8'; flat 2x4 in non-bearing inside walls), doubled framing around stair openings, and an arrow for the floor joists or roof trusses overhead, with notes. The plan set adds a framing sheet for each floor.
- **Plumbing and heating/cooling plans:** "Show: Plumbing plan" lays out drains (sized by fixture, with the building drain out to the sewer, cleanouts and stacks from upper floors), vents through the roof for each wet room, and hot and cold PEX from the water heater to every fixture. "Show: Heating and cooling plan" lays out a trunk duct, a supply register per 150 sq ft of each room near its outside wall, a central return and bedroom jump ducts, bath fans, and the equipment sized from floor area. Both are schematic sheets in the plan set (P and M), and their pipe, duct and equipment take the place of the plumbing and HVAC allowances in the cost estimate.
- **Cabinets and fixtures (F):** pick from kitchen (base, sink, wall and pantry cabinets, island, refrigerator, range, dishwasher), bath (toilet, vanities, tub, shower) and laundry (washer, dryer, water heater). Click near a wall and the item backs up against it facing the room, and cabinets close up into a run. Drag to move, change width from standard sizes or turn it in Details. They show in 3D and on the materials list with countertop length.
- **Electrical (F, Electrical group):** outlets, GFCI outlets, switches and 3-way switches, wall lights, ceiling and recessed lights, ceiling fans, smoke alarms and bath fans, drawn with the usual plan symbols on their own Electrical layer. Wall devices snap to the wall face and can sit over cabinets; set their height in Details. The materials list counts the devices, wall and ceiling boxes (fan-rated for fans) and cover plates.
- **Outside finishes:** click Finishes… to pick the siding (fiber cement or vinyl lap, board and batten, cedar shingles, stucco or brick), the roofing (asphalt shingles, standing seam metal or concrete tile) and the siding, roof and trim colours. The 3D view shows them with casings around doors and windows, the elevations draw the siding courses, battens or brick and the roofing pattern in the chosen colours with a finish note, and the materials list switches to the right products: planks, squares, bundles, bricks and mortar, J-channel, corner boards, casing, fascia, soffit, gutters, paint, and shingles, metal panels or tile.
- **Inside finishes:** select a room to set its floor (luxury vinyl plank, hardwood, laminate, carpet, tile or sealed concrete) and wall paint colour. Naming a room Bath, Kitchen or Bedroom picks the usual floor. The plan hints at tile and board floors, the 3D view shows floor and paint colours on each side of every wall, and the materials list gives each room's flooring with boxes or square yards, cement board, thinset, grout, pad and underlayment, and wall paint by colour.
- **Elevations (Cmd+E):** View > Elevations… shows the front, back and both sides drawn from the model, with hidden lines removed, a ground line and floor, wall-top and ridge heights. Save all four on one 11x17 sheet (A-2) at a standard scale.
- **Guided steps:** a bar under the toolbar walks through Rooms, Doors and windows, Floors and stairs, Kitchen and bath, Roof and Plan set. Each step ticks itself off as the plan fills in, picks the right tool when clicked and says what to do in plain words.
- **Plan set (Cmd+Shift+P):** File > Export plan set… saves one PDF with a sheet per floor plan, the elevations and the materials list, each with a title block.
- **Metric units:** View > Metric units shows and accepts metres and millimetres, uses a 100 mm grid, prints at 1:50 or 1:100 on A3, and new plans remember the choice. The materials list stays in US lumber sizes.
- **Remodel mode:** draw or trace the house as it is, then Remodel > Mark whole floor as existing. Draw the new work as usual, and mark walls, doors, windows and fixtures to be removed (Remodel menu, or "Work" in Details). The plan shows new walls solid, existing walls light grey and demolition dashed, and plan sheets get a remodel legend with notes. 3D, elevations, sections and the roof show the house after demolition. The materials list counts only new work, with a Demolition section (wall removal by the foot, doors, windows, fixtures, infill and a roll-off dumpster sized to the debris). Remodel settings… says whether the foundation, roof and siding stay. DXF export puts existing and demolished walls on A-WALL-EXST and A-WALL-DEMO.
- **Floors:** add a floor above (optionally starting with the outside walls of the floor below), an empty floor or a basement from the Floors menu, and switch floors in the toolbar. The floor below shows as faint outlines and its wall ends are snap points, so upper walls stack cleanly. The 3D view shows the current floor and everything below it.
- **3D view (Cmd+3):** shows the house beside the plan and updates as you draw: walls with door and window openings, window glass and room floors. Drag to turn, right-drag to move, scroll to zoom, double-click to reset. The sun casts real shadows; pick morning, noon, afternoon or evening in View > Sun (north comes from Site and lot). View > Walk through (Cmd+Shift+W) puts you outside the front door at eye height: W A S D or the arrows to walk, Shift to hurry, drag to look, Page Up/Down to change floors, Esc to stop. Walls stop you and doorways let you through. View > Save 3D picture… saves the view as a large PNG or JPEG for clients.
- Scroll to zoom, middle-drag or hold Space and drag to pan, Cmd+0 to fit.

## Build on macOS

```sh
brew install cmake ninja qt
cmake --preset macos-debug
cmake --build --preset macos-debug
ctest --preset macos-debug
open build/macos-debug/src/app/HewnHome.app
```

Requires Qt 6.4 or newer and CMake 3.21 or newer. On Linux, use the `linux-debug` preset with your distribution's Qt 6 packages.

## Layout

```
src/core/   hewn_core: model, units, geometry, snapping, file format (no UI code)
src/app/    HewnHome app: main window, plan canvas, tools, undo commands, PDF export
tests/      unit tests for the core (Qt Test)
docs/       roadmap and architecture
```

See [docs/roadmap.md](docs/roadmap.md) for the plan.

## Mac installer

The **release** workflow (`.github/workflows/release.yml`) builds `HewnHome-<version>.dmg` for Apple silicon and Intel Macs (macOS 12 or later) with Qt 6.8 LTS. Run it from the Actions tab (the .dmg appears under Artifacts), or push a tag such as `v0.2.0` to attach it to a GitHub release.

Without signing secrets the app is signed ad hoc: it opens with right-click > Open the first time. To make a signed, notarized .dmg that opens with a double-click, add these repository secrets (Settings > Secrets and variables > Actions):

| Secret | What it is |
|---|---|
| `MACOS_CERTIFICATE` | Your "Developer ID Application" certificate exported from Keychain Access as a .p12, then base64 encoded (`base64 -i cert.p12 \| pbcopy`) |
| `MACOS_CERTIFICATE_PASSWORD` | The password you gave the .p12 when exporting it |
| `MACOS_SIGN_IDENTITY` | The certificate's name, such as `Developer ID Application: Your Name (TEAMID)` |
| `APPLE_ID` | The Apple ID email of your developer account |
| `APPLE_TEAM_ID` | Your 10-character team ID (developer.apple.com > Account > Membership) |
| `APPLE_APP_PASSWORD` | An app-specific password from account.apple.com > Sign-In and Security |

To build a .dmg on your own Mac: build Release, then run `packaging/macos/make-icns.sh` and `packaging/macos/make-dmg.sh build/src/app/HewnHome.app HewnHome.dmg` (the same secrets as environment variables turn on signing and notarizing).

