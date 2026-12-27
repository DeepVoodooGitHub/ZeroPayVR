# ZeroPayVR – Blueprint readability standards

Applies to every Blueprint change, by people or by agents through MCP. Do not rearrange unrelated existing
sections, and never change behaviour only to improve layout.

## Layout

1. Execution runs left to right on one main row per event or function. Insert new steps inline on that row and move
   the following nodes of the same flow right if needed, instead of placing them above, below or behind it.
2. No backward exec wires. A failure or alternative branch drops below the main row and ends there (error message,
   return, reset). Keep it out of other sections' comment boxes unless it belongs there.
3. Pure nodes (getters, conversions, comparisons) sit directly below or left of the node that consumes them. A
   variable getter can feed several pins; do not duplicate it just to shorten a wire.
4. Long exec wires between sections run through reroute knots placed in the empty gaps between comment boxes, at
   right angles. Never run them diagonally across other sections.
5. Spacing: about 40–80 units between nodes on a row, so that pins and titles stay readable at zoom −4.
6. Several glue nodes that do one thing (convert, check, append, branch) become one C++ helper or Blueprint function
   with a clear name. Example: `AddUnresolvedDependencies` (Missing / All Resolved) replaced five nodes.

## Comments

7. One comment box per logical step, with a short title that says what the step does and why
   ("Never replace the files of a mounted mod"). New boxes must not overlap existing boxes or headers.
8. Node notes (the speech bubble) explain non-obvious conditions, ordering requirements and cross-asset effects.

## Agents working through MCP

* MCP places a node exactly where `CreateNode` (`pos`) or `SetNodePosition` puts it. There is no automatic placement
  unless a layout tool is called. `ArrangeNodes` / `ArrangeGraphLayered` are not suitable for existing graphs (they
  moved nodes into other sections); use them only on a new, empty function graph, and check the result.
* Create comment boxes with an explicit rectangle; sizing from node estimates is unreliable.
* Always check the finished graph visually: the SlateInspector toolset can open the Blueprint editor, jump to a node
  through Find Results and screenshot the graph panel. Fix overlaps before saving.
* Save each changed asset explicitly, keep a backup of the original, and never save an asset that was changed only
  by an experiment.
* Do not compile `EUW_ZP_ModioWindow` while its window is open (it crashes the editor); save it and let it compile on
  load.
