# Road Rug technical design

## Contact and depth

Use persistent mesh edges and a scratch uniform grid for broad-phase candidates. Test swept primitive bounds padded by cloth thickness. Detect vertex–triangle and edge–edge proximity, preserve the previous side on crossing, and distribute unilateral normal and friction corrections over the participating vertices. Refit candidate bounds for each pass and use bounded substep travel. Keep the floor as an independent constraint. Measure candidate/solve cost, stretch, retained layer separation, and resting speed. Use one shared camera-depth rule for picking and rasterization.

## Desktop icons

Keep native scanning and add a separate optional Shell icon controller. Each persisted pose has a stable Shell parsing name, a position in device-independent units relative to its display, and an explicit back-to-front order. Draw one alpha-composited surface per display below all rug layers. Resolve pointer selection from front to back. Delegate activation and item menus to the Shell and keep layout gestures independent from filesystem operations. Keep the native desktop visible until the controller has a ready replacement and can restore native visibility after an unexpected exit. Recover both layers when Explorer replaces its windows.

## Resizing

Use dedicated overlay handles and a per-scene resize transaction anchored to the opposite edge or corner. Compute requested dimensions in DIPs, limit to a valid work-area footprint, and update the cloth rest lengths and current pose together. Preserve material coordinates, angular placement and motion where possible. Finish the transaction with grid resampling if dimensions merit another particle spacing. Keep presets as shortcuts and expose exact width/height and aspect lock without a restart.

## Verification

Run MSVC Release builds and CTest before each merge. Add deterministic geometry and integration tests as implementations land. Exercise the interactive Explorer session and report separately where a test uses synthetic windows or Shell items.
