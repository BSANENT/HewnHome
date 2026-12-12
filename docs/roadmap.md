# HewnHome roadmap

The full roadmap and architecture doc lives in Claude Docs:
https://claude.ai/artifact/9xjViuKRVFgoASRfaWLGNF

## Summary

**Audience:** small contractors and homeowners, not architects. Every feature must let a first-time user get a correct result without a manual.

**Phase 1 (MVP), Draw a plan.** Walls with snapping, live dimensions, rooms with names and area, doors and windows, layers, undo/redo, save/open, PDF plan sheets, basic 3D view. Done when a real house plan prints to scale as a PDF.
- 1a (this scaffold): the 2D editor.
- 1b: 3D view (Qt RHI via QRhiWidget) and Open CASCADE geometry.

**Phase 2, Build it for me.** Rooms auto-build walls everywhere, automatic gable and hip roofs, multiple floors and stairs, elevations and sections, materials list, cabinets and fixtures, guided step bar, Advanced mode, Windows build. Done when a homeowner builds a 2-storey house in under 2 hours.

**Phase 3, Permit-ready.** Plan-set templates and title blocks, framing plans, electrical and plumbing, site plan, cost estimate, DXF, code checks, Python scripting, renders. Done when a plan set is accepted by a building department.

## Architecture rules

- `hewn_core` is plain C++ plus QtCore. No widgets, no GUI.
- The model stores millimetres. Imperial or metric is display only.
- Views never change the model directly. Tools create `QUndoCommand`s and push them onto the document's undo stack.
- `.hewn` files are versioned JSON. Bump `kFormatVersion` and add a migration when the layout changes.
